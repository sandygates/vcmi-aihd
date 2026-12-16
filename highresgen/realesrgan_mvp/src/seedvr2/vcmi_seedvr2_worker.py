#!/usr/bin/env python3
"""Persistent SeedVR2 image worker used by the VCMI generator core."""

import argparse
import contextlib
import json
import os
import struct
import sys
import time
import traceback
from types import SimpleNamespace


def emit_protocol(stream, payload):
    stream.write(json.dumps(payload, ensure_ascii=False) + "\n")
    stream.flush()


def emit_response(stream, payload, response_path):
    emit_protocol(stream, payload)
    if response_path:
        temporary_path = response_path + ".tmp"
        with open(temporary_path, "w", encoding="utf-8") as output:
            json.dump(payload, output, ensure_ascii=False)
            output.flush()
            os.fsync(output.fileno())
        os.replace(temporary_path, response_path)


def parse_args():
    parser = argparse.ArgumentParser()
    parser.add_argument("--backend", required=True)
    parser.add_argument("--model-dir", required=True)
    parser.add_argument("--dit-model", required=True)
    parser.add_argument("--vae-model", required=True)
    parser.add_argument("--gpu", type=int, default=-1)
    parser.add_argument("--blocks-to-swap", type=int, default=16)
    parser.add_argument("--vae-tile-size", type=int, default=1024)
    parser.add_argument("--seed", type=int, default=42)
    parser.add_argument("--ready-file", default="")
    parser.add_argument("--debug", action="store_true")
    return parser.parse_args()


def make_inference_args(cli):
    return SimpleNamespace(
        model_dir=cli.model_dir,
        dit_model=cli.dit_model,
        resolution=1080,
        max_resolution=0,
        batch_size=1,
        uniform_batch_size=False,
        seed=cli.seed,
        prepend_frames=0,
        temporal_overlap=0,
        input_noise_scale=0.0,
        latent_noise_scale=0.0,
        color_correction="lab",
        dit_offload_device="cpu",
        vae_offload_device="cpu",
        tensor_offload_device="cpu",
        blocks_to_swap=max(0, min(32, cli.blocks_to_swap)),
        swap_io_components=True,
        vae_encode_tiled=True,
        vae_encode_tile_size=cli.vae_tile_size,
        vae_encode_tile_overlap=max(16, cli.vae_tile_size // 8),
        vae_decode_tiled=True,
        vae_decode_tile_size=cli.vae_tile_size,
        vae_decode_tile_overlap=max(16, cli.vae_tile_size // 8),
        tile_debug="false",
        attention_mode="sdpa",
        compile_dit=False,
        compile_vae=False,
        compile_backend="inductor",
        compile_mode="default",
        compile_fullgraph=False,
        compile_dynamic=False,
        compile_dynamo_cache_size_limit=64,
        compile_dynamo_recompile_limit=128,
        cache_dit=True,
        cache_vae=True,
        debug=cli.debug,
    )


def read_safetensors_header(path):
    with open(path, "rb") as stream:
        header_size = struct.unpack("<Q", stream.read(8))[0]
        return json.loads(stream.read(header_size).decode("utf-8"))


def is_convrot_int8_checkpoint(path):
    if not str(path).lower().endswith(".safetensors"):
        return False
    try:
        header = read_safetensors_header(path)
    except (OSError, ValueError, json.JSONDecodeError):
        return False
    comfy_quant = next(
        (info for key, info in header.items() if key.endswith(".comfy_quant")),
        None,
    )
    if comfy_quant is None:
        return False
    try:
        with open(path, "rb") as stream:
            header_size = struct.unpack("<Q", stream.read(8))[0]
            start, end = comfy_quant["data_offsets"]
            stream.seek(8 + header_size + start)
            descriptor = json.loads(stream.read(end - start).decode("utf-8"))
    except (OSError, KeyError, ValueError, json.JSONDecodeError):
        return False
    return (
        descriptor.get("format") == "int8_tensorwise"
        and bool(descriptor.get("convrot", False))
    )


def build_hadamard(size, torch, device, dtype):
    if size < 4 or (size & (size - 1)) != 0:
        raise ValueError(f"Unsupported ConvRot group size: {size}")
    h4 = torch.tensor(
        [[1, 1, 1, -1], [1, 1, -1, 1], [1, -1, 1, 1], [-1, 1, 1, 1]],
        dtype=dtype,
        device=device,
    )
    matrix = h4
    current = 4
    while current < size:
        matrix = torch.kron(matrix, h4)
        current *= 4
    if current != size:
        raise ValueError(f"Unsupported ConvRot group size: {size}")
    return (matrix / (size**0.5)).contiguous()


def dequantize_convrot_state_dict(path, torch, device, debug=None):
    from safetensors.torch import load_file

    started = time.perf_counter()
    state = load_file(path, device="cpu")
    quantized_bases = sorted(
        key[: -len(".weight_scale")]
        for key, tensor in state.items()
        if key.endswith(".weight_scale")
        and key[: -len(".weight_scale")] + ".weight" in state
        and state[key[: -len(".weight_scale")] + ".weight"].dtype == torch.int8
    )
    if not quantized_bases:
        return state

    compute_device = torch.device("cuda" if torch.cuda.is_available() else "cpu")
    hadamard_cache = {}
    with torch.inference_mode():
        for base in quantized_bases:
            quantized = state.pop(base + ".weight")
            scale = state.pop(base + ".weight_scale")
            descriptor = state.pop(base + ".comfy_quant", None)
            group_size = 256
            if descriptor is not None:
                try:
                    raw = bytes(descriptor.to("cpu", dtype=torch.uint8).tolist())
                    group_size = int(
                        json.loads(raw.decode("utf-8")).get("convrot_groupsize", 256)
                    )
                except (ValueError, TypeError, json.JSONDecodeError):
                    group_size = 256
            if quantized.ndim != 2 or quantized.shape[1] % group_size != 0:
                raise ValueError(
                    f"Unsupported ConvRot weight shape for {base}: "
                    f"{tuple(quantized.shape)} with group size {group_size}"
                )
            output_dtype = torch.float16
            cache_key = (group_size, compute_device, output_dtype)
            if cache_key not in hadamard_cache:
                hadamard_cache[cache_key] = build_hadamard(
                    group_size,
                    torch,
                    compute_device,
                    output_dtype,
                )
            matrix = hadamard_cache[cache_key]
            out_features, in_features = quantized.shape
            weights = (
                quantized.to(device=compute_device, dtype=torch.float32)
                * scale.to(device=compute_device, dtype=torch.float32)
            ).to(output_dtype)
            grouped = weights.reshape(
                out_features,
                in_features // group_size,
                group_size,
            )
            restored = torch.matmul(grouped, matrix.T).reshape(
                out_features,
                in_features,
            )
            state[base + ".weight"] = restored.to(
                device="cpu",
                dtype=output_dtype,
            ).contiguous()

    target_device = torch.device(device)
    if target_device.type != "cpu":
        for key in list(state):
            state[key] = state[key].to(target_device)
    elapsed = time.perf_counter() - started
    print(
        f"[vcmi] Dequantized {len(quantized_bases)} ConvRot INT8 tensors "
        f"to FP16 in {elapsed:.2f}s",
        file=sys.stderr,
        flush=True,
    )
    if "torch" in sys.modules:
        torch.cuda.empty_cache()
    return state


def install_convrot_support(model_loader, torch):
    original_loader = model_loader.load_quantized_state_dict

    def load_quantized_state_dict(
        checkpoint_path,
        device=torch.device("cpu"),
        debug=None,
    ):
        if is_convrot_int8_checkpoint(checkpoint_path):
            return dequantize_convrot_state_dict(
                checkpoint_path,
                torch,
                device,
                debug,
            )
        return original_loader(checkpoint_path, device=device, debug=debug)

    model_loader.load_quantized_state_dict = load_quantized_state_dict


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    if hasattr(sys.stderr, "reconfigure"):
        sys.stderr.reconfigure(encoding="utf-8", errors="replace")

    protocol_output = sys.stdout
    cli = parse_args()

    if cli.gpu >= 0:
        os.environ["CUDA_VISIBLE_DEVICES"] = str(cli.gpu)
        device_id = "0"
    else:
        device_id = "0"

    backend = os.path.abspath(cli.backend)
    if backend not in sys.path:
        sys.path.insert(0, backend)

    with contextlib.redirect_stdout(sys.stderr):
        import cv2
        import numpy as np
        import inference_cli
        import src.core.model_loader as seedvr2_model_loader
        import torch

        if not torch.cuda.is_available():
            raise RuntimeError("CUDA is not available in the SeedVR2 runtime.")

        install_convrot_support(seedvr2_model_loader, torch)
        inference_cli.debug.enabled = cli.debug
        inference_args = make_inference_args(cli)
        runner_cache = {}

    emit_protocol(protocol_output, {"ready": True, "backend": "seedvr2-python"})
    if cli.ready_file:
        temporary_ready = cli.ready_file + ".tmp"
        with open(temporary_ready, "w", encoding="utf-8") as output:
            json.dump(
                {"ready": True, "backend": "seedvr2-python"},
                output,
                ensure_ascii=False,
            )
            output.flush()
            os.fsync(output.fileno())
        os.replace(temporary_ready, cli.ready_file)

    while True:
        line = sys.stdin.readline()
        if not line:
            break
        line = line.strip()
        if not line:
            continue

        response_path = None
        try:
            request = json.loads(line)
            input_path = request["input"]
            output_path = request["output"]
            response_path = request.get("response")
            scale = int(request["scale"])
            if scale < 1:
                raise ValueError("Scale must be positive.")

            source = cv2.imread(input_path, cv2.IMREAD_UNCHANGED)
            if source is None:
                raise RuntimeError(f"Cannot read input image: {input_path}")
            if source.ndim == 2:
                rgb = cv2.cvtColor(source, cv2.COLOR_GRAY2RGB)
            elif source.shape[2] == 4:
                rgb = cv2.cvtColor(source, cv2.COLOR_BGRA2RGB)
            else:
                rgb = cv2.cvtColor(source, cv2.COLOR_BGR2RGB)

            source_height, source_width = rgb.shape[:2]
            target_width = source_width * scale
            target_height = source_height * scale
            inference_args.resolution = min(target_width, target_height)
            inference_args.max_resolution = max(target_width, target_height)
            inference_args.seed = int(request.get("seed", cli.seed))
            inference_args.blocks_to_swap = max(
                0, min(32, int(request.get("blocks_to_swap", cli.blocks_to_swap)))
            )

            frames = torch.from_numpy(
                (rgb.astype(np.float32) / 255.0)[None, ...]
            ).to(torch.float16)

            with contextlib.redirect_stdout(sys.stderr), torch.inference_mode():
                result = inference_cli._process_frames_core(
                    frames_tensor=frames,
                    args=inference_args,
                    device_id=device_id,
                    debug=inference_cli.debug,
                    runner_cache=runner_cache,
                )
            output = result[0].detach().cpu().numpy()
            output = np.clip(output, 0.0, 1.0)
            if output.shape[1] != target_width or output.shape[0] != target_height:
                output = cv2.resize(
                    output,
                    (target_width, target_height),
                    interpolation=(
                        cv2.INTER_AREA
                        if target_width < output.shape[1]
                        or target_height < output.shape[0]
                        else cv2.INTER_LANCZOS4
                    ),
                )
            output_bgr = cv2.cvtColor(
                (output * 255.0 + 0.5).astype(np.uint8),
                cv2.COLOR_RGB2BGR,
            )
            if not cv2.imwrite(output_path, output_bgr):
                raise RuntimeError(f"Failed to write output image: {output_path}")

            emit_response(protocol_output, {"ok": True}, response_path)
            del frames, result, output, output_bgr, rgb, source
        except Exception as exc:
            traceback.print_exc(file=sys.stderr)
            sys.stderr.flush()
            emit_response(
                protocol_output,
                {"ok": False, "error": str(exc)},
                response_path,
            )
            if "torch" in sys.modules:
                torch.cuda.empty_cache()


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Persistent Kandinsky-ImageSR-2.0 Flash worker used by the VCMI generator core."""

import argparse
import json
import os
import sys
import time
import traceback
from pathlib import Path

import numpy as np
from PIL import Image


def emit_protocol(stream, payload):
    stream.write(json.dumps(payload, ensure_ascii=False) + "\n")
    stream.flush()


def write_json_atomic(path, payload):
    if not path:
        return
    temporary_path = path + ".tmp"
    with open(temporary_path, "w", encoding="utf-8") as output:
        json.dump(payload, output, ensure_ascii=False)
        output.flush()
        os.fsync(output.fileno())
    os.replace(temporary_path, path)


def emit_response(stream, payload, response_path):
    emit_protocol(stream, payload)
    write_json_atomic(response_path, payload)


def parse_args():
    parser = argparse.ArgumentParser()
    parser.add_argument("--backend", required=True)
    parser.add_argument("--model-dir", required=True)
    parser.add_argument("--dit-model", required=True)
    parser.add_argument("--vae-model", default="")
    parser.add_argument("--gpu", type=int, default=-1)
    parser.add_argument("--creativity", type=int, default=4)
    parser.add_argument("--ready-file", default="")
    parser.add_argument("--telemetry-file", default="")
    return parser.parse_args()


def read_input_image(path, input_format, width, height):
    if input_format == "raw-rgba8":
        raw = Path(path).read_bytes()
        expected = width * height * 4
        if len(raw) != expected:
            raise ValueError(
                f"Unexpected raw-rgba8 size for {path}: {len(raw)} != {expected}"
            )
        rgba = np.frombuffer(raw, dtype=np.uint8).reshape((height, width, 4))
        return Image.fromarray(rgba[:, :, :3].copy(), "RGB")
    return Image.open(path).convert("RGB")


def write_output_image(image, path, output_format, expected_width, expected_height):
    rgb = image.convert("RGB")
    if rgb.size != (expected_width, expected_height):
        rgb = rgb.resize((expected_width, expected_height), Image.Resampling.LANCZOS)
    if output_format == "raw-rgb8":
        data = np.ascontiguousarray(np.asarray(rgb, dtype=np.uint8)).tobytes()
        expected = expected_width * expected_height * 3
        if len(data) != expected:
            raise ValueError(
                f"Unexpected raw-rgb8 output size: {len(data)} != {expected}"
            )
        Path(path).write_bytes(data)
        return
    rgb.save(path)


def write_telemetry(path, torch_module, *, active, oom_count, batch_size, last_step_ms):
    if not path:
        return
    alloc_mb = -1.0
    res_mb = -1.0
    if torch_module is not None and torch_module.cuda.is_available():
        try:
            alloc_mb = round(torch_module.cuda.memory_allocated() / (1024.0 * 1024.0), 1)
            res_mb = round(torch_module.cuda.memory_reserved() / (1024.0 * 1024.0), 1)
        except Exception:
            pass
    payload = {
        "pid": os.getpid(),
        "active": bool(active),
        "timestampMs": int(time.time() * 1000),
        "oomCount": int(oom_count),
        "residentOff": 0,
        "blocksToSwap": 0,
        "cpuDecodeActive": 0,
        "cpuDecodeCount": 0,
        "batchSize": int(batch_size),
        "lastStepMs": round(float(last_step_ms), 2) if last_step_ms >= 0 else -1.0,
        "lastVaeDecodeMs": -1.0,
        "torchVramAllocatedMb": alloc_mb,
        "torchVramReservedMb": res_mb,
    }
    try:
        write_json_atomic(path, payload)
    except Exception:
        pass


def main():
    args = parse_args()
    backend_dir = Path(args.backend)
    if str(backend_dir) not in sys.path:
        sys.path.insert(0, str(backend_dir))

    import torch
    from kandinsky_image_sr.quantization import load_quantized_pipeline

    if not torch.cuda.is_available():
        raise RuntimeError("CUDA GPU is required for Kandinsky-ImageSR-2.0 Flash.")

    device_index = args.gpu if args.gpu >= 0 else 0
    device = torch.device(f"cuda:{device_index}")
    torch.cuda.set_device(device)

    bundle_dir = Path(args.model_dir)
    weights_path = bundle_dir / args.dit_model
    if not weights_path.is_file():
        raise FileNotFoundError(f"Kandinsky weights not found: {weights_path}")

    creativity = max(0, min(8, int(args.creativity)))
    pipe = load_quantized_pipeline(str(bundle_dir), weights_path, device)
    pipe.enable_acceleration()

    # Warm up CUDA kernels so steady-state frame timing is smooth.
    warm_source = Image.fromarray(
        np.full((64, 64, 3), 127, dtype=np.uint8),
        "RGB",
    )
    with torch.inference_mode():
        _ = pipe(warm_source, upscale_factor=4, creativity=creativity)
    torch.cuda.synchronize(device)
    torch.cuda.empty_cache()

    oom_count = 0
    write_telemetry(
        args.telemetry_file,
        torch,
        active=True,
        oom_count=oom_count,
        batch_size=0,
        last_step_ms=-1.0,
    )
    ready_payload = {"ready": True, "backend": "kandinsky-python"}
    emit_protocol(sys.stdout, ready_payload)
    write_json_atomic(args.ready_file, ready_payload)

    for raw_line in sys.stdin:
        line = raw_line.strip()
        if not line:
            continue
        response_path = ""
        try:
            request = json.loads(line)
            if request.get("command") == "shutdown":
                break
            response_path = str(request.get("response") or "")
            scale = int(request.get("scale", 4))
            input_format = str(request.get("inputFormat") or "")
            output_format = str(request.get("outputFormat") or "")
            in_w = int(request.get("inputWidth", 0))
            in_h = int(request.get("inputHeight", 0))
            out_w = int(request.get("outputWidth", in_w * scale))
            out_h = int(request.get("outputHeight", in_h * scale))
            req_creativity = (
                max(0, min(8, int(request["creativity"])))
                if "creativity" in request
                else creativity
            )

            if "inputs" in request and "outputs" in request:
                input_paths = list(request["inputs"])
                output_paths = list(request["outputs"])
            else:
                input_paths = [request["input"]]
                output_paths = [request["output"]]
            if len(input_paths) != len(output_paths) or not input_paths:
                raise ValueError("Mismatched or empty input/output paths.")

            upscale_factor = 2 if scale == 2 else (1 if scale == 1 else 4)
            step_started = time.perf_counter()
            for src_path, dst_path in zip(input_paths, output_paths):
                pil_rgb = read_input_image(src_path, input_format, in_w, in_h)
                try:
                    with torch.inference_mode():
                        result = pipe(
                            pil_rgb,
                            upscale_factor=upscale_factor,
                            creativity=req_creativity,
                        ).images[0]
                except torch.cuda.OutOfMemoryError:
                    oom_count += 1
                    torch.cuda.empty_cache()
                    with torch.inference_mode():
                        result = pipe(
                            pil_rgb,
                            upscale_factor=upscale_factor,
                            creativity=req_creativity,
                        ).images[0]
                write_output_image(result, dst_path, output_format, out_w, out_h)

            torch.cuda.synchronize(device)
            elapsed_ms = (time.perf_counter() - step_started) * 1000.0
            write_telemetry(
                args.telemetry_file,
                torch,
                active=True,
                oom_count=oom_count,
                batch_size=len(input_paths),
                last_step_ms=elapsed_ms,
            )
            emit_response(sys.stdout, {"ok": True}, response_path)
        except Exception as exc:
            traceback.print_exc(file=sys.stderr)
            sys.stderr.flush()
            emit_response(
                sys.stdout,
                {"ok": False, "error": str(exc)},
                response_path,
            )

    write_telemetry(
        args.telemetry_file,
        torch,
        active=False,
        oom_count=oom_count,
        batch_size=0,
        last_step_ms=-1.0,
    )


if __name__ == "__main__":
    main()

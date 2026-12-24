#!/usr/bin/env python3
"""Persistent Kandinsky-ImageSR-2.0 Flash worker used by the VCMI generator core."""

import argparse
import ctypes
import json
import os
import sys
import time
import traceback
from pathlib import Path

import numpy as np
from PIL import Image


def lower_process_priority():
    if os.name != "nt":
        return
    try:
        kernel32 = ctypes.windll.kernel32
        BELOW_NORMAL_PRIORITY_CLASS = 0x00004000
        kernel32.SetPriorityClass(
            kernel32.GetCurrentProcess(),
            BELOW_NORMAL_PRIORITY_CLASS,
        )
    except Exception:
        pass


class _GpuDisplayPacer:
    """Periodic CUDA sync + brief sleep so Windows DWM can composite smoothly on shared display GPUs."""

    def __init__(self, torch_module, device):
        self._torch = torch_module
        self._device = device
        default_interval = 60.0 if os.name == "nt" else 0.0
        default_sleep = 18.0 if os.name == "nt" else 0.0
        try:
            interval_ms = float(
                os.environ.get("VCMI_GPU_YIELD_INTERVAL_MS", str(default_interval))
            )
        except ValueError:
            interval_ms = default_interval
        try:
            sleep_ms = float(
                os.environ.get("VCMI_GPU_YIELD_SLEEP_MS", str(default_sleep))
            )
        except ValueError:
            sleep_ms = default_sleep
        self._interval_s = max(0.0, interval_ms) / 1000.0
        self._sleep_s = max(0.0, sleep_ms) / 1000.0
        self._enabled = self._interval_s > 0.0 and self._sleep_s > 0.0
        self._last_yield = time.perf_counter()

    def reset(self):
        self._last_yield = time.perf_counter()

    def maybe_yield(self, *, force=False, sync_before_check=False):
        if not self._enabled:
            return
        if sync_before_check:
            self._torch.cuda.synchronize(self._device)
        now = time.perf_counter()
        if not force and (now - self._last_yield) < self._interval_s:
            return
        if not sync_before_check:
            self._torch.cuda.synchronize(self._device)
        time.sleep(self._sleep_s)
        self._last_yield = time.perf_counter()

    def attach_to_pipeline(self, pipe):
        if not self._enabled:
            return

        def _ff_hook(_module, inputs, _output):
            # Synchronize mid-image only on large token grids so async CUDA launches
            # cannot queue seconds of unbroken work ahead of Windows DWM.
            large_grid = False
            if inputs and hasattr(inputs[0], "ndim") and inputs[0].ndim >= 2:
                large_grid = inputs[0].shape[1] >= 2048
            self.maybe_yield(force=False, sync_before_check=large_grid)

        def _vae_hook(_module, _inputs, _output):
            self.maybe_yield(force=False, sync_before_check=True)

        blocks = getattr(getattr(pipe, "transformer", None), "visual_transformer_blocks", None)
        if blocks is not None:
            for index, block in enumerate(blocks):
                if index % 6 == 5:
                    ff = getattr(block, "feed_forward", None)
                    if ff is not None:
                        ff.register_forward_hook(_ff_hook)
        vae = getattr(pipe, "vae", None)
        if vae is not None:
            for submodule_name in ("encoder", "decoder"):
                submodule = getattr(vae, submodule_name, None)
                if submodule is not None:
                    submodule.register_forward_hook(_vae_hook)


def reclaim_vram_if_pressured(torch_module, device):
    try:
        free_bytes, _total_bytes = torch_module.cuda.mem_get_info(device)
        allocated_bytes = torch_module.cuda.memory_allocated(device)
        reserved_bytes = torch_module.cuda.memory_reserved(device)
        free_mb = free_bytes / (1024.0 * 1024.0)
        cached_unused_mb = max(0.0, (reserved_bytes - allocated_bytes) / (1024.0 * 1024.0))
        if free_mb < 1024.0 or cached_unused_mb > 512.0:
            torch_module.cuda.empty_cache()
    except Exception:
        pass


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
    lower_process_priority()
    args = parse_args()
    backend_dir = Path(args.backend)
    if str(backend_dir) not in sys.path:
        sys.path.insert(0, str(backend_dir))

    import torch
    from kandinsky_image_sr.quantization import load_quantized_pipeline

    torch.set_num_threads(max(1, min(4, os.cpu_count() or 4)))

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

    pacer = _GpuDisplayPacer(torch, device)
    pacer.attach_to_pipeline(pipe)

    # Warm up CUDA kernels so steady-state frame timing is smooth.
    warm_source = Image.fromarray(
        np.full((64, 64, 3), 127, dtype=np.uint8),
        "RGB",
    )
    with torch.inference_mode():
        _ = pipe(warm_source, upscale_factor=4, creativity=creativity)
    torch.cuda.synchronize(device)
    torch.cuda.empty_cache()
    pacer.reset()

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
                reclaim_vram_if_pressured(torch, device)
                pacer.maybe_yield(force=False)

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
            pacer.maybe_yield(force=False)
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

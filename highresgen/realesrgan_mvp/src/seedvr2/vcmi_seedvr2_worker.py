#!/usr/bin/env python3
"""Persistent SeedVR2 image and animation worker used by the VCMI generator core."""

import argparse
import collections
import contextlib
import gc
import json
import math
import os
import queue
import struct
import sys
import threading
import time
import traceback
from types import SimpleNamespace

try:
    import triton
    import triton.language as tl
    import triton.language.extra.cuda.libdevice as triton_libdevice
except Exception:
    triton = None
    tl = None
    triton_libdevice = None


if triton is not None:
    @triton.jit
    def _vcmi_quantize_rows_kernel(
        source,
        output,
        row_scale,
        K: tl.constexpr,
        BLOCK_K: tl.constexpr,
        SCALE_FLOOR: tl.constexpr,
    ):
        row = tl.program_id(0)
        offsets = tl.arange(0, BLOCK_K)
        maximum = 0.0
        for start in range(0, K, BLOCK_K):
            mask = start + offsets < K
            values = tl.load(
                source + row * K + start + offsets,
                mask=mask,
                other=0.0,
            )
            magnitude = tl.abs(values.to(tl.float32))
            maximum = tl.maximum(maximum, tl.max(magnitude, axis=0))
        maximum = tl.maximum(maximum, SCALE_FLOOR).to(tl.float16)
        tl.store(row_scale + row, maximum)
        multiplier = (127.0 / maximum.to(tl.float32)).to(tl.float16)
        for start in range(0, K, BLOCK_K):
            mask = start + offsets < K
            values = tl.load(
                source + row * K + start + offsets,
                mask=mask,
                other=0.0,
            )
            scaled = (values * multiplier).to(tl.float16)
            rounded = triton_libdevice.rint(scaled.to(tl.float32))
            rounded = tl.maximum(tl.minimum(rounded, 127.0), -127.0)
            tl.store(
                output + row * K + start + offsets,
                rounded.to(tl.int8),
                mask=mask,
            )


    @triton.jit
    def _vcmi_dequantize_epilogue_kernel(
        accum,
        row_scale,
        weight_scale,
        bias,
        output,
        N: tl.constexpr,
        BLOCK_N: tl.constexpr,
        HAS_BIAS: tl.constexpr,
    ):
        row = tl.program_id(0)
        offsets = tl.program_id(1) * BLOCK_N + tl.arange(0, BLOCK_N)
        mask = offsets < N
        acc = tl.load(
            accum + row * N + offsets,
            mask=mask,
            other=0,
        ).to(tl.float32)
        scale = tl.load(row_scale + row).to(tl.float32)
        weights = tl.load(weight_scale + offsets, mask=mask, other=0.0)
        value = (acc * scale) * weights
        if HAS_BIAS:
            value += tl.load(bias + offsets, mask=mask, other=0.0)
        tl.store(
            output + row * N + offsets,
            value.to(tl.float16),
            mask=mask,
        )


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


# Single-frame residency and BlockSwap budgets keep peak reserved VRAM below
# Windows WDDM shared-memory paging cliffs (~6.5 GiB on 8 GB GPUs) while
# preserving identical output-affecting parameters across GPUs.
DEFAULT_RESIDENT_MAX_PIXELS = 900_000
DEFAULT_SINGLE_NO_SWAP_MAX_PIXELS = 3_500_000
ADAPTIVE_BLOCK_SWAP_TIERS = (
    (DEFAULT_SINGLE_NO_SWAP_MAX_PIXELS, 0),
)
DEFAULT_BLOCKS_TO_SWAP = 16
MAX_BLOCKS_TO_SWAP = 32
BLOCK_SWAP_ESCALATION_STEPS = (16, 24, 32)
# Output-affecting temporal batching and VAE tiling are invariant across GPUs
# so identical inputs produce identical outputs on 6 GB through 32 GB cards.
DEFAULT_TEMPORAL_MAX_BATCH = 21
DEFAULT_DIT_NO_SWAP_MAX_PIXELS = 12_000_000
DEFAULT_DIT_FULL_SWAP_MAX_PIXELS = 24_000_000
DEFAULT_TEMPORAL_RESIDENT_MAX_PIXELS = 1_400_000
DEFAULT_GPU_BATCH_MAX_PIXELS = 650_000
DEFAULT_GPU_BATCH_MAX = 8
# 6 memory-scheduling tiers (32 / 24 / 16 / 12 / 8 / <=6 GB): control only
# residency, DiT offloading, BlockSwap, and independent single-frame batching.
# (min_vram_gib, single_resident_max_pixels, single_no_swap_max_pixels,
#  temporal_resident_max_pixels, dit_no_swap_max_pixels,
#  dit_full_swap_max_pixels, gpu_batch_max_pixels)
VRAM_PIXEL_BUDGET_TIERS = (
    (30.0, 24_000_000, 28_000_000, 28_000_000, 28_000_000, 96_000_000, 6_000_000),
    (22.0, 16_000_000, 20_000_000, 18_000_000, 18_000_000, 64_000_000, 4_000_000),
    (15.0,  8_000_000, 12_000_000,  8_000_000, 14_000_000, 48_000_000, 2_200_000),
    (11.0,  4_000_000,  8_000_000,  3_000_000, 10_000_000, 36_000_000, 1_400_000),
    (7.5,     900_000,  3_500_000,  1_400_000, 12_000_000, 24_000_000,   650_000),
    (0.0,     400_000,  1_800_000,          0,  4_000_000, 12_000_000,   300_000),
)


def compute_effective_vram_gib(total_vram_bytes, free_vram_bytes=None):
    if not total_vram_bytes:
        return None
    total_gib = float(total_vram_bytes) / (1024.0 ** 3)
    if free_vram_bytes is None:
        return total_gib
    free_gib = max(0.0, float(free_vram_bytes) / (1024.0 ** 3))
    # Account for ~1.5 GiB normal desktop/browser overhead so an 8 GB card stays
    # in the 8 GB tier while a heavily occupied card steps down cleanly.
    return min(total_gib, free_gib + 1.5)


def resolve_vae_tile_size(temporal_batch, default_tile_size):
    default_tile = max(64, int(default_tile_size))
    temporal_batch = max(1, int(temporal_batch))
    if temporal_batch <= 1:
        return default_tile
    # Fixed per-batch tile caps stay VRAM-invariant so identical inputs produce
    # identical tile seams across all GPUs. Causal temporal slicing (split_size=4)
    # bounds per-tile Conv3d activations to <=5 frames regardless of batch size.
    cap = (
        640 if temporal_batch <= 5
        else 576 if temporal_batch <= 9
        else 512
    )
    return min(default_tile, cap)


def resolve_vae_tile_overlap(tile_size):
    tile = max(64, int(tile_size))
    # Align to the 8x spatial VAE downscale factor; 40-48 px (5-6 latent
    # tokens) blends multi-frame seams cleanly while cutting redundant tile work.
    aligned = (tile // 12 // 8) * 8
    return min(64, max(16, aligned))


def resolve_vram_pixel_budgets(total_vram_bytes, free_vram_bytes=None, env=None):
    environ = os.environ if env is None else env
    single_resident = DEFAULT_RESIDENT_MAX_PIXELS
    single_no_swap = DEFAULT_SINGLE_NO_SWAP_MAX_PIXELS
    temporal_resident = DEFAULT_TEMPORAL_RESIDENT_MAX_PIXELS
    dit_no_swap = DEFAULT_DIT_NO_SWAP_MAX_PIXELS
    dit_full_swap = DEFAULT_DIT_FULL_SWAP_MAX_PIXELS
    gpu_batch = DEFAULT_GPU_BATCH_MAX_PIXELS
    effective_gib = compute_effective_vram_gib(total_vram_bytes, free_vram_bytes)
    if effective_gib is not None:
        for (
            min_gib,
            tier_single_resident,
            tier_single_no_swap,
            tier_temporal_resident,
            tier_dit_no_swap,
            tier_dit_full_swap,
            tier_batch,
        ) in VRAM_PIXEL_BUDGET_TIERS:
            if effective_gib >= min_gib:
                single_resident = tier_single_resident
                single_no_swap = tier_single_no_swap
                temporal_resident = tier_temporal_resident
                dit_no_swap = tier_dit_no_swap
                dit_full_swap = tier_dit_full_swap
                gpu_batch = tier_batch
                break

    if "VCMI_SEEDVR2_RESIDENT_MAX_PIXELS" in environ:
        single_resident = max(0, int(environ["VCMI_SEEDVR2_RESIDENT_MAX_PIXELS"]))
    if "VCMI_SEEDVR2_GPU_BATCH_MAX_PIXELS" in environ:
        gpu_batch = max(1, int(environ["VCMI_SEEDVR2_GPU_BATCH_MAX_PIXELS"]))
    return (
        single_resident,
        single_no_swap,
        temporal_resident,
        dit_no_swap,
        dit_full_swap,
        gpu_batch,
    )


def should_keep_models_resident(
    temporal_batch,
    model_width,
    model_height,
    blocks_to_swap,
    temporal_resident_max_pixels,
    single_resident_max_pixels=DEFAULT_RESIDENT_MAX_PIXELS,
):
    if int(blocks_to_swap) > 0:
        return False
    temporal_batch = max(1, int(temporal_batch))
    frame_pixels = int(model_width) * int(model_height)
    if temporal_batch <= 1:
        return frame_pixels <= int(single_resident_max_pixels)
    padded_pixels = temporal_batch * frame_pixels
    return padded_pixels <= int(temporal_resident_max_pixels)


def next_blocks_to_swap(current_blocks):
    current = max(0, int(current_blocks))
    for step in BLOCK_SWAP_ESCALATION_STEPS:
        if current < step:
            return step
    return MAX_BLOCKS_TO_SWAP


def next_oom_temporal_batch(current_batch):
    current = max(1, int(current_batch))
    for candidate in (13, 9, 5, 1):
        if current > candidate:
            return candidate
    return 1


def is_cuda_oom_error(exc, torch):
    for attr in ("OutOfMemoryError",):
        oom_type = getattr(torch, attr, None)
        if oom_type is not None and isinstance(exc, oom_type):
            return True
    cuda_oom_type = getattr(getattr(torch, "cuda", None), "OutOfMemoryError", None)
    if cuda_oom_type is not None and isinstance(exc, cuda_oom_type):
        return True
    message = str(exc).lower()
    return any(
        token in message
        for token in (
            "out of memory",
            "allocation on device",
            "cublas_status_alloc_failed",
            "cudnn_status_alloc_failed",
        )
    )


def clamp_blocks_to_swap(value):
    return max(0, min(MAX_BLOCKS_TO_SWAP, int(value)))


def generate_comfy_noise(latent, seed, dtype, torch):
    generator = torch.Generator(device="cpu").manual_seed(int(seed))
    noise_bcthw = torch.randn(
        (
            1,
            latent.shape[3],
            latent.shape[0],
            latent.shape[1],
            latent.shape[2],
        ),
        generator=generator,
        dtype=torch.float32,
    )
    return (
        noise_bcthw[0]
        .permute(1, 2, 3, 0)
        .to(device=latent.device, dtype=dtype)
        .contiguous()
    )


def resolve_blocks_to_swap(
    model_width,
    model_height,
    requested,
    configured,
    temporal_frames=1,
    resident_max_pixels=None,
    full_swap_max_pixels=None,
):
    if requested is not None:
        return clamp_blocks_to_swap(requested)
    if configured >= 0:
        return clamp_blocks_to_swap(configured)

    pixels = int(model_width) * int(model_height) * max(1, int(temporal_frames))
    if full_swap_max_pixels is not None and pixels > int(full_swap_max_pixels):
        return MAX_BLOCKS_TO_SWAP
    if resident_max_pixels is not None:
        return 0 if pixels <= int(resident_max_pixels) else DEFAULT_BLOCKS_TO_SWAP
    for max_pixels, blocks in ADAPTIVE_BLOCK_SWAP_TIERS:
        if pixels <= max_pixels:
            return blocks
    return DEFAULT_BLOCKS_TO_SWAP


def resolve_temporal_batch(frame_count, max_batch=None):
    frame_count = max(1, int(frame_count))
    if frame_count <= 1:
        return 1, 0

    if max_batch is None:
        max_batch = int(
            os.environ.get(
                "VCMI_SEEDVR2_TEMPORAL_MAX_BATCH",
                str(DEFAULT_TEMPORAL_MAX_BATCH),
            )
        )
    max_batch = max(1, int(max_batch))
    if max_batch < 5:
        return 1, 0

    # SeedVR2 causal video VAE uses 4n + 1 temporal batch sizes.
    desired_batch = (((frame_count - 1) + 3) // 4) * 4 + 1
    capped_batch = min(desired_batch, max_batch)
    batch = ((capped_batch - 1) // 4) * 4 + 1
    if batch < 5:
        return 1, 0
    overlap = 1 if batch < frame_count else 0
    return batch, overlap


def parse_args():
    parser = argparse.ArgumentParser()
    parser.add_argument("--backend", required=True)
    parser.add_argument("--model-dir", required=True)
    parser.add_argument("--dit-model", required=True)
    parser.add_argument("--vae-model", required=True)
    parser.add_argument("--gpu", type=int, default=-1)
    parser.add_argument("--blocks-to-swap", type=int, default=-1)
    parser.add_argument("--vae-tile-size", type=int, default=1024)
    parser.add_argument("--seed", type=int, default=0)
    parser.add_argument("--ready-file", default="")
    parser.add_argument("--telemetry-file", default="")
    parser.add_argument("--debug", action="store_true")
    return parser.parse_args()


class TelemetryTracker:
    """Writes live SeedVR2 runtime metrics atomically for GUI sampling."""

    def __init__(self, path="", torch_module=None):
        self._path = str(path or "")
        self._torch = torch_module
        self._lock = threading.Lock()
        self._state = {
            "pid": os.getpid(),
            "active": True,
            "timestampMs": int(time.time() * 1000),
            "oomCount": 0,
            "residentOff": 0,
            "blocksToSwap": 0,
            "cpuDecodeActive": 0,
            "cpuDecodeCount": 0,
            "batchSize": 0,
            "lastStepMs": -1.0,
            "lastVaeDecodeMs": -1.0,
            "torchVramAllocatedMb": -1.0,
            "torchVramReservedMb": -1.0,
        }

    def set_torch(self, torch_module):
        with self._lock:
            self._torch = torch_module

    def snapshot(self):
        with self._lock:
            return dict(self._state)

    def _sample_vram_locked(self):
        torch_mod = self._torch
        if torch_mod is None:
            return
        try:
            if torch_mod.cuda.is_available():
                mib = 1024.0 * 1024.0
                self._state["torchVramAllocatedMb"] = round(
                    float(torch_mod.cuda.memory_allocated()) / mib,
                    1,
                )
                self._state["torchVramReservedMb"] = round(
                    float(torch_mod.cuda.memory_reserved()) / mib,
                    1,
                )
        except Exception:
            pass

    def _flush_locked(self):
        if not self._path:
            return
        self._state["timestampMs"] = int(time.time() * 1000)
        payload = json.dumps(self._state, ensure_ascii=False)
        temporary_path = f"{self._path}.{os.getpid()}.tmp"
        for attempt in range(3):
            try:
                directory = os.path.dirname(self._path)
                if directory:
                    os.makedirs(directory, exist_ok=True)
                with open(temporary_path, "w", encoding="utf-8") as output:
                    output.write(payload)
                    output.flush()
                os.replace(temporary_path, self._path)
                return
            except OSError:
                if attempt < 2:
                    time.sleep(0.01)

    def update(self, sample_vram=True, **fields):
        with self._lock:
            self._state.update(fields)
            if sample_vram:
                self._sample_vram_locked()
            self._flush_locked()

    def record_oom(self, **fields):
        with self._lock:
            self._state["oomCount"] = int(self._state["oomCount"]) + 1
            if fields:
                self._state.update(fields)
            self._sample_vram_locked()
            self._flush_locked()

    def begin_cpu_decode(self):
        with self._lock:
            self._state["cpuDecodeActive"] = 1
            self._state["cpuDecodeCount"] = (
                int(self._state["cpuDecodeCount"]) + 1
            )
            self._sample_vram_locked()
            self._flush_locked()

    def end_cpu_decode(self, decode_ms):
        with self._lock:
            self._state["cpuDecodeActive"] = 0
            self._state["lastVaeDecodeMs"] = round(float(decode_ms), 1)
            self._sample_vram_locked()
            self._flush_locked()

    def mark_inactive(self):
        with self._lock:
            self._state["active"] = False
            self._state["cpuDecodeActive"] = 0
            self._flush_locked()


def make_inference_args(cli):
    def enabled(name, default="0"):
        return (
            os.environ.get(name, default)
            .strip()
            .lower()
            not in {"0", "false", "off", "no"}
        )

    initial_blocks = (
        DEFAULT_BLOCKS_TO_SWAP
        if cli.blocks_to_swap < 0
        else clamp_blocks_to_swap(cli.blocks_to_swap)
    )
    default_tile_overlap = resolve_vae_tile_overlap(cli.vae_tile_size)
    tile_overlap = max(
        16,
        int(
            os.environ.get(
                "VCMI_SEEDVR2_VAE_TILE_OVERLAP",
                str(default_tile_overlap),
            )
        ),
    )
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
        blocks_to_swap=initial_blocks,
        swap_io_components=True,
        vae_encode_tiled=True,
        vae_encode_tile_size=cli.vae_tile_size,
        vae_encode_tile_overlap=tile_overlap,
        vae_decode_tiled=True,
        vae_decode_tile_size=cli.vae_tile_size,
        vae_decode_tile_overlap=tile_overlap,
        tile_debug="false",
        attention_mode="sdpa",
        compile_dit=enabled("VCMI_SEEDVR2_COMPILE_DIT"),
        compile_vae=enabled("VCMI_SEEDVR2_COMPILE_VAE"),
        compile_backend=os.environ.get(
            "VCMI_SEEDVR2_COMPILE_BACKEND",
            "inductor",
        ),
        compile_mode=os.environ.get(
            "VCMI_SEEDVR2_COMPILE_MODE",
            "default",
        ),
        compile_fullgraph=enabled("VCMI_SEEDVR2_COMPILE_FULLGRAPH"),
        compile_dynamic=enabled(
            "VCMI_SEEDVR2_COMPILE_DYNAMIC",
            "1",
        ),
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


def convrot_group_size(descriptor, torch):
    group_size = 256
    if descriptor is None:
        return group_size
    try:
        raw = bytes(descriptor.to("cpu", dtype=torch.uint8).tolist())
        group_size = int(
            json.loads(raw.decode("utf-8")).get("convrot_groupsize", group_size)
        )
    except (RuntimeError, ValueError, TypeError, json.JSONDecodeError):
        pass
    return group_size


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


def supports_native_int8_mm(torch):
    if not torch.cuda.is_available() or not hasattr(torch, "_int_mm"):
        return False
    try:
        left = torch.zeros((17, 256), dtype=torch.int8, device="cuda")
        right = torch.zeros((256, 256), dtype=torch.int8, device="cuda").t()
        torch._int_mm(left, right)
        torch.cuda.synchronize()
        return True
    except RuntimeError:
        return False


def dequantize_convrot_state_dict(
    path,
    torch,
    device,
    debug=None,
    compute_dtype=None,
):
    from safetensors.torch import load_file

    started = time.perf_counter()
    state = load_file(path, device="cpu")
    output_dtype = compute_dtype if compute_dtype is not None else torch.float16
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
    with torch.no_grad():
        for base in quantized_bases:
            quantized = state.pop(base + ".weight")
            scale = state.pop(base + ".weight_scale")
            descriptor = state.pop(base + ".comfy_quant", None)
            group_size = convrot_group_size(descriptor, torch)
            if quantized.ndim != 2 or quantized.shape[1] % group_size != 0:
                raise ValueError(
                    f"Unsupported ConvRot weight shape for {base}: "
                    f"{tuple(quantized.shape)} with group size {group_size}"
                )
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

    if output_dtype != torch.float16:
        for key, tensor in list(state.items()):
            if tensor.is_floating_point() and tensor.dtype == torch.float16:
                state[key] = tensor.to(dtype=output_dtype)

    target_device = torch.device(device)
    if target_device.type != "cpu":
        for key in list(state):
            state[key] = state[key].to(target_device)
    elapsed = time.perf_counter() - started
    dtype_label = "BF16" if output_dtype == torch.bfloat16 else "FP16"
    print(
        f"[vcmi] Dequantized {len(quantized_bases)} ConvRot INT8 tensors "
        f"to {dtype_label} in {elapsed:.2f}s",
        file=sys.stderr,
        flush=True,
    )
    if "torch" in sys.modules:
        torch.cuda.empty_cache()
    return state


def load_convrot_int8_state_dict(path, torch, device, compute_dtype=None):
    from safetensors.torch import load_file

    started = time.perf_counter()
    state = load_file(path, device=str(device))
    quantized_bases = sorted(
        key[: -len(".weight")]
        for key, tensor in state.items()
        if key.endswith(".weight")
        and tensor.dtype == torch.int8
        and key[: -len(".weight")] + ".weight_scale" in state
    )
    if not quantized_bases:
        raise ValueError(f"Checkpoint has no ConvRot INT8 weights: {path}")

    weight_bytes = 0
    for base in quantized_bases:
        weight = state[base + ".weight"]
        scale = state[base + ".weight_scale"]
        descriptor = state.pop(base + ".comfy_quant", None)
        group_size = convrot_group_size(descriptor, torch)
        if (
            weight.ndim != 2
            or weight.shape[0] <= 0
            or weight.shape[1] <= 0
            or weight.shape[1] % group_size != 0
            or weight.shape[0] % 8 != 0
            or weight.shape[1] % 8 != 0
        ):
            raise ValueError(
                f"Unsupported native INT8 weight shape for {base}: "
                f"{tuple(weight.shape)} with group size {group_size}"
            )
        scale = scale.to(dtype=torch.float32).contiguous().reshape(-1)
        if scale.numel() != weight.shape[0]:
            raise ValueError(
                f"ConvRot scale count mismatch for {base}: "
                f"{scale.numel()} scales for {weight.shape[0]} outputs"
            )
        scale._convrot_group_size = group_size
        state[base + ".weight_scale"] = scale
        weight_bytes += weight.numel()

    if compute_dtype is not None and compute_dtype != torch.float16:
        for key, tensor in list(state.items()):
            if tensor.is_floating_point() and tensor.dtype == torch.float16:
                state[key] = tensor.to(dtype=compute_dtype)

    elapsed = time.perf_counter() - started
    dtype_label = "BF16" if compute_dtype == torch.bfloat16 else "FP16"
    print(
        f"[vcmi] Loaded {len(quantized_bases)} ConvRot INT8 tensors directly "
        f"({weight_bytes / (1024 * 1024):.0f} MiB, native GPU _int_mm, {dtype_label}) "
        f"in {elapsed:.2f}s",
        file=sys.stderr,
        flush=True,
    )
    return state


def install_convrot_support(model_loader, torch, compute_dtype=None):
    original_loader = model_loader.load_quantized_state_dict
    original_standard_loader = model_loader._load_standard_weights
    native_setting = os.environ.get("VCMI_SEEDVR2_NATIVE_INT8", "1").strip().lower()
    native_enabled = native_setting not in {"0", "false", "off", "no"}
    native_supported = native_enabled and supports_native_int8_mm(torch)
    triton_enabled = (
        native_supported
        and triton is not None
        and os.environ.get(
            "VCMI_SEEDVR2_TRITON_INT8",
            "1",
        ).strip().lower()
        not in {"0", "false", "off", "no"}
    )
    hadamard_cache = {}
    row_chunk = max(
        1,
        int(os.environ.get("VCMI_SEEDVR2_INT8_ROW_CHUNK", "512")),
    )

    class ConvRotInt8Linear(torch.nn.Module):
        def __init__(self, weight, weight_scale, bias, group_size):
            super().__init__()
            if weight.dtype != torch.int8:
                raise TypeError(f"Expected INT8 weight, got {weight.dtype}")
            self.in_features = weight.shape[1]
            self.out_features = weight.shape[0]
            self.group_size = int(group_size)
            self.weight = torch.nn.Parameter(weight.detach(), requires_grad=False)
            self.register_buffer(
                "weight_scale",
                weight_scale.detach().to(dtype=torch.float32).contiguous(),
                persistent=False,
            )
            self.register_buffer(
                "weight_scale_quantized",
                (
                    weight_scale.detach().to(dtype=torch.float32)
                    / 127.0
                ).contiguous(),
                persistent=False,
            )
            if bias is not None:
                self.bias = torch.nn.Parameter(
                    bias.detach().to(dtype=torch.float32),
                    requires_grad=False,
                )
            else:
                self.register_parameter("bias", None)

        def _rotation(self, device, dtype):
            key = (str(device), str(dtype), self.group_size)
            matrix = hadamard_cache.get(key)
            if matrix is None:
                matrix = build_hadamard(
                    self.group_size,
                    torch,
                    device,
                    dtype,
                )
                hadamard_cache[key] = matrix
            return matrix

        def _int_mm(self, activations, weight_t):
            rows = activations.shape[0]
            if rows == 0:
                return torch.empty(
                    (0, self.out_features),
                    dtype=torch.int32,
                    device=activations.device,
                )
            if rows >= 17:
                return torch._int_mm(activations, weight_t)
            padded = torch.zeros(
                (17, activations.shape[1]),
                dtype=torch.int8,
                device=activations.device,
            )
            padded[:rows].copy_(activations)
            return torch._int_mm(padded, weight_t)[:rows]

        def forward(self, x):
            if x.shape[-1] != self.in_features:
                raise RuntimeError(
                    f"ConvRotInt8Linear expected {self.in_features} features, "
                    f"got {x.shape[-1]}"
                )
            if self.weight.dtype != torch.int8:
                raise RuntimeError(
                    f"ConvRot INT8 weight was converted to {self.weight.dtype}"
                )
            if x.device.type != "cuda":
                raise RuntimeError("ConvRot INT8 execution requires a CUDA tensor")

            original_shape = x.shape
            flat = x.reshape(-1, self.in_features)
            rows = flat.shape[0]
            if rows == 0:
                return torch.empty(
                    (*original_shape[:-1], self.out_features),
                    dtype=x.dtype,
                    device=x.device,
                )

            groups = self.in_features // self.group_size
            rotation = self._rotation(x.device, x.dtype)
            weight_t = self.weight.t()
            scale_floor = 1e-4 if x.dtype == torch.float16 else 1e-8

            if (
                triton_enabled
                and x.dtype == torch.float16
                and self.in_features >= 1024
            ):
                output = torch.empty(
                    (rows, self.out_features),
                    dtype=x.dtype,
                    device=x.device,
                )
                has_bias = self.bias is not None
                bias = (
                    self.bias
                    if has_bias
                    else self.weight_scale_quantized
                )
                for start in range(0, rows, row_chunk):
                    end = min(start + row_chunk, rows)
                    chunk = flat[start:end]
                    chunk_rows = end - start
                    rotated = torch.matmul(
                        chunk.reshape(
                            chunk_rows,
                            groups,
                            self.group_size,
                        ),
                        rotation,
                    ).reshape(chunk_rows, self.in_features)
                    quantized = torch.empty(
                        (chunk_rows, self.in_features),
                        dtype=torch.int8,
                        device=x.device,
                    )
                    row_scale = torch.empty(
                        (chunk_rows,),
                        dtype=torch.float16,
                        device=x.device,
                    )
                    _vcmi_quantize_rows_kernel[(chunk_rows,)](
                        rotated,
                        quantized,
                        row_scale,
                        K=self.in_features,
                        BLOCK_K=1024,
                        SCALE_FLOOR=scale_floor,
                        num_warps=8,
                    )
                    accum = self._int_mm(quantized, weight_t)
                    _vcmi_dequantize_epilogue_kernel[
                        (
                            chunk_rows,
                            triton.cdiv(self.out_features, 1024),
                        )
                    ](
                        accum,
                        row_scale,
                        self.weight_scale_quantized,
                        bias,
                        output[start:end],
                        N=self.out_features,
                        BLOCK_N=1024,
                        HAS_BIAS=has_bias,
                        num_warps=4,
                    )
                return output.reshape(
                    *original_shape[:-1],
                    self.out_features,
                )

            def apply_chunk(chunk):
                rotated = torch.matmul(
                    chunk.reshape(chunk.shape[0], groups, self.group_size),
                    rotation,
                ).reshape(chunk.shape[0], self.in_features)
                abs_max = rotated.abs().amax(dim=1, keepdim=True)
                row_scale = (abs_max.float() / 127.0).clamp(min=1e-30)
                denom = row_scale.to(dtype=rotated.dtype)
                tiny = torch.finfo(rotated.dtype).tiny
                denom = torch.where(
                    denom == 0,
                    torch.full_like(denom, tiny),
                    denom,
                )
                quantized = (
                    (rotated / denom)
                    .round_()
                    .clamp_(-128.0, 127.0)
                    .to(torch.int8)
                )
                accum = self._int_mm(quantized, weight_t)
                chunk_scales = (
                    row_scale
                    * self.weight_scale.reshape(1, -1)
                )
                scaled = (accum.to(torch.float32) * chunk_scales).to(x.dtype)
                if self.bias is not None:
                    scaled.add_(
                        self.bias.to(dtype=scaled.dtype).reshape(1, -1)
                    )
                return scaled

            if rows <= row_chunk:
                scaled = apply_chunk(flat)
                return scaled.to(x.dtype).reshape(
                    *original_shape[:-1],
                    self.out_features,
                )

            output = torch.empty(
                (rows, self.out_features),
                dtype=x.dtype,
                device=x.device,
            )
            for start in range(0, rows, row_chunk):
                end = min(start + row_chunk, rows)
                output[start:end].copy_(apply_chunk(flat[start:end]))

            return output.reshape(*original_shape[:-1], self.out_features)

    def wrap_standard_weights(
        model,
        state,
        used_meta,
        model_type,
        model_type_lower,
        debug=None,
    ):
        quantized_tensors = {}
        for key, tensor in list(state.items()):
            if not key.endswith(".weight") or tensor.dtype != torch.int8:
                continue
            base = key[: -len(".weight")]
            scale = state.get(base + ".weight_scale")
            group_size = getattr(scale, "_convrot_group_size", None)
            if group_size is not None:
                quantized_tensors[base] = (
                    state.pop(key),
                    state.pop(base + ".weight_scale"),
                    int(group_size),
                )

        model = original_standard_loader(
            model,
            state,
            used_meta,
            model_type,
            model_type_lower,
            debug=debug,
        )
        if not quantized_tensors:
            return model

        for base, (weight, scale, group_size) in quantized_tensors.items():
            module = model.get_submodule(base)
            if not isinstance(module, torch.nn.Linear):
                raise TypeError(
                    f"ConvRot INT8 target {base} is "
                    f"{type(module).__name__}, expected nn.Linear"
                )
            replacement = ConvRotInt8Linear(
                weight,
                scale,
                module.bias,
                group_size,
            )
            parent_path, _, attribute = base.rpartition(".")
            parent = model.get_submodule(parent_path) if parent_path else model
            setattr(parent, attribute, replacement)

        print(
            f"[vcmi] Enabled direct INT8 execution for "
            f"{len(quantized_tensors)} linear layers",
            file=sys.stderr,
            flush=True,
        )
        if debug is not None:
            debug.log(
                f"Enabled direct INT8 execution for {len(quantized_tensors)} layers",
                category="precision",
                force=True,
            )
        return model

    def load_quantized_state_dict(
        checkpoint_path,
        device=torch.device("cpu"),
        debug=None,
    ):
        if is_convrot_int8_checkpoint(checkpoint_path):
            if native_supported:
                return load_convrot_int8_state_dict(
                    checkpoint_path,
                    torch,
                    device,
                    compute_dtype=compute_dtype,
                )
            print(
                "[vcmi] Native INT8 kernel unavailable; falling back to dequantized weights",
                file=sys.stderr,
                flush=True,
            )
            return dequantize_convrot_state_dict(
                checkpoint_path,
                torch,
                device,
                debug,
                compute_dtype=compute_dtype,
            )
        return original_loader(checkpoint_path, device=device, debug=debug)

    model_loader.load_quantized_state_dict = load_quantized_state_dict
    model_loader._load_standard_weights = wrap_standard_weights


def install_single_frame_vae_support(torch):
    from src.models.video_vae_v3.modules.causal_inflation_lib import (
        InflatedCausalConv3d,
    )
    from src.models.video_vae_v3.modules.types import MemoryState

    if getattr(InflatedCausalConv3d.forward, "_vcmi_single_frame", False):
        return

    original_forward = InflatedCausalConv3d.forward
    conv2d = torch.nn.functional.conv2d

    def single_frame_forward(
        self,
        input,
        memory_state=MemoryState.UNSET,
    ):
        if (
            not self.training
            and memory_state == MemoryState.DISABLED
            and torch.is_tensor(input)
            and input.ndim == 5
            and input.shape[2] == 1
            and self.dilation[0] == 1
        ):
            weight = self.weight
            if weight.shape[2] == 1:
                weight_2d = weight[:, :, 0]
            else:
                weight_2d = weight.sum(dim=2)
            output = conv2d(
                input[:, :, 0],
                weight_2d,
                self.bias,
                stride=(self.stride[1], self.stride[2]),
                padding=(self.padding[1], self.padding[2]),
                dilation=(self.dilation[1], self.dilation[2]),
                groups=self.groups,
            )
            return output.unsqueeze(2)
        return original_forward(self, input, memory_state)

    single_frame_forward._vcmi_single_frame = True
    InflatedCausalConv3d.forward = single_frame_forward


def install_conv3d_benchmark_support(torch):
    from src.models.video_vae_v3.modules.causal_inflation_lib import (
        InflatedCausalConv3d,
    )
    from src.optimization.compatibility import (
        NVIDIA_CONV3D_MEMORY_BUG_WORKAROUND,
    )

    if not NVIDIA_CONV3D_MEMORY_BUG_WORKAROUND:
        return
    if getattr(InflatedCausalConv3d._conv_forward, "_vcmi_cudnn_bench", False):
        return

    original_conv_forward = InflatedCausalConv3d._conv_forward

    def benchmarked_conv_forward(self, input, weight, bias, *args, **kwargs):
        if (
            torch.backends.cudnn.benchmark
            and weight.dtype in (torch.float16, torch.bfloat16)
            and hasattr(torch.backends.cudnn, "is_available")
            and torch.backends.cudnn.is_available()
            and getattr(torch.backends.cudnn, "enabled", True)
        ):
            try:
                out = torch.cudnn_convolution(
                    input,
                    weight,
                    self.padding,
                    self.stride,
                    self.dilation,
                    self.groups,
                    benchmark=True,
                    deterministic=False,
                    allow_tf32=True,
                )
                if bias is not None:
                    out += bias.reshape((1, -1) + (1,) * (out.ndim - 2))
                return out
            except RuntimeError:
                # Fall back to the non-benchmarked workaround path first so
                # workspace OOM does not drop into the buggy 3x-memory Conv3d path.
                pass
        return original_conv_forward(self, input, weight, bias, *args, **kwargs)

    benchmarked_conv_forward._vcmi_cudnn_bench = True
    InflatedCausalConv3d._conv_forward = benchmarked_conv_forward


def install_native_resolution_fast_paths(torch):
    from src.models.dit_3b import na as seedvr2_na

    if getattr(seedvr2_na.flatten, "_vcmi_fast", False):
        return

    original_flatten = seedvr2_na.flatten
    original_unflatten = seedvr2_na.unflatten

    def flatten_single_fast(hid):
        if len(hid) == 1:
            tensor = hid[0]
            target_shape = tuple(tensor.shape[:-1])
            shape = torch.tensor(
                target_shape,
                dtype=torch.long,
                device=tensor.device,
            ).unsqueeze(0)
            shape._vcmi_single_shape = target_shape
            return tensor.flatten(0, -2), shape
        return original_flatten(hid)

    def unflatten_single_fast(hid, hid_shape):
        single_shape = getattr(hid_shape, "_vcmi_single_shape", None)
        if single_shape is not None and len(hid_shape) == 1:
            return [hid.unflatten(0, list(single_shape))]
        return original_unflatten(hid, hid_shape)

    flatten_single_fast._vcmi_fast = True
    unflatten_single_fast._vcmi_fast = True
    seedvr2_na.flatten = flatten_single_fast
    seedvr2_na.unflatten = unflatten_single_fast


def install_persistent_cache_support(
    inference_cli,
    generation_phases,
    memory_manager,
    cache_policy,
    torch,
    telemetry=None,
):
    if getattr(inference_cli.load_text_embeddings, "_vcmi_cached", False):
        return

    original_load_text_embeddings = inference_cli.load_text_embeddings
    original_prepare_runner = inference_cli.prepare_runner
    original_manage_model_device = generation_phases.manage_model_device
    original_cleanup_dit = generation_phases.cleanup_dit
    original_cleanup_vae = generation_phases.cleanup_vae
    original_upscale_all_batches = generation_phases.upscale_all_batches
    text_embedding_cache = {}
    temp_attrs = (
        "_temp_cache",
        "_block_cache",
        "_swap_cache",
        "_generation_cache",
        "_rope_cache",
        "_intermediate_cache",
        "_backward_cache",
    )

    def cached_load_text_embeddings(
        script_directory,
        device,
        dtype,
        debug=None,
    ):
        key = (str(script_directory), str(device), str(dtype))
        cached = text_embedding_cache.get(key)
        if cached is None:
            cached = original_load_text_embeddings(
                script_directory,
                device,
                dtype,
                debug=debug,
            )
            text_embedding_cache[key] = cached
        return cached

    def prepare_runner_cached(*args, **kwargs):
        ctx = kwargs.get("ctx")
        if ctx is not None and cache_policy.get("compute_dtype") is not None:
            ctx["compute_dtype"] = cache_policy["compute_dtype"]
        runner, cache_context = original_prepare_runner(*args, **kwargs)
        # ComfyUI loads the fp16 SeedVR2 VAE as fp16 and runs the DiT in bf16.
        runner.config.vae.dtype = {
            torch.bfloat16: "bfloat16",
            torch.float32: "float32",
        }.get(cache_policy.get("vae_dtype"), "float16")
        runner._vae_dtype_override = cache_policy.get("vae_dtype", torch.float16)
        runner.config.vae.use_sample = False
        runner.config.diffusion.timesteps.transform = False
        runner._vcmi_keep_models_resident = bool(
            cache_policy.get("enabled", True)
        )
        if not getattr(runner.inference, "_vcmi_comfy_noise", False):
            original_inference = runner.inference

            def inference_with_comfy_noise(*inf_args, **inf_kwargs):
                pending_seed = getattr(runner, "_vcmi_pending_seed", None)
                if pending_seed is not None and "noises" in inf_kwargs:
                    inf_kwargs["noises"] = [
                        generate_comfy_noise(
                            noise,
                            pending_seed,
                            noise.dtype,
                            torch,
                        )
                        for noise in inf_kwargs["noises"]
                    ]
                return original_inference(*inf_args, **inf_kwargs)

            inference_with_comfy_noise._vcmi_comfy_noise = True
            runner.inference = inference_with_comfy_noise
        if not getattr(runner.vae_encode, "_vcmi_cpu_fallback", False):
            original_vae_encode = runner.vae_encode

            def encode_on_cpu(input_samples):
                original_dtype = cache_policy.get("vae_dtype", torch.float16)
                print(
                    "[vcmi] Falling back to CPU RAM for VAE encoding",
                    file=sys.stderr,
                    flush=True,
                )
                try:
                    gc.collect()
                    torch.cuda.empty_cache()
                    runner.vae.to(
                        device=torch.device("cpu"),
                        dtype=torch.float32,
                    )
                    cpu_samples = [
                        item.detach().to(
                            device=torch.device("cpu"),
                            dtype=torch.float32,
                        )
                        for item in input_samples
                    ]
                    return original_vae_encode(cpu_samples)
                finally:
                    try:
                        runner.vae.to(dtype=original_dtype)
                    except Exception:
                        pass

            def vae_encode_with_fallback(samples):
                if cache_policy.get("cpu_vae_encode", False):
                    return encode_on_cpu(samples)
                try:
                    return original_vae_encode(samples)
                except Exception as exc:
                    if not is_cuda_oom_error(exc, torch):
                        raise
                    exc = None
                    gc.collect()
                    torch.cuda.empty_cache()
                    if telemetry is not None:
                        telemetry.record_oom()
                    if (
                        getattr(runner, "_vcmi_keep_models_resident", False)
                        and getattr(runner, "dit", None) is not None
                    ):
                        print(
                            "[vcmi] CUDA OOM during VAE encode with resident DiT; "
                            "offloading DiT to RAM and retrying GPU VAE encode",
                            file=sys.stderr,
                            flush=True,
                        )
                        runner._vcmi_keep_models_resident = False
                        cache_policy["enabled"] = False
                        generation_phases.manage_model_device(
                            model=runner.dit,
                            target_device=torch.device("cpu"),
                            model_name="DiT",
                            debug=inference_cli.debug,
                            reason="VAE encode OOM DiT offload",
                            runner=runner,
                        )
                        gc.collect()
                        torch.cuda.empty_cache()
                        if telemetry is not None:
                            telemetry.update(residentOff=1)
                        try:
                            return original_vae_encode(samples)
                        except Exception as retry_exc:
                            if not is_cuda_oom_error(retry_exc, torch):
                                raise
                            retry_exc = None
                            gc.collect()
                            torch.cuda.empty_cache()
                            if telemetry is not None:
                                telemetry.record_oom()
                    return encode_on_cpu(samples)

            vae_encode_with_fallback._vcmi_cpu_fallback = True
            runner.vae_encode = vae_encode_with_fallback
        if not getattr(runner.vae_decode, "_vcmi_cpu_fallback", False):
            original_vae_decode = runner.vae_decode

            def decode_on_cpu(input_latents, started_at):
                original_dtype = cache_policy.get("vae_dtype", torch.float16)
                print(
                    "[vcmi] Falling back to CPU RAM for VAE decoding",
                    file=sys.stderr,
                    flush=True,
                )
                if telemetry is not None:
                    telemetry.begin_cpu_decode()
                try:
                    gc.collect()
                    torch.cuda.empty_cache()
                    runner.vae.to(
                        device=torch.device("cpu"),
                        dtype=torch.float32,
                    )
                    cpu_latents = [
                        item.detach().to(
                            device=torch.device("cpu"),
                            dtype=torch.float32,
                        )
                        for item in input_latents
                    ]
                    decoded = original_vae_decode(cpu_latents)
                    return decoded
                finally:
                    try:
                        runner.vae.to(dtype=original_dtype)
                    except Exception:
                        pass
                    elapsed_ms = (time.perf_counter() - started_at) * 1000.0
                    if telemetry is not None:
                        telemetry.end_cpu_decode(elapsed_ms)

            def vae_decode_with_fallback(latents):
                started_at = time.perf_counter()
                if cache_policy.get("cpu_vae_decode", False):
                    return decode_on_cpu(latents, started_at)
                try:
                    decoded = original_vae_decode(latents)
                    if telemetry is not None:
                        telemetry.update(
                            lastVaeDecodeMs=round(
                                (time.perf_counter() - started_at) * 1000.0,
                                1,
                            ),
                        )
                    return decoded
                except Exception as exc:
                    if not is_cuda_oom_error(exc, torch):
                        raise
                    exc = None
                    gc.collect()
                    torch.cuda.empty_cache()
                    if telemetry is not None:
                        telemetry.record_oom()
                    if (
                        getattr(runner, "_vcmi_keep_models_resident", False)
                        and getattr(runner, "dit", None) is not None
                    ):
                        print(
                            "[vcmi] CUDA OOM during VAE decode with resident DiT; "
                            "offloading DiT to RAM and retrying GPU VAE decode",
                            file=sys.stderr,
                            flush=True,
                        )
                        runner._vcmi_keep_models_resident = False
                        cache_policy["enabled"] = False
                        generation_phases.manage_model_device(
                            model=runner.dit,
                            target_device=torch.device("cpu"),
                            model_name="DiT",
                            debug=inference_cli.debug,
                            reason="VAE decode OOM DiT offload",
                            runner=runner,
                        )
                        gc.collect()
                        torch.cuda.empty_cache()
                        if telemetry is not None:
                            telemetry.update(residentOff=1)
                        try:
                            decoded = original_vae_decode(latents)
                            if telemetry is not None:
                                telemetry.update(
                                    lastVaeDecodeMs=round(
                                        (time.perf_counter() - started_at)
                                        * 1000.0,
                                        1,
                                    ),
                                )
                            return decoded
                        except Exception as retry_exc:
                            if not is_cuda_oom_error(retry_exc, torch):
                                raise
                            retry_exc = None
                            gc.collect()
                            torch.cuda.empty_cache()
                            if telemetry is not None:
                                telemetry.record_oom()
                    return decode_on_cpu(latents, started_at)

            vae_decode_with_fallback._vcmi_cpu_fallback = True
            runner.vae_decode = vae_decode_with_fallback
        return runner, cache_context

    def upscale_all_batches_comfy_noise(runner, ctx, debug, *args, **kwargs):
        seed = kwargs.get("seed", args[1] if len(args) > 1 else 0)
        runner._vcmi_pending_seed = seed
        try:
            return original_upscale_all_batches(
                runner,
                ctx,
                debug,
                *args,
                **kwargs,
            )
        finally:
            runner._vcmi_pending_seed = None

    def manage_model_device_cached(
        model,
        target_device,
        model_name,
        debug=None,
        reason=None,
        runner=None,
    ):
        keep_resident = (
            runner is not None
            and getattr(runner, "_vcmi_keep_models_resident", False)
        )
        target_type = str(target_device).split(":", 1)[0].lower()
        if keep_resident and target_type == "cpu":
            return False
        return original_manage_model_device(
            model=model,
            target_device=target_device,
            model_name=model_name,
            debug=debug,
            reason=reason,
            runner=runner,
        )

    def cleanup_dit_cached(runner, debug=None, cache_model=False):
        if not cache_model or not getattr(
            runner,
            "_vcmi_keep_models_resident",
            False,
        ):
            return original_cleanup_dit(
                runner,
                debug=debug,
                cache_model=cache_model,
            )
        if not runner or not hasattr(runner, "dit"):
            return
        model = runner.dit
        actual = model.dit_model if hasattr(model, "dit_model") else model
        memory_manager.clear_rope_lru_caches(model=actual, debug=debug)
        for attr in temp_attrs:
            if hasattr(actual, attr):
                delattr(actual, attr)
        runner._dit_checkpoint = None
        runner._dit_dtype_override = None
        runner.sampler = None
        runner.sampling_timesteps = None
        runner.schedule = None

    def cleanup_vae_cached(runner, debug=None, cache_model=False):
        if not cache_model or not getattr(
            runner,
            "_vcmi_keep_models_resident",
            False,
        ):
            return original_cleanup_vae(
                runner,
                debug=debug,
                cache_model=cache_model,
            )
        if not runner or not hasattr(runner, "vae"):
            return
        for attr in temp_attrs:
            if hasattr(runner.vae, attr):
                delattr(runner.vae, attr)
        runner._vae_checkpoint = None
        runner._vae_dtype_override = None

    original_lab_color_transfer = generation_phases.lab_color_transfer

    def lab_color_transfer_with_fallback(sample, reference, *args, **kwargs):
        try:
            return original_lab_color_transfer(sample, reference, *args, **kwargs)
        except Exception as exc:
            if not is_cuda_oom_error(exc, torch):
                raise
            exc = None
            gc.collect()
            torch.cuda.empty_cache()
            if telemetry is not None:
                telemetry.record_oom()
            print(
                "[vcmi] CUDA OOM during LAB color transfer; falling back to CPU RAM",
                file=sys.stderr,
                flush=True,
            )
            return original_lab_color_transfer(
                sample.detach().to("cpu", dtype=torch.float32),
                reference.detach().to("cpu", dtype=torch.float32),
                *args,
                **kwargs,
            )

    cached_load_text_embeddings._vcmi_cached = True
    inference_cli.load_text_embeddings = cached_load_text_embeddings
    inference_cli.prepare_runner = prepare_runner_cached
    generation_phases.manage_model_device = manage_model_device_cached
    generation_phases.load_text_embeddings = cached_load_text_embeddings
    generation_phases.cleanup_text_embeddings = lambda ctx, debug=None: None
    generation_phases.cleanup_dit = cleanup_dit_cached
    generation_phases.cleanup_vae = cleanup_vae_cached
    generation_phases.upscale_all_batches = upscale_all_batches_comfy_noise
    generation_phases.lab_color_transfer = lab_color_transfer_with_fallback
    inference_cli.upscale_all_batches = upscale_all_batches_comfy_noise


def pad_extreme_aspect(rgb, max_aspect_ratio=4.0):
    import cv2

    batched = rgb.ndim == 4
    height, width = rgb.shape[1:3] if batched else rgb.shape[:2]
    pad_top = pad_bottom = pad_left = pad_right = 0
    if width > height * max_aspect_ratio:
        target_height = math.ceil(width / max_aspect_ratio)
        target_height = ((target_height + 15) // 16) * 16
        delta = target_height - height
        pad_top = delta // 2
        pad_bottom = delta - pad_top
    elif height > width * max_aspect_ratio:
        target_width = math.ceil(height / max_aspect_ratio)
        target_width = ((target_width + 15) // 16) * 16
        delta = target_width - width
        pad_left = delta // 2
        pad_right = delta - pad_left

    if pad_top == pad_bottom == pad_left == pad_right == 0:
        return rgb, (0, 0, width, height)

    if batched:
        import numpy as np

        padded = np.stack(
            [
                cv2.copyMakeBorder(
                    frame,
                    pad_top,
                    pad_bottom,
                    pad_left,
                    pad_right,
                    cv2.BORDER_REPLICATE,
                )
                for frame in rgb
            ],
            axis=0,
        )
        padded_height, padded_width = padded.shape[1:3]
    else:
        padded = cv2.copyMakeBorder(
            rgb,
            pad_top,
            pad_bottom,
            pad_left,
            pad_right,
            cv2.BORDER_REPLICATE,
        )
        padded_height, padded_width = padded.shape[:2]
    print(
        f"[vcmi] Padded extreme aspect {width}x{height} -> "
        f"{padded_width}x{padded_height}",
        file=sys.stderr,
        flush=True,
    )
    return padded, (pad_left, pad_top, width, height)


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    if hasattr(sys.stderr, "reconfigure"):
        sys.stderr.reconfigure(encoding="utf-8", errors="replace")

    protocol_output = sys.stdout
    # Route all library prints to stderr so stdout carries only JSON protocol lines.
    sys.stdout = sys.stderr
    cli = parse_args()

    if cli.gpu >= 0:
        os.environ["CUDA_VISIBLE_DEVICES"] = str(cli.gpu)
        device_id = "0"
    else:
        device_id = "0"

    backend = os.path.abspath(cli.backend)
    if backend not in sys.path:
        sys.path.insert(0, backend)

    cache_policy = {
        "enabled": True,
        "cpu_vae_encode": False,
        "cpu_vae_decode": False,
    }
    telemetry = TelemetryTracker(cli.telemetry_file)
    with contextlib.redirect_stdout(sys.stderr):
        import cv2
        import numpy as np
        from PIL import Image
        import inference_cli
        import src.core.generation_phases as seedvr2_generation_phases
        import src.core.model_loader as seedvr2_model_loader
        import src.optimization.performance as seedvr2_performance
        import src.optimization.memory_manager as seedvr2_memory_manager
        import src.utils.color_fix as seedvr2_color_fix
        import torch

        if not torch.cuda.is_available():
            raise RuntimeError("CUDA is not available in the SeedVR2 runtime.")

        try:
            free_vram_bytes, total_vram_bytes = torch.cuda.mem_get_info(
                int(device_id)
            )
        except Exception:
            free_vram_bytes = None
            try:
                total_vram_bytes = torch.cuda.get_device_properties(
                    int(device_id)
                ).total_memory
            except Exception:
                total_vram_bytes = None
        (
            resident_max_pixels,
            single_no_swap_max_pixels,
            temporal_resident_max_pixels,
            dit_no_swap_max_pixels,
            dit_full_swap_max_pixels,
            batch_max_pixels,
        ) = resolve_vram_pixel_budgets(total_vram_bytes, free_vram_bytes)
        effective_gib = compute_effective_vram_gib(
            total_vram_bytes,
            free_vram_bytes,
        )
        vram_label = (
            f"{total_vram_bytes / (1024 ** 3):.1f} GiB"
            if total_vram_bytes
            else "unknown"
        )
        free_label = (
            f" (free={free_vram_bytes / (1024 ** 3):.1f} GiB, "
            f"effective={effective_gib:.1f} GiB)"
            if free_vram_bytes is not None and effective_gib is not None
            else ""
        )
        print(
            f"[vcmi] VRAM={vram_label}{free_label} scheduling: "
            f"single_resident={resident_max_pixels:,} px, "
            f"single_no_swap={single_no_swap_max_pixels:,} px, "
            f"temporal_resident={temporal_resident_max_pixels:,} px, "
            f"dit_no_swap={dit_no_swap_max_pixels:,} px, "
            f"dit_full_swap={dit_full_swap_max_pixels:,} px, "
            f"batch={batch_max_pixels:,} px, "
            f"unified_max_batch={DEFAULT_TEMPORAL_MAX_BATCH}",
            file=sys.stderr,
            flush=True,
        )

        torch.backends.cudnn.benchmark = (
            os.environ.get("VCMI_SEEDVR2_CUDNN_BENCHMARK", "1")
            .strip()
            .lower()
            not in {"0", "false", "off", "no"}
        )
        default_compute_dtype = (
            "bf16" if torch.cuda.is_bf16_supported() else "fp16"
        )
        cache_policy["compute_dtype"] = (
            torch.bfloat16
            if os.environ.get(
                "VCMI_SEEDVR2_COMPUTE_DTYPE",
                default_compute_dtype,
            )
            .strip()
            .lower()
            in {"bf16", "bfloat16"}
            else torch.float16
        )
        cache_policy["vae_dtype"] = (
            torch.bfloat16
            if os.environ.get("VCMI_SEEDVR2_VAE_DTYPE", "fp16")
            .strip()
            .lower()
            in {"bf16", "bfloat16"}
            else (
                torch.float32
                if os.environ.get("VCMI_SEEDVR2_VAE_DTYPE", "fp16")
                .strip()
                .lower()
                in {"fp32", "float32"}
                else torch.float16
            )
        )
        install_convrot_support(
            seedvr2_model_loader,
            torch,
            compute_dtype=cache_policy["compute_dtype"],
        )
        install_native_resolution_fast_paths(torch)
        if os.environ.get(
            "VCMI_SEEDVR2_SINGLE_FRAME_VAE",
            "1",
        ).strip().lower() not in {"0", "false", "off", "no"}:
            install_single_frame_vae_support(torch)
        install_conv3d_benchmark_support(torch)
        telemetry.set_torch(torch)
        install_persistent_cache_support(
            inference_cli,
            seedvr2_generation_phases,
            seedvr2_memory_manager,
            cache_policy,
            torch,
            telemetry=telemetry,
        )
        inference_cli.debug.enabled = cli.debug
        inference_args = make_inference_args(cli)
        runner_cache = {}
        telemetry.update(
            active=True,
            residentOff=0,
            blocksToSwap=0,
            cpuDecodeActive=0,
            batchSize=0,
        )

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

    raw_requests = queue.Queue(maxsize=32)
    gpu_requests = queue.Queue(maxsize=16)
    completed_requests = queue.Queue(maxsize=16)
    stop = object()
    last_blocks_to_swap = None
    batch_enabled = (
        os.environ.get("VCMI_SEEDVR2_GPU_BATCH", "1")
        .strip()
        .lower()
        in {"1", "true", "on", "yes"}
    )
    batch_max = max(
        1,
        min(
            DEFAULT_GPU_BATCH_MAX,
            int(
                os.environ.get(
                    "VCMI_SEEDVR2_GPU_BATCH_MAX",
                    str(DEFAULT_GPU_BATCH_MAX),
                )
            ),
        ),
    )
    batch_wait_seconds = max(
        0.0,
        float(os.environ.get("VCMI_SEEDVR2_GPU_BATCH_WAIT_MS", "15"))
        / 1000.0,
    )
    batch_stats = {
        "jobs": 0,
        "batches": 0,
        "batched_jobs": 0,
        "fallback_jobs": 0,
    }
    def prepare_input(request):
        response_path = request.get("response")
        try:
            input_paths = request.get("inputs")
            output_paths = request.get("outputs")
            if input_paths is None:
                input_paths = [request["input"]]
                output_paths = [request["output"]]
            if (
                not isinstance(input_paths, list)
                or not isinstance(output_paths, list)
                or not input_paths
                or len(input_paths) != len(output_paths)
            ):
                raise ValueError(
                    "SeedVR2 requires one output path per input frame."
                )
            scale = int(request["scale"])
            if scale < 1:
                raise ValueError("Scale must be positive.")

            input_format = str(request.get("inputFormat", "png")).lower()
            raw_input_width = 0
            raw_input_height = 0
            if input_format == "raw-rgba8":
                raw_input_width = int(request["inputWidth"])
                raw_input_height = int(request["inputHeight"])
                if raw_input_width <= 0 or raw_input_height <= 0:
                    raise ValueError("Raw input dimensions must be positive.")

            rgb_frames = []
            for input_path in input_paths:
                if input_format == "raw-rgba8":
                    raw = np.fromfile(input_path, dtype=np.uint8)
                    expected = raw_input_width * raw_input_height * 4
                    if raw.size != expected:
                        raise RuntimeError(
                            f"Invalid raw input size: {input_path}"
                        )
                    rgba = raw.reshape(
                        raw_input_height,
                        raw_input_width,
                        4,
                    )
                    rgb = np.ascontiguousarray(rgba[:, :, :3])
                else:
                    source = cv2.imread(input_path, cv2.IMREAD_UNCHANGED)
                    if source is None:
                        raise RuntimeError(
                            f"Cannot read input image: {input_path}"
                        )
                    if source.ndim == 2:
                        rgb = cv2.cvtColor(source, cv2.COLOR_GRAY2RGB)
                    elif source.shape[2] == 4:
                        rgb = cv2.cvtColor(source, cv2.COLOR_BGRA2RGB)
                    else:
                        rgb = cv2.cvtColor(source, cv2.COLOR_BGR2RGB)
                rgb_frames.append(rgb)

            source_height, source_width = rgb_frames[0].shape[:2]
            for index, frame in enumerate(rgb_frames[1:], start=1):
                if frame.shape[:2] != (source_height, source_width):
                    raise ValueError(
                        "SeedVR2 animation frames must have matching dimensions; "
                        f"frame 0 is {source_width}x{source_height}, "
                        f"frame {index} is {frame.shape[1]}x{frame.shape[0]}."
                    )
            target_width = source_width * scale
            target_height = source_height * scale
            request_output_width = request.get("outputWidth")
            request_output_height = request.get("outputHeight")
            if (
                request_output_width is not None
                and int(request_output_width) != target_width
            ) or (
                request_output_height is not None
                and int(request_output_height) != target_height
            ):
                raise ValueError(
                    "SeedVR2 output dimensions do not match the input and scale."
                )
            frame_count = len(rgb_frames)
            rgb_frames = np.stack(rgb_frames, axis=0)
            rgb_frames, crop = pad_extreme_aspect(rgb_frames)
            padded_height, padded_width = rgb_frames.shape[1:3]
            model_width = padded_width * scale
            model_height = padded_height * scale
            if scale > 1:
                rgb_frames = np.stack(
                    [
                        np.asarray(
                            Image.fromarray(frame).resize(
                                (model_width, model_height),
                                Image.Resampling.LANCZOS,
                            )
                        )
                        for frame in rgb_frames
                    ],
                    axis=0,
                )
            # Match ComfyUI's SeedVR2Preprocess input: replicate edges to a
            # multiple of 16 instead of letting DivisiblePad insert zeros.
            pad_bottom = (-model_height) % 16
            pad_right = (-model_width) % 16
            if pad_bottom or pad_right:
                rgb_frames = np.pad(
                    rgb_frames,
                    ((0, 0), (0, pad_bottom), (0, pad_right), (0, 0)),
                    mode="edge",
                )
                model_height, model_width = rgb_frames.shape[1:3]
            frames = torch.from_numpy(
                rgb_frames.astype(np.float32) / 255.0
            )
            temporal_batch, temporal_overlap = resolve_temporal_batch(
                frame_count,
            )
            effective_temporal_frames = (
                temporal_batch
                if temporal_batch > 1
                else 1
            )
            swap_budget = (
                dit_no_swap_max_pixels
                if temporal_batch > 1
                else single_no_swap_max_pixels
            )
            full_swap_budget = (
                dit_full_swap_max_pixels
                if temporal_batch > 1
                else dit_full_swap_max_pixels
            )
            blocks_to_swap = resolve_blocks_to_swap(
                model_width,
                model_height,
                request.get("blocks_to_swap"),
                cli.blocks_to_swap,
                temporal_frames=effective_temporal_frames,
                resident_max_pixels=swap_budget,
                full_swap_max_pixels=full_swap_budget,
            )
            return {
                "request": request,
                "response": response_path,
                "frames": frames,
                "frame_count": frame_count,
                "source_width": source_width,
                "source_height": source_height,
                "target_width": target_width,
                "target_height": target_height,
                "padded_width": padded_width,
                "padded_height": padded_height,
                "model_width": model_width,
                "model_height": model_height,
                "crop": crop,
                "scale": scale,
                "seed": int(request.get("seed", cli.seed)),
                "temporal_batch": temporal_batch,
                "temporal_overlap": temporal_overlap,
                "blocks_to_swap": blocks_to_swap,
            }
        except Exception as exc:
            traceback.print_exc(file=sys.stderr)
            sys.stderr.flush()
            return {
                "response": response_path,
                "error": str(exc),
            }

    def result_to_frame_batch(result):
        if torch.is_tensor(result):
            tensor = result.detach().cpu()
        elif isinstance(result, (list, tuple)):
            tensor = torch.stack(
                [item.detach().cpu() for item in result],
                dim=0,
            )
        else:
            raise RuntimeError("SeedVR2 returned an unsupported result type.")
        if tensor.ndim == 3:
            tensor = tensor.unsqueeze(0)
        if tensor.ndim != 4:
            raise RuntimeError(
                "SeedVR2 returned an unexpected frame tensor shape: "
                f"{tuple(tensor.shape)}"
            )
        return tensor.numpy()

    def run_gpu(job):
        nonlocal last_blocks_to_swap
        if "error" in job:
            return job
        temporal_batch = job.get("temporal_batch", 1)
        temporal_overlap = job.get("temporal_overlap", 0)
        blocks_to_swap = job["blocks_to_swap"]
        frame_count = job.get("frame_count", 1)
        force_offload_dit = False
        force_cpu_vae = False
        step_started = time.perf_counter()
        while True:
            keep_resident = (
                not force_offload_dit
                and should_keep_models_resident(
                    temporal_batch,
                    job["model_width"],
                    job["model_height"],
                    blocks_to_swap,
                    temporal_resident_max_pixels,
                    single_resident_max_pixels=resident_max_pixels,
                )
            )
            try:
                inference_args.resolution = min(
                    job["model_width"],
                    job["model_height"],
                )
                inference_args.max_resolution = max(
                    job["model_width"],
                    job["model_height"],
                )
                inference_args.batch_size = temporal_batch
                inference_args.temporal_overlap = temporal_overlap
                inference_args.seed = job["seed"]
                inference_args.blocks_to_swap = blocks_to_swap
                cache_policy["enabled"] = keep_resident
                cache_policy["cpu_vae_encode"] = force_cpu_vae
                cache_policy["cpu_vae_decode"] = force_cpu_vae
                inference_args.swap_io_components = blocks_to_swap > 0
                vae_tile = resolve_vae_tile_size(
                    temporal_batch,
                    cli.vae_tile_size,
                )
                vae_overlap = resolve_vae_tile_overlap(vae_tile)
                inference_args.vae_encode_tile_size = vae_tile
                inference_args.vae_decode_tile_size = vae_tile
                inference_args.vae_encode_tile_overlap = vae_overlap
                inference_args.vae_decode_tile_overlap = vae_overlap
                cached_ctx = runner_cache.get("ctx")
                if cached_ctx is not None:
                    cached_ctx["dit_offload_device"] = torch.device("cpu")
                    cached_ctx["vae_offload_device"] = torch.device("cpu")
                cached_runner = runner_cache.get("runner")
                if cached_runner is not None:
                    cached_runner._vcmi_keep_models_resident = keep_resident
                    cached_runner.encode_tile_size = (vae_tile, vae_tile)
                    cached_runner.decode_tile_size = (vae_tile, vae_tile)
                    cached_runner.encode_tile_overlap = (
                        vae_overlap,
                        vae_overlap,
                    )
                    cached_runner.decode_tile_overlap = (
                        vae_overlap,
                        vae_overlap,
                    )
                    if (
                        not keep_resident
                        and getattr(cached_runner, "dit", None) is not None
                    ):
                        seedvr2_generation_phases.manage_model_device(
                            model=cached_runner.dit,
                            target_device=torch.device("cpu"),
                            model_name="DiT",
                            debug=inference_cli.debug,
                            reason="Offloaded VAE VRAM headroom",
                            runner=cached_runner,
                        )
                        torch.cuda.empty_cache()
                telemetry.update(
                    residentOff=0 if keep_resident else 1,
                    blocksToSwap=blocks_to_swap,
                    cpuDecodeActive=0,
                    batchSize=temporal_batch,
                )
                if blocks_to_swap != last_blocks_to_swap:
                    megapixels = (
                        job["model_width"] * job["model_height"] / 1_000_000.0
                    )
                    print(
                        f"[vcmi] BlockSwap {blocks_to_swap}/{MAX_BLOCKS_TO_SWAP} "
                        f"for {job['model_width']}x{job['model_height']} "
                        f"({megapixels:.2f} MP), "
                        f"resident={cache_policy['enabled']}",
                        file=sys.stderr,
                        flush=True,
                    )
                    last_blocks_to_swap = blocks_to_swap

                with contextlib.redirect_stdout(sys.stderr), torch.no_grad():
                    result = inference_cli._process_frames_core(
                        frames_tensor=job["frames"],
                        args=inference_args,
                        device_id=device_id,
                        debug=inference_cli.debug,
                        runner_cache=runner_cache,
                    )
                cache_policy["cpu_vae_encode"] = False
                cache_policy["cpu_vae_decode"] = False
                telemetry.update(
                    lastStepMs=round(
                        (time.perf_counter() - step_started) * 1000.0,
                        1,
                    ),
                    residentOff=0 if cache_policy["enabled"] else 1,
                    blocksToSwap=blocks_to_swap,
                    cpuDecodeActive=0,
                    batchSize=temporal_batch,
                )
                job.pop("frames", None)
                job["_result"] = result
                return job
            except Exception as exc:
                is_oom = is_cuda_oom_error(exc, torch)
                err_text = str(exc)
                if is_oom:
                    exc = None
                    gc.collect()
                    torch.cuda.empty_cache()
                    # Escalate memory offloading first so outputs remain
                    # invariant; only step down temporal_batch as a last resort
                    # after max BlockSwap and CPU VAE both OOM.
                    if keep_resident:
                        print(
                            f"[vcmi] CUDA OOM with resident models "
                            f"(temporal batch {temporal_batch}, "
                            f"{job['model_width']}x{job['model_height']}), "
                            "retrying with DiT/VAE offloaded to RAM",
                            file=sys.stderr,
                            flush=True,
                        )
                        force_offload_dit = True
                        telemetry.record_oom(
                            residentOff=1,
                            blocksToSwap=blocks_to_swap,
                            batchSize=temporal_batch,
                        )
                        continue
                    if blocks_to_swap < MAX_BLOCKS_TO_SWAP:
                        upgraded_blocks = next_blocks_to_swap(blocks_to_swap)
                        print(
                            f"[vcmi] CUDA OOM at BlockSwap {blocks_to_swap}/{MAX_BLOCKS_TO_SWAP} "
                            f"(temporal batch {temporal_batch}, "
                            f"{job['model_width']}x{job['model_height']}), "
                            f"retrying with BlockSwap {upgraded_blocks}/{MAX_BLOCKS_TO_SWAP}",
                            file=sys.stderr,
                            flush=True,
                        )
                        blocks_to_swap = upgraded_blocks
                        telemetry.record_oom(
                            residentOff=1,
                            blocksToSwap=blocks_to_swap,
                            batchSize=temporal_batch,
                        )
                        continue
                    if not force_cpu_vae:
                        print(
                            f"[vcmi] CUDA OOM at max BlockSwap {blocks_to_swap}/{MAX_BLOCKS_TO_SWAP} "
                            f"(temporal batch {temporal_batch}, "
                            f"{job['model_width']}x{job['model_height']}), "
                            "retrying with CPU RAM VAE encoding/decoding",
                            file=sys.stderr,
                            flush=True,
                        )
                        force_cpu_vae = True
                        telemetry.record_oom(
                            residentOff=1,
                            blocksToSwap=blocks_to_swap,
                            batchSize=temporal_batch,
                        )
                        continue
                    if temporal_batch > 1:
                        reduced_batch = next_oom_temporal_batch(temporal_batch)
                        print(
                            f"[vcmi] CUDA OOM even at max BlockSwap + CPU VAE "
                            f"(temporal batch {temporal_batch}, "
                            f"{job['model_width']}x{job['model_height']}), "
                            f"stepping temporal batch down to {reduced_batch}",
                            file=sys.stderr,
                            flush=True,
                        )
                        temporal_batch = reduced_batch
                        temporal_overlap = (
                            1
                            if temporal_batch > 1
                            and temporal_batch < frame_count
                            else 0
                        )
                        telemetry.record_oom(
                            residentOff=1,
                            blocksToSwap=blocks_to_swap,
                            batchSize=temporal_batch,
                        )
                        continue
                    telemetry.record_oom(
                        residentOff=1,
                        blocksToSwap=blocks_to_swap,
                        batchSize=temporal_batch,
                    )
                else:
                    torch.cuda.empty_cache()
                cache_policy["cpu_vae_encode"] = False
                cache_policy["cpu_vae_decode"] = False
                traceback.print_exc(file=sys.stderr)
                sys.stderr.flush()
                job.pop("frames", None)
                job["error"] = err_text
                return job

    def ensure_fast_runner():
        runner = runner_cache.get("runner")
        ctx = runner_cache.get("ctx")
        if runner is not None and ctx is not None:
            ctx["dit_offload_device"] = torch.device("cpu")
            ctx["vae_offload_device"] = torch.device("cpu")
            return runner, ctx
        platform_type = inference_cli.get_gpu_backend()
        inference_device = inference_cli._device_id_to_name(
            device_id,
            platform_type,
        )
        ctx = inference_cli.setup_generation_context(
            dit_device=inference_device,
            vae_device=inference_device,
            dit_offload_device="cpu",
            vae_offload_device="cpu",
            tensor_offload_device="cpu",
            debug=inference_cli.debug,
        )
        ctx["compute_dtype"] = cache_policy["compute_dtype"]
        cache_policy["enabled"] = True
        runner, cache_context = inference_cli.prepare_runner(
            dit_model=inference_args.dit_model,
            vae_model=inference_cli.DEFAULT_VAE,
            model_dir=inference_args.model_dir,
            debug=inference_cli.debug,
            ctx=ctx,
            dit_cache=True,
            vae_cache=True,
            dit_id="cli_dit",
            vae_id="cli_vae",
            block_swap_config={
                "blocks_to_swap": 0,
                "swap_io_components": False,
                "offload_device": "cpu",
            },
            encode_tiled=inference_args.vae_encode_tiled,
            encode_tile_size=(
                inference_args.vae_encode_tile_size,
                inference_args.vae_encode_tile_size,
            ),
            encode_tile_overlap=(
                inference_args.vae_encode_tile_overlap,
                inference_args.vae_encode_tile_overlap,
            ),
            decode_tiled=inference_args.vae_decode_tiled,
            decode_tile_size=(
                inference_args.vae_decode_tile_size,
                inference_args.vae_decode_tile_size,
            ),
            decode_tile_overlap=(
                inference_args.vae_decode_tile_overlap,
                inference_args.vae_decode_tile_overlap,
            ),
            tile_debug="false",
            attention_mode=inference_args.attention_mode,
        )
        ctx["cache_context"] = cache_context
        runner._vcmi_keep_models_resident = True
        runner.config.vae.use_sample = False
        runner.config.diffusion.timesteps.transform = False
        seedvr2_generation_phases.materialize_model(
            runner,
            "vae",
            ctx["vae_device"],
            runner.config,
            inference_cli.debug,
        )
        seedvr2_generation_phases.materialize_model(
            runner,
            "dit",
            ctx["dit_device"],
            runner.config,
            inference_cli.debug,
        )
        global_cache = cache_context.get("global_cache")
        if global_cache is not None:
            if not cache_context.get("cached_vae", False):
                runner.vae._model_name = cache_context["vae_model"]
                global_cache.set_vae(
                    {"node_id": cache_context["vae_id"], "cache_model": True},
                    runner.vae,
                    cache_context["vae_model"],
                    inference_cli.debug,
                )
            if not cache_context.get("cached_dit", False):
                runner.dit._model_name = cache_context["dit_model"]
                global_cache.set_dit(
                    {"node_id": cache_context["dit_id"], "cache_model": True},
                    runner.dit,
                    cache_context["dit_model"],
                    inference_cli.debug,
                )
            global_cache.set_runner(
                cache_context["dit_id"],
                cache_context["vae_id"],
                runner,
                inference_cli.debug,
            )
        seedvr2_generation_phases.manage_model_device(
            model=runner.vae,
            target_device=ctx["vae_device"],
            model_name="VAE",
            debug=inference_cli.debug,
            runner=runner,
        )
        seedvr2_generation_phases.manage_model_device(
            model=runner.dit,
            target_device=ctx["dit_device"],
            model_name="DiT",
            debug=inference_cli.debug,
            runner=runner,
        )
        runner_cache["runner"] = runner
        runner_cache["ctx"] = ctx
        ctx["text_embeds"] = inference_cli.load_text_embeddings(
            inference_cli.script_directory,
            ctx["dit_device"],
            ctx["compute_dtype"],
            inference_cli.debug,
        )
        return runner, ctx

    def run_gpu_batch(jobs):
        nonlocal last_blocks_to_swap
        runner, ctx = ensure_fast_runner()
        if (
            getattr(runner, "_blockswap_active", False)
            or last_blocks_to_swap not in {None, 0}
        ):
            # Cleanly unwrap BlockSwap before resident batch execution.
            runner, cache_context = inference_cli.prepare_runner(
                dit_model=inference_args.dit_model,
                vae_model=inference_cli.DEFAULT_VAE,
                model_dir=inference_args.model_dir,
                debug=inference_cli.debug,
                ctx=ctx,
                dit_cache=True,
                vae_cache=True,
                dit_id="cli_dit",
                vae_id="cli_vae",
                block_swap_config={
                    "blocks_to_swap": 0,
                    "swap_io_components": False,
                    "offload_device": "cpu",
                },
                encode_tiled=inference_args.vae_encode_tiled,
                encode_tile_size=(
                    inference_args.vae_encode_tile_size,
                    inference_args.vae_encode_tile_size,
                ),
                encode_tile_overlap=(
                    inference_args.vae_encode_tile_overlap,
                    inference_args.vae_encode_tile_overlap,
                ),
                decode_tiled=inference_args.vae_decode_tiled,
                decode_tile_size=(
                    inference_args.vae_decode_tile_size,
                    inference_args.vae_decode_tile_size,
                ),
                decode_tile_overlap=(
                    inference_args.vae_decode_tile_overlap,
                    inference_args.vae_decode_tile_overlap,
                ),
                tile_debug="false",
                attention_mode=inference_args.attention_mode,
            )
            ctx["cache_context"] = cache_context
            runner_cache["runner"] = runner
            if getattr(runner, "_vae_config_needs_application", False):
                seedvr2_generation_phases.apply_model_specific_config(
                    runner.vae,
                    runner,
                    runner.config,
                    False,
                    inference_cli.debug,
                )
            if getattr(runner, "_dit_config_needs_application", False):
                seedvr2_generation_phases.apply_model_specific_config(
                    runner.dit,
                    runner,
                    runner.config,
                    True,
                    inference_cli.debug,
                )
            last_blocks_to_swap = 0

        first = jobs[0]
        inference_args.resolution = min(
            first["model_width"],
            first["model_height"],
        )
        inference_args.max_resolution = max(
            first["model_width"],
            first["model_height"],
        )
        inference_args.batch_size = 1
        inference_args.temporal_overlap = 0
        inference_args.blocks_to_swap = 0
        inference_args.swap_io_components = False
        cache_policy["enabled"] = True
        cache_policy["cpu_vae_encode"] = False
        cache_policy["cpu_vae_decode"] = False
        runner._vcmi_keep_models_resident = True
        batch_started = time.perf_counter()
        telemetry.update(
            residentOff=0,
            blocksToSwap=0,
            cpuDecodeActive=0,
            batchSize=len(jobs),
        )
        single_tile = max(64, int(cli.vae_tile_size))
        single_overlap = resolve_vae_tile_overlap(single_tile)
        runner.encode_tile_size = (single_tile, single_tile)
        runner.decode_tile_size = (single_tile, single_tile)
        runner.encode_tile_overlap = (single_overlap, single_overlap)
        runner.decode_tile_overlap = (single_overlap, single_overlap)

        old_grouping = runner.config.vae.get("grouping", False)
        try:
            runner.config.vae.grouping = True
        except Exception:
            return None

        try:
            keep_keys = {
                "dit_device",
                "vae_device",
                "dit_offload_device",
                "vae_offload_device",
                "tensor_offload_device",
                "compute_dtype",
            }
            for key in list(ctx):
                if key not in keep_keys:
                    del ctx[key]
            seedvr2_generation_phases.manage_model_device(
                model=runner.vae,
                target_device=ctx["vae_device"],
                model_name="VAE",
                debug=inference_cli.debug,
                runner=runner,
            )
            seedvr2_generation_phases.manage_model_device(
                model=runner.dit,
                target_device=ctx["dit_device"],
                model_name="DiT",
                debug=inference_cli.debug,
                runner=runner,
            )
            ctx["text_embeds"] = inference_cli.load_text_embeddings(
                inference_cli.script_directory,
                ctx["dit_device"],
                ctx["compute_dtype"],
                inference_cli.debug,
            )
            if (
                not getattr(runner, "_vcmi_diffusion_configured", False)
                or getattr(runner, "sampler", None) is None
            ):
                runner.config.vae.use_sample = False
                runner.config.diffusion.cfg.scale = 1.0
                runner.config.diffusion.cfg.rescale = 0.0
                runner.config.diffusion.timesteps.sampling.steps = 1
                runner.config.diffusion.timesteps.transform = False
                runner.configure_diffusion(
                    device=ctx["dit_device"],
                    dtype=ctx["compute_dtype"],
                )
                runner._vcmi_diffusion_configured = True

            with (
                contextlib.redirect_stdout(sys.stderr),
                torch.no_grad(),
            ):
                vae_dtype = cache_policy.get("vae_dtype", torch.float16)
                transformed = []
                references = []
                for job in jobs:
                    video = job["frames"].permute(0, 3, 1, 2).to(
                        device=ctx["vae_device"],
                        dtype=torch.float32,
                    )
                    video = video.clamp(0.0, 1.0) * 2.0 - 1.0
                    references.append(video)
                    transformed.append(
                        video.to(dtype=vae_dtype).permute(1, 0, 2, 3)
                    )

                latents = runner.vae_encode(transformed)
                del transformed
                noises = []
                conditions = []
                for job, latent in zip(jobs, latents):
                    latent = latent.to(
                        device=ctx["dit_device"],
                        dtype=ctx["compute_dtype"],
                    )
                    base_noise = generate_comfy_noise(
                        latent,
                        job["seed"],
                        ctx["compute_dtype"],
                        torch,
                    )
                    noises.append(base_noise)
                    conditions.append(
                        runner.get_condition(
                            base_noise,
                            task="sr",
                            latent_blur=latent,
                        )
                    )
                del latents

                text_embeds = ctx["text_embeds"]
                batch_texts = {
                    "texts_pos": text_embeds["texts_pos"] * len(jobs),
                    "texts_neg": text_embeds["texts_neg"] * len(jobs),
                }
                upscaled = runner.inference(
                    noises=noises,
                    conditions=conditions,
                    **batch_texts,
                )
                del noises, conditions, batch_texts
                decoded = runner.vae_decode(
                    [item.to(dtype=vae_dtype) for item in upscaled]
                )
                del upscaled
                samples = seedvr2_performance.optimized_video_rearrange(
                    decoded
                )
                del decoded

                prepared_results = []
                for job, reference_video, sample in zip(
                    jobs,
                    references,
                    samples,
                ):
                    input_video = reference_video
                    height = job["model_height"]
                    width = job["model_width"]
                    if sample.shape[-2:] != (height, width):
                        sample = sample[..., :height, :width]
                    if input_video.shape[-2:] != (height, width):
                        input_video = input_video[..., :height, :width]
                    sample = seedvr2_generation_phases.lab_color_transfer(
                        sample.float(),
                        input_video.float(),
                        inference_cli.debug,
                        luminance_weight=0.8,
                    )
                    sample.clamp_(-1, 1).mul_(0.5).add_(0.5)
                    result = (
                        seedvr2_performance
                        .optimized_sample_to_image_format(sample)
                    )
                    if result.dtype in (
                        torch.bfloat16,
                        torch.float8_e4m3fn,
                        torch.float8_e5m2,
                    ):
                        result = result.to(torch.float32)
                    result = result.cpu()
                    prepared_results.append(result)
                del references, samples

                for job, result in zip(jobs, prepared_results):
                    job.pop("frames", None)
                    job["_result"] = result
                telemetry.update(
                    lastStepMs=round(
                        (time.perf_counter() - batch_started) * 1000.0,
                        1,
                    ),
                    residentOff=0,
                    blocksToSwap=0,
                    cpuDecodeActive=0,
                    batchSize=len(jobs),
                )
        except Exception as exc:
            if is_cuda_oom_error(exc, torch):
                telemetry.record_oom(
                    residentOff=0,
                    blocksToSwap=0,
                    batchSize=len(jobs),
                )
            traceback.print_exc(file=sys.stderr)
            sys.stderr.flush()
            exc = None
            gc.collect()
            torch.cuda.empty_cache()
            return None
        finally:
            runner.config.vae.grouping = old_grouping
        return jobs

    def write_output(job):
        response_path = job.get("response")
        try:
            if "error" in job:
                raise RuntimeError(job["error"])
            request = job["request"]
            output_paths = request.get("outputs")
            if output_paths is None:
                output_paths = [request["output"]]
            model_width = job["model_width"]
            model_height = job["model_height"]
            target_width = job["target_width"]
            target_height = job["target_height"]
            scale = job["scale"]
            if "_result" in job and "output" not in job:
                job["output"] = result_to_frame_batch(
                    job.pop("_result")
                )
            output = np.asarray(job["output"])
            if output.ndim == 3:
                output = output[None, ...]
            if output.ndim != 4 or output.shape[0] != len(output_paths):
                raise RuntimeError(
                    "SeedVR2 returned an unexpected number of output frames."
                )
            for output_path, frame in zip(output_paths, output):
                frame = np.clip(frame, 0.0, 1.0)
                if (
                    frame.shape[1] != model_width
                    or frame.shape[0] != model_height
                ):
                    if frame.dtype not in (np.uint8, np.float32, np.float64):
                        frame = frame.astype(np.float32)
                    frame = cv2.resize(
                        frame,
                        (model_width, model_height),
                        interpolation=(
                            cv2.INTER_AREA
                            if model_width < frame.shape[1]
                            or model_height < frame.shape[0]
                            else cv2.INTER_LANCZOS4
                        ),
                    )
                left, top, _, _ = job["crop"]
                x = int(left * scale)
                y = int(top * scale)
                if (
                    frame.shape[1] >= x + target_width
                    and frame.shape[0] >= y + target_height
                    and (
                        frame.shape[1] != target_width
                        or frame.shape[0] != target_height
                        or x != 0
                        or y != 0
                    )
                ):
                    frame = frame[
                        y : y + target_height,
                        x : x + target_width,
                    ]
                if (
                    frame.shape[1] != target_width
                    or frame.shape[0] != target_height
                ):
                    if frame.dtype not in (np.uint8, np.float32, np.float64):
                        frame = frame.astype(np.float32)
                    frame = cv2.resize(
                        frame,
                        (target_width, target_height),
                        interpolation=(
                            cv2.INTER_AREA
                            if target_width < frame.shape[1]
                            or target_height < frame.shape[0]
                            else cv2.INTER_LANCZOS4
                        ),
                    )
                output_rgb = np.ascontiguousarray(
                    (frame * 255.0).astype(np.uint8)
                )
                output_format = str(
                    request.get("outputFormat", "png")
                ).lower()
                if output_format == "raw-rgb8":
                    if (
                        output_rgb.shape[1] != target_width
                        or output_rgb.shape[0] != target_height
                    ):
                        raise RuntimeError(
                            "SeedVR2 returned an unexpected raw output extent."
                        )
                    with open(output_path, "wb") as raw_output:
                        output_rgb.tofile(raw_output)
                else:
                    output_bgr = cv2.cvtColor(
                        output_rgb,
                        cv2.COLOR_RGB2BGR,
                    )
                    if not cv2.imwrite(output_path, output_bgr):
                        raise RuntimeError(
                            f"Failed to write output image: {output_path}"
                        )

            emit_response(protocol_output, {"ok": True}, response_path)
        except Exception as exc:
            traceback.print_exc(file=sys.stderr)
            sys.stderr.flush()
            emit_response(
                protocol_output,
                {"ok": False, "error": str(exc)},
                response_path,
            )
        finally:
            job.pop("_result", None)
            job.pop("output", None)

    def input_loop():
        while True:
            request = raw_requests.get()
            if request is stop:
                gpu_requests.put(stop)
                return
            gpu_requests.put(prepare_input(request))

    def gpu_loop():
        pending = collections.deque()
        max_pending_scan = 16

        def matches_single_batch(candidate, width, height):
            return (
                candidate is not stop
                and "error" not in candidate
                and candidate.get("frame_count", 1) == 1
                and candidate.get("blocks_to_swap") == 0
                and candidate["model_width"] == width
                and candidate["model_height"] == height
            )

        while True:
            if pending:
                job = pending.popleft()
            else:
                job = gpu_requests.get()
            if job is stop:
                completed_requests.put(stop)
                return

            jobs = [job]
            single_resident_eligible = (
                "error" not in job
                and job.get("frame_count", 1) == 1
                and job.get("blocks_to_swap") == 0
                and job["model_width"] * job["model_height"] <= resident_max_pixels
            )
            if (
                batch_enabled
                and batch_max > 1
                and single_resident_eligible
            ):
                width = job["model_width"]
                height = job["model_height"]
                pixels = width * height
                pixel_batch_cap = max(
                    1,
                    batch_max_pixels // max(1, pixels),
                )
                allowed_batch = min(batch_max, pixel_batch_cap)

                if pending and len(jobs) < allowed_batch:
                    retained = collections.deque()
                    while pending:
                        candidate = pending.popleft()
                        if (
                            len(jobs) < allowed_batch
                            and pixels * (len(jobs) + 1) <= batch_max_pixels
                            and matches_single_batch(candidate, width, height)
                        ):
                            jobs.append(candidate)
                        else:
                            retained.append(candidate)
                    pending = retained

                deadline = time.monotonic() + batch_wait_seconds
                while (
                    len(jobs) < allowed_batch
                    and pixels * (len(jobs) + 1) <= batch_max_pixels
                    and len(pending) < max_pending_scan
                ):
                    timeout = max(0.0, deadline - time.monotonic())
                    if timeout <= 0.0 and raw_requests.qsize() > 0:
                        timeout = min(0.015, batch_wait_seconds)
                    try:
                        candidate = gpu_requests.get(timeout=timeout)
                    except queue.Empty:
                        break
                    if candidate is stop:
                        pending.append(candidate)
                        break
                    if matches_single_batch(candidate, width, height):
                        jobs.append(candidate)
                    else:
                        pending.append(candidate)

            results = None
            if single_resident_eligible:
                try:
                    results = run_gpu_batch(jobs)
                except Exception:
                    traceback.print_exc(file=sys.stderr)
                    sys.stderr.flush()
                    results = None
            if results is None:
                results = [run_gpu(item) for item in jobs]
                if len(jobs) > 1:
                    batch_stats["fallback_jobs"] += len(jobs)
            else:
                batch_stats["batched_jobs"] += len(jobs)
            batch_stats["jobs"] += len(jobs)
            batch_stats["batches"] += 1
            if batch_stats["jobs"] >= 100:
                print(
                    "[vcmi] GPU batch "
                    f"jobs={batch_stats['jobs']} "
                    f"batches={batch_stats['batches']} "
                    f"batched_jobs={batch_stats['batched_jobs']} "
                    f"fallback_jobs={batch_stats['fallback_jobs']}",
                    file=sys.stderr,
                    flush=True,
                )
                batch_stats.update(
                    jobs=0,
                    batches=0,
                    batched_jobs=0,
                    fallback_jobs=0,
                )
            for result in results:
                completed_requests.put(result)

    def output_loop():
        while True:
            job = completed_requests.get()
            if job is stop:
                return
            write_output(job)

    threads = [
        threading.Thread(
            target=input_loop,
            name="seedvr2-input",
            daemon=True,
        ),
        threading.Thread(
            target=gpu_loop,
            name="seedvr2-gpu",
            daemon=True,
        ),
        threading.Thread(
            target=output_loop,
            name="seedvr2-output",
            daemon=True,
        ),
    ]
    for thread in threads:
        thread.start()

    try:
        while True:
            line = sys.stdin.readline()
            if not line:
                break
            line = line.strip()
            if not line:
                continue
            try:
                request = json.loads(line)
            except Exception as exc:
                traceback.print_exc(file=sys.stderr)
                sys.stderr.flush()
                completed_requests.put({"error": str(exc)})
                continue
            raw_requests.put(request)
    finally:
        raw_requests.put(stop)
        for thread in threads:
            thread.join()
        telemetry.mark_inactive()


if __name__ == "__main__":
    main()

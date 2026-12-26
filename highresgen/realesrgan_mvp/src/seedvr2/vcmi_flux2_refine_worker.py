#!/usr/bin/env python3
"""Persistent ComfyUI AI refine & matting worker (FLUX.2-Klein, Qwen-Image-Edit-2511, Qwen-Image-2.1, BiRefNet)."""

import argparse
from collections import deque
import gc
import json
import math
import os
import sys
import time
import traceback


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
    parser.add_argument("--comfy-dir", required=True)
    parser.add_argument("--models-dir", default="")
    parser.add_argument("--unet", default="flux-2-klein-4b-Q4_K_M.gguf")
    parser.add_argument("--clip", default="qwen_3_4b_fp8_mixed.safetensors")
    parser.add_argument("--vae", default="flux2-vae.safetensors")
    parser.add_argument("--gpu", type=int, default=-1)
    parser.add_argument("--ready-file", default="")
    return parser.parse_args()


def compute_work_size(orig_w, orig_h, target_resolution, allow_upscale=True):
    resolution = max(256, min(1536, int(target_resolution or 640)))
    long_side = max(orig_w, orig_h, 1)
    scale = float(resolution) / float(long_side)
    if not allow_upscale:
        scale = min(1.0, scale)
    work_w = max(64, int(round((orig_w * scale) / 32.0)) * 32)
    work_h = max(64, int(round((orig_h * scale) / 32.0)) * 32)
    return work_w, work_h


def compute_work_size_area(orig_w, orig_h, target_resolution, div=16):
    resolution = max(256, min(1536, int(target_resolution or 1024)))
    scale = math.sqrt((resolution * resolution) / float(max(orig_w * orig_h, 1)))
    work_w = max(256, int(round((orig_w * scale) / float(div))) * div)
    work_h = max(256, int(round((orig_h * scale) / float(div))) * div)
    return work_w, work_h


def move_tensors_to_cpu(obj, torch):
    if torch.is_tensor(obj):
        return obj.detach().cpu()
    if isinstance(obj, dict):
        return {k: move_tensors_to_cpu(v, torch) for k, v in obj.items()}
    if isinstance(obj, list):
        return [move_tensors_to_cpu(v, torch) for v in obj]
    if isinstance(obj, tuple):
        return tuple(move_tensors_to_cpu(v, torch) for v in obj)
    return obj


def remove_small_mask_components(binary_mask, min_area, np):
    """Drop isolated tiny connected components (4-connected) without cropping legitimate foliage tips."""
    h, w = binary_mask.shape
    visited = np.zeros((h, w), dtype=np.bool_)
    keep = np.zeros((h, w), dtype=np.bool_)
    ys, xs = np.nonzero(binary_mask)
    for y0, x0 in zip(ys.tolist(), xs.tolist()):
        if visited[y0, x0]:
            continue
        q = deque([(y0, x0)])
        visited[y0, x0] = True
        comp = []
        while q:
            cy, cx = q.popleft()
            comp.append((cy, cx))
            if cy > 0 and binary_mask[cy - 1, cx] and not visited[cy - 1, cx]:
                visited[cy - 1, cx] = True
                q.append((cy - 1, cx))
            if cy + 1 < h and binary_mask[cy + 1, cx] and not visited[cy + 1, cx]:
                visited[cy + 1, cx] = True
                q.append((cy + 1, cx))
            if cx > 0 and binary_mask[cy, cx - 1] and not visited[cy, cx - 1]:
                visited[cy, cx - 1] = True
                q.append((cy, cx - 1))
            if cx + 1 < w and binary_mask[cy, cx + 1] and not visited[cy, cx + 1]:
                visited[cy, cx + 1] = True
                q.append((cy, cx + 1))
        if len(comp) >= min_area:
            for cy, cx in comp:
                keep[cy, cx] = True
    return keep


def pick_studio_backdrop(rgba_im, np):
    """Pick a flat backdrop color that contrasts with the opaque foreground (slate-blue for snow, light gray otherwise)."""
    arr = np.asarray(rgba_im, dtype=np.uint8)
    opaque = arr[..., 3] >= 250
    if int(np.count_nonzero(opaque)) < 16:
        return (205, 210, 205)
    rgb = arr[opaque, :3].astype(np.float32)
    luma = 0.299 * rgb[:, 0] + 0.587 * rgb[:, 1] + 0.114 * rgb[:, 2]
    if float(np.median(luma)) >= 155.0 or float(np.mean(luma >= 215.0)) >= 0.25:
        return (110, 128, 146)
    return (205, 210, 205)


def extract_shadow_layer(rgba_im, Image, ImageFilter, np):
    """Separate HoMM3 semi-transparent ground shadow (0 < alpha < 250) from opaque sprite body."""
    arr = np.asarray(rgba_im, dtype=np.uint8)
    alpha = arr[..., 3]
    sh_raw = np.where((alpha > 0) & (alpha < 250), alpha, 0).astype(np.uint8)
    if int(np.count_nonzero(sh_raw)) < 16:
        return None
    # Strip tiny isolated dust specks from shadow before softening.
    sh_keep = remove_small_mask_components(sh_raw > 0, min_area=12, np=np)
    sh_clean = np.where(sh_keep, sh_raw, 0).astype(np.uint8)
    if int(np.count_nonzero(sh_clean)) < 16:
        return None
    sh_soft = Image.fromarray(sh_clean, mode="L").filter(ImageFilter.GaussianBlur(radius=1.4))
    w, h = rgba_im.size
    zero = Image.new("L", (w, h), 0)
    return Image.merge("RGBA", (zero, zero, zero, sh_soft))


def decontaminate_and_downsample_matte(
    gen_rgb_hi,
    matte_hi,
    target_w,
    target_h,
    orig_body_4x,
    orig_rgb_4x,
    preserve_color,
    Image,
    ImageFilter,
    np,
):
    """Color-decontaminate high-res BiRefNet matte, premultiply-downsample to target size, and optionally anchor hue."""
    alpha_f = np.clip(matte_hi.astype(np.float32) / 255.0, 0.0, 1.0)
    rgb_f = gen_rgb_hi.astype(np.float32)

    bg_mask = alpha_f < 0.03
    if int(np.count_nonzero(bg_mask)) >= 64:
        c_bg = np.median(rgb_f[bg_mask], axis=0).astype(np.float32)
    else:
        border = np.concatenate([rgb_f[0, :, :], rgb_f[-1, :, :], rgb_f[:, 0, :], rgb_f[:, -1, :]], axis=0)
        c_bg = np.median(border, axis=0).astype(np.float32)

    # Propagate nearest opaque foreground color outward for fringe leaf tips.
    solid = alpha_f >= 0.90
    fg_prop = rgb_f.copy()
    valid = solid.copy()
    for _ in range(10):
        if valid.all():
            break
        v_f = valid.astype(np.float32)
        num = np.zeros_like(fg_prop)
        den = np.zeros_like(v_f)
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                if dy == 0 and dx == 0:
                    continue
                sy0, sy1 = max(0, -dy), fg_prop.shape[0] - max(0, dy)
                sx0, sx1 = max(0, -dx), fg_prop.shape[1] - max(0, dx)
                ty0, ty1 = max(0, dy), fg_prop.shape[0] - max(0, -dy)
                tx0, tx1 = max(0, dx), fg_prop.shape[1] - max(0, -dx)
                w = v_f[sy0:sy1, sx0:sx1]
                num[ty0:ty1, tx0:tx1] += fg_prop[sy0:sy1, sx0:sx1] * w[..., None]
                den[ty0:ty1, tx0:tx1] += w
        upd = (~valid) & (den > 0)
        fg_prop[upd] = num[upd] / den[upd, None]
        valid |= upd

    unblend = np.clip(
        (rgb_f - (1.0 - alpha_f[..., None]) * c_bg[None, None, :]) / np.maximum(alpha_f[..., None], 0.25),
        0.0,
        255.0,
    )
    blend_t = np.clip((alpha_f - 0.12) / 0.42, 0.0, 1.0)[..., None]
    clean_fg = np.where(alpha_f[..., None] >= 0.97, rgb_f, unblend * blend_t + fg_prop * (1.0 - blend_t))

    premul = clean_fg * alpha_f[..., None]
    p_r = np.asarray(
        Image.fromarray(np.clip(premul[..., 0], 0, 255).astype(np.uint8), "L").resize((target_w, target_h), Image.Resampling.LANCZOS),
        dtype=np.float32,
    )
    p_g = np.asarray(
        Image.fromarray(np.clip(premul[..., 1], 0, 255).astype(np.uint8), "L").resize((target_w, target_h), Image.Resampling.LANCZOS),
        dtype=np.float32,
    )
    p_b = np.asarray(
        Image.fromarray(np.clip(premul[..., 2], 0, 255).astype(np.uint8), "L").resize((target_w, target_h), Image.Resampling.LANCZOS),
        dtype=np.float32,
    )
    a4 = np.asarray(
        Image.fromarray(matte_hi, "L").resize((target_w, target_h), Image.Resampling.LANCZOS),
        dtype=np.float32,
    ) / 255.0
    a4 = np.where(a4 < 0.025, 0.0, a4)

    # Drop isolated floating background specks using connected-component area filtering (preserves feathery tips).
    fg_total = int(np.count_nonzero(a4 >= 0.10))
    if fg_total >= 64:
        min_comp = max(12, int(fg_total * 0.004))
        keep_cc = remove_small_mask_components(a4 >= 0.08, min_area=min_comp, np=np)
        # Keep a 2px feather halo around retained components.
        keep_soft = np.asarray(
            Image.fromarray(np.where(keep_cc, 255, 0).astype(np.uint8), "L").filter(ImageFilter.MaxFilter(5)),
            dtype=np.float32,
        ) / 255.0
        a4 = a4 * keep_soft

    rgb4 = np.clip(np.stack([p_r, p_g, p_b], axis=-1) / np.maximum(a4[..., None], 1e-4), 0.0, 255.0)

    if preserve_color:
        rad = 12
        ob_f = np.asarray(orig_body_4x, dtype=np.float32) / 255.0
        org_f = np.asarray(orig_rgb_4x, dtype=np.float32)

        def norm_blur(img_f, mask_f):
            w_blur = np.asarray(
                Image.fromarray(np.clip(mask_f * 255.0, 0, 255).astype(np.uint8), "L").filter(
                    ImageFilter.GaussianBlur(radius=rad)
                ),
                dtype=np.float32,
            ) / 255.0
            out = np.zeros_like(img_f)
            for c in range(3):
                ch = Image.fromarray(np.clip(img_f[..., c] * mask_f, 0, 255).astype(np.uint8), "L").filter(
                    ImageFilter.GaussianBlur(radius=rad)
                )
                out[..., c] = np.asarray(ch, dtype=np.float32) / np.maximum(w_blur, 0.08)
            return out, w_blur

        ref_low, _ = norm_blur(rgb4, a4)
        org_low, org_w = norm_blur(org_f, ob_f)
        anchor_w = np.clip(org_w * 1.4, 0.0, 1.0)[..., None] * 0.40
        rgb4 = np.clip(rgb4 + (org_low - ref_low) * anchor_w, 0.0, 255.0)

    return Image.merge(
        "RGBA",
        (
            Image.fromarray(np.clip(rgb4[..., 0] + 0.5, 0, 255).astype(np.uint8), "L"),
            Image.fromarray(np.clip(rgb4[..., 1] + 0.5, 0, 255).astype(np.uint8), "L"),
            Image.fromarray(np.clip(rgb4[..., 2] + 0.5, 0, 255).astype(np.uint8), "L"),
            Image.fromarray(np.clip(a4 * 255.0 + 0.5, 0, 255).astype(np.uint8), "L"),
        ),
    )


def parse_contours(raw_contours, scale, orig_w, orig_h):
    if not isinstance(raw_contours, list):
        return []
    factor = max(1.0, float(scale or 1))
    parsed = []
    for entry in raw_contours:
        if not isinstance(entry, dict):
            continue
        raw_points = entry.get("points")
        if not isinstance(raw_points, list):
            continue
        points = []
        for pt in raw_points:
            if not isinstance(pt, (list, tuple)) or len(pt) != 2:
                continue
            try:
                x = float(pt[0]) * factor
                y = float(pt[1]) * factor
            except (TypeError, ValueError):
                continue
            if math.isfinite(x) and math.isfinite(y):
                points.append((x, y))
        if len(points) >= 3:
            parsed.append({
                "include": bool(entry.get("include", True)),
                "points": points,
            })
    return parsed


def compute_roi_box(contours, orig_w, orig_h, context_padding):
    include_points = [
        pt
        for contour in contours
        if contour["include"]
        for pt in contour["points"]
    ]
    if not include_points:
        return (0, 0, orig_w, orig_h)
    min_x = min(pt[0] for pt in include_points)
    max_x = max(pt[0] for pt in include_points)
    min_y = min(pt[1] for pt in include_points)
    max_y = max(pt[1] for pt in include_points)
    pad = max(0, int(context_padding or 0))
    x0 = max(0, int(math.floor(min_x)) - pad)
    y0 = max(0, int(math.floor(min_y)) - pad)
    x1 = min(orig_w, int(math.ceil(max_x)) + pad)
    y1 = min(orig_h, int(math.ceil(max_y)) + pad)
    if x1 <= x0 or y1 <= y0:
        return (0, 0, orig_w, orig_h)
    return (x0, y0, x1, y1)


def compute_axis_spans(start, length, resolution, overlap):
    max_tile = max(64, int(round(resolution * 1.15)))
    if length <= max_tile:
        return [(start, start + length)]
    eff_overlap = min(max(0, int(overlap or 0)), max_tile // 2)
    stride = max(1, max_tile - eff_overlap)
    count = max(2, int(math.ceil((length - eff_overlap) / float(stride))))
    tile_len = int(math.ceil((length + (count - 1) * eff_overlap) / float(count)))
    tile_len = min(length, max(64, tile_len))
    step = (length - tile_len) / float(count - 1)
    spans = []
    for idx in range(count):
        a = start + int(round(idx * step))
        b = min(start + length, a + tile_len)
        a = max(start, b - tile_len)
        spans.append((a, b))
    return spans


def compute_tile_boxes(roi_box, resolution, tile_overlap, tiled):
    rx0, ry0, rx1, ry1 = roi_box
    rw = rx1 - rx0
    rh = ry1 - ry0
    if not tiled:
        return [roi_box]
    xs = compute_axis_spans(rx0, rw, resolution, tile_overlap)
    ys = compute_axis_spans(ry0, rh, resolution, tile_overlap)
    return [(x0, y0, x1, y1) for y0, y1 in ys for x0, x1 in xs]


def build_tile_weight(tile_box, roi_box, tile_overlap, np):
    tx0, ty0, tx1, ty1 = tile_box
    rx0, ry0, rx1, ry1 = roi_box
    tw = tx1 - tx0
    th = ty1 - ty0
    wx = np.ones((tw,), dtype=np.float32)
    wy = np.ones((th,), dtype=np.float32)
    overlap = max(0, int(tile_overlap or 0))
    if overlap > 0:
        fx = min(overlap, tw // 2)
        if fx > 0:
            ramp_x = 0.5 - 0.5 * np.cos(np.pi * np.linspace(0.0, 1.0, fx, dtype=np.float32))
            if tx0 > rx0:
                wx[:fx] *= np.maximum(ramp_x, 1e-4)
            if tx1 < rx1:
                wx[-fx:] *= np.maximum(ramp_x[::-1], 1e-4)
        fy = min(overlap, th // 2)
        if fy > 0:
            ramp_y = 0.5 - 0.5 * np.cos(np.pi * np.linspace(0.0, 1.0, fy, dtype=np.float32))
            if ty0 > ry0:
                wy[:fy] *= np.maximum(ramp_y, 1e-4)
            if ty1 < ry1:
                wy[-fy:] *= np.maximum(ramp_y[::-1], 1e-4)
    return wy[:, None] * wx[None, :]


def build_contour_mask(contours, orig_w, orig_h, feather, Image, ImageDraw, ImageFilter, np):
    has_include = any(c["include"] for c in contours)
    mask_im = Image.new("L", (orig_w, orig_h), 0 if has_include else 255)
    draw = ImageDraw.Draw(mask_im)
    for contour in contours:
        fill = 255 if contour["include"] else 0
        draw.polygon(contour["points"], fill=fill)
    radius = max(0, int(feather or 0))
    if radius > 0:
        mask_im = mask_im.filter(ImageFilter.GaussianBlur(radius=radius))
    return np.asarray(mask_im, dtype=np.float32) / 255.0


def apply_wavelet_color_preserve(refined_rgb_f32, orig_rgb_f32, scale, Image, ImageFilter, np):
    radius = max(4, int(round(2.5 * max(1.0, float(scale or 1.0)))))
    ref_u8 = np.clip(refined_rgb_f32 + 0.5, 0, 255).astype(np.uint8)
    orig_u8 = np.clip(orig_rgb_f32 + 0.5, 0, 255).astype(np.uint8)
    ref_low = np.asarray(
        Image.fromarray(ref_u8, mode="RGB").filter(ImageFilter.GaussianBlur(radius=radius)),
        dtype=np.float32,
    )
    orig_low = np.asarray(
        Image.fromarray(orig_u8, mode="RGB").filter(ImageFilter.GaussianBlur(radius=radius)),
        dtype=np.float32,
    )
    return np.clip(refined_rgb_f32 - ref_low + orig_low, 0.0, 255.0)


def main():
    cli = parse_args()
    if cli.gpu >= 0:
        os.environ["CUDA_VISIBLE_DEVICES"] = str(cli.gpu)

    comfy_dir = os.path.abspath(cli.comfy_dir)
    if not os.path.isdir(comfy_dir):
        raise RuntimeError(f"ComfyUI directory does not exist: {comfy_dir}")

    # Redirect ComfyUI startup logs to stderr so stdout carries only protocol JSON.
    protocol_stream = sys.stdout
    sys.stdout = sys.stderr

    os.chdir(comfy_dir)
    if comfy_dir not in sys.path:
        sys.path.insert(0, comfy_dir)

    # ComfyUI reads sys.argv during module import; isolate from worker CLI flags.
    sys.argv = ["main.py", "--lowvram", "--reserve-vram", "1.2"]

    import comfy.options
    comfy.options.enable_args_parsing()
    import cuda_malloc  # noqa: F401
    import comfy_kitchen
    comfy_kitchen.int8_attention_is_available = lambda device=None: False

    import numpy as np
    from PIL import Image, ImageDraw, ImageFilter
    import torch
    import comfy.model_management
    import folder_paths
    if cli.models_dir:
        models_dir = os.path.abspath(cli.models_dir)
        for folder_key, subdirs in (
            ("diffusion_models", ("diffusion_models", "unet")),
            ("text_encoders", ("text_encoders", "clip")),
            ("vae", ("vae",)),
            ("loras", ("loras",)),
            ("background_removal", ("background_removal",)),
        ):
            for subdir in subdirs:
                candidate = os.path.join(models_dir, subdir)
                if os.path.isdir(candidate):
                    folder_paths.add_model_folder_path(
                        folder_key,
                        candidate,
                        is_default=True,
                    )
    import nodes
    from comfy_extras.nodes_flux import EmptyFlux2LatentImage, Flux2Scheduler
    from comfy_extras.nodes_custom_sampler import (
        CFGGuider,
        KSamplerSelect,
        RandomNoise,
        SamplerCustomAdvanced,
    )
    from comfy_extras.nodes_edit_model import ReferenceLatent
    from comfy_extras.nodes_qwen import (
        QwenImage21Cache,
        TextEncodeQwenImage21,
        TextEncodeQwenImageEditPlus,
    )
    from comfy_extras.nodes_model_advanced import ModelSamplingAuraFlow
    from comfy_extras.nodes_cfg import CFGNorm
    from comfy_extras.nodes_bg_removal import LoadBackgroundRemovalModel, RemoveBackground

    custom_nodes_dir = os.path.join(comfy_dir, "custom_nodes")
    if custom_nodes_dir not in sys.path:
        sys.path.insert(0, custom_nodes_dir)
    gguf_pkg = __import__("ComfyUI-GGUF")
    unet_loader_cls = gguf_pkg.NODE_CLASS_MAPPINGS["UnetLoaderGGUF"]

    active_model_id = None
    active_bundle = None
    birefnet_model = None

    def release_vram():
        comfy.model_management.unload_all_models()
        comfy.model_management.soft_empty_cache()
        gc.collect()
        if torch.cuda.is_available():
            torch.cuda.empty_cache()

    def ensure_refine_model(model_id):
        nonlocal active_model_id, active_bundle
        normalized = (model_id or "flux2-klein-4b").strip()
        if active_model_id == normalized and active_bundle is not None:
            return active_bundle

        active_bundle = None
        active_model_id = None
        release_vram()

        if normalized == "qwen-image-edit-2511":
            # 20B Qwen-Image-Edit-2511 uses two-stage CLIP -> UNet offloading per request to stay safe on 8 GB VRAM.
            return (None, None, None)

        t0 = time.perf_counter()
        if normalized == "qwen-image-2.1-turbo":
            unet_name = "qwen-image-2.1-turbo-Q4_K_M.gguf"
            clip_name = "qwen3vl_8b_w4a8.safetensors"
            vae_name = "qwen_image_2.1_vae_bf16.safetensors"
            print(
                f"[ai-refine] Loading Qwen-Image-2.1 Turbo: unet={unet_name} clip={clip_name} vae={vae_name}",
                file=sys.stderr,
                flush=True,
            )
            raw_model = unet_loader_cls().load_unet(unet_name)[0]
            model = QwenImage21Cache.execute(raw_model, "auto", "default")[0]
            clip = nodes.CLIPLoader().load_clip(clip_name, type="qwen_image", device="default")[0]
            vae = nodes.VAELoader().load_vae(vae_name)[0]
        elif normalized == "flux2-klein-4b":
            print(
                f"[ai-refine] Loading FLUX.2-Klein 4B: unet={cli.unet} clip={cli.clip} vae={cli.vae}",
                file=sys.stderr,
                flush=True,
            )
            model = unet_loader_cls().load_unet(cli.unet)[0]
            clip = nodes.CLIPLoader().load_clip(cli.clip, type="flux2", device="default")[0]
            vae = nodes.VAELoader().load_vae(cli.vae)[0]
        else:
            raise RuntimeError(f"Unsupported AI refine model: {normalized}")

        print(
            f"[ai-refine] Loaded {normalized} in {time.perf_counter() - t0:.1f}s",
            file=sys.stderr,
            flush=True,
        )
        active_model_id = normalized
        active_bundle = (model, clip, vae)
        return active_bundle

    def ensure_birefnet():
        nonlocal birefnet_model
        if birefnet_model is not None:
            return birefnet_model
        t0 = time.perf_counter()
        print("[ai-refine] Loading BiRefNet matting model: birefnet.safetensors", file=sys.stderr, flush=True)
        birefnet_model = LoadBackgroundRemovalModel.execute("birefnet.safetensors")[0]
        print(f"[ai-refine] Loaded BiRefNet in {time.perf_counter() - t0:.1f}s", file=sys.stderr, flush=True)
        return birefnet_model

    def np_to_comfy(rgb_u8):
        return torch.from_numpy(rgb_u8.astype(np.float32) / 255.0).unsqueeze(0)

    def comfy_to_np(tensor):
        arr = tensor[0].detach().cpu().float().numpy()
        if arr.ndim == 3 and arr.shape[2] > 3:
            arr = arr[:, :, :3]
        return np.clip(arr * 255.0 + 0.5, 0, 255).astype(np.uint8)

    def refine_file(request):
        nonlocal active_model_id, active_bundle, birefnet_model
        input_path = request.get("input", "")
        output_path = request.get("output", "") or input_path
        prompt = (request.get("prompt") or "").strip()
        model_id = (request.get("model") or "flux2-klein-4b").strip()
        seed = int(request.get("seed", 42))
        default_steps = 8 if model_id in ("qwen-image-2.1-turbo", "qwen-image-edit-2511") else 4
        steps = max(1, min(30, int(request.get("steps", default_steps))))
        cfg = float(request.get("cfg", 1.0))
        resolution = max(256, min(1536, int(request.get("resolution", 640))))
        scale = max(1.0, float(request.get("scale", 1)))
        tiled = bool(request.get("tiled", False))
        tile_overlap = max(0, min(1024, int(request.get("tileOverlap", 256))))
        context_padding = max(0, min(2048, int(request.get("contextPadding", 160))))
        feather = max(0, min(256, int(request.get("feather", 16))))
        matting = bool(request.get("matting", False))
        preserve_color = bool(request.get("preserveColor", False))
        reference_path = (request.get("referenceImage") or "").strip()

        if not input_path or not os.path.isfile(input_path):
            raise RuntimeError(f"Refine input file does not exist: {input_path}")
        if not prompt:
            raise RuntimeError("Refine prompt is empty.")
        if reference_path and not os.path.isfile(reference_path):
            raise RuntimeError(f"Refine reference image does not exist: {reference_path}")

        model, clip, vae = ensure_refine_model(model_id)

        ts = time.perf_counter()
        with Image.open(input_path) as src_im:
            rgba = src_im.convert("RGBA")
        orig_w, orig_h = rgba.size
        alpha = rgba.getchannel("A")
        contours = parse_contours(request.get("contours"), scale, orig_w, orig_h)
        has_include_contours = any(c["include"] for c in contours)
        open_edge_matting = matting and not contours and not tiled

        shadow_layer = None
        orig_body_mask = None
        orig_body_rgb = rgba.convert("RGB")
        if open_edge_matting:
            # Strip semi-transparent ground shadow (0 < alpha < 250) and composite opaque body onto a high-contrast backdrop.
            shadow_layer = extract_shadow_layer(rgba, Image, ImageFilter, np)
            a_arr = np.asarray(alpha, dtype=np.uint8)
            orig_body_mask = Image.fromarray(np.where(a_arr >= 250, 255, 0).astype(np.uint8), mode="L")
            body_aa = orig_body_mask.filter(ImageFilter.GaussianBlur(radius=0.6))
            body_rgba = Image.merge("RGBA", (*orig_body_rgb.split(), body_aa))
            backdrop_rgb = pick_studio_backdrop(rgba, np)
            studio_bg = Image.new("RGBA", (orig_w, orig_h), (*backdrop_rgb, 255))
            studio_bg.alpha_composite(body_rgba)
            rgb_im = studio_bg.convert("RGB")
        elif matting:
            neutral_bg = Image.new("RGBA", (orig_w, orig_h), (200, 200, 200, 255))
            neutral_bg.alpha_composite(rgba)
            rgb_im = neutral_bg.convert("RGB")
        else:
            rgb_im = orig_body_rgb

        ref_rgb_im = None
        if reference_path:
            with Image.open(reference_path) as raw_ref:
                ref_rgba = raw_ref.convert("RGBA")
            ref_bg = Image.new("RGBA", ref_rgba.size, (200, 200, 200, 255))
            ref_bg.alpha_composite(ref_rgba)
            ref_rgb_im = ref_bg.convert("RGB")

        roi_box = (
            compute_roi_box(contours, orig_w, orig_h, context_padding)
            if has_include_contours
            else (0, 0, orig_w, orig_h)
        )
        tile_boxes = compute_tile_boxes(roi_box, resolution, tile_overlap, tiled)
        allow_upscale = not tiled

        with torch.inference_mode():
            pos_base = None
            neg_base = None
            if model_id == "flux2-klein-4b":
                pos_base = nodes.CLIPTextEncode().encode(clip, prompt)[0]
                neg_base = nodes.CLIPTextEncode().encode(clip, "")[0]

            def run_tile_raw(tile_rgb_im):
                """Run diffusion on a tile and return raw high-resolution RGB uint8 at (work_w, work_h)."""
                tw, th = tile_rgb_im.size
                if model_id == "qwen-image-edit-2511":
                    work_w, work_h = compute_work_size_area(tw, th, resolution, div=16)
                else:
                    work_w, work_h = compute_work_size(
                        tw,
                        th,
                        resolution,
                        allow_upscale=allow_upscale,
                    )
                resized = np.array(
                    tile_rgb_im.resize((work_w, work_h), Image.Resampling.LANCZOS)
                )
                img_t = np_to_comfy(resized)
                ref_t = None
                if ref_rgb_im is not None:
                    ref_resized = np.array(
                        ref_rgb_im.resize((work_w, work_h), Image.Resampling.LANCZOS)
                    )
                    ref_t = np_to_comfy(ref_resized)

                if model_id == "qwen-image-edit-2511":
                    # Stage 1: encode with Qwen2.5-VL 7B + Qwen-Image VAE, then unload CLIP before loading 20B UNet.
                    release_vram()
                    q_clip = nodes.CLIPLoader().load_clip(
                        "qwen_2.5_vl_7b_fp8_scaled.safetensors", type="qwen_image", device="default"
                    )[0]
                    q_vae = nodes.VAELoader().load_vae("qwen_image_vae.safetensors")[0]
                    enc_kwargs = {"vae": q_vae, "image1": img_t}
                    if ref_t is not None:
                        enc_kwargs["image2"] = ref_t
                    pos = TextEncodeQwenImageEditPlus.execute(q_clip, prompt, **enc_kwargs)[0]
                    neg = pos if cfg <= 1.0 else TextEncodeQwenImageEditPlus.execute(q_clip, "", **enc_kwargs)[0]
                    ref_lat = pos[0][1]["reference_latents"][0]
                    latent = {"samples": torch.zeros_like(ref_lat)}
                    pos = move_tensors_to_cpu(pos, torch)
                    neg = move_tensors_to_cpu(neg, torch)
                    latent = move_tensors_to_cpu(latent, torch)
                    del q_clip
                    release_vram()

                    # Stage 2: load Qwen-Image-Edit-2511 Q4_K_M + Lightning 8-step LoRA and sample.
                    raw_unet = unet_loader_cls().load_unet("qwen-image-edit-2511-Q4_K_M.gguf")[0]
                    q_model = nodes.LoraLoaderModelOnly().load_lora_model_only(
                        raw_unet, "Qwen-Image-Edit-2511-Lightning-8steps-V1.0-bf16.safetensors", 1.0
                    )[0]
                    q_model = ModelSamplingAuraFlow().patch_aura(q_model, 3.1)[0]
                    q_model = CFGNorm.execute(q_model, 1.0)[0]
                    sampled = nodes.common_ksampler(
                        q_model, seed, steps, cfg, "euler", "simple", pos, neg, latent, denoise=1.0
                    )[0]
                    decoded = nodes.VAEDecode().decode(q_vae, sampled)[0]
                    refined_work_rgb = comfy_to_np(decoded)
                    del q_model, raw_unet, q_vae, pos, neg, latent, sampled, decoded
                    release_vram()
                    return refined_work_rgb

                if model_id == "qwen-image-2.1-turbo":
                    images_arg = {"image_1": img_t}
                    if ref_t is not None:
                        images_arg["image_2"] = ref_t
                    pos, neg, latent = TextEncodeQwenImage21.execute(
                        clip,
                        prompt,
                        "",
                        vae=vae,
                        resolution=max(work_w, work_h),
                        images=images_arg,
                    )
                    sampled = nodes.common_ksampler(
                        model,
                        seed,
                        steps,
                        cfg,
                        "euler",
                        "simple",
                        pos,
                        neg,
                        latent,
                        denoise=1.0,
                    )[0]
                    decoded = nodes.VAEDecode().decode(vae, sampled)[0]
                else:
                    ref_latent = nodes.VAEEncode().encode(vae, img_t)[0]
                    pos = ReferenceLatent.execute(pos_base, ref_latent)[0]
                    neg = ReferenceLatent.execute(neg_base, ref_latent)[0]
                    if ref_t is not None:
                        ref2_latent = nodes.VAEEncode().encode(vae, ref_t)[0]
                        pos = ReferenceLatent.execute(pos, ref2_latent)[0]
                        neg = ReferenceLatent.execute(neg, ref2_latent)[0]

                    guider = CFGGuider.execute(model, pos, neg, cfg)[0]
                    sampler = KSamplerSelect.execute("euler")[0]
                    sigmas = Flux2Scheduler.execute(steps, work_w, work_h)[0]
                    noise = RandomNoise.execute(seed)[0]
                    latent = EmptyFlux2LatentImage.execute(work_w, work_h, 1)[0]

                    sampled = SamplerCustomAdvanced.execute(
                        noise,
                        guider,
                        sampler,
                        sigmas,
                        latent,
                    )[0]
                    decoded = nodes.VAEDecode().decode(vae, sampled)[0]

                return comfy_to_np(decoded)

            def run_tile(tile_rgb_im):
                tw, th = tile_rgb_im.size
                refined_work_rgb = run_tile_raw(tile_rgb_im)
                if (refined_work_rgb.shape[1], refined_work_rgb.shape[0]) == (tw, th):
                    return refined_work_rgb
                return np.asarray(
                    Image.fromarray(refined_work_rgb, mode="RGB").resize(
                        (tw, th),
                        Image.Resampling.LANCZOS,
                    )
                )

            rx0, ry0, rx1, ry1 = roi_box
            rw = rx1 - rx0
            rh = ry1 - ry0
            if open_edge_matting:
                # Run BiRefNet at full generated work resolution, decontaminate backdrop color, downsample premultiplied, then restore shadow.
                gen_rgb_hi = run_tile_raw(rgb_im)
                bg_model = ensure_birefnet()
                mask_t = RemoveBackground.execute(bg_model, np_to_comfy(gen_rgb_hi))[0]
                matte_hi = np.clip(mask_t[0].detach().cpu().float().numpy() * 255.0 + 0.5, 0, 255).astype(np.uint8)
                fg_rgba = decontaminate_and_downsample_matte(
                    gen_rgb_hi,
                    matte_hi,
                    orig_w,
                    orig_h,
                    orig_body_mask,
                    orig_body_rgb,
                    preserve_color,
                    Image,
                    ImageFilter,
                    np,
                )
                if shadow_layer is not None:
                    refined_rgba = shadow_layer.copy()
                    refined_rgba.alpha_composite(fg_rgba)
                else:
                    refined_rgba = fg_rgba
            else:
                if len(tile_boxes) == 1:
                    tx0, ty0, tx1, ty1 = tile_boxes[0]
                    roi_refined = run_tile(rgb_im.crop((tx0, ty0, tx1, ty1))).astype(np.float32)
                else:
                    acc = np.zeros((rh, rw, 3), dtype=np.float32)
                    wsum = np.zeros((rh, rw, 1), dtype=np.float32)
                    for tile_box in tile_boxes:
                        tx0, ty0, tx1, ty1 = tile_box
                        tile_out = run_tile(rgb_im.crop(tile_box)).astype(np.float32)
                        weight = build_tile_weight(tile_box, roi_box, tile_overlap, np)[..., None]
                        lx0, ly0 = tx0 - rx0, ty0 - ry0
                        lx1, ly1 = tx1 - rx0, ty1 - ry0
                        acc[ly0:ly1, lx0:lx1] += tile_out * weight
                        wsum[ly0:ly1, lx0:lx1] += weight
                    roi_refined = acc / np.maximum(wsum, 1e-6)

                orig_rgb_arr = np.asarray(rgb_im, dtype=np.float32)
                if preserve_color:
                    roi_refined = apply_wavelet_color_preserve(
                        roi_refined,
                        orig_rgb_arr[ry0:ry1, rx0:rx1],
                        scale,
                        Image,
                        ImageFilter,
                        np,
                    )
                if contours:
                    refined_full = orig_rgb_arr.copy()
                    refined_full[ry0:ry1, rx0:rx1] = roi_refined
                    mask = build_contour_mask(
                        contours,
                        orig_w,
                        orig_h,
                        feather,
                        Image,
                        ImageDraw,
                        ImageFilter,
                        np,
                    )
                    blended = orig_rgb_arr * (1.0 - mask[..., None]) + refined_full * mask[..., None]
                    final_rgb_u8 = np.clip(blended + 0.5, 0, 255).astype(np.uint8)
                else:
                    final_rgb_u8 = np.clip(roi_refined + 0.5, 0, 255).astype(np.uint8)

                final_alpha = alpha
                if matting:
                    bg_model = ensure_birefnet()
                    mask_t = RemoveBackground.execute(bg_model, np_to_comfy(final_rgb_u8))[0]
                    mask_np = np.clip(mask_t[0].detach().cpu().float().numpy() * 255.0 + 0.5, 0, 255).astype(np.uint8)
                    final_alpha = Image.fromarray(mask_np, mode="L")

                refined_rgb = Image.fromarray(final_rgb_u8, mode="RGB")
                refined_rgba = Image.merge("RGBA", (*refined_rgb.split(), final_alpha))

        parent_dir = os.path.dirname(os.path.abspath(output_path))
        if parent_dir:
            os.makedirs(parent_dir, exist_ok=True)
        temp_output = output_path + ".vcmi-refine-tmp.png"
        with open(temp_output, "wb") as out_file:
            refined_rgba.save(out_file, format="PNG")
            out_file.flush()
            os.fsync(out_file.fileno())
        os.replace(temp_output, output_path)

        elapsed = time.perf_counter() - ts
        print(
            f"[ai-refine] Refined {os.path.basename(output_path)} "
            f"(model={model_id}, matting={matting}, preserveColor={preserve_color}, ref={bool(reference_path)}, "
            f"{orig_w}x{orig_h}, roi={rx0},{ry0}..{rx1},{ry1}, "
            f"tiles={len(tile_boxes)}, contours={len(contours)}, "
            f"res={resolution}, seed={seed}, steps={steps}) "
            f"in {elapsed:.1f}s",
            file=sys.stderr,
            flush=True,
        )
        return elapsed

    emit_response(protocol_stream, {"ready": True}, cli.ready_file)

    for raw_line in sys.stdin:
        line = raw_line.strip()
        if not line:
            continue
        response_path = ""
        try:
            request = json.loads(line)
            response_path = request.get("response", "")
            if request.get("command") == "shutdown":
                emit_response(protocol_stream, {"ok": True}, response_path)
                break
            elapsed = refine_file(request)
            emit_response(
                protocol_stream,
                {"ok": True, "elapsedSec": round(elapsed, 3)},
                response_path,
            )
        except Exception as exc:
            traceback.print_exc(file=sys.stderr)
            emit_response(
                protocol_stream,
                {"ok": False, "error": str(exc)},
                response_path,
            )


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Persistent ComfyUI AI refine & matting worker (FLUX.2-Klein, Qwen-Image-2.1, BiRefNet)."""

import argparse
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
    sys.argv = ["main.py", "--lowvram"]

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
    from comfy_extras.nodes_qwen import QwenImage21Cache, TextEncodeQwenImage21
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
        input_path = request.get("input", "")
        output_path = request.get("output", "") or input_path
        prompt = (request.get("prompt") or "").strip()
        model_id = (request.get("model") or "flux2-klein-4b").strip()
        seed = int(request.get("seed", 42))
        default_steps = 8 if model_id == "qwen-image-2.1-turbo" else 4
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
        if matting:
            # Composite transparent sprites onto neutral gray so generative refine & BiRefNet see clean edges.
            neutral_bg = Image.new("RGBA", (orig_w, orig_h), (200, 200, 200, 255))
            neutral_bg.alpha_composite(rgba)
            rgb_im = neutral_bg.convert("RGB")
        else:
            rgb_im = rgba.convert("RGB")

        ref_rgb_im = None
        if reference_path:
            with Image.open(reference_path) as raw_ref:
                ref_rgba = raw_ref.convert("RGBA")
            ref_bg = Image.new("RGBA", ref_rgba.size, (200, 200, 200, 255))
            ref_bg.alpha_composite(ref_rgba)
            ref_rgb_im = ref_bg.convert("RGB")

        contours = parse_contours(request.get("contours"), scale, orig_w, orig_h)
        has_include_contours = any(c["include"] for c in contours)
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

            def run_tile(tile_rgb_im):
                tw, th = tile_rgb_im.size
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

                refined_work_rgb = comfy_to_np(decoded)
                if (work_w, work_h) == (tw, th):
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

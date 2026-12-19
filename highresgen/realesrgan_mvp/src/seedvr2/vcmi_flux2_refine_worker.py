#!/usr/bin/env python3
"""Persistent FLUX.2-Klein semantic image refinement worker for VCMI highresgen."""

import argparse
import json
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
    parser.add_argument("--unet", default="flux-2-klein-4b-Q4_K_M.gguf")
    parser.add_argument("--clip", default="qwen_3_4b_fp8_mixed.safetensors")
    parser.add_argument("--vae", default="flux2-vae.safetensors")
    parser.add_argument("--gpu", type=int, default=-1)
    parser.add_argument("--ready-file", default="")
    return parser.parse_args()


def compute_work_size(orig_w, orig_h, target_resolution):
    resolution = max(256, min(1536, int(target_resolution or 640)))
    long_side = max(orig_w, orig_h, 1)
    scale = float(resolution) / float(long_side)
    work_w = max(64, int(round((orig_w * scale) / 32.0)) * 32)
    work_h = max(64, int(round((orig_h * scale) / 32.0)) * 32)
    return work_w, work_h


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
    from PIL import Image
    import torch
    import nodes
    from comfy_extras.nodes_flux import EmptyFlux2LatentImage, Flux2Scheduler
    from comfy_extras.nodes_custom_sampler import (
        CFGGuider,
        KSamplerSelect,
        RandomNoise,
        SamplerCustomAdvanced,
    )
    from comfy_extras.nodes_edit_model import ReferenceLatent

    custom_nodes_dir = os.path.join(comfy_dir, "custom_nodes")
    if custom_nodes_dir not in sys.path:
        sys.path.insert(0, custom_nodes_dir)
    gguf_pkg = __import__("ComfyUI-GGUF")
    unet_loader_cls = gguf_pkg.NODE_CLASS_MAPPINGS["UnetLoaderGGUF"]

    t0 = time.perf_counter()
    print(
        f"[flux2-refine] Loading unet={cli.unet} clip={cli.clip} vae={cli.vae}",
        file=sys.stderr,
        flush=True,
    )
    model = unet_loader_cls().load_unet(cli.unet)[0]
    clip = nodes.CLIPLoader().load_clip(cli.clip, type="flux2", device="default")[0]
    vae = nodes.VAELoader().load_vae(cli.vae)[0]
    print(
        f"[flux2-refine] Models loaded in {time.perf_counter() - t0:.1f}s",
        file=sys.stderr,
        flush=True,
    )

    def np_to_comfy(rgb_u8):
        return torch.from_numpy(rgb_u8.astype(np.float32) / 255.0).unsqueeze(0)

    def comfy_to_np(tensor):
        arr = tensor[0].detach().cpu().float().numpy()
        return np.clip(arr * 255.0 + 0.5, 0, 255).astype(np.uint8)

    def refine_file(request):
        input_path = request.get("input", "")
        output_path = request.get("output", "") or input_path
        prompt = (request.get("prompt") or "").strip()
        seed = int(request.get("seed", 42))
        steps = max(1, min(30, int(request.get("steps", 4))))
        cfg = float(request.get("cfg", 1.0))
        resolution = int(request.get("resolution", 640))

        if not input_path or not os.path.isfile(input_path):
            raise RuntimeError(f"Refine input file does not exist: {input_path}")
        if not prompt:
            raise RuntimeError("Refine prompt is empty.")

        ts = time.perf_counter()
        with Image.open(input_path) as src_im:
            rgba = src_im.convert("RGBA")
        orig_w, orig_h = rgba.size
        alpha = rgba.getchannel("A")
        rgb_im = rgba.convert("RGB")

        work_w, work_h = compute_work_size(orig_w, orig_h, resolution)
        resized = np.array(
            rgb_im.resize((work_w, work_h), Image.Resampling.LANCZOS)
        )
        img_t = np_to_comfy(resized)

        with torch.inference_mode():
            ref_latent = nodes.VAEEncode().encode(vae, img_t)[0]
            pos = nodes.CLIPTextEncode().encode(clip, prompt)[0]
            neg = nodes.CLIPTextEncode().encode(clip, "")[0]
            pos = ReferenceLatent.execute(pos, ref_latent)[0]
            neg = ReferenceLatent.execute(neg, ref_latent)[0]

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

        refined_rgb = Image.fromarray(refined_work_rgb, mode="RGB").resize(
            (orig_w, orig_h),
            Image.Resampling.LANCZOS,
        )
        refined_rgba = Image.merge("RGBA", (*refined_rgb.split(), alpha))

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
            f"[flux2-refine] Refined {os.path.basename(output_path)} "
            f"({orig_w}x{orig_h} via {work_w}x{work_h}, seed={seed}, steps={steps}) "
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

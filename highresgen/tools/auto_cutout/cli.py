"""Single-image CLI invoked by HighResContourEditorModule for VLM auto-cutout schemes."""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from PIL import Image

from .models import (
    BiRefNetRunner,
    ManagedLocalVlmServer,
    Sam2Runner,
    resolve_default_vlm_config,
)
from .pipeline import run_vlm_sam2_loop, run_vlm_select
from .svg_contour import mask_to_svg_contours


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Run VLM + BiRefNet / SAM 2.1 auto-cutout on one image.")
    parser.add_argument("--mode", choices=("vlm-select", "vlm-sam2"), required=True)
    parser.add_argument("--input", type=Path, required=True, help="Input RGB/RGBA image path.")
    parser.add_argument("--output-mask", type=Path, required=True, help="Output grayscale mask PNG path.")
    parser.add_argument("--output-json", type=Path, required=True, help="Output metadata JSON path.")
    parser.add_argument("--output-svg", type=Path, default=None, help="Optional output SVG contour path.")
    parser.add_argument("--build-root", type=Path, default=None, help="Build directory containing ai-matting-models.")
    parser.add_argument("--vlm-config", type=Path, default=None, help="Path to local vlm_config.json.")
    parser.add_argument("--max-rounds", type=int, default=2, help="Max self-correction rounds for vlm-sam2.")
    parser.add_argument(
        "--candidate",
        action="append",
        default=[],
        help="Extra precomputed candidate mask as key=path (repeatable, used by vlm-select).",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    if not args.input.is_file():
        print(f"Input image not found: {args.input}", file=sys.stderr)
        return 2

    vlm_config = resolve_default_vlm_config(args.vlm_config)
    if vlm_config is None:
        print("Local VLM config was not found (expected D:\\AI\\local-vlm\\vlm_config.json).", file=sys.stderr)
        return 3

    source = Image.open(args.input).convert("RGB")
    extra_candidates: dict[str, Image.Image] = {}
    for entry in args.candidate:
        if "=" not in entry:
            continue
        key, raw_path = entry.split("=", 1)
        p = Path(raw_path)
        if p.is_file():
            extra_candidates[key.strip()] = Image.open(p).convert("L")

    birefnet = BiRefNetRunner(build_root=args.build_root)
    sam2 = Sam2Runner(build_root=args.build_root) if args.mode == "vlm-sam2" else None

    try:
        # Run CUDA BiRefNet before starting Qwen3-VL-8B (~6 GB VRAM) and free GPU memory first.
        precomputed_birefnet: dict[str, Image.Image] = {}
        for variant in ("portrait", "general"):
            mask = birefnet.predict(source, variant)
            if mask is not None:
                precomputed_birefnet[variant] = mask
        birefnet.release()

        with ManagedLocalVlmServer(vlm_config):
            if args.mode == "vlm-select":
                res = run_vlm_select(
                    source=source,
                    vlm_config=vlm_config,
                    birefnet=None,
                    extra_candidates=extra_candidates,
                    precomputed_birefnet=precomputed_birefnet,
                )
            else:
                assert sam2 is not None
                res = run_vlm_sam2_loop(
                    source=source,
                    vlm_config=vlm_config,
                    sam2=sam2,
                    birefnet=None,
                    max_rounds=args.max_rounds,
                    precomputed_birefnet=precomputed_birefnet,
                )
    finally:
        birefnet.release()
        if sam2 is not None:
            sam2.release()

    args.output_mask.parent.mkdir(parents=True, exist_ok=True)
    res.mask.convert("L").save(args.output_mask)

    svg_text = ""
    path_count = 0
    point_count = 0
    if args.output_svg is not None:
        svg_text, path_count, point_count = mask_to_svg_contours(res.mask)
        args.output_svg.parent.mkdir(parents=True, exist_ok=True)
        args.output_svg.write_text(svg_text, encoding="utf-8")

    payload = {
        "ok": True,
        "mode": res.mode,
        "selectedScheme": res.selected_scheme,
        "provider": res.provider,
        "verdict": res.verdict,
        "score": res.score,
        "rounds": res.rounds,
        "reason": res.reason,
        "defects": res.defects,
        "details": res.details,
        "elapsedMs": res.elapsed_ms,
        "pathCount": path_count,
        "pointCount": point_count,
    }
    args.output_json.parent.mkdir(parents=True, exist_ok=True)
    args.output_json.write_text(json.dumps(payload, ensure_ascii=False, indent=2), encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

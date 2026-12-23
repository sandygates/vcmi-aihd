"""Unattended batch CLI for VLM + BiRefNet + SAM 2.1 auto-cutout with manual review queue export."""

from __future__ import annotations

import argparse
import json
import sys
import time
from pathlib import Path
from typing import Any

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
    parser = argparse.ArgumentParser(
        description="Batch auto-cutout using Qwen3-VL-8B + BiRefNet + SAM 2.1 (commercial-safe)."
    )
    parser.add_argument("--input-dir", type=Path, required=True, help="Directory containing source PNG images.")
    parser.add_argument("--output-dir", type=Path, required=True, help="Output directory for masks, SVGs, and reports.")
    parser.add_argument("--mode", choices=("vlm-select", "vlm-sam2"), default="vlm-sam2")
    parser.add_argument("--glob", default="*.png", help="Filename glob pattern inside --input-dir (default: *.png).")
    parser.add_argument("--limit", type=int, default=0, help="Optional maximum number of images to process (0 = all).")
    parser.add_argument("--resume", action="store_true", help="Skip images whose mask PNG already exists.")
    parser.add_argument("--max-rounds", type=int, default=2, help="Max self-correction rounds for vlm-sam2.")
    parser.add_argument("--target-size", default="", help="Optional WxH output mask size (e.g. 232x256).")
    parser.add_argument("--build-root", type=Path, default=None, help="Build directory containing ai-matting-models.")
    parser.add_argument("--vlm-config", type=Path, default=None, help="Path to local vlm_config.json.")
    return parser.parse_args(argv)


def _parse_size(spec: str) -> tuple[int, int] | None:
    if not spec.strip():
        return None
    parts = spec.lower().split("x")
    if len(parts) != 2:
        raise ValueError(f"Invalid --target-size '{spec}', expected WxH (e.g. 232x256).")
    return int(parts[0]), int(parts[1])


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    if not args.input_dir.is_dir():
        print(f"Input directory not found: {args.input_dir}", file=sys.stderr)
        return 2

    vlm_config = resolve_default_vlm_config(args.vlm_config)
    if vlm_config is None:
        print("Local VLM config was not found (expected D:\\AI\\local-vlm\\vlm_config.json).", file=sys.stderr)
        return 3

    target_size = _parse_size(args.target_size)
    files = sorted(args.input_dir.glob(args.glob))
    if args.limit > 0:
        files = files[: args.limit]
    if not files:
        print(f"No matching files in {args.input_dir} for pattern '{args.glob}'.", file=sys.stderr)
        return 1

    mask_dir = args.output_dir / "mask"
    mask_dir.mkdir(parents=True, exist_ok=True)

    birefnet = BiRefNetRunner(build_root=args.build_root)
    sam2 = Sam2Runner(build_root=args.build_root) if args.mode == "vlm-sam2" else None
    records: list[dict[str, Any]] = []
    start_all = time.monotonic()

    try:
        # Keep local Qwen3-VL-8B + SAM 2.1 warm across the full batch and release VRAM on exit.
        with ManagedLocalVlmServer(vlm_config):
            for idx, img_path in enumerate(files, start=1):
                stem = img_path.stem
                mask_out = mask_dir / f"{stem}.PNG"
                svg_out = mask_dir / f"{stem}.svg"
                if args.resume and mask_out.is_file() and svg_out.is_file():
                    print(f"[{idx}/{len(files)}] SKIP {img_path.name} (exists)", flush=True)
                    continue

                source = Image.open(img_path).convert("RGB")
                if target_size is not None and source.size != target_size:
                    source = source.resize(target_size, Image.Resampling.LANCZOS)

                try:
                    if args.mode == "vlm-select":
                        res = run_vlm_select(source=source, vlm_config=vlm_config, birefnet=birefnet)
                    else:
                        assert sam2 is not None
                        res = run_vlm_sam2_loop(
                            source=source,
                            vlm_config=vlm_config,
                            sam2=sam2,
                            birefnet=birefnet,
                            max_rounds=args.max_rounds,
                        )
                    res.mask.convert("L").save(mask_out)
                    svg_text, path_count, point_count = mask_to_svg_contours(res.mask)
                    if svg_text:
                        svg_out.write_text(svg_text, encoding="utf-8")

                    rec = {
                        "file": img_path.name,
                        "maskPath": str(mask_out),
                        "svgPath": str(svg_out) if svg_text else "",
                        "mode": res.mode,
                        "selectedScheme": res.selected_scheme,
                        "provider": res.provider,
                        "verdict": res.verdict,
                        "score": res.score,
                        "rounds": res.rounds,
                        "pathCount": path_count,
                        "pointCount": point_count,
                        "reason": res.reason,
                        "defects": res.defects,
                        "elapsedMs": res.elapsed_ms,
                    }
                    records.append(rec)
                    print(
                        f"[{idx}/{len(files)}] {img_path.name} -> {res.verdict} "
                        f"(score={res.score}, rounds={res.rounds}, paths={path_count}, "
                        f"pts={point_count}, {res.elapsed_ms/1000:.1f}s) {res.reason}",
                        flush=True,
                    )
                except Exception as exc:
                    rec = {
                        "file": img_path.name,
                        "mode": args.mode,
                        "verdict": "NEEDS_MANUAL",
                        "score": 0,
                        "reason": f"处理异常：{exc}",
                        "defects": [str(exc)],
                    }
                    records.append(rec)
                    print(f"[{idx}/{len(files)}] ERROR {img_path.name}: {exc}", file=sys.stderr, flush=True)
    finally:
        birefnet.release()
        if sam2 is not None:
            sam2.release()

    pass_count = sum(1 for r in records if r.get("verdict") == "PASS")
    warn_count = sum(1 for r in records if r.get("verdict") == "WARN")
    manual_queue = sorted(
        [r for r in records if r.get("verdict") != "PASS"],
        key=lambda r: int(r.get("score", 0)),
    )

    report = {
        "mode": args.mode,
        "totalProcessed": len(records),
        "passCount": pass_count,
        "warnCount": warn_count,
        "needsManualCount": sum(1 for r in records if r.get("verdict") == "NEEDS_MANUAL"),
        "elapsedSec": round(time.monotonic() - start_all, 2),
        "items": records,
    }
    report_path = args.output_dir / "auto_cutout_report.json"
    queue_path = args.output_dir / "needs_manual_queue.json"
    report_path.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    queue_path.write_text(json.dumps(manual_queue, ensure_ascii=False, indent=2), encoding="utf-8")
    print(
        f"Done: {len(records)} processed | PASS={pass_count} WARN={warn_count} "
        f"NEEDS_MANUAL={report['needsManualCount']} | report={report_path}",
        flush=True,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

"""Persistent stdio JSON-line SAM 2.1 worker with embedding cache, Focal-SAM2 ROI, and AI edge map."""

from __future__ import annotations

import argparse
import json
import os
import sys
import time
from collections import OrderedDict
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image, ImageFilter

from .models import find_sam2_model_dir


def _sobel_edge_u8(prob_01: np.ndarray) -> np.ndarray:
    """Compute crisp normalized 0..255 Sobel gradient magnitude from a continuous [0, 1] probability map."""
    p = np.pad(prob_01.astype(np.float32), 1, mode="edge")
    gx = (
        -p[:-2, :-2] + p[:-2, 2:]
        - 2.0 * p[1:-1, :-2] + 2.0 * p[1:-1, 2:]
        - p[2:, :-2] + p[2:, 2:]
    )
    gy = (
        -p[:-2, :-2] - 2.0 * p[:-2, 1:-1] - p[:-2, 2:]
        + p[2:, :-2] + 2.0 * p[2:, 1:-1] + p[2:, 2:]
    )
    mag = np.hypot(gx, gy)
    max_v = float(mag.max())
    if max_v > 1e-5:
        mag = np.clip(mag / max(0.35, max_v) * 255.0, 0.0, 255.0)
    else:
        mag = np.zeros_like(mag)
    edge_im = Image.fromarray(mag.astype(np.uint8), mode="L").filter(ImageFilter.GaussianBlur(radius=0.8))
    return np.asarray(edge_im, dtype=np.uint8)


class InteractiveSam2Engine:
    def __init__(self, build_root: Path | None = None, cache_size: int = 4) -> None:
        self.build_root = build_root
        self.cache_size = max(1, cache_size)
        self._model = None
        self._processor = None
        self._device = "cpu"
        self._model_name = ""
        self._embed_cache: OrderedDict[str, dict[str, Any]] = OrderedDict()

    def ensure_loaded(self) -> None:
        if self._model is not None:
            return
        model_dir = find_sam2_model_dir(self.build_root)
        if model_dir is None:
            raise FileNotFoundError(
                "SAM 2.1 model not found under build/ai-matting-models/sam2.1-hiera-small/"
            )
        import torch  # type: ignore
        from transformers import Sam2Model, Sam2Processor  # type: ignore

        req_dev = os.environ.get("VCMI_HD_SAM2_DEVICE", "cpu").strip().lower()
        if req_dev == "cuda" and torch.cuda.is_available():
            self._device = "cuda"
            dtype = torch.float16
        else:
            self._device = "cpu"
            dtype = torch.float32
            torch.set_num_threads(max(4, min(10, (os.cpu_count() or 8) // 2)))

        self._processor = Sam2Processor.from_pretrained(str(model_dir))
        self._model = Sam2Model.from_pretrained(str(model_dir), dtype=dtype).to(self._device).eval()
        self._model_name = model_dir.name

    def _get_embeddings(self, image_key: str, image_path: Path) -> tuple[dict[str, Any], bool, int]:
        self.ensure_loaded()
        stat = image_path.stat()
        cache_id = f"{image_key}|{stat.st_size}|{stat.st_mtime_ns}"
        if cache_id in self._embed_cache:
            self._embed_cache.move_to_end(cache_id)
            return self._embed_cache[cache_id], True, 0

        import torch  # type: ignore

        t0 = time.monotonic()
        rgb = Image.open(image_path).convert("RGB")
        img_inp = self._processor(images=rgb, return_tensors="pt").to(self._device)
        with torch.no_grad():
            embeddings = self._model.get_image_embeddings(img_inp["pixel_values"])
        if self._device == "cuda":
            torch.cuda.synchronize()
        encode_ms = int((time.monotonic() - t0) * 1000)

        entry = {
            "embeddings": embeddings,
            "original_sizes": img_inp["original_sizes"],
            "size": rgb.size,
            "rgb": rgb,
        }
        self._embed_cache[cache_id] = entry
        while len(self._embed_cache) > self.cache_size:
            self._embed_cache.popitem(last=False)
        return entry, False, encode_ms

    def prewarm(self, image_key: str, image_path: Path) -> dict[str, Any]:
        _, hit, encode_ms = self._get_embeddings(image_key, image_path)
        return {
            "ok": True,
            "device": self._device,
            "model": self._model_name,
            "cacheHit": hit,
            "encodeMs": encode_ms,
        }

    def edge_map(
        self,
        image_key: str,
        image_path: Path,
        output_edge_path: Path,
    ) -> dict[str, Any]:
        """Generate a continuous semantic boundary strength PNG (0..255) using cached SAM 2.1 embeddings."""
        import torch  # type: ignore

        entry, cache_hit, encode_ms = self._get_embeddings(image_key, image_path)
        w, h = entry["size"]
        t0 = time.monotonic()

        # Probe central subject + box using cached embeddings to get multi-scale soft foreground boundaries.
        box = [w * 0.06, h * 0.04, w * 0.94, h * 0.99]
        pts = [[w * 0.5, h * 0.48], [w * 0.04, h * 0.04], [w * 0.96, h * 0.04]]
        lbls = [1, 0, 0]
        inp = self._processor(
            images=entry["rgb"],
            input_boxes=[[box]],
            input_points=[[pts]],
            input_labels=[[lbls]],
            return_tensors="pt",
        ).to(self._device)

        with torch.no_grad():
            outputs = self._model(
                image_embeddings=entry["embeddings"],
                input_points=inp["input_points"],
                input_labels=inp["input_labels"],
                input_boxes=inp["input_boxes"],
                multimask_output=True,
            )
            logits = self._processor.post_process_masks(
                outputs.pred_masks.cpu(),
                entry["original_sizes"].cpu(),
                binarize=False,
            )[0]
        if self._device == "cuda":
            torch.cuda.synchronize()
        decode_ms = int((time.monotonic() - t0) * 1000)

        # Combine boundary strength across SAM 2.1's 3 mask granularities so both body & part edges snap cleanly.
        combined_edge = np.zeros((h, w), dtype=np.float32)
        scores = outputs.iou_scores.cpu().numpy()[0, 0]
        for idx in range(logits.shape[1]):
            weight = 1.0 if idx == int(np.argmax(scores)) else 0.65
            prob = 1.0 / (1.0 + np.exp(-np.clip(logits[0, idx].numpy().astype(np.float32), -20.0, 20.0)))
            edge_u8 = _sobel_edge_u8(prob).astype(np.float32) * weight
            combined_edge = np.maximum(combined_edge, edge_u8)

        out_u8 = np.clip(np.rint(combined_edge), 0, 255).astype(np.uint8)
        output_edge_path.parent.mkdir(parents=True, exist_ok=True)
        Image.fromarray(out_u8, mode="L").save(output_edge_path)
        return {
            "ok": True,
            "device": self._device,
            "cacheHit": cache_hit,
            "encodeMs": encode_ms,
            "decodeMs": decode_ms,
        }

    def _segment_focal_roi(
        self,
        rgb: Image.Image,
        clean_pts: list[list[float]],
        clean_lbls: list[int],
        bbox: list[float] | None,
    ) -> tuple[np.ndarray, float, int]:
        """Focal-SAM2: crop and upscale a tight local ROI around the click/box so edits never alter distant edges."""
        import torch  # type: ignore

        w, h = rgb.size
        if bbox is not None:
            bx1, by1, bx2, by2 = bbox
            bw = max(24.0, bx2 - bx1)
            bh = max(24.0, by2 - by1)
            pad_x = max(24.0, bw * 0.45)
            pad_y = max(24.0, bh * 0.45)
            rx1 = max(0, int(np.floor(bx1 - pad_x)))
            ry1 = max(0, int(np.floor(by1 - pad_y)))
            rx2 = min(w, int(np.ceil(bx2 + pad_x)))
            ry2 = min(h, int(np.ceil(by2 + pad_y)))
        else:
            cx, cy = clean_pts[0]
            half = max(48, min(w, h) // 4)
            rx1 = max(0, int(round(cx)) - half)
            ry1 = max(0, int(round(cy)) - half)
            rx2 = min(w, rx1 + half * 2)
            ry2 = min(h, ry1 + half * 2)
            rx1 = max(0, rx2 - half * 2)
            ry1 = max(0, ry2 - half * 2)

        roi_w = max(16, rx2 - rx1)
        roi_h = max(16, ry2 - ry1)
        upscale_size = 384
        sx = upscale_size / float(roi_w)
        sy = upscale_size / float(roi_h)
        roi_im = rgb.crop((rx1, ry1, rx2, ry2)).resize((upscale_size, upscale_size), Image.Resampling.LANCZOS)

        proc_kwargs: dict[str, Any] = {"images": roi_im, "return_tensors": "pt"}
        if bbox is not None:
            proc_kwargs["input_boxes"] = [[[
                max(0.0, (bbox[0] - rx1) * sx),
                max(0.0, (bbox[1] - ry1) * sy),
                min(float(upscale_size), (bbox[2] - rx1) * sx),
                min(float(upscale_size), (bbox[3] - ry1) * sy),
            ]]]
        local_pts = [
            [
                max(0.0, min(float(upscale_size - 1), (px - rx1) * sx)),
                max(0.0, min(float(upscale_size - 1), (py - ry1) * sy)),
            ]
            for px, py in clean_pts
        ]
        if local_pts:
            proc_kwargs["input_points"] = [[local_pts]]
            proc_kwargs["input_labels"] = [[clean_lbls]]

        t0 = time.monotonic()
        inp = self._processor(**proc_kwargs).to(self._device)
        with torch.no_grad():
            outputs = self._model(**inp, multimask_output=True)
            masks = self._processor.post_process_masks(
                outputs.pred_masks.cpu(),
                inp["original_sizes"].cpu(),
            )[0]
        if self._device == "cuda":
            torch.cuda.synchronize()
        elapsed_ms = int((time.monotonic() - t0) * 1000)

        scores = outputs.iou_scores.cpu().numpy()[0, 0]
        max_score = float(np.max(scores))
        best_idx = int(np.argmax(scores))
        best_area = 10**12
        for cand_idx in range(len(scores)):
            if float(scores[cand_idx]) < max_score - 0.14:
                continue
            cand_bin = masks[0, cand_idx].numpy() > 0.5
            area = int(cand_bin.sum())
            cov = area / max(1, cand_bin.size)
            # Prefer a compact local mask that doesn't flood the entire crop window.
            if 16 <= area < best_area and cov <= 0.78:
                best_area = area
                best_idx = cand_idx

        local_bin = (masks[0, best_idx].numpy() > 0.5).astype(np.uint8) * 255
        roi_mask = Image.fromarray(local_bin, mode="L").resize((roi_w, roi_h), Image.Resampling.NEAREST)
        full_mask = np.zeros((h, w), dtype=np.uint8)
        full_mask[ry1:ry2, rx1:rx2] = np.asarray(roi_mask, dtype=np.uint8)
        return full_mask, float(scores[best_idx]), elapsed_ms

    def segment(
        self,
        image_key: str,
        image_path: Path,
        points: list[list[float]],
        labels: list[int],
        bbox: list[float] | None,
        granularity: str,
        op: str,
        focal: bool,
        base_mask_path: Path | None,
        output_mask_path: Path,
    ) -> dict[str, Any]:
        import torch  # type: ignore

        self.ensure_loaded()
        rgb = Image.open(image_path).convert("RGB")
        w, h = rgb.size

        clean_bbox: list[float] | None = None
        if bbox is not None and len(bbox) == 4:
            x1, y1, x2, y2 = [float(v) for v in bbox]
            x1, x2 = max(0.0, min(x1, x2)), min(float(w), max(x1, x2))
            y1, y2 = max(0.0, min(y1, y2)), min(float(h), max(y1, y2))
            if x2 > x1 + 2.0 and y2 > y1 + 2.0:
                clean_bbox = [x1, y1, x2, y2]

        clean_pts: list[list[float]] = []
        clean_lbls: list[int] = []
        for pt, lb in zip(points, labels):
            if isinstance(pt, (list, tuple)) and len(pt) >= 2:
                clean_pts.append([
                    max(0.0, min(float(w - 1), float(pt[0]))),
                    max(0.0, min(float(h - 1), float(pt[1]))),
                ])
                clean_lbls.append(1 if int(lb) > 0 else 0)

        if clean_bbox is None and not clean_pts:
            return {"ok": False, "error": "至少需要提供 1 个点击点位或框选区域。"}

        use_focal = focal and op in ("add", "subtract")
        if use_focal:
            sam_bin, iou_score, decode_ms = self._segment_focal_roi(rgb, clean_pts, clean_lbls, clean_bbox)
            cache_hit = False
            encode_ms = 0
            gran = "focal"
        else:
            entry, cache_hit, encode_ms = self._get_embeddings(image_key, image_path)
            t0 = time.monotonic()
            proc_kwargs: dict[str, Any] = {"images": entry["rgb"], "return_tensors": "pt"}
            if clean_bbox is not None:
                proc_kwargs["input_boxes"] = [[clean_bbox]]
            if clean_pts:
                proc_kwargs["input_points"] = [[clean_pts]]
                proc_kwargs["input_labels"] = [[clean_lbls]]

            inp = self._processor(**proc_kwargs).to(self._device)
            model_kwargs: dict[str, Any] = {
                "image_embeddings": entry["embeddings"],
                "multimask_output": True,
            }
            if "input_points" in inp:
                model_kwargs["input_points"] = inp["input_points"]
                model_kwargs["input_labels"] = inp["input_labels"]
            if "input_boxes" in inp:
                model_kwargs["input_boxes"] = inp["input_boxes"]

            with torch.no_grad():
                outputs = self._model(**model_kwargs)
                masks = self._processor.post_process_masks(
                    outputs.pred_masks.cpu(),
                    entry["original_sizes"].cpu(),
                )[0]
            if self._device == "cuda":
                torch.cuda.synchronize()
            decode_ms = int((time.monotonic() - t0) * 1000)

            scores = outputs.iou_scores.cpu().numpy()[0, 0]
            gran = granularity.strip().lower()
            if gran == "auto":
                gran = "part" if op in ("add", "subtract") else "whole"

            if gran == "whole" and len(scores) >= 3:
                max_score = float(np.max(scores))
                best_idx = int(np.argmax(scores))
                best_area = -1
                for cand_idx in range(len(scores)):
                    if float(scores[cand_idx]) < max_score - 0.14:
                        continue
                    cand_bin = masks[0, cand_idx].numpy() > 0.5
                    area = int(cand_bin.sum())
                    cov = area / max(1, cand_bin.size)
                    if cov <= 0.96 and area > best_area:
                        best_area = area
                        best_idx = cand_idx
            elif gran == "part" and len(scores) >= 3:
                max_score = float(np.max(scores))
                best_idx = int(np.argmax(scores))
                best_area = 10**12
                for cand_idx in range(len(scores)):
                    if float(scores[cand_idx]) < max_score - 0.12:
                        continue
                    cand_bin = masks[0, cand_idx].numpy() > 0.5
                    area = int(cand_bin.sum())
                    if area >= 16 and area < best_area:
                        best_area = area
                        best_idx = cand_idx
            else:
                best_idx = int(np.argmax(scores))

            sam_bin = (masks[0, best_idx].numpy() > 0.5).astype(np.uint8) * 255
            iou_score = float(scores[best_idx])

        final_mask = sam_bin
        if op in ("add", "subtract") and base_mask_path is not None and base_mask_path.is_file():
            base_im = Image.open(base_mask_path).convert("L").resize((w, h), Image.Resampling.NEAREST)
            base_arr = (np.asarray(base_im, dtype=np.uint8) >= 128).astype(np.uint8) * 255
            if op == "add":
                final_mask = np.maximum(base_arr, sam_bin)
            elif op == "subtract":
                final_mask = np.where(sam_bin >= 128, 0, base_arr).astype(np.uint8)

        output_mask_path.parent.mkdir(parents=True, exist_ok=True)
        Image.fromarray(final_mask, mode="L").save(output_mask_path)
        return {
            "ok": True,
            "device": self._device,
            "model": self._model_name,
            "cacheHit": cache_hit,
            "encodeMs": encode_ms,
            "decodeMs": decode_ms,
            "iouScore": round(iou_score, 4),
            "coverage": round(float((final_mask >= 128).mean()), 4),
            "granularity": gran,
            "focal": use_focal,
            "op": op,
        }


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Persistent interactive SAM 2.1 JSON-line worker.")
    parser.add_argument("--build-root", type=Path, default=None)
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    engine = InteractiveSam2Engine(build_root=args.build_root)
    sys.stdout.write(json.dumps({"ok": True, "ready": True}) + "\n")
    sys.stdout.flush()

    for raw_line in sys.stdin:
        line = raw_line.strip()
        if not line:
            continue
        try:
            req = json.loads(line)
            cmd = str(req.get("cmd", "")).strip().lower()
            if cmd == "quit":
                sys.stdout.write(json.dumps({"ok": True, "bye": True}) + "\n")
                sys.stdout.flush()
                return 0
            if cmd == "ping":
                engine.ensure_loaded()
                resp = {"ok": True, "device": engine._device, "model": engine._model_name}
            elif cmd == "prewarm":
                resp = engine.prewarm(
                    image_key=str(req.get("imageKey", "")),
                    image_path=Path(str(req["imagePath"])),
                )
            elif cmd == "edge_map":
                resp = engine.edge_map(
                    image_key=str(req.get("imageKey", "")),
                    image_path=Path(str(req["imagePath"])),
                    output_edge_path=Path(str(req["outputEdgePath"])),
                )
            elif cmd == "segment":
                base_raw = req.get("baseMaskPath")
                resp = engine.segment(
                    image_key=str(req.get("imageKey", "")),
                    image_path=Path(str(req["imagePath"])),
                    points=list(req.get("points") or []),
                    labels=list(req.get("labels") or []),
                    bbox=req.get("bbox"),
                    granularity=str(req.get("granularity", "auto")),
                    op=str(req.get("op", "replace")),
                    focal=bool(req.get("focal", False)),
                    base_mask_path=Path(str(base_raw)) if base_raw else None,
                    output_mask_path=Path(str(req["outputMaskPath"])),
                )
            else:
                resp = {"ok": False, "error": f"Unknown command: {cmd}"}
        except Exception as exc:
            resp = {"ok": False, "error": str(exc)}

        sys.stdout.write(json.dumps(resp, ensure_ascii=False) + "\n")
        sys.stdout.flush()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

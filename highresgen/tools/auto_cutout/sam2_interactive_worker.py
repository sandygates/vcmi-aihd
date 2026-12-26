"""Persistent stdio JSON-line cutout worker: CUDA BiRefNet, SAM 2.1 interactive/edge-map, and warm VLM pipelines."""

from __future__ import annotations

import argparse
import atexit
import gc
import json
import os
import sys
import threading
import time
from collections import OrderedDict
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image, ImageFilter

from .models import (
    Ben2Runner,
    BiRefNetRunner,
    ManagedLocalVlmServer,
    Sam2Runner,
    VitMatteRunner,
    find_sam2_model_dir,
    resolve_default_vlm_config,
)
from .pipeline import _max_combine, run_vlm_sam2_loop, run_vlm_select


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

        req_dev = os.environ.get("VCMI_HD_SAM2_DEVICE", "auto").strip().lower()
        if req_dev in ("auto", "cuda", "gpu") and torch.cuda.is_available():
            self._device = "cuda"
            dtype = torch.float16
        else:
            self._device = "cpu"
            dtype = torch.float32
            torch.set_num_threads(max(4, min(16, (os.cpu_count() or 8) // 2)))

        self._processor = Sam2Processor.from_pretrained(str(model_dir))
        self._model = Sam2Model.from_pretrained(str(model_dir), dtype=dtype).to(self._device).eval()
        self._model_name = model_dir.name

    def release(self) -> None:
        self._embed_cache.clear()
        self._model = None
        self._processor = None
        gc.collect()
        if "torch" in sys.modules:
            try:
                torch = sys.modules["torch"]
                if torch.cuda.is_available():
                    torch.cuda.empty_cache()
            except Exception:
                pass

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


class UnifiedCutoutWorker:
    """Keeps CUDA BiRefNet, SAM 2.1, and optional local VLM warm while enforcing 8 GB VRAM hygiene."""

    def __init__(self, build_root: Path | None = None, mask_cache_size: int = 24) -> None:
        self.build_root = build_root
        self.sam2 = InteractiveSam2Engine(build_root=build_root)
        self.birefnet = BiRefNetRunner(build_root=build_root, max_sessions=2, prefer_gpu=True)
        self.ben2 = Ben2Runner(build_root=build_root, prefer_gpu=True)
        self.vitmatte = VitMatteRunner(build_root=build_root, prefer_gpu=True)
        self._vlm_sam2: Sam2Runner | None = None
        self._vlm_server: ManagedLocalVlmServer | None = None
        self._vlm_config_key: str = ""
        self._mask_cache: OrderedDict[str, Image.Image] = OrderedDict()
        self._mask_cache_size = max(4, int(mask_cache_size))
        self._lock = threading.Lock()
        self._stop_event = threading.Event()
        self._last_activity = time.monotonic()
        try:
            self._idle_sec = max(0.0, float(os.environ.get("VCMI_HD_CUTOUT_IDLE_SEC", "180")))
        except ValueError:
            self._idle_sec = 180.0
        self._reaper = threading.Thread(target=self._reaper_loop, daemon=True)
        self._reaper.start()

    def _reaper_loop(self) -> None:
        while not self._stop_event.wait(15.0):
            if self._idle_sec <= 0.0:
                continue
            if time.monotonic() - self._last_activity < self._idle_sec:
                continue
            if self._lock.acquire(blocking=False):
                try:
                    if time.monotonic() - self._last_activity >= self._idle_sec:
                        self._release_gpu_and_vlm_locked()
                finally:
                    self._lock.release()

    def _stop_vlm_locked(self) -> None:
        if self._vlm_server is not None:
            try:
                self._vlm_server.__exit__(None, None, None)
            except Exception:
                pass
            self._vlm_server = None
            self._vlm_config_key = ""

    def _release_gpu_and_vlm_locked(self) -> None:
        self._stop_vlm_locked()
        self.birefnet.release()
        self.ben2.release()
        self.vitmatte.release()
        self.sam2.release()
        if self._vlm_sam2 is not None:
            self._vlm_sam2.release()
            self._vlm_sam2 = None

    def _ensure_vlm_locked(self, vlm_config) -> None:
        cfg_key = f"{vlm_config.base_url}|{vlm_config.model}"
        if self._vlm_server is not None and self._vlm_config_key == cfg_key:
            return
        self._stop_vlm_locked()
        srv = ManagedLocalVlmServer(vlm_config)
        srv.__enter__()
        self._vlm_server = srv
        self._vlm_config_key = cfg_key

    def _mask_cache_id(self, image_key: str, image_path: Path, variant: str) -> str:
        stat = image_path.stat()
        return f"{image_key}|{stat.st_size}|{stat.st_mtime_ns}|{variant}"

    def _get_cached_mask_locked(self, cache_id: str) -> Image.Image | None:
        if cache_id in self._mask_cache:
            self._mask_cache.move_to_end(cache_id)
            return self._mask_cache[cache_id]
        return None

    def _put_cached_mask_locked(self, cache_id: str, mask: Image.Image) -> None:
        self._mask_cache[cache_id] = mask
        self._mask_cache.move_to_end(cache_id)
        while len(self._mask_cache) > self._mask_cache_size:
            self._mask_cache.popitem(last=False)

    def _predict_birefnet_variant_locked(
        self,
        rgb: Image.Image,
        image_key: str,
        image_path: Path,
        variant: str,
        *,
        force_cpu: bool = False,
    ) -> tuple[Image.Image | None, bool, str]:
        cid = self._mask_cache_id(image_key, image_path, variant)
        cached = self._get_cached_mask_locked(cid)
        if cached is not None:
            return cached, True, "Cache"
        mask = self.birefnet.predict(rgb, variant, force_cpu=force_cpu)
        if mask is None:
            return None, False, ""
        self._put_cached_mask_locked(cid, mask)
        return mask, False, self.birefnet.last_provider

    def _handle_birefnet_locked(self, req: dict[str, Any]) -> dict[str, Any]:
        variant = str(req.get("variant", "union")).strip().lower()
        image_key = str(req.get("imageKey", ""))
        image_path = Path(str(req["imagePath"]))
        output_mask_path = Path(str(req["outputMaskPath"]))
        if variant not in ("portrait", "general", "union"):
            return {"ok": False, "error": f"Unknown BiRefNet variant: {variant}"}

        t0 = time.monotonic()
        rgb = Image.open(image_path).convert("RGB")

        needed = ("portrait", "general") if variant == "union" else (variant,)
        all_cached = all(
            self._get_cached_mask_locked(self._mask_cache_id(image_key, image_path, v)) is not None
            for v in needed
        )
        # Reclaim VLM VRAM when running fresh CUDA BiRefNet so 8 GB VRAM never spills to WDDM RAM.
        if not all_cached and self._vlm_server is not None:
            self._stop_vlm_locked()

        if variant == "union":
            m_p, hit_p, prov_p = self._predict_birefnet_variant_locked(rgb, image_key, image_path, "portrait")
            if m_p is None:
                return {"ok": False, "error": "未找到 birefnet-portrait ONNX 模型文件。"}
            m_g, hit_g, prov_g = self._predict_birefnet_variant_locked(rgb, image_key, image_path, "general")
            if m_g is None:
                return {"ok": False, "error": "未找到 birefnet-general ONNX 模型文件。"}
            final_mask = _max_combine(m_p, m_g)
            cache_hit = hit_p and hit_g
            if cache_hit:
                provider = "CUDA(Cache)" if self.birefnet.last_provider == "CUDA" else "Cache"
            else:
                providers = [p for p in (prov_p, prov_g) if p and p != "Cache"]
                provider = "+".join(dict.fromkeys(providers)) or self.birefnet.last_provider
        else:
            final_mask, cache_hit, provider = self._predict_birefnet_variant_locked(
                rgb, image_key, image_path, variant
            )
            if final_mask is None:
                return {"ok": False, "error": f"未找到 birefnet-{variant} ONNX 模型文件。"}
            if cache_hit and self.birefnet.last_provider == "CUDA":
                provider = "CUDA(Cache)"

        output_mask_path.parent.mkdir(parents=True, exist_ok=True)
        final_mask.convert("L").save(output_mask_path)
        return {
            "ok": True,
            "provider": provider,
            "cacheHit": cache_hit,
            "elapsedMs": int((time.monotonic() - t0) * 1000),
        }

    def _handle_ben2_locked(self, req: dict[str, Any]) -> dict[str, Any]:
        image_key = str(req.get("imageKey", ""))
        image_path = Path(str(req["imagePath"]))
        output_mask_path = Path(str(req["outputMaskPath"]))

        t0 = time.monotonic()
        cid = self._mask_cache_id(image_key, image_path, "ben2")
        cached = self._get_cached_mask_locked(cid)
        if cached is not None:
            output_mask_path.parent.mkdir(parents=True, exist_ok=True)
            cached.convert("L").save(output_mask_path)
            provider = "CUDA(Cache)" if self.ben2.last_provider == "CUDA" else "Cache"
            return {
                "ok": True,
                "provider": provider,
                "cacheHit": True,
                "elapsedMs": int((time.monotonic() - t0) * 1000),
            }

        if self._vlm_server is not None:
            self._stop_vlm_locked()
        rgb = Image.open(image_path).convert("RGB")
        mask = self.ben2.predict(rgb)
        if mask is None:
            return {"ok": False, "error": "未找到 BEN2_Base.onnx 模型文件（build/ai-matting-models/ben2-base/）。"}
        self._put_cached_mask_locked(cid, mask)
        output_mask_path.parent.mkdir(parents=True, exist_ok=True)
        mask.convert("L").save(output_mask_path)
        return {
            "ok": True,
            "provider": self.ben2.last_provider,
            "cacheHit": False,
            "elapsedMs": int((time.monotonic() - t0) * 1000),
        }

    def _handle_vitmatte_locked(self, req: dict[str, Any]) -> dict[str, Any]:
        image_key = str(req.get("imageKey", ""))
        image_path = Path(str(req["imagePath"]))
        output_mask_path = Path(str(req["outputMaskPath"]))
        base_mask_raw = str(req.get("baseMaskPath", "")).strip()

        t0 = time.monotonic()
        if self._vlm_server is not None:
            self._stop_vlm_locked()
        rgb = Image.open(image_path).convert("RGB")

        coarse_mask: Image.Image | None = None
        seed_source = "current"
        if base_mask_raw:
            base_p = Path(base_mask_raw)
            if base_p.is_file():
                cand = Image.open(base_p).convert("L")
                arr = np.asarray(cand, dtype=np.uint8)
                fg_ratio = float((arr >= 128).mean())
                if 0.002 <= fg_ratio <= 0.995:
                    coarse_mask = cand

        if coarse_mask is None:
            # No active contour mask provided (or empty): seed a coarse mask using BEN2 or BiRefNet union.
            m_ben = self._get_cached_mask_locked(self._mask_cache_id(image_key, image_path, "ben2"))
            if m_ben is None:
                m_ben = self.ben2.predict(rgb)
                if m_ben is not None:
                    self._put_cached_mask_locked(self._mask_cache_id(image_key, image_path, "ben2"), m_ben)
            if m_ben is not None:
                coarse_mask = m_ben
                seed_source = "BEN2"
            else:
                m_p, _, _ = self._predict_birefnet_variant_locked(rgb, image_key, image_path, "portrait")
                m_g, _, _ = self._predict_birefnet_variant_locked(rgb, image_key, image_path, "general")
                if m_p is not None and m_g is not None:
                    coarse_mask = _max_combine(m_p, m_g)
                    seed_source = "BiRefNet"
                elif m_p is not None or m_g is not None:
                    coarse_mask = m_p or m_g
                    seed_source = "BiRefNet"

        if coarse_mask is None:
            return {"ok": False, "error": "ViTMatte 需要初始轮廓或 BEN2/BiRefNet 粗蒙版作为 Trimap 来源。"}

        refined = self.vitmatte.predict(rgb, coarse_mask, is_trimap=False)
        output_mask_path.parent.mkdir(parents=True, exist_ok=True)
        refined.convert("L").save(output_mask_path)
        dev = "CUDA" if self.vitmatte.device == "cuda" else "CPU"
        return {
            "ok": True,
            "provider": f"ViTMatte({dev})+{seed_source}",
            "seedSource": seed_source,
            "elapsedMs": int((time.monotonic() - t0) * 1000),
        }

    def _handle_vlm_cutout_locked(self, req: dict[str, Any]) -> dict[str, Any]:
        mode = str(req.get("mode", "")).strip().lower()
        if mode not in ("vlm-select", "vlm-sam2"):
            return {"ok": False, "error": f"Unsupported VLM cutout mode: {mode}"}

        image_key = str(req.get("imageKey", ""))
        image_path = Path(str(req["imagePath"]))
        output_mask_path = Path(str(req["outputMaskPath"]))
        vlm_cfg_raw = str(req.get("vlmConfig", "")).strip()
        max_rounds = int(req.get("maxRounds", 2))

        vlm_config = resolve_default_vlm_config(vlm_cfg_raw or None)
        if vlm_config is None:
            return {"ok": False, "error": "未找到本地 VLM 配置文件（D:/AI/local-vlm/vlm_config.json）。"}

        rgb = Image.open(image_path).convert("RGB")
        extra_candidates: dict[str, Image.Image] = {}
        raw_extras = req.get("extraCandidates") or {}
        if isinstance(raw_extras, dict):
            for k, p_str in raw_extras.items():
                p = Path(str(p_str))
                if p.is_file():
                    extra_candidates[str(k)] = Image.open(p).convert("L")

        # Compute/reuse BiRefNet portrait & general masks on CUDA first, then free GPU VRAM for Qwen3-VL-8B.
        precomputed: dict[str, Image.Image] = {}
        missing = [
            v
            for v in ("portrait", "general")
            if self._get_cached_mask_locked(self._mask_cache_id(image_key, image_path, v)) is None
        ]
        if missing and self._vlm_server is not None:
            # Running BiRefNet on CPU takes ~35s vs ~0.5s on CUDA + ~4s VLM reload; prefer freeing VLM first.
            self._stop_vlm_locked()

        for v in ("portrait", "general"):
            mask, _, _ = self._predict_birefnet_variant_locked(rgb, image_key, image_path, v)
            if mask is not None:
                precomputed[v] = mask

        # Release CUDA models before VLM (~6 GB VRAM) runs so RTX 4060 8 GB never spills to shared RAM.
        self.birefnet.release()
        self.ben2.release()
        self.vitmatte.release()
        self.sam2.release()
        self._ensure_vlm_locked(vlm_config)

        if mode == "vlm-select":
            res = run_vlm_select(
                source=rgb,
                vlm_config=vlm_config,
                birefnet=None,
                extra_candidates=extra_candidates,
                precomputed_birefnet=precomputed,
            )
        else:
            if self._vlm_sam2 is None:
                self._vlm_sam2 = Sam2Runner(build_root=self.build_root)
            res = run_vlm_sam2_loop(
                source=rgb,
                vlm_config=vlm_config,
                sam2=self._vlm_sam2,
                birefnet=None,
                max_rounds=max_rounds,
                precomputed_birefnet=precomputed,
            )

        output_mask_path.parent.mkdir(parents=True, exist_ok=True)
        res.mask.convert("L").save(output_mask_path)
        return {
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
        }

    def handle(self, req: dict[str, Any]) -> tuple[dict[str, Any], bool]:
        cmd = str(req.get("cmd", "")).strip().lower()
        with self._lock:
            self._last_activity = time.monotonic()
            if cmd == "quit":
                self._release_gpu_and_vlm_locked()
                return {"ok": True, "bye": True}, True
            if cmd == "ping":
                self.sam2.ensure_loaded()
                return {"ok": True, "device": self.sam2._device, "model": self.sam2._model_name}, False
            if cmd == "birefnet":
                return self._handle_birefnet_locked(req), False
            if cmd == "ben2":
                return self._handle_ben2_locked(req), False
            if cmd == "vitmatte":
                return self._handle_vitmatte_locked(req), False
            if cmd == "vlm_cutout":
                return self._handle_vlm_cutout_locked(req), False
            if cmd in ("prewarm", "edge_map", "segment"):
                if self._vlm_server is not None and self.sam2._model is None:
                    self._stop_vlm_locked()
                if cmd == "prewarm":
                    return (
                        self.sam2.prewarm(
                            image_key=str(req.get("imageKey", "")),
                            image_path=Path(str(req["imagePath"])),
                        ),
                        False,
                    )
                if cmd == "edge_map":
                    return (
                        self.sam2.edge_map(
                            image_key=str(req.get("imageKey", "")),
                            image_path=Path(str(req["imagePath"])),
                            output_edge_path=Path(str(req["outputEdgePath"])),
                        ),
                        False,
                    )
                base_raw = req.get("baseMaskPath")
                return (
                    self.sam2.segment(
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
                    ),
                    False,
                )
            return {"ok": False, "error": f"Unknown command: {cmd}"}, False

    def shutdown(self) -> None:
        self._stop_event.set()
        with self._lock:
            self._release_gpu_and_vlm_locked()


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Persistent interactive cutout JSON-line worker.")
    parser.add_argument("--build-root", type=Path, default=None)
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    worker = UnifiedCutoutWorker(build_root=args.build_root)
    atexit.register(worker.shutdown)
    sys.stdout.write(json.dumps({"ok": True, "ready": True}) + "\n")
    sys.stdout.flush()

    try:
        for raw_line in sys.stdin:
            line = raw_line.strip()
            if not line:
                continue
            should_exit = False
            try:
                req = json.loads(line)
                resp, should_exit = worker.handle(req)
            except Exception as exc:
                resp = {"ok": False, "error": str(exc)}

            sys.stdout.write(json.dumps(resp, ensure_ascii=False) + "\n")
            sys.stdout.flush()
            if should_exit:
                return 0
    finally:
        worker.shutdown()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

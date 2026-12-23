"""Layer 3a: High-sensitivity face ROI detection and local quality gate."""

from __future__ import annotations

import os
from pathlib import Path
from typing import Any

import cv2
import numpy as np
from PIL import Image

from .metrics_basic import (
    _detail_noise_ringing,
    _masked_gmsd,
    _resize_rgba_premultiplied,
    _rgb_to_lab,
    _rgb_to_luma,
    _to_rgba_f32,
)


def _find_haar_cascade() -> str | None:
    candidates: list[Path] = []
    if hasattr(cv2, "data") and hasattr(cv2.data, "haarcascades"):
        base = Path(cv2.data.haarcascades)
        candidates.append(base / "haarcascade_frontalface_default.xml")
        candidates.append(base / "haarcascade_frontalface_alt2.xml")
    env_path = os.environ.get("VCMI_FACE_CASCADE_XML")
    if env_path:
        candidates.insert(0, Path(env_path))
    for p in candidates:
        if p.is_file():
            return str(p)
    return None


_CASCADE_CACHE: Any = False


def _get_cascade() -> Any:
    global _CASCADE_CACHE
    if _CASCADE_CACHE is False:
        cascade_cls = getattr(cv2, "CascadeClassifier", None)
        xml = _find_haar_cascade() if cascade_cls is not None else None
        if xml and cascade_cls is not None:
            clf = cascade_cls(xml)
            _CASCADE_CACHE = clf if not clf.empty() else None
        else:
            _CASCADE_CACHE = None
    return _CASCADE_CACHE


def detect_face_roi(
    cand_im: Image.Image,
    category: str,
) -> dict[str, Any] | None:
    """Detect face ROI in normalized [0..1] coordinates.

    Uses OpenCV Haar cascade when available, and falls back to a portrait-region
    foreground heuristic for assets classified as 'portrait' so portrait face
    gating remains active without external cascade files.
    """
    rgba = _to_rgba_f32(cand_im)
    h, w = rgba.shape[:2]
    if h < 32 or w < 32:
        return None

    clf = _get_cascade()
    if clf is not None:
        rgb_u8 = np.clip(rgba[:, :, :3], 0, 255).astype(np.uint8)
        gray = cv2.cvtColor(rgb_u8, cv2.COLOR_RGB2GRAY)
        min_side = max(24, min(w, h) // 6)
        boxes = clf.detectMultiScale(gray, scaleFactor=1.1, minNeighbors=4, minSize=(min_side, min_side))
        if len(boxes) > 0:
            # Pick the largest detected face box.
            x, y, bw, bh = max(boxes, key=lambda b: int(b[2]) * int(b[3]))
            return {
                "x": round(x / w, 4),
                "y": round(y / h, 4),
                "w": round(bw / w, 4),
                "h": round(bh / h, 4),
                "method": "haar",
            }

    if category != "portrait":
        return None

    # Portrait fallback: tighten around non-transparent upper-center head/face area.
    fg = rgba[:, :, 3] > 32
    if np.any(fg):
        ys, xs = np.nonzero(fg)
        x0, x1 = int(xs.min()), int(xs.max()) + 1
        y0, y1 = int(ys.min()), int(ys.max()) + 1
    else:
        x0, y0, x1, y1 = 0, 0, w, h

    fw = x1 - x0
    fh = y1 - y0
    rx0 = x0 + int(fw * 0.16)
    rx1 = x0 + int(fw * 0.84)
    ry0 = y0 + int(fh * 0.08)
    ry1 = y0 + int(fh * 0.74)
    if rx1 - rx0 < 16 or ry1 - ry0 < 16:
        return None

    return {
        "x": round(rx0 / w, 4),
        "y": round(ry0 / h, 4),
        "w": round((rx1 - rx0) / w, 4),
        "h": round((ry1 - ry0) / h, 4),
        "method": "portrait_prior",
    }


def compute_face_metrics(
    orig_im: Image.Image,
    cand_im: Image.Image,
    face_roi: dict[str, Any] | None,
) -> dict[str, Any]:
    """Compute strict face-region fidelity, structural warping (GMSD), and skin noise metrics."""
    if not face_roi:
        return {"face_detected": False}

    ow, oh = orig_im.size
    cw, ch = cand_im.size

    def crop_norm(im: Image.Image, w: int, h: int) -> Image.Image:
        x0 = max(0, min(w - 1, int(round(face_roi["x"] * w))))
        y0 = max(0, min(h - 1, int(round(face_roi["y"] * h))))
        x1 = max(x0 + 1, min(w, int(round((face_roi["x"] + face_roi["w"]) * w))))
        y1 = max(y0 + 1, min(h, int(round((face_roi["y"] + face_roi["h"]) * h))))
        return im.crop((x0, y0, x1, y1))

    o_crop = crop_norm(orig_im.convert("RGBA"), ow, oh)
    c_crop = crop_norm(cand_im.convert("RGBA"), cw, ch)
    if o_crop.width < 6 or o_crop.height < 6 or c_crop.width < 12 or c_crop.height < 12:
        return {"face_detected": False}

    o_arr = _to_rgba_f32(o_crop)
    c_arr = _to_rgba_f32(c_crop)
    cd_arr = _resize_rgba_premultiplied(c_arr, o_crop.size, cv2.INTER_AREA)

    mask = o_arr[:, :, 3] > 32
    if not np.any(mask):
        mask = np.ones((o_arr.shape[0], o_arr.shape[1]), dtype=bool)

    lab_o = _rgb_to_lab(o_arr[:, :, :3])
    lab_c = _rgb_to_lab(cd_arr[:, :, :3])
    delta_e = np.linalg.norm(lab_c - lab_o, axis=2)[mask]
    face_de_p95 = float(np.percentile(delta_e, 95))

    face_gmsd = _masked_gmsd(
        _rgb_to_luma(cd_arr[:, :, :3]),
        _rgb_to_luma(o_arr[:, :, :3]),
        mask,
    )
    dnr = _detail_noise_ringing(o_arr, c_arr)

    return {
        "face_detected": True,
        "face_roi": face_roi,
        "face_delta_e_p95": round(face_de_p95, 2),
        "face_gmsd": round(face_gmsd, 4),
        "face_flat_noise_sigma": dnr["flat_noise_sigma"],
        "face_detail_gain": dnr["detail_gain"],
    }

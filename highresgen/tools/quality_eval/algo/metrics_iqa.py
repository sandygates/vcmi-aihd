"""Layer 2: Optional perceptual & no-reference IQA plugins (pyiqa / lpips).

Gracefully degrades when heavy deep-learning IQA dependencies are not installed.
For transparent sprites, crops to the tight foreground bounding box on a neutral
mid-gray backdrop so transparent padding does not corrupt NR-IQA scores.
"""

from __future__ import annotations

from typing import Any

import numpy as np
from PIL import Image


def _prepare_sprite_for_iqa(image: Image.Image) -> Image.Image:
    rgba = image.convert("RGBA")
    arr = np.asarray(rgba)
    fg = arr[:, :, 3] > 16
    if np.any(fg) and np.any(~fg):
        ys, xs = np.nonzero(fg)
        pad = 4
        x0 = max(0, int(xs.min()) - pad)
        y0 = max(0, int(ys.min()) - pad)
        x1 = min(rgba.width, int(xs.max()) + pad + 1)
        y1 = min(rgba.height, int(ys.max()) + pad + 1)
        rgba = rgba.crop((x0, y0, x1, y1))
    bg = Image.new("RGBA", rgba.size, (128, 128, 128, 255))
    bg.alpha_composite(rgba)
    return bg.convert("RGB")


class OptionalIqaEvaluator:
    """Lazy-loading wrapper around pyiqa (DISTS + TOPIQ-NR) or lpips."""

    def __init__(self, enabled: bool = False, device: str | None = None) -> None:
        self.enabled = enabled
        self.available = False
        self.backend_info: dict[str, Any] = {"enabled": enabled, "available": False, "metrics": []}
        self._torch = None
        self._device = device
        self._dists = None
        self._topiq = None
        self._lpips = None

        if not enabled:
            return

        try:
            import torch
        except ImportError:
            self.backend_info["reason"] = "torch not installed"
            return

        self._torch = torch
        if self._device is None:
            self._device = "cuda" if torch.cuda.is_available() else "cpu"

        try:
            import pyiqa

            self._dists = pyiqa.create_metric("dists", device=self._device)
            self._topiq = pyiqa.create_metric("topiq_nr", device=self._device)
            self.available = True
            self.backend_info = {
                "enabled": True,
                "available": True,
                "backend": "pyiqa",
                "device": self._device,
                "metrics": ["backproj_dists", "nr_topiq"],
            }
            return
        except Exception as exc:
            self.backend_info["pyiqa_error"] = str(exc)

        try:
            import lpips

            self._lpips = lpips.LPIPS(net="alex").to(self._device).eval()
            self.available = True
            self.backend_info = {
                "enabled": True,
                "available": True,
                "backend": "lpips",
                "device": self._device,
                "metrics": ["backproj_lpips"],
            }
        except Exception as exc:
            self.backend_info["lpips_error"] = str(exc)

    def _to_tensor(self, rgb_im: Image.Image):
        arr = np.asarray(rgb_im, dtype=np.float32) / 255.0
        t = self._torch.from_numpy(arr).permute(2, 0, 1).unsqueeze(0)
        return t.to(self._device)

    def evaluate(self, orig_im: Image.Image, cand_im: Image.Image) -> dict[str, float]:
        if not self.available or self._torch is None:
            return {}

        out: dict[str, float] = {}
        with self._torch.no_grad():
            cand_rgb = _prepare_sprite_for_iqa(cand_im)
            # Match original aspect & size for back-projection perceptual comparison.
            orig_rgb = _prepare_sprite_for_iqa(orig_im)
            cand_down = cand_im.convert("RGBA").resize(orig_im.size, Image.Resampling.BOX)
            cand_down_rgb = _prepare_sprite_for_iqa(cand_down)
            if cand_down_rgb.size != orig_rgb.size:
                cand_down_rgb = cand_down_rgb.resize(orig_rgb.size, Image.Resampling.BICUBIC)

            if self._topiq is not None and min(cand_rgb.size) >= 64:
                t_cand = self._to_tensor(cand_rgb)
                out["nr_topiq"] = round(float(self._topiq(t_cand).item()), 4)

            if self._dists is not None and min(orig_rgb.size) >= 32:
                t_o = self._to_tensor(orig_rgb)
                t_c = self._to_tensor(cand_down_rgb)
                out["backproj_dists"] = round(float(self._dists(t_c, t_o).item()), 4)
            elif self._lpips is not None and min(orig_rgb.size) >= 32:
                t_o = self._to_tensor(orig_rgb) * 2.0 - 1.0
                t_c = self._to_tensor(cand_down_rgb) * 2.0 - 1.0
                out["backproj_lpips"] = round(float(self._lpips(t_c, t_o).item()), 4)

        return out

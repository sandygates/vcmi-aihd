"""Commercial-safe VLM + BiRefNet + SAM 2.1 automated cutout & contour toolbox."""

from .pipeline import AutoCutoutResult, run_vlm_sam2_loop, run_vlm_select

__all__ = [
    "AutoCutoutResult",
    "run_vlm_select",
    "run_vlm_sam2_loop",
]

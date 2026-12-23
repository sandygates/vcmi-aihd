"""Standards loader and automatic asset category inference."""

from __future__ import annotations

import json
import re
from pathlib import Path
from typing import Any

DEFAULT_STANDARDS_PATH = Path(__file__).resolve().parents[1] / "standards.json"

PORTRAIT_PATTERNS = re.compile(
    r"(portrait|twcrport|cprsmall|hpl\d|hps\d|hero|face|头像|肖像)",
    re.IGNORECASE,
)
SCENE_BG_PATTERNS = re.compile(
    r"(back|bg|terrain|town-bg|t[a-z]{3}back|crbkg|tpcas|t[a-z]+tl|城镇背景|地形|场景)",
    re.IGNORECASE,
)
UI_ICON_PATTERNS = re.compile(
    r"(icon|skill|secsk|un32|un44|ilck|imrl|resour|pskill|spell|artifact|art|图标|技能|宝物|界面|ui)",
    re.IGNORECASE,
)


def load_standards(path: Path | str | None = None) -> dict[str, Any]:
    target = Path(path) if path is not None else DEFAULT_STANDARDS_PATH
    if not target.is_file():
        raise FileNotFoundError(f"Evaluation standards file not found: {target}")
    data = json.loads(target.read_text(encoding="utf-8"))
    if "categories" not in data or not isinstance(data["categories"], dict):
        raise ValueError(f"Invalid standards schema in {target}: missing 'categories'")
    return data


def infer_category(
    name: str,
    width: int,
    height: int,
    has_alpha: bool,
    is_animation: bool = False,
    domain_hint: str = "",
) -> str:
    """Infer asset evaluation category from name, dimensions, alpha, and animation flag."""
    if is_animation:
        return "sprite_anim"
    probe = f"{domain_hint} {name}"
    if PORTRAIT_PATTERNS.search(probe):
        return "portrait"
    if SCENE_BG_PATTERNS.search(probe):
        return "scene_bg"
    if UI_ICON_PATTERNS.search(probe):
        return "ui_icon"
    if not has_alpha and max(width, height) >= 320:
        return "scene_bg"
    if max(width, height) <= 64 and not has_alpha:
        return "ui_icon"
    return "sprite_static"

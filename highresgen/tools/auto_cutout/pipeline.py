"""Automated VLM + BiRefNet + SAM 2.1 cutout pipelines (vlm-select & vlm-sam2)."""

from __future__ import annotations

import time
from dataclasses import dataclass, field
from typing import Any

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

from .models import BiRefNetRunner, Sam2Runner, VlmConfig, vlm_chat_json


@dataclass
class AutoCutoutResult:
    mode: str
    mask: Image.Image
    verdict: str  # "PASS" | "WARN" | "NEEDS_MANUAL"
    score: int
    reason: str
    selected_scheme: str = ""
    provider: str = ""
    rounds: int = 1
    defects: list[str] = field(default_factory=list)
    details: dict[str, Any] = field(default_factory=dict)
    elapsed_ms: int = 0


def _checker_bg(size: tuple[int, int], tile: int = 10) -> Image.Image:
    w, h = size
    bg = Image.new("RGBA", (w, h), (38, 44, 54, 255))
    draw = ImageDraw.Draw(bg)
    for y in range(0, h, tile):
        for x in range(0, w, tile):
            if ((x // tile) + (y // tile)) % 2 == 0:
                draw.rectangle((x, y, min(w - 1, x + tile - 1), min(h - 1, y + tile - 1)), fill=(62, 70, 84, 255))
    return bg


def _mask_coverage(mask: Image.Image) -> float:
    arr = np.asarray(mask.convert("L"), dtype=np.uint8) >= 128
    return float(arr.mean())


def _mask_iou(a: Image.Image, b: Image.Image) -> float:
    ma = np.asarray(a.convert("L"), dtype=np.uint8) >= 128
    mb = np.asarray(b.convert("L"), dtype=np.uint8) >= 128
    inter = int(np.logical_and(ma, mb).sum())
    union = int(np.logical_or(ma, mb).sum())
    return inter / max(1, union)


def _max_combine(a: Image.Image, b: Image.Image) -> Image.Image:
    ga = np.asarray(a.convert("L"), dtype=np.uint8)
    gb = np.asarray(b.convert("L").resize(a.size, Image.Resampling.BILINEAR), dtype=np.uint8)
    return Image.fromarray(np.maximum(ga, gb), mode="L")


def _morph_dilate(mask: Image.Image, radius: int) -> np.ndarray:
    if radius <= 0:
        return np.asarray(mask.convert("L"), dtype=np.uint8) >= 128
    size = radius * 2 + 1
    dil = mask.convert("L").filter(ImageFilter.MaxFilter(size=size))
    return np.asarray(dil, dtype=np.uint8) >= 128


def _morph_erode(mask: Image.Image, radius: int) -> np.ndarray:
    if radius <= 0:
        return np.asarray(mask.convert("L"), dtype=np.uint8) >= 128
    size = radius * 2 + 1
    ero = mask.convert("L").filter(ImageFilter.MinFilter(size=size))
    return np.asarray(ero, dtype=np.uint8) >= 128


def _render_cutout_panel(source: Image.Image, mask: Image.Image, size: tuple[int, int]) -> Image.Image:
    rgb = source.convert("RGB").resize(size, Image.Resampling.LANCZOS)
    m = mask.convert("L").resize(size, Image.Resampling.BILINEAR)
    rgba = rgb.convert("RGBA")
    rgba.putalpha(m)
    panel = _checker_bg(size)
    panel.alpha_composite(rgba)
    return panel.convert("RGB")


def _render_contour_overlay(source: Image.Image, mask: Image.Image, size: tuple[int, int]) -> Image.Image:
    rgb = source.convert("RGB").resize(size, Image.Resampling.LANCZOS)
    m = mask.convert("L").resize(size, Image.Resampling.NEAREST)
    arr = np.asarray(m, dtype=np.uint8) >= 128
    dil = _morph_dilate(m, 1)
    edge = np.logical_and(dil, ~arr)
    out = np.asarray(rgb, dtype=np.uint8).copy()
    # Dim background slightly and highlight boundary in bright cyan-green
    out[~arr] = (out[~arr].astype(np.float32) * 0.45).astype(np.uint8)
    out[edge] = np.array([0, 255, 160], dtype=np.uint8)
    return Image.fromarray(out, mode="RGB")


def _render_gridded_source(source: Image.Image, size: tuple[int, int] = (232, 256)) -> Image.Image:
    """Draw normalized 0..1000 coordinate ticks on an outer frame so Qwen3-VL grounding is accurate."""
    pad_l, pad_t, pad_r, pad_b = 30, 20, 10, 10
    w, h = size
    canvas = Image.new("RGB", (w + pad_l + pad_r, h + pad_t + pad_b), (24, 27, 34))
    resized = source.convert("RGB").resize((w, h), Image.Resampling.LANCZOS)
    canvas.paste(resized, (pad_l, pad_t))
    draw = ImageDraw.Draw(canvas)
    draw.rectangle((pad_l - 1, pad_t - 1, pad_l + w, pad_t + h), outline=(140, 160, 190), width=1)
    for tick in (0, 250, 500, 750, 1000):
        tx = pad_l + int(round(w * tick / 1000.0))
        ty = pad_t + int(round(h * tick / 1000.0))
        draw.line((tx, pad_t - 4, tx, pad_t), fill=(200, 220, 240))
        draw.text((max(2, tx - 10), 4), str(tick), fill=(210, 225, 245))
        draw.line((pad_l - 4, ty, pad_l, ty), fill=(200, 220, 240))
        draw.text((2, max(2, ty - 6)), str(tick), fill=(210, 225, 245))
    return canvas


def _compose_candidate_sheet(
    source: Image.Image,
    candidates: list[tuple[str, str, Image.Image]],
) -> Image.Image:
    """Build [Original] + [A..N Cutout on checker] + [Contour Overlay row] sheet for VLM judge."""
    cell_w, cell_h = 160, 176
    label_h = 22
    pad = 8
    cols = 1 + len(candidates)
    width = pad + cols * (cell_w + pad)
    height = pad + 2 * (label_h + cell_h + pad)
    sheet = Image.new("RGB", (width, height), (20, 24, 30))
    draw = ImageDraw.Draw(sheet)

    orig_rgb = source.convert("RGB").resize((cell_w, cell_h), Image.Resampling.LANCZOS)
    # Column 0: Original
    draw.text((pad + 4, pad + 5), "ORIGINAL", fill=(240, 244, 250))
    sheet.paste(orig_rgb, (pad, pad + label_h))
    draw.text((pad + 4, pad + label_h + cell_h + pad + 5), "ORIGINAL (REF)", fill=(170, 185, 205))
    sheet.paste(orig_rgb, (pad, pad + 2 * label_h + cell_h + pad))

    for idx, (letter, label, mask) in enumerate(candidates, start=1):
        x = pad + idx * (cell_w + pad)
        cov = _mask_coverage(mask) * 100.0
        draw.text((x + 4, pad + 5), f"{letter}: {label} ({cov:.0f}%)", fill=(255, 232, 130))
        sheet.paste(_render_cutout_panel(source, mask, (cell_w, cell_h)), (x, pad + label_h))

        y2 = pad + label_h + cell_h + pad
        draw.text((x + 4, y2 + 5), f"{letter}: CONTOUR OVERLAY", fill=(140, 245, 200))
        sheet.paste(_render_contour_overlay(source, mask, (cell_w, cell_h)), (x, y2 + label_h))

    return sheet


def _compose_audit_sheet(source: Image.Image, mask: Image.Image, round_idx: int) -> Image.Image:
    cell_w, cell_h = 176, 194
    label_h = 22
    pad = 8
    gridded = _render_gridded_source(source, (cell_w, cell_h))
    gw, gh = gridded.size
    width = pad + gw + pad + cell_w + pad + cell_w + pad
    height = pad + label_h + max(gh, cell_h) + pad
    sheet = Image.new("RGB", (width, height), (20, 24, 30))
    draw = ImageDraw.Draw(sheet)

    draw.text((pad + 4, pad + 5), "1. ORIGINAL (0-1000 GRID)", fill=(235, 240, 250))
    sheet.paste(gridded, (pad, pad + label_h))

    x2 = pad + gw + pad
    cov = _mask_coverage(mask) * 100.0
    draw.text((x2 + 4, pad + 5), f"2. CUTOUT R{round_idx} ({cov:.0f}%)", fill=(255, 232, 130))
    sheet.paste(_render_cutout_panel(source, mask, (cell_w, cell_h)), (x2, pad + label_h + (gh - cell_h) // 2))

    x3 = x2 + cell_w + pad
    draw.text((x3 + 4, pad + 5), "3. CONTOUR OVERLAY", fill=(140, 245, 200))
    sheet.paste(_render_contour_overlay(source, mask, (cell_w, cell_h)), (x3, pad + label_h + (gh - cell_h) // 2))
    return sheet


def _fuse_sam2_with_birefnet(sam2_mask: Image.Image, birefnet_mask: Image.Image | None) -> Image.Image:
    """Use SAM 2.1 for semantic object lock & BiRefNet for crisp edges inside the boundary band."""
    if birefnet_mask is None:
        return sam2_mask
    s_mask = sam2_mask.convert("L")
    b_mask = birefnet_mask.convert("L").resize(s_mask.size, Image.Resampling.BILINEAR)
    iou = _mask_iou(s_mask, b_mask)
    if iou < 0.45:
        # BiRefNet disagrees heavily with VLM-prompted SAM 2.1; trust SAM 2.1 semantic lock.
        return s_mask

    s_bin = np.asarray(s_mask, dtype=np.uint8) >= 128
    b_bin = np.asarray(b_mask, dtype=np.uint8) >= 128
    core = _morph_erode(s_mask, 4)
    support = _morph_dilate(s_mask, 7)
    fused = np.logical_or(core, np.logical_and(support, b_bin))
    # Keep SAM2 pixels that are clearly inside strong foreground if BiRefNet drops thin weapons
    fused = np.logical_or(fused, np.logical_and(s_bin, _morph_erode(s_mask, 2)))
    return Image.fromarray(fused.astype(np.uint8) * 255, mode="L")


def _norm_to_px_point(pt: Any, width: int, height: int) -> list[float] | None:
    if not isinstance(pt, (list, tuple)) or len(pt) < 2:
        return None
    try:
        x = float(pt[0])
        y = float(pt[1])
    except (TypeError, ValueError):
        return None
    if 0.0 <= x <= 1.0 and 0.0 <= y <= 1.0:
        x *= width
        y *= height
    else:
        x = max(0.0, min(1000.0, x)) * width / 1000.0
        y = max(0.0, min(1000.0, y)) * height / 1000.0
    return [max(0.0, min(width - 1.0, x)), max(0.0, min(height - 1.0, y))]


def _norm_to_px_box(box: Any, width: int, height: int) -> list[float] | None:
    if not isinstance(box, (list, tuple)) or len(box) != 4:
        return None
    try:
        vals = [float(v) for v in box]
    except (TypeError, ValueError):
        return None
    if max(vals) <= 1.0:
        x1, y1, x2, y2 = vals[0] * width, vals[1] * height, vals[2] * width, vals[3] * height
    else:
        x1 = max(0.0, min(1000.0, vals[0])) * width / 1000.0
        y1 = max(0.0, min(1000.0, vals[1])) * height / 1000.0
        x2 = max(0.0, min(1000.0, vals[2])) * width / 1000.0
        y2 = max(0.0, min(1000.0, vals[3])) * height / 1000.0
    x1, x2 = min(x1, x2), max(x1, x2)
    y1, y2 = min(y1, y2), max(y1, y2)
    if x2 - x1 < 8 or y2 - y1 < 8:
        return None
    return [max(0.0, x1), max(0.0, y1), min(float(width), x2), min(float(height), y2)]


def run_vlm_select(
    source: Image.Image,
    vlm_config: VlmConfig,
    birefnet: BiRefNetRunner | None,
    extra_candidates: dict[str, Image.Image] | None = None,
    precomputed_birefnet: dict[str, Image.Image] | None = None,
) -> AutoCutoutResult:
    """Scheme 1: Generate multi-algorithm candidates and use Qwen3-VL-8B to pick the best cutout."""
    t0 = time.monotonic()
    raw_candidates: list[tuple[str, str, Image.Image]] = []

    pre = precomputed_birefnet or {}
    m_portrait = pre.get("portrait") if "portrait" in pre else (birefnet.predict(source, "portrait") if birefnet else None)
    m_general = pre.get("general") if "general" in pre else (birefnet.predict(source, "general") if birefnet else None)
    # Put BiRefNet-Union first as the recall-preserving default anchor.
    if m_portrait is not None and m_general is not None:
        raw_candidates.append(("birefnet-union", "BiRefNet联合", _max_combine(m_portrait, m_general)))
    if m_general is not None:
        raw_candidates.append(("birefnet-general", "BiRefNet通用", m_general))
    if m_portrait is not None:
        raw_candidates.append(("birefnet-portrait", "BiRefNet肖像", m_portrait))

    label_map = {"grabcut": "GrabCut", "projection": "投影抠图"}
    for key, mask in (extra_candidates or {}).items():
        raw_candidates.append((key, label_map.get(key, key), mask.convert("L").resize(source.size, Image.Resampling.BILINEAR)))

    # Filter degenerate masks and deduplicate near-identical candidates (IoU > 0.985)
    filtered: list[tuple[str, str, Image.Image]] = []
    for scheme_id, label, mask in raw_candidates:
        cov = _mask_coverage(mask)
        if cov < 0.015 or cov > 0.985:
            continue
        if any(_mask_iou(mask, existing[2]) > 0.985 for existing in filtered):
            continue
        filtered.append((scheme_id, label, mask))

    if not filtered:
        # Fall back to whichever candidate has non-zero coverage
        fallback = next((c for c in raw_candidates if _mask_coverage(c[2]) > 0.002), None)
        if fallback is None:
            raise RuntimeError("所有候选抠图方案均未检测到有效前景。")
        filtered = [fallback]

    letters = "ABCDEFGHIJ"
    labeled: list[tuple[str, str, str, Image.Image]] = [
        (letters[i], scheme_id, label, mask)
        for i, (scheme_id, label, mask) in enumerate(filtered[: len(letters)])
    ]

    sheet = _compose_candidate_sheet(source, [(item[0], item[2], item[3]) for item in labeled])
    options_text = "\n".join(
        f"- {letter}: {label} (id={scheme_id}, 前景占比={_mask_coverage(mask)*100:.1f}%)"
        for letter, scheme_id, label, mask in labeled
    )

    system_prompt = (
        "你是游戏美术抠图质检专家，负责从多个自动抠图候选中选出最完整、最干净的一张。"
        "你必须只输出严格 JSON，不要输出任何额外解释。"
    )
    user_prompt = (
        "图片第一列是原图(ORIGINAL)，后面每一列是一个抠图候选（上排是透明棋盘格抠图效果，下排是原图叠青绿色轮廓线）。\n"
        f"候选列表：\n{options_text}\n\n"
        "请按以下红线标准评选最佳候选：\n"
        "1. 主体完整（最高优先级）：头部、脸、角、翅膀、武器、披风、暗色肩甲绝不能被切掉；若两个候选相近，优先选更完整（BiRefNet联合）而不是切掉暗部衣角的单模型；\n"
        "2. 背景干净：仅当某候选残留明显大片背景/边框时才淘汰它；\n"
        "3. 极端漏抠救场：若 BiRefNet 前景占比异常偏低（主体大面积缺失），优先改选更完整的 GrabCut 或其他候选。\n\n"
        "输出严格 JSON：\n"
        '{"winner": "A", "verdict": "PASS或WARN或NEEDS_MANUAL", "score": 0到100整数, '
        '"defects": ["主要瑕疵，无则空数组"], "reason": "一句简短中文结论(不超过45字)"}'
    )

    vlm_resp = vlm_chat_json(vlm_config, system_prompt, user_prompt, sheet, max_tokens=320)
    winner_letter = str(vlm_resp.get("winner", "A")).strip().upper()[:1]
    chosen = next((item for item in labeled if item[0] == winner_letter), labeled[0])

    verdict_raw = str(vlm_resp.get("verdict", "PASS")).strip().upper()
    score = int(max(0, min(100, int(vlm_resp.get("score", 80)))))
    reason = str(vlm_resp.get("reason", f"优选 {chosen[2]}")).strip()
    defects = [str(d) for d in (vlm_resp.get("defects") or []) if str(d).strip()]
    if "PASS" in verdict_raw:
        verdict = "PASS"
    elif "MANUAL" in verdict_raw or "FAIL" in verdict_raw:
        verdict = "NEEDS_MANUAL"
    elif "WARN" in verdict_raw:
        verdict = "WARN"
    else:
        verdict = "PASS" if (score >= 85 and not defects) else ("WARN" if score >= 70 else "NEEDS_MANUAL")

    return AutoCutoutResult(
        mode="vlm-select",
        mask=chosen[3],
        verdict=verdict,
        score=score,
        reason=reason,
        selected_scheme=chosen[1],
        provider="Qwen3-VL-8B+BiRefNet",
        rounds=1,
        defects=defects,
        details={
            "winnerLetter": chosen[0],
            "winnerLabel": chosen[2],
            "candidatesEvaluated": [
                {"letter": item[0], "scheme": item[1], "label": item[2], "coverage": round(_mask_coverage(item[3]), 4)}
                for item in labeled
            ],
        },
        elapsed_ms=int((time.monotonic() - t0) * 1000),
    )


def run_vlm_sam2_loop(
    source: Image.Image,
    vlm_config: VlmConfig,
    sam2: Sam2Runner,
    birefnet: BiRefNetRunner | None = None,
    max_rounds: int = 2,
    precomputed_birefnet: dict[str, Image.Image] | None = None,
) -> AutoCutoutResult:
    """Scheme 2+3: Qwen3-VL-8B grounding -> SAM 2.1 CUDA -> BiRefNet edge fusion -> VLM self-correction loop."""
    t0 = time.monotonic()
    w, h = source.size

    # Stage 1: VLM Grounding on coordinate-gridded source image
    gridded = _render_gridded_source(source, (232, 256))
    ground_sys = (
        "你是高精度视觉定位专家。图像周围标有 0 到 1000 的归一化坐标刻度（左到右 x=0..1000，上到下 y=0..1000）。"
        "请定位画面中的主要前景角色/生物/物体（包含头部、发丝、角、翅膀、武器、披风），不要包含纯背景。"
        "你必须只输出严格 JSON。"
    )
    ground_user = (
        "分析图像并输出前景分割提示，坐标一律使用 0..1000 整数：\n"
        '- "subject_type": "portrait"（人形/英雄头像）或 "creature"（怪兽/动物/带翅膀武器生物）或 "object"（纯物品/建筑）\n'
        '- "subject_desc": 简短中文主体名称（如"持矛枪兵"、"狮鹫"）\n'
        '- "bbox_2d": [x1, y1, x2, y2] 紧凑完整包住主体的矩形框\n'
        '- "positive_points": 3个必属前景的点 [[x,y], ...]（1个中心 + 2个容易漏抠的部位如武器/头部/翅膀）\n'
        '- "negative_points": 3个必属背景的点 [[x,y], ...]（避开前景，落在背景角落/空隙）\n'
        "只返回 JSON。"
    )
    ground = vlm_chat_json(vlm_config, ground_sys, ground_user, gridded, max_tokens=360)

    subject_type = str(ground.get("subject_type", "creature")).strip().lower()
    subject_desc = str(ground.get("subject_desc", "前景主体")).strip()
    bbox = _norm_to_px_box(ground.get("bbox_2d"), w, h)
    if bbox is None:
        bbox = [w * 0.06, h * 0.05, w * 0.94, h * 0.99]

    pos_pts = [
        p for p in (_norm_to_px_point(pt, w, h) for pt in (ground.get("positive_points") or []))
        if p is not None
    ]
    neg_pts = [
        p for p in (_norm_to_px_point(pt, w, h) for pt in (ground.get("negative_points") or []))
        if p is not None
    ]
    if not pos_pts:
        pos_pts = [[(bbox[0] + bbox[2]) * 0.5, (bbox[1] + bbox[3]) * 0.5]]

    # Build a strong BiRefNet-Union reference mask when available so VLM+SAM2 never loses body recall.
    birefnet_ref: Image.Image | None = None
    m_p = precomputed_birefnet.get("portrait") if precomputed_birefnet else (birefnet.predict(source, "portrait") if birefnet else None)
    m_g = precomputed_birefnet.get("general") if precomputed_birefnet else (birefnet.predict(source, "general") if birefnet else None)
    if m_p is not None and m_g is not None:
        birefnet_ref = _max_combine(m_p, m_g)
    else:
        birefnet_ref = m_g or m_p

    best_mask: Image.Image | None = None
    best_score = -1
    best_verdict = "NEEDS_MANUAL"
    best_reason = ""
    best_defects: list[str] = []
    best_iou = 0.0
    rounds_run = 0
    round_logs: list[dict[str, Any]] = []

    audit_sys = (
        "你是游戏美术抠图质检与修补专家。图1是带0-1000坐标刻度的原图，图2是当前透明抠图效果，图3是原图叠青绿色轮廓线。"
        "你必须严格检查是否有主体漏抠（切掉头/角/武器/翅膀/发丝）或大片背景残留，并只输出严格 JSON。"
    )

    for round_idx in range(1, max(1, max_rounds) + 1):
        rounds_run = round_idx
        sam_mask, sam_iou = sam2.predict(
            source,
            bbox=bbox,
            positive_points=pos_pts,
            negative_points=neg_pts,
            prefer_whole_object=True,
        )
        # Anchor on BiRefNet-Union when healthy (>=15% cov) and use SAM 2.1 to rescue collapsed BiRefNet
        # frames (like dark creatures) or add missing semantic parts without shrinking the body.
        if birefnet_ref is not None:
            bi_cov = _mask_coverage(birefnet_ref)
            sam_cov = _mask_coverage(sam_mask)
            if bi_cov < 0.15 and sam_cov >= 0.15:
                candidate_mask = sam_mask
            elif sam_cov < bi_cov * 0.65:
                # SAM 2.1 only grabbed a sub-part (e.g. head/helmet); preserve BiRefNet-Union body + SAM2 union.
                candidate_mask = _max_combine(birefnet_ref, sam_mask)
            else:
                candidate_mask = _fuse_sam2_with_birefnet(sam_mask, birefnet_ref)
        else:
            candidate_mask = sam_mask
        cov = _mask_coverage(candidate_mask)

        audit_sheet = _compose_audit_sheet(source, candidate_mask, round_idx)
        audit_user = (
            f"当前第 {round_idx} 轮抠图（主体：{subject_desc}，前景占比：{cov*100:.1f}%）。请检查图2和图3：\n"
            '- 如果主体完整且背景干净，输出 "verdict": "PASS"\n'
            '- 如果存在漏抠部位或残留背景，输出 "verdict": "FIX"（若难以自动修补则输出 "NEEDS_MANUAL"），\n'
            '  并结合图1的0..1000刻度给出局部修正点：\n'
            '  "add_positive_points": [[x,y], ...]（点在被切掉/漏抠的主体区域，最多3个，没有则[]）\n'
            '  "add_negative_points": [[x,y], ...]（点在残留背景区域，最多3个，没有则[]）\n'
            '  "refined_bbox_2d": 若原框太小可给扩展后的 [x1,y1,x2,y2]，否则 null\n'
            "输出严格 JSON：\n"
            '{"verdict": "PASS或FIX或NEEDS_MANUAL", "score": 0到100整数, '
            '"defects": ["缺陷描述"], "reason": "简短中文总结(不超过45字)", '
            '"add_positive_points": [], "add_negative_points": [], "refined_bbox_2d": null}'
        )
        audit = vlm_chat_json(vlm_config, audit_sys, audit_user, audit_sheet, max_tokens=360)
        verdict_raw = str(audit.get("verdict", "PASS")).strip().upper()
        score = int(max(0, min(100, int(audit.get("score", 80)))))
        reason = str(audit.get("reason", "")).strip() or f"{subject_desc} 第 {round_idx} 轮完成"
        defects = [str(d) for d in (audit.get("defects") or []) if str(d).strip()]

        round_logs.append({
            "round": round_idx,
            "sam2Iou": round(sam_iou, 4),
            "coverage": round(cov, 4),
            "verdict": verdict_raw,
            "score": score,
            "reason": reason,
            "defects": defects,
        })

        if score > best_score or best_mask is None:
            best_mask = candidate_mask
            best_score = score
            best_verdict = "PASS" if verdict_raw == "PASS" else ("WARN" if score >= 75 else "NEEDS_MANUAL")
            best_reason = reason
            best_defects = defects
            best_iou = sam_iou

        if verdict_raw == "PASS" or round_idx >= max_rounds:
            break

        # Apply VLM self-correction feedback for next SAM 2.1 round
        added_pos = [
            p for p in (_norm_to_px_point(pt, w, h) for pt in (audit.get("add_positive_points") or []))
            if p is not None
        ]
        added_neg = [
            p for p in (_norm_to_px_point(pt, w, h) for pt in (audit.get("add_negative_points") or []))
            if p is not None
        ]
        refined_box = _norm_to_px_box(audit.get("refined_bbox_2d"), w, h)
        if not added_pos and not added_neg and refined_box is None:
            break
        pos_pts.extend(added_pos[:3])
        neg_pts.extend(added_neg[:3])
        if refined_box is not None:
            bbox = [
                min(bbox[0], refined_box[0]),
                min(bbox[1], refined_box[1]),
                max(bbox[2], refined_box[2]),
                max(bbox[3], refined_box[3]),
            ]

    assert best_mask is not None
    provider = f"Qwen3-VL-8B+SAM2.1({sam2.device.upper()})"
    if birefnet_ref is not None:
        provider += "+BiRefNet"

    return AutoCutoutResult(
        mode="vlm-sam2",
        mask=best_mask,
        verdict=best_verdict,
        score=best_score,
        reason=best_reason,
        selected_scheme="vlm-sam2",
        provider=provider,
        rounds=rounds_run,
        defects=best_defects,
        details={
            "subjectType": subject_type,
            "subjectDesc": subject_desc,
            "sam2Iou": round(best_iou, 4),
            "bbox": [round(v, 1) for v in bbox],
            "positivePoints": [[round(x, 1), round(y, 1)] for x, y in pos_pts],
            "negativePoints": [[round(x, 1), round(y, 1)] for x, y in neg_pts],
            "roundLogs": round_logs,
        },
        elapsed_ms=int((time.monotonic() - t0) * 1000),
    )

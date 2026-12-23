"""Layer 4: Category-weighted scoring, hard veto gating, and improvement/degradation summary."""

from __future__ import annotations

from typing import Any


def _clamp(value: float, lo: float = 0.0, hi: float = 100.0) -> float:
    return max(lo, min(hi, value))


def _score_candidate(
    metrics: dict[str, Any],
    cat_cfg: dict[str, Any],
    vlm_cand: dict[str, Any] | None,
    vlm_thresholds: dict[str, Any],
    eval_mode: str,
) -> dict[str, Any]:
    th = cat_cfg["thresholds"]
    w = cat_cfg["weights"]

    veto_reasons: list[str] = []
    warn_reasons: list[str] = []
    improvements: list[str] = []
    degradations: list[str] = []

    def check_upper(val: float | None, warn_key: str, veto_key: str, label: str, unit: str = "") -> None:
        if val is None or warn_key not in th or veto_key not in th:
            return
        if val >= th[veto_key]:
            veto_reasons.append(f"{label}超红线 ({val}{unit} >= {th[veto_key]}{unit})")
            degradations.append(f"{label}严重异常 ({val}{unit})")
        elif val >= th[warn_key]:
            warn_reasons.append(f"{label}偏高 ({val}{unit} >= {th[warn_key]}{unit})")
            degradations.append(f"{label}偏高 ({val}{unit})")

    def check_lower(val: float | None, warn_key: str, veto_key: str, label: str) -> None:
        if val is None or warn_key not in th or veto_key not in th:
            return
        if val <= th[veto_key]:
            veto_reasons.append(f"{label}过低 ({val} <= {th[veto_key]})")
            degradations.append(f"{label}严重不足 ({val})")
        elif val <= th[warn_key]:
            warn_reasons.append(f"{label}偏低 ({val} <= {th[warn_key]})")
            degradations.append(f"{label}略低 ({val})")

    # --- 1. Sub-dimension scores (0..100) ---
    de_p95 = float(metrics.get("lab_delta_e_p95", 0.0))
    psnr = float(metrics.get("backproj_psnr", 35.0))
    fidelity_score = _clamp(100.0 - de_p95 * 2.4 + (psnr - 28.0) * 1.1)

    gmsd = float(metrics.get("backproj_gmsd", 0.0))
    ssim = float(metrics.get("backproj_ssim", 1.0))
    structure_score = _clamp(ssim * 70.0 + (1.0 - min(1.0, gmsd / 0.25)) * 30.0)
    if "backproj_dists" in metrics:
        dists_score = _clamp((1.0 - metrics["backproj_dists"] * 2.5) * 100.0)
        structure_score = 0.55 * structure_score + 0.45 * dists_score

    detail_gain = float(metrics.get("detail_gain", 1.0))
    # Empirically, clean 4x upscaling of low-res pixel art yields detail_gain ~ 2.0..6.5 vs bicubic.
    if detail_gain < 1.0:
        detail_score = _clamp(detail_gain * 55.0)
    elif detail_gain <= 6.5:
        detail_score = _clamp(55.0 + (detail_gain - 1.0) * (45.0 / 5.5))
    else:
        detail_score = _clamp(100.0 - (detail_gain - 6.5) * 4.0)
    if "nr_topiq" in metrics:
        # TOPIQ-NR roughly in [0, 1]
        detail_score = 0.50 * detail_score + 0.50 * _clamp(metrics["nr_topiq"] * 100.0)

    flat_noise = float(metrics.get("flat_noise_sigma", 0.0))
    ringing = float(metrics.get("ringing_overshoot", 0.0))
    cleanliness_score = _clamp(100.0 - max(0.0, flat_noise - 1.0) * 10.0 - ringing * 120.0)

    has_alpha = bool(metrics.get("has_alpha", False))
    alpha_iou = float(metrics.get("alpha_iou", 1.0))
    edge_dark = float(metrics.get("alpha_edge_darkening", 0.0))
    alpha_score = 100.0 if not has_alpha else _clamp(alpha_iou * 75.0 + 25.0 - edge_dark * 1.4)

    static_flicker = metrics.get("static_flicker")
    warped_flicker = metrics.get("warped_flicker")
    if static_flicker is not None:
        temporal_score = _clamp(100.0 - float(static_flicker) * 5.0 - float(warped_flicker or 0.0) * 2.0)
    else:
        temporal_score = 100.0

    fg_iou = float(metrics.get("mapping_fg_iou", 1.0))
    c_shift = float(metrics.get("mapping_centroid_shift", 0.0))
    hist_corr = float(metrics.get("mapping_hist_corr", 1.0))
    mapping_align_score = _clamp(fg_iou * 55.0 + max(0.0, hist_corr) * 30.0 + (1.0 - min(1.0, c_shift * 4.0)) * 15.0)

    # --- 2. Hard veto & warning checks ---
    # In 'mapping' mode the candidate intentionally comes from a clearer alternate source,
    # so strict pixel-aligned back-projection metrics (Lab dE, GMSD, orig-boundary alpha/ringing)
    # reflect intentional source replacement rather than defects; gate on coarse alignment + intrinsic quality instead.
    if eval_mode != "mapping":
        check_upper(de_p95, "lab_delta_e_p95_warn", "lab_delta_e_p95_veto", "Lab 色差 p95")
        check_upper(gmsd, "gmsd_warn", "gmsd_veto", "结构失真 GMSD")
        check_upper(ringing, "ringing_overshoot_warn", "ringing_overshoot_veto", "边缘振铃过冲")
        if has_alpha:
            check_upper(edge_dark, "alpha_edge_darkening_warn", "alpha_edge_darkening_veto", "透明边缘黑边")
            check_lower(alpha_iou, "alpha_iou_warn", "alpha_iou_veto", "透明轮廓 IoU")
        if metrics.get("face_detected"):
            check_upper(metrics.get("face_gmsd"), "face_gmsd_warn", "face_gmsd_veto", "人脸区结构畸变 GMSD")
            check_upper(metrics.get("face_delta_e_p95"), "face_delta_e_warn", "face_delta_e_veto", "人脸区色差 p95")
            check_upper(metrics.get("face_flat_noise_sigma"), "face_flat_noise_warn", "face_flat_noise_veto", "人脸区皮肤噪声 σ")
        if static_flicker is not None:
            check_upper(float(static_flicker), "static_flicker_warn", "static_flicker_veto", "动画静止区闪烁")
    else:
        check_lower(fg_iou, "mapping_fg_iou_warn", "mapping_fg_iou_veto", "映射轮廓重合度")
        check_upper(c_shift, "mapping_centroid_warn", "mapping_centroid_veto", "映射质心偏移")
        check_lower(hist_corr, "mapping_hist_corr_warn", "mapping_hist_corr_veto", "映射主色调相关性")
        if metrics.get("face_detected"):
            check_upper(metrics.get("face_flat_noise_sigma"), "face_flat_noise_warn", "face_flat_noise_veto", "人脸区皮肤噪声 σ")

    check_upper(flat_noise, "flat_noise_sigma_warn", "flat_noise_sigma_veto", "平坦区噪声 σ")
    if warped_flicker is not None:
        check_upper(float(warped_flicker), "warped_flicker_warn", "warped_flicker_veto", "动画光流对齐闪烁")

    if "tile_seam_ratio" in metrics:
        check_upper(metrics["tile_seam_ratio"], "tile_seam_ratio_warn", "tile_seam_ratio_veto", "平铺接缝跳变比", "x")

    # --- 3. Layer 3b VLM semantic redlines ---
    vlm_score_opt: float | None = None
    if vlm_cand:
        vlm_checks = [
            ("face_anomaly", "face_anomaly_warn", "face_anomaly_veto", "VLM 检出人脸/五官畸变"),
            ("material_hallucination", "material_hallucination_warn", "material_hallucination_veto", "VLM 检出材质语义错乱"),
            ("mapping_mismatch", "mapping_mismatch_warn", "mapping_mismatch_veto", "VLM 检出映射身份/姿态错位"),
            ("artifact_severity", "artifact_severity_warn", "artifact_severity_veto", "VLM 检出明显伪影"),
        ]
        for field, wk, vk, label in vlm_checks:
            if field == "mapping_mismatch" and eval_mode != "mapping":
                continue
            sev = vlm_cand.get(field)
            if sev is None and field == "artifact_severity":
                sev = vlm_cand.get("artifact")
            if sev is None:
                continue
            if sev >= vlm_thresholds[vk]:
                veto_reasons.append(f"{label} (等级 {sev}/3)")
                degradations.append(f"{label} ({sev}/3)")
            elif sev >= vlm_thresholds[wk]:
                warn_reasons.append(f"{label} (等级 {sev}/3)")
                degradations.append(f"{label} ({sev}/3)")

        vis_raw = vlm_cand.get("visual_score")
        if vis_raw is None:
            vis_raw = vlm_cand.get("score")
        if isinstance(vis_raw, (int, float)):
            vlm_score_opt = float(_clamp(float(vis_raw)))
        for p in vlm_cand.get("pros") or []:
            improvements.append(f"VLM: {p}")
        for c in vlm_cand.get("cons") or []:
            degradations.append(f"VLM: {c}")

    # --- 4. Positive improvement highlights ---
    if detail_gain >= 1.5 and flat_noise < th.get("flat_noise_sigma_warn", 4.0):
        improvements.append(f"有效细节清晰度提升 ({detail_gain:.2f}x) 且平坦区干净")
    elif detail_gain < 0.92:
        degradations.append(f"画面偏糊/涂抹 (细节增益仅 {detail_gain:.2f}x)")
    if de_p95 <= 8.0:
        improvements.append(f"色彩还原高度准确 (Lab ΔE p95={de_p95:.1f})")
    if gmsd <= 0.08 and ssim >= 0.92:
        improvements.append(f"结构轮廓保真极佳 (SSIM={ssim:.3f}, GMSD={gmsd:.3f})")
    if has_alpha and edge_dark <= 4.0 and alpha_iou >= 0.96:
        improvements.append("透明边界洁净无黑边")
    if static_flicker is not None and float(static_flicker) <= 2.5:
        improvements.append(f"动画静止区极稳 (flicker={static_flicker})")

    # --- 5. Weighted total with hard gating ---
    sub_scores = {
        "fidelity": round(fidelity_score, 1),
        "structure": round(structure_score, 1),
        "detail": round(detail_score, 1),
        "cleanliness": round(cleanliness_score, 1),
        "alpha": round(alpha_score, 1),
        "temporal": round(temporal_score, 1),
        "mapping_align": round(mapping_align_score, 1),
    }

    active_weights = dict(w)
    if not has_alpha:
        active_weights["alpha"] = 0.0
    if static_flicker is None:
        active_weights["temporal"] = 0.0
    if eval_mode != "mapping":
        active_weights["mapping_align"] = 0.0
    else:
        # In mapping mode, replace pixel-strict fidelity/structure/alpha with coarse mapping alignment
        # and emphasize intrinsic detail & cleanliness.
        active_weights["fidelity"] = 0.0
        active_weights["structure"] = 0.0
        active_weights["alpha"] = 0.0
        active_weights["detail"] = 0.35
        active_weights["cleanliness"] = 0.25
        active_weights["mapping_align"] = 0.30
        if static_flicker is not None:
            active_weights["temporal"] = 0.10

    w_sum = sum(active_weights.values()) or 1.0
    base_score = sum(sub_scores[k] * (active_weights[k] / w_sum) for k in sub_scores)
    if vlm_score_opt is not None:
        base_score = 0.65 * base_score + 0.35 * vlm_score_opt

    if veto_reasons:
        status = "VETO"
        final_score = min(35.0, base_score * 0.45)
    elif warn_reasons:
        status = "WARN"
        final_score = base_score * 0.85
    else:
        status = "PASS"
        final_score = base_score

    return {
        "status": status,
        "final_score": round(final_score, 1),
        "base_score": round(base_score, 1),
        "sub_scores": sub_scores,
        "veto_reasons": veto_reasons,
        "warn_reasons": warn_reasons,
        "improvements": improvements,
        "degradations": degradations,
    }


def evaluate_item(
    category: str,
    candidate_metrics: dict[str, dict[str, Any]],
    standards: dict[str, Any],
    eval_mode: str = "multi-model",
    vlm_result: dict[str, Any] | None = None,
) -> dict[str, Any]:
    """Score all candidates for one asset item, pick recommended winner, and compute spread."""
    categories = standards["categories"]
    cat_cfg = categories.get(category) or categories["sprite_static"]
    vlm_th = standards["vlm_veto_thresholds"]
    vlm_cands = (vlm_result or {}).get("candidates") or {}

    scored: dict[str, dict[str, Any]] = {}
    for name, m in candidate_metrics.items():
        scored[name] = _score_candidate(
            metrics=m,
            cat_cfg=cat_cfg,
            vlm_cand=vlm_cands.get(name),
            vlm_thresholds=vlm_th,
            eval_mode=eval_mode,
        )

    # Rank: PASS > WARN > VETO, then highest final_score.
    rank_prio = {"PASS": 2, "WARN": 1, "VETO": 0}
    ordered = sorted(
        scored.items(),
        key=lambda kv: (rank_prio[kv[1]["status"]], kv[1]["final_score"]),
        reverse=True,
    )
    scores_list = [v["final_score"] for _, v in ordered]
    score_spread = round(max(scores_list) - min(scores_list), 1) if len(scores_list) >= 2 else 0.0

    best_name, best_eval = ordered[0]
    if best_eval["status"] == "VETO":
        auto_winner = "none_acceptable"
    elif len(ordered) >= 2 and ordered[0][1]["status"] == ordered[1][1]["status"] and (ordered[0][1]["final_score"] - ordered[1][1]["final_score"]) < 2.0:
        auto_winner = "tie"
    else:
        auto_winner = best_name

    # Risk score helps rank items for human or VLM triage.
    any_veto = any(v["status"] == "VETO" for v in scored.values())
    any_warn = any(v["status"] == "WARN" for v in scored.values())
    risk_score = (100.0 if any_veto else 0.0) + (40.0 if any_warn else 0.0) + score_spread
    if category == "portrait":
        risk_score += 20.0

    return {
        "category": category,
        "category_label": cat_cfg["label"],
        "candidates": scored,
        "ranking": [name for name, _ in ordered],
        "auto_winner": auto_winner,
        "score_spread": score_spread,
        "risk_score": round(risk_score, 1),
        "any_veto": any_veto,
        "any_warn": any_warn,
        "vlm_summary": (vlm_result or {}).get("summary", ""),
    }


def aggregate_summary(items: list[dict[str, Any]], candidate_names: list[str]) -> dict[str, Any]:
    """Aggregate per-candidate pass/warn/veto rates, wins, and category breakdowns."""
    per_cand: dict[str, dict[str, Any]] = {}
    for name in candidate_names:
        scores = []
        pass_cnt = warn_cnt = veto_cnt = win_cnt = 0
        for item in items:
            ev = item["evaluation"]
            ce = ev["candidates"].get(name)
            if not ce:
                continue
            scores.append(ce["final_score"])
            if ce["status"] == "PASS":
                pass_cnt += 1
            elif ce["status"] == "WARN":
                warn_cnt += 1
            else:
                veto_cnt += 1
            if ev["auto_winner"] == name:
                win_cnt += 1
        n = len(scores)
        per_cand[name] = {
            "count": n,
            "avg_score": round(sum(scores) / n, 1) if n else 0.0,
            "pass_count": pass_cnt,
            "warn_count": warn_cnt,
            "veto_count": veto_cnt,
            "win_count": win_cnt,
            "pass_rate_pct": round(pass_cnt / n * 100.0, 1) if n else 0.0,
        }

    cat_counts: dict[str, int] = {}
    veto_items = 0
    warn_items = 0
    for item in items:
        cat = item["evaluation"]["category"]
        cat_counts[cat] = cat_counts.get(cat, 0) + 1
        if item["evaluation"]["any_veto"]:
            veto_items += 1
        elif item["evaluation"]["any_warn"]:
            warn_items += 1

    return {
        "total_items": len(items),
        "veto_items": veto_items,
        "warn_items": warn_items,
        "clean_items": len(items) - veto_items - warn_items,
        "category_counts": cat_counts,
        "candidates": per_cand,
    }

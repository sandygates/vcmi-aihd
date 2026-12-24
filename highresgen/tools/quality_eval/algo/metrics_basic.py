"""Layer 1: Fast CPU-only pixel, color, structure, noise, alpha, mapping, and temporal metrics."""

from __future__ import annotations

import math
from typing import Any

import cv2
import numpy as np
from PIL import Image


def _to_rgba_f32(image: Image.Image) -> np.ndarray:
    return np.asarray(image.convert("RGBA"), dtype=np.float32)


def _rgb_to_lab(rgb_f32: np.ndarray) -> np.ndarray:
    """Convert RGB float32 [0..255] to CIE Lab (L in [0..100], a/b in [-128..127])."""
    rgb_u8 = np.clip(np.round(rgb_f32), 0, 255).astype(np.uint8)
    lab_u8 = cv2.cvtColor(rgb_u8, cv2.COLOR_RGB2LAB).astype(np.float32)
    lab = np.empty_like(lab_u8)
    lab[:, :, 0] = lab_u8[:, :, 0] * (100.0 / 255.0)
    lab[:, :, 1] = lab_u8[:, :, 1] - 128.0
    lab[:, :, 2] = lab_u8[:, :, 2] - 128.0
    return lab


def _rgb_to_luma(rgb_f32: np.ndarray) -> np.ndarray:
    return 0.2126 * rgb_f32[:, :, 0] + 0.7152 * rgb_f32[:, :, 1] + 0.0722 * rgb_f32[:, :, 2]


def _masked_ssim(pred_luma: np.ndarray, ref_luma: np.ndarray, mask: np.ndarray) -> float:
    h, w = ref_luma.shape
    if h < 5 or w < 5 or not np.any(mask):
        return 1.0
    ksize = min(7, h if h % 2 == 1 else h - 1, w if w % 2 == 1 else w - 1)
    ksize = max(3, ksize)
    sigma = 1.5
    ux = cv2.GaussianBlur(pred_luma, (ksize, ksize), sigma, borderType=cv2.BORDER_REFLECT)
    uy = cv2.GaussianBlur(ref_luma, (ksize, ksize), sigma, borderType=cv2.BORDER_REFLECT)
    vx = cv2.GaussianBlur(pred_luma * pred_luma, (ksize, ksize), sigma, borderType=cv2.BORDER_REFLECT) - ux * ux
    vy = cv2.GaussianBlur(ref_luma * ref_luma, (ksize, ksize), sigma, borderType=cv2.BORDER_REFLECT) - uy * uy
    cov = cv2.GaussianBlur(pred_luma * ref_luma, (ksize, ksize), sigma, borderType=cv2.BORDER_REFLECT) - ux * uy
    c1 = (0.01 * 255.0) ** 2
    c2 = (0.03 * 255.0) ** 2
    smap = ((2.0 * ux * uy + c1) * (2.0 * cov + c2)) / (
        (ux * ux + uy * uy + c1) * (np.maximum(vx, 0.0) + np.maximum(vy, 0.0) + c2) + 1e-8
    )
    return float(np.clip(np.mean(smap[mask]), -1.0, 1.0))


def _masked_gmsd(pred_luma: np.ndarray, ref_luma: np.ndarray, mask: np.ndarray) -> float:
    """Gradient Magnitude Similarity Deviation (lower is better; sensitive to structural warping)."""
    if ref_luma.shape[0] < 3 or ref_luma.shape[1] < 3 or not np.any(mask):
        return 0.0
    kx = np.array([[1, 0, -1], [1, 0, -1], [1, 0, -1]], dtype=np.float32) / 3.0
    ky = kx.T
    gp_x = cv2.filter2D(pred_luma, cv2.CV_32F, kx)
    gp_y = cv2.filter2D(pred_luma, cv2.CV_32F, ky)
    gr_x = cv2.filter2D(ref_luma, cv2.CV_32F, kx)
    gr_y = cv2.filter2D(ref_luma, cv2.CV_32F, ky)
    mp = np.sqrt(gp_x * gp_x + gp_y * gp_y + 1e-6)
    mr = np.sqrt(gr_x * gr_x + gr_y * gr_y + 1e-6)
    c = 170.0
    gms = (2.0 * mp * mr + c) / (mp * mp + mr * mr + c)
    vals = gms[mask]
    return float(np.std(vals)) if vals.size else 0.0


def _resize_rgba_premultiplied(rgba_f32: np.ndarray, size: tuple[int, int], interp: int) -> np.ndarray:
    """Resize RGBA using premultiplied RGB so transparent (0,0,0,0) pixels do not bleed dark halos."""
    if float(rgba_f32[:, :, 3].min()) >= 250.0:
        return cv2.resize(rgba_f32, size, interpolation=interp)
    alpha = np.clip(rgba_f32[:, :, 3:4] / 255.0, 0.0, 1.0)
    premul = np.empty_like(rgba_f32)
    premul[:, :, :3] = rgba_f32[:, :, :3] * alpha
    premul[:, :, 3:4] = rgba_f32[:, :, 3:4]
    resized = cv2.resize(premul, size, interpolation=interp)
    out = np.empty_like(resized)
    a_out = np.clip(resized[:, :, 3:4], 0.0, 255.0)
    a_norm = np.maximum(a_out / 255.0, 1e-4)
    out[:, :, :3] = np.where(a_out > 1.0, np.clip(resized[:, :, :3] / a_norm, 0.0, 255.0), 0.0)
    out[:, :, 3:4] = a_out
    return out


def _detail_noise_ringing(
    orig_rgba: np.ndarray,
    cand_rgba: np.ndarray,
) -> dict[str, float]:
    """Separate valid high-frequency detail gain from flat-region noise and edge ringing."""
    ch, cw = cand_rgba.shape[:2]
    oh, ow = orig_rgba.shape[:2]

    # Crop transparent sprites to their tight foreground bbox so empty padding does not waste CPU/RAM.
    if float(cand_rgba[:, :, 3].min()) < 200.0:
        fg_c = cand_rgba[:, :, 3] > 16
        if not np.any(fg_c):
            return {
                "sharpness_laplacian": 0.0,
                "detail_gain": 1.0,
                "texture_detail_gain": 1.0,
                "hf_texture_gain": 1.0,
                "has_texture_zone": False,
                "flat_noise_sigma": 0.0,
                "ringing_overshoot": 0.0,
            }
        ys, xs = np.nonzero(fg_c)
        sx = cw / max(1.0, float(ow))
        sy = ch / max(1.0, float(oh))
        ox0 = max(0, int(xs.min() / sx) - 2)
        oy0 = max(0, int(ys.min() / sy) - 2)
        ox1 = min(ow, int(math.ceil((xs.max() + 1) / sx)) + 2)
        oy1 = min(oh, int(math.ceil((ys.max() + 1) / sy)) + 2)
        cx0 = max(0, int(round(ox0 * sx)))
        cy0 = max(0, int(round(oy0 * sy)))
        cx1 = min(cw, int(round(ox1 * sx)))
        cy1 = min(ch, int(round(oy1 * sy)))
        if (ox1 - ox0) >= 4 and (oy1 - oy0) >= 4 and (cx1 - cx0) >= 8 and (cy1 - cy0) >= 8:
            orig_rgba = orig_rgba[oy0:oy1, ox0:ox1]
            cand_rgba = cand_rgba[cy0:cy1, cx0:cx1]
            ch, cw = cand_rgba.shape[:2]

    orig_bicubic = _resize_rgba_premultiplied(orig_rgba, (cw, ch), cv2.INTER_CUBIC)
    orig_luma = _rgb_to_luma(orig_bicubic[:, :, :3])
    cand_luma = _rgb_to_luma(cand_rgba[:, :, :3])
    mask = (cand_rgba[:, :, 3] > 200) & (orig_bicubic[:, :, 3] > 200)
    if np.count_nonzero(mask) < 16:
        return {
            "sharpness_laplacian": 0.0,
            "detail_gain": 1.0,
            "texture_detail_gain": 1.0,
            "hf_texture_gain": 1.0,
            "has_texture_zone": False,
            "flat_noise_sigma": 0.0,
            "ringing_overshoot": 0.0,
        }

    # Erode mask by 2px so alpha borders do not pollute interior texture statistics.
    mask_u8 = mask.astype(np.uint8)
    interior = cv2.erode(mask_u8, np.ones((5, 5), dtype=np.uint8), iterations=1) > 0
    if np.count_nonzero(interior) < 16:
        interior = mask

    gx = cv2.Sobel(orig_luma, cv2.CV_32F, 1, 0, ksize=3)
    gy = cv2.Sobel(orig_luma, cv2.CV_32F, 0, 1, ksize=3)
    orig_grad = np.sqrt(gx * gx + gy * gy)

    cand_lap = np.abs(cv2.Laplacian(cand_luma, cv2.CV_32F, ksize=3))
    orig_lap = np.abs(cv2.Laplacian(orig_luma, cv2.CV_32F, ksize=3))
    sharpness_laplacian = float(np.mean(cand_lap[interior]))

    # Partition interior into true flat zone, mid-frequency texture zone, and strong edge zone.
    # Cap flat_thresh at 14.0 so heavily textured sprites (e.g. stone walls) are never misclassified as flat.
    grad_vals = orig_grad[interior]
    flat_thresh = min(14.0, max(8.0, float(np.percentile(grad_vals, 35))))
    median_grad = float(np.percentile(grad_vals, 50))
    edge_thresh = max(20.0, float(np.percentile(grad_vals, 75)))
    flat_zone = interior & (orig_grad <= flat_thresh)
    edge_zone = interior & (orig_grad >= edge_thresh)
    texture_zone = interior & (~flat_zone) & (~edge_zone)

    if np.count_nonzero(edge_zone) >= 16:
        base_edge_lap = float(np.mean(orig_lap[edge_zone]))
        cand_edge_lap = float(np.mean(cand_lap[edge_zone]))
        detail_gain = cand_edge_lap / max(1.0, base_edge_lap)
    else:
        detail_gain = sharpness_laplacian / max(1.0, float(np.mean(orig_lap[interior])))

    # Measure 4x fine micro-detail reconstruction inside genuinely textured surfaces (grass, stone, wood, armor).
    # Require median interior gradient >= 6.0 and >= 18% texture coverage so pure flat-color vector/UI shapes
    # (whose only mid-gradient pixels are the 2px bicubic blur shoulder around their outline) are excluded.
    interior_count = int(np.count_nonzero(interior))
    tex_count = int(np.count_nonzero(texture_zone))
    has_texture_zone = False
    texture_detail_gain = detail_gain
    hf_texture_gain = 1.0
    if median_grad >= 6.0 and tex_count >= max(48, int(0.18 * interior_count)):
        orig_hf = np.abs(orig_luma - cv2.GaussianBlur(orig_luma, (0, 0), 1.8))
        base_hf = float(np.mean(orig_hf[texture_zone]))
        if base_hf >= 0.5:
            has_texture_zone = True
            base_tex_lap = float(np.mean(orig_lap[texture_zone]))
            cand_tex_lap = float(np.mean(cand_lap[texture_zone]))
            texture_detail_gain = cand_tex_lap / max(1.0, base_tex_lap)

            cand_hf = np.abs(cand_luma - cv2.GaussianBlur(cand_luma, (0, 0), 1.8))
            hf_texture_gain = float(np.mean(cand_hf[texture_zone])) / max(0.5, base_hf)

    # Robust noise std (Donoho-Johnstone on 3x3 Laplacian) inside genuinely flat zones:
    # separates ugly high-frequency grain/noise from smooth micro-texture or valid edges.
    if np.count_nonzero(flat_zone) >= 24:
        lap_kernel = np.array([[1, -2, 1], [-2, 4, -2], [1, -2, 1]], dtype=np.float32)
        imm_noise = np.abs(cv2.filter2D(cand_luma, cv2.CV_32F, lap_kernel))
        sigma_factor = math.sqrt(math.pi / 2.0) / 6.0
        flat_noise_sigma = float(np.median(imm_noise[flat_zone]) * sigma_factor)
    else:
        flat_noise_sigma = 0.0

    # Ringing / overshoot near strong edges: compare cand pixel against local min/max of bicubic orig.
    if np.count_nonzero(edge_zone) >= 16:
        kernel = np.ones((5, 5), dtype=np.uint8)
        band = (cv2.dilate(edge_zone.astype(np.uint8), kernel, iterations=1) > 0) & interior
        local_max = cv2.dilate(orig_luma, kernel, iterations=1)
        local_min = cv2.erode(orig_luma, kernel, iterations=1)
        over = np.maximum(0.0, cand_luma - local_max - 4.0)
        under = np.maximum(0.0, local_min - cand_luma - 4.0)
        overshoot = (over + under)[band]
        ringing_overshoot = float(np.mean(overshoot > 10.0)) if overshoot.size else 0.0
    else:
        ringing_overshoot = 0.0

    return {
        "sharpness_laplacian": round(sharpness_laplacian, 2),
        "detail_gain": round(detail_gain, 3),
        "texture_detail_gain": round(texture_detail_gain, 3),
        "hf_texture_gain": round(hf_texture_gain, 3),
        "has_texture_zone": has_texture_zone,
        "flat_noise_sigma": round(flat_noise_sigma, 2),
        "ringing_overshoot": round(ringing_overshoot, 4),
    }


def _alpha_metrics(orig_rgba: np.ndarray, cand_down_rgba: np.ndarray) -> dict[str, float]:
    has_alpha = bool(np.any(orig_rgba[:, :, 3] < 250))
    if not has_alpha:
        return {
            "has_alpha": False,
            "alpha_iou": 1.0,
            "alpha_edge_darkening": 0.0,
            "alpha_edge_brightening": 0.0,
        }
    orig_fg = orig_rgba[:, :, 3] > 128
    cand_fg = cand_down_rgba[:, :, 3] > 128
    union = np.count_nonzero(orig_fg | cand_fg)
    inter = np.count_nonzero(orig_fg & cand_fg)
    alpha_iou = float(inter / union) if union > 0 else 1.0

    opaque = orig_rgba[:, :, 3] > 200
    trans = orig_rgba[:, :, 3] < 16
    dil = cv2.dilate(trans.astype(np.uint8), np.ones((3, 3), dtype=np.uint8), iterations=1) > 0
    boundary = opaque & dil
    if np.any(boundary):
        luma_o = _rgb_to_luma(orig_rgba[:, :, :3])[boundary]
        luma_c = _rgb_to_luma(cand_down_rgba[:, :, :3])[boundary]
        darkening = float(np.mean(np.maximum(0.0, luma_o - luma_c)))
        brightening = float(np.mean(np.maximum(0.0, luma_c - luma_o)))
    else:
        darkening = 0.0
        brightening = 0.0

    return {
        "has_alpha": True,
        "alpha_iou": round(alpha_iou, 4),
        "alpha_edge_darkening": round(darkening, 2),
        "alpha_edge_brightening": round(brightening, 2),
    }


def _mapping_alignment_metrics(orig_rgba: np.ndarray, cand_down_rgba: np.ndarray) -> dict[str, float]:
    """Measure silhouette, centroid, and color palette alignment (critical for mapped replacement)."""
    h, w = orig_rgba.shape[:2]
    has_alpha = bool(np.any(orig_rgba[:, :, 3] < 250))
    if has_alpha:
        m_o = orig_rgba[:, :, 3] > 64
        m_c = cand_down_rgba[:, :, 3] > 64
    else:
        m_o = np.ones((h, w), dtype=bool)
        m_c = np.ones((h, w), dtype=bool)

    union = np.count_nonzero(m_o | m_c)
    fg_iou = float(np.count_nonzero(m_o & m_c) / union) if union > 0 else 1.0

    def centroid(m: np.ndarray) -> tuple[float, float]:
        ys, xs = np.nonzero(m)
        if xs.size == 0:
            return (w / 2.0, h / 2.0)
        return (float(np.mean(xs)), float(np.mean(ys)))

    cx_o, cy_o = centroid(m_o)
    cx_c, cy_c = centroid(m_c)
    centroid_shift = math.hypot(cx_c - cx_o, cy_c - cy_o) / max(1.0, float(min(w, h)))

    # CIE Lab 3D-marginal histogram correlation over foreground.
    lab_o = _rgb_to_lab(orig_rgba[:, :, :3])
    lab_c = _rgb_to_lab(cand_down_rgba[:, :, :3])
    corrs = []
    ranges = [(0.0, 100.0), (-128.0, 127.0), (-128.0, 127.0)]
    for ch_idx, (lo, hi) in enumerate(ranges):
        vo = lab_o[:, :, ch_idx][m_o]
        vc = lab_c[:, :, ch_idx][m_c]
        if vo.size < 4 or vc.size < 4:
            continue
        ho, _ = np.histogram(vo, bins=24, range=(lo, hi), density=False)
        hc, _ = np.histogram(vc, bins=24, range=(lo, hi), density=False)
        ho = ho.astype(np.float32)
        hc = hc.astype(np.float32)
        ho /= max(1.0, float(ho.sum()))
        hc /= max(1.0, float(hc.sum()))
        corr = float(cv2.compareHist(ho, hc, cv2.HISTCMP_CORREL))
        if math.isfinite(corr):
            corrs.append(corr)
    hist_corr = float(np.mean(corrs)) if corrs else 1.0

    return {
        "mapping_fg_iou": round(fg_iou, 4),
        "mapping_centroid_shift": round(centroid_shift, 4),
        "mapping_hist_corr": round(hist_corr, 4),
    }


def _tile_seam_ratio(cand_rgba: np.ndarray) -> float:
    """Measure cross-border discontinuity when tiled cyclically (relevant to terrain/scene backgrounds)."""
    if np.any(cand_rgba[:, :, 3] < 250):
        return 1.0
    luma = _rgb_to_luma(cand_rgba[:, :, :3])
    h, w = luma.shape
    if h < 16 or w < 16:
        return 1.0
    seam_v = float(np.mean(np.abs(luma[:, 0] - luma[:, -1])))
    seam_h = float(np.mean(np.abs(luma[0, :] - luma[-1, :])))
    inner_v = float(np.mean(np.abs(np.diff(luma, axis=1))))
    inner_h = float(np.mean(np.abs(np.diff(luma, axis=0))))
    ratio_v = seam_v / max(1.0, inner_v)
    ratio_h = seam_h / max(1.0, inner_h)
    return round(max(ratio_v, ratio_h), 3)


def compute_basic_metrics(
    orig_im: Image.Image,
    cand_im: Image.Image,
    check_seam: bool = False,
) -> dict[str, Any]:
    """Compute Layer-1 evaluation metrics for a single original + upscaled candidate pair."""
    orig_rgba = _to_rgba_f32(orig_im)
    cand_rgba = _to_rgba_f32(cand_im)
    ow, oh = orig_im.size
    cand_down = _resize_rgba_premultiplied(cand_rgba, (ow, oh), cv2.INTER_AREA)

    mask_o = orig_rgba[:, :, 3] > 16
    if not np.any(mask_o):
        mask_o = np.ones((oh, ow), dtype=bool)

    diff_rgb = cand_down[mask_o, :3] - orig_rgba[mask_o, :3]
    mse = float(np.mean(diff_rgb * diff_rgb))
    mae = float(np.mean(np.abs(diff_rgb)))
    psnr = 99.0 if mse < 1e-6 else float(10.0 * math.log10((255.0 ** 2) / mse))

    lab_o = _rgb_to_lab(orig_rgba[:, :, :3])
    lab_c = _rgb_to_lab(cand_down[:, :, :3])
    delta_e = np.linalg.norm(lab_c - lab_o, axis=2)[mask_o]
    lab_de_mean = float(np.mean(delta_e))
    lab_de_p95 = float(np.percentile(delta_e, 95))

    luma_o = _rgb_to_luma(orig_rgba[:, :, :3])
    luma_c = _rgb_to_luma(cand_down[:, :, :3])
    ssim = _masked_ssim(luma_c, luma_o, mask_o)
    gmsd = _masked_gmsd(luma_c, luma_o, mask_o)

    dnr = _detail_noise_ringing(orig_rgba, cand_rgba)
    alpha_m = _alpha_metrics(orig_rgba, cand_down)
    map_m = _mapping_alignment_metrics(orig_rgba, cand_down)

    metrics: dict[str, Any] = {
        "orig_w": ow,
        "orig_h": oh,
        "cand_w": cand_im.width,
        "cand_h": cand_im.height,
        "scale_x": round(cand_im.width / max(1, ow), 2),
        "backproj_psnr": round(psnr, 2),
        "backproj_mae": round(mae, 2),
        "lab_delta_e_mean": round(lab_de_mean, 2),
        "lab_delta_e_p95": round(lab_de_p95, 2),
        "backproj_ssim": round(ssim, 4),
        "backproj_gmsd": round(gmsd, 4),
        **dnr,
        **alpha_m,
        **map_m,
    }
    if check_seam:
        metrics["tile_seam_ratio"] = _tile_seam_ratio(cand_rgba)
    return metrics


def compute_temporal_metrics(
    orig_frames: list[Image.Image],
    cand_frames: list[Image.Image],
) -> dict[str, float]:
    """Compute static-region flicker and optical-flow-warped motion-region flicker for animations."""
    n = min(len(orig_frames), len(cand_frames))
    if n < 2:
        return {"static_flicker": 0.0, "warped_flicker": 0.0, "frame_count": n}

    dis = cv2.DISOpticalFlow_create(cv2.DISOPTICAL_FLOW_PRESET_ULTRAFAST)
    static_vals: list[float] = []
    warped_vals: list[float] = []

    for i in range(n - 1):
        oa_u8 = np.asarray(orig_frames[i].convert("RGBA"), dtype=np.uint8)
        ob_u8 = np.asarray(orig_frames[i + 1].convert("RGBA"), dtype=np.uint8)
        ca_u8 = np.asarray(cand_frames[i].convert("RGBA"), dtype=np.uint8)
        cb_u8 = np.asarray(cand_frames[i + 1].convert("RGBA"), dtype=np.uint8)
        if ca_u8.shape != cb_u8.shape:
            continue

        ch, cw = ca_u8.shape[:2]
        oh, ow = oa_u8.shape[:2]

        # Crop to union foreground bbox in uint8 before float32 math to avoid wasting CPU/RAM on empty borders.
        union_fg_c = (ca_u8[:, :, 3] > 32) | (cb_u8[:, :, 3] > 32)
        if not np.any(union_fg_c):
            continue
        ys, xs = np.nonzero(union_fg_c)
        sx = cw / max(1.0, float(ow))
        sy = ch / max(1.0, float(oh))
        ox0 = max(0, int(xs.min() / sx) - 2)
        oy0 = max(0, int(ys.min() / sy) - 2)
        ox1 = min(ow, int(math.ceil((xs.max() + 1) / sx)) + 2)
        oy1 = min(oh, int(math.ceil((ys.max() + 1) / sy)) + 2)
        cx0 = max(0, int(round(ox0 * sx)))
        cy0 = max(0, int(round(oy0 * sy)))
        cx1 = min(cw, int(round(ox1 * sx)))
        cy1 = min(ch, int(round(oy1 * sy)))
        if (cx1 - cx0) < 4 or (cy1 - cy0) < 4 or (ox1 - ox0) < 2 or (oy1 - oy0) < 2:
            continue

        oa = oa_u8[oy0:oy1, ox0:ox1].astype(np.float32)
        ob = ob_u8[oy0:oy1, ox0:ox1].astype(np.float32)
        ca_c = ca_u8[cy0:cy1, cx0:cx1].astype(np.float32)
        cb_c = cb_u8[cy0:cy1, cx0:cx1].astype(np.float32)
        bh, bw = ca_c.shape[:2]

        vis_o = (oa[:, :, 3] > 160) & (ob[:, :, 3] > 160)
        static_o = vis_o & (np.max(np.abs(ob[:, :, :3] - oa[:, :, :3]), axis=2) < 2.0)
        static_c = cv2.resize(static_o.astype(np.uint8), (bw, bh), interpolation=cv2.INTER_NEAREST) > 0
        if np.any(static_c):
            static_vals.append(float(np.mean(np.abs(cb_c[static_c, :3] - ca_c[static_c, :3]))))

        # Optical-flow warped temporal error on foreground crop (capped at 512px max side).
        vis_c = (ca_c[:, :, 3] > 160) & (cb_c[:, :, 3] > 160)
        if np.count_nonzero(vis_c) >= 32 and bh >= 16 and bw >= 16:
            ca_f, cb_f = ca_c, cb_c
            fh, fw = bh, bw
            if max(bh, bw) > 512:
                fscale = 512.0 / max(bh, bw)
                fw, fh = max(16, int(round(bw * fscale))), max(16, int(round(bh * fscale)))
                ca_f = cv2.resize(ca_c, (fw, fh), interpolation=cv2.INTER_AREA)
                cb_f = cv2.resize(cb_c, (fw, fh), interpolation=cv2.INTER_AREA)
            ga = cv2.cvtColor(np.clip(ca_f[:, :, :3], 0, 255).astype(np.uint8), cv2.COLOR_RGB2GRAY)
            gb = cv2.cvtColor(np.clip(cb_f[:, :, :3], 0, 255).astype(np.uint8), cv2.COLOR_RGB2GRAY)
            flow = dis.calc(gb, ga, None)
            grid_x, grid_y = np.meshgrid(np.arange(fw, dtype=np.float32), np.arange(fh, dtype=np.float32))
            map_x = grid_x + flow[:, :, 0]
            map_y = grid_y + flow[:, :, 1]
            warped_a = cv2.remap(ca_f[:, :, :3], map_x, map_y, interpolation=cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE)
            warped_alpha = cv2.remap(ca_f[:, :, 3], map_x, map_y, interpolation=cv2.INTER_NEAREST, borderMode=cv2.BORDER_CONSTANT)
            valid = (ca_f[:, :, 3] > 160) & (cb_f[:, :, 3] > 160) & (warped_alpha > 160)
            if np.any(valid):
                warped_vals.append(float(np.mean(np.abs(cb_f[valid, :3] - warped_a[valid]))))

    return {
        "static_flicker": round(float(np.mean(static_vals)), 2) if static_vals else 0.0,
        "warped_flicker": round(float(np.mean(warped_vals)), 2) if warped_vals else 0.0,
        "frame_count": n,
    }

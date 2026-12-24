"""Full benchmark suite comparing cutout schemes against manual ground-truth masks."""

from __future__ import annotations

import argparse
import csv
import json
import os
import subprocess
import sys
import time
from concurrent.futures import ProcessPoolExecutor, as_completed
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

from .models import (
    BiRefNetRunner,
    ManagedLocalVlmServer,
    Sam2Runner,
    resolve_default_vlm_config,
)
from .pipeline import run_vlm_sam2_loop, run_vlm_select

ALL_SCHEMES = (
    ("birefnet-portrait", "BiRefNet 肖像"),
    ("birefnet-general", "BiRefNet 通用"),
    ("birefnet-union", "BiRefNet 联合"),
    ("projection", "投影抠图"),
    ("grabcut", "GrabCut"),
    ("vlm-select", "AI 智能优选"),
    ("vlm-sam2", "VLM+SAM2 闭环"),
)


def _birefnet_worker_chunk(
    variant: str,
    tasks: list[tuple[int, str, str]],
    build_root_str: str | None,
    threads_per_worker: int,
) -> list[tuple[int, int]]:
    os.environ["OMP_NUM_THREADS"] = str(threads_per_worker)
    from .models import _ensure_onnxruntime, find_birefnet_model

    build_root = Path(build_root_str) if build_root_str else None
    model_path = find_birefnet_model(variant, build_root)
    if model_path is None:
        raise FileNotFoundError(f"BiRefNet model not found for variant={variant}")

    ort = _ensure_onnxruntime()
    so = ort.SessionOptions()
    so.graph_optimization_level = ort.GraphOptimizationLevel.ORT_ENABLE_BASIC
    so.enable_cpu_mem_arena = False
    so.enable_mem_pattern = False
    so.intra_op_num_threads = threads_per_worker
    so.inter_op_num_threads = 1
    so.log_severity_level = 3
    sess = ort.InferenceSession(str(model_path), sess_options=so, providers=["CPUExecutionProvider"])
    inp_name = sess.get_inputs()[0].name
    mean = BiRefNetRunner.MEAN
    std = BiRefNetRunner.STD

    timings: list[tuple[int, int]] = []
    for frame, in_path, out_path in tasks:
        out_p = Path(out_path)
        if out_p.is_file():
            timings.append((frame, 0))
            continue
        t0 = time.monotonic()
        rgb = Image.open(in_path).convert("RGB")
        resized = rgb.resize((1024, 1024), Image.Resampling.BILINEAR)
        arr = np.asarray(resized, dtype=np.float32) / 255.0
        norm = (np.transpose(arr, (2, 0, 1)) - mean) / std
        tensor = np.expand_dims(norm, axis=0).astype(np.float32)
        logits = np.squeeze(sess.run(None, {inp_name: tensor})[0]).astype(np.float32)
        logits = np.where(np.isfinite(logits), logits, -60.0)
        logits = np.clip(logits, -60.0, 60.0)
        probs = 1.0 / (1.0 + np.exp(-logits))
        p_min, p_max = float(probs.min()), float(probs.max())
        if p_max - p_min > 1e-6:
            probs = (probs - p_min) / (p_max - p_min)
        mask_u8 = np.clip(np.rint(probs * 255.0), 0, 255).astype(np.uint8)
        mask_im = Image.fromarray(mask_u8, mode="L").resize(rgb.size, Image.Resampling.LANCZOS)
        out_p.parent.mkdir(parents=True, exist_ok=True)
        mask_im.save(out_p)
        timings.append((frame, int((time.monotonic() - t0) * 1000)))
    return timings


def run_birefnet_stage(
    frames: list[int],
    source_dir: Path,
    out_dir: Path,
    build_root: Path | None,
    workers: int,
) -> None:
    masks_dir = out_dir / "masks"
    timings_path = masks_dir / "birefnet_timings.json"
    timings: dict[str, dict[str, int]] = (
        json.loads(timings_path.read_text(encoding="utf-8")) if timings_path.is_file() else {}
    )
    threads_per_worker = max(2, min(8, (os.cpu_count() or 16) // max(1, workers)))

    for variant, scheme_id in (("portrait", "birefnet-portrait"), ("general", "birefnet-general")):
        scheme_dir = masks_dir / scheme_id
        scheme_dir.mkdir(parents=True, exist_ok=True)
        pending = [
            (f, str(source_dir / f"000_{f:05d}.PNG"), str(scheme_dir / f"0_{f}.PNG"))
            for f in frames
            if not (scheme_dir / f"0_{f}.PNG").is_file()
        ]
        if not pending:
            print(f"[{scheme_id}] All {len(frames)} frames already cached.", flush=True)
            continue

        t0 = time.monotonic()
        chunks: list[list[tuple[int, str, str]]] = [[] for _ in range(max(1, min(workers, len(pending))))]
        for i, item in enumerate(pending):
            chunks[i % len(chunks)].append(item)

        done_cnt = 0
        scheme_timings = timings.setdefault(scheme_id, {})
        with ProcessPoolExecutor(max_workers=len(chunks)) as pool:
            futs = [
                pool.submit(_birefnet_worker_chunk, variant, chunk, str(build_root) if build_root else None, threads_per_worker)
                for chunk in chunks
            ]
            for fut in as_completed(futs):
                for frame, ms in fut.result():
                    scheme_timings[str(frame)] = ms
                    done_cnt += 1
                print(
                    f"[{scheme_id}] {done_cnt}/{len(pending)} done ({time.monotonic() - t0:.1f}s)",
                    flush=True,
                )
        timings_path.write_text(json.dumps(timings, indent=2), encoding="utf-8")

    # Compute birefnet-union instantaneously from portrait + general
    union_dir = masks_dir / "birefnet-union"
    union_dir.mkdir(parents=True, exist_ok=True)
    for f in frames:
        out_p = union_dir / f"0_{f}.PNG"
        if out_p.is_file():
            continue
        mp = np.asarray(Image.open(masks_dir / "birefnet-portrait" / f"0_{f}.PNG").convert("L"), dtype=np.uint8)
        mg = np.asarray(Image.open(masks_dir / "birefnet-general" / f"0_{f}.PNG").convert("L"), dtype=np.uint8)
        Image.fromarray(np.maximum(mp, mg), mode="L").save(out_p)
    print(f"[birefnet-union] Built all {len(frames)} union masks.", flush=True)


def wait_for_gpu_idle(min_free_mb: int, poll_sec: int = 15) -> None:
    """Wait politely until another process releases GPU VRAM before starting local VLM."""
    if min_free_mb <= 0:
        return
    waited = 0
    while True:
        try:
            out = subprocess.check_output(
                [
                    "nvidia-smi",
                    "--query-gpu=memory.used,memory.free,utilization.gpu",
                    "--format=csv,noheader,nounits",
                ],
                text=True,
                timeout=10,
            ).strip()
            line = out.splitlines()[0]
            used_mb, free_mb, util = [int(x.strip()) for x in line.split(",")[:3]]
        except Exception:
            return
        if free_mb >= min_free_mb and util < 50:
            if waited > 0:
                print(
                    f"[gpu-wait] GPU is now available (used={used_mb} MiB, free={free_mb} MiB, util={util}%).",
                    flush=True,
                )
            return
        print(
            f"[gpu-wait] Another task is using GPU (used={used_mb} MiB, free={free_mb} MiB < {min_free_mb} MiB, util={util}%). "
            f"Waiting {poll_sec}s... (waited {waited}s)",
            flush=True,
        )
        time.sleep(poll_sec)
        waited += poll_sec


def run_vlm_stage(
    stage_mode: str,
    frames: list[int],
    source_dir: Path,
    out_dir: Path,
    build_root: Path | None,
    vlm_config_path: Path | None,
    max_rounds: int,
    wait_gpu_free_mb: int = 5500,
) -> None:
    masks_dir = out_dir / "masks"
    scheme_dir = masks_dir / stage_mode
    meta_dir = out_dir / "meta" / stage_mode
    scheme_dir.mkdir(parents=True, exist_ok=True)
    meta_dir.mkdir(parents=True, exist_ok=True)

    pending = [f for f in frames if not (scheme_dir / f"0_{f}.PNG").is_file() or not (meta_dir / f"0_{f}.json").is_file()]
    if not pending:
        print(f"[{stage_mode}] All {len(frames)} frames already cached.", flush=True)
        return

    wait_for_gpu_idle(wait_gpu_free_mb)

    vlm_config = resolve_default_vlm_config(vlm_config_path)
    if vlm_config is None:
        raise RuntimeError("Local VLM config not found.")

    sam2 = Sam2Runner(build_root=build_root) if stage_mode == "vlm-sam2" else None
    t_stage = time.monotonic()

    try:
        with ManagedLocalVlmServer(vlm_config):
            for idx, f in enumerate(pending, start=1):
                src_im = Image.open(source_dir / f"000_{f:05d}.PNG").convert("RGB")
                pre_bi: dict[str, Image.Image] = {}
                p_path = masks_dir / "birefnet-portrait" / f"0_{f}.PNG"
                g_path = masks_dir / "birefnet-general" / f"0_{f}.PNG"
                if p_path.is_file():
                    pre_bi["portrait"] = Image.open(p_path).convert("L")
                if g_path.is_file():
                    pre_bi["general"] = Image.open(g_path).convert("L")

                try:
                    if stage_mode == "vlm-select":
                        extras: dict[str, Image.Image] = {}
                        for extra_key in ("grabcut", "projection"):
                            ep = masks_dir / extra_key / f"0_{f}.PNG"
                            if ep.is_file():
                                extras[extra_key] = Image.open(ep).convert("L")
                        res = run_vlm_select(
                            source=src_im,
                            vlm_config=vlm_config,
                            birefnet=None,
                            extra_candidates=extras,
                            precomputed_birefnet=pre_bi,
                        )
                    else:
                        assert sam2 is not None
                        res = run_vlm_sam2_loop(
                            source=src_im,
                            vlm_config=vlm_config,
                            sam2=sam2,
                            birefnet=None,
                            max_rounds=max_rounds,
                            precomputed_birefnet=pre_bi,
                        )
                    res.mask.convert("L").save(scheme_dir / f"0_{f}.PNG")
                    meta = {
                        "frame": f,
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
                    (meta_dir / f"0_{f}.json").write_text(json.dumps(meta, ensure_ascii=False, indent=2), encoding="utf-8")
                    elapsed = time.monotonic() - t_stage
                    avg = elapsed / idx
                    eta = avg * (len(pending) - idx)
                    print(
                        f"[{stage_mode}] [{idx}/{len(pending)}] frame={f:3d} -> {res.verdict:12s} "
                        f"score={res.score:3d} sel={res.selected_scheme} ({res.elapsed_ms/1000:.1f}s | ETA {eta/60:.1f}m)",
                        flush=True,
                    )
                except Exception as exc:
                    print(f"[{stage_mode}] ERROR frame={f}: {exc}", file=sys.stderr, flush=True)
                    meta = {
                        "frame": f,
                        "mode": stage_mode,
                        "verdict": "ERROR",
                        "score": 0,
                        "reason": str(exc),
                        "elapsedMs": 0,
                    }
                    (meta_dir / f"0_{f}.json").write_text(json.dumps(meta, ensure_ascii=False, indent=2), encoding="utf-8")
    finally:
        if sam2 is not None:
            sam2.release()


def _boundary(mask_bin: np.ndarray) -> np.ndarray:
    im = Image.fromarray(mask_bin.astype(np.uint8) * 255, mode="L")
    ero = np.asarray(im.filter(ImageFilter.MinFilter(size=3)), dtype=np.uint8) >= 128
    return np.logical_and(mask_bin, ~ero)


def _dilate_bin(mask_bin: np.ndarray, radius: int) -> np.ndarray:
    im = Image.fromarray(mask_bin.astype(np.uint8) * 255, mode="L")
    dil = np.asarray(im.filter(ImageFilter.MaxFilter(size=radius * 2 + 1)), dtype=np.uint8) >= 128
    return dil


def compute_mask_metrics(pred_im: Image.Image, gt_im: Image.Image) -> dict[str, float]:
    gt = np.asarray(gt_im.convert("L"), dtype=np.uint8) >= 128
    pred = np.asarray(pred_im.convert("L").resize(gt_im.size, Image.Resampling.BILINEAR), dtype=np.uint8) >= 128

    tp = int(np.logical_and(pred, gt).sum())
    fp = int(np.logical_and(pred, ~gt).sum())
    fn = int(np.logical_and(~pred, gt).sum())
    union = tp + fp + fn

    iou = tp / union if union > 0 else 1.0
    dice = (2 * tp) / (2 * tp + fp + fn) if (2 * tp + fp + fn) > 0 else 1.0
    recall = tp / (tp + fn) if (tp + fn) > 0 else 1.0
    precision = tp / (tp + fp) if (tp + fp) > 0 else 1.0

    gt_b = _boundary(gt)
    pr_b = _boundary(pred)
    bf_scores = {}
    for rad in (2, 4):
        if not np.any(gt_b) and not np.any(pr_b):
            bf = 1.0
        elif not np.any(gt_b) or not np.any(pr_b):
            bf = 0.0
        else:
            pr_match = int(np.logical_and(pr_b, _dilate_bin(gt_b, rad)).sum())
            gt_match = int(np.logical_and(gt_b, _dilate_bin(pr_b, rad)).sum())
            bp = pr_match / int(pr_b.sum())
            br = gt_match / int(gt_b.sum())
            bf = (2 * bp * br / (bp + br)) if (bp + br) > 0 else 0.0
        bf_scores[f"bf1_{rad}px"] = bf

    return {
        "iou": iou,
        "dice": dice,
        "recall": recall,
        "precision": precision,
        "miss_rate": 1.0 - recall,
        "bg_leak_rate": 1.0 - precision,
        "bf1_2px": bf_scores["bf1_2px"],
        "bf1_4px": bf_scores["bf1_4px"],
        "pred_cov": float(pred.mean()),
        "gt_cov": float(gt.mean()),
    }


def _render_diff_thumb(source: Image.Image, pred_im: Image.Image, gt_im: Image.Image, size: tuple[int, int] = (116, 128)) -> Image.Image:
    """Visual diff: dim background, keep TP crisp, tint FN(missed foreground) bright RED, FP(bg leak) bright CYAN."""
    rgb = np.asarray(source.convert("RGB").resize(size, Image.Resampling.LANCZOS), dtype=np.uint8).copy()
    gt = np.asarray(gt_im.convert("L").resize(size, Image.Resampling.NEAREST), dtype=np.uint8) >= 128
    pr = np.asarray(pred_im.convert("L").resize(size, Image.Resampling.NEAREST), dtype=np.uint8) >= 128
    tn = np.logical_and(~gt, ~pr)
    fn = np.logical_and(gt, ~pr)
    fp = np.logical_and(~gt, pr)
    rgb[tn] = (rgb[tn].astype(np.float32) * 0.25).astype(np.uint8)
    rgb[fn] = np.clip(rgb[fn].astype(np.float32) * 0.35 + np.array([220, 30, 30]) * 0.65, 0, 255).astype(np.uint8)
    rgb[fp] = np.clip(rgb[fp].astype(np.float32) * 0.35 + np.array([25, 195, 255]) * 0.65, 0, 255).astype(np.uint8)
    return Image.fromarray(rgb, mode="RGB")


def build_report(
    frames: list[int],
    source_dir: Path,
    gt_dir: Path,
    out_dir: Path,
) -> dict[str, Any]:
    masks_dir = out_dir / "masks"
    meta_root = out_dir / "meta"
    thumbs_dir = out_dir / "thumbs"
    thumbs_dir.mkdir(parents=True, exist_ok=True)

    available_schemes = [
        (sid, label)
        for sid, label in ALL_SCHEMES
        if (masks_dir / sid).is_dir() and any((masks_dir / sid).glob("*.PNG"))
    ]

    per_frame: list[dict[str, Any]] = []
    agg: dict[str, list[dict[str, float]]] = {sid: [] for sid, _ in available_schemes}
    vlm_audit: dict[str, dict[str, int]] = {}

    for f in frames:
        src_path = source_dir / f"000_{f:05d}.PNG"
        gt_path = gt_dir / f"0_{f}.PNG"
        src_im = Image.open(src_path).convert("RGB")
        gt_im = Image.open(gt_path).convert("L")

        # Save source & GT visual thumbnails once
        src_thumb = thumbs_dir / f"src_{f:03d}.png"
        if not src_thumb.is_file():
            src_im.resize((116, 128), Image.Resampling.LANCZOS).save(src_thumb)
        gt_thumb = thumbs_dir / f"gt_{f:03d}.png"
        if not gt_thumb.is_file():
            _render_diff_thumb(src_im, gt_im, gt_im).save(gt_thumb)

        row: dict[str, Any] = {"frame": f, "schemes": {}}
        best_sid = ""
        best_iou = -1.0
        for sid, _ in available_schemes:
            pred_path = masks_dir / sid / f"0_{f}.PNG"
            if not pred_path.is_file():
                continue
            pred_im = Image.open(pred_path).convert("L")
            m = compute_mask_metrics(pred_im, gt_im)

            diff_thumb = thumbs_dir / f"{sid}_{f:03d}.png"
            if not diff_thumb.is_file():
                _render_diff_thumb(src_im, pred_im, gt_im).save(diff_thumb)

            meta_path = meta_root / sid / f"0_{f}.json"
            meta_info: dict[str, Any] = {}
            if meta_path.is_file():
                meta_info = json.loads(meta_path.read_text(encoding="utf-8"))
                verdict = str(meta_info.get("verdict", ""))
                if verdict in ("PASS", "WARN", "NEEDS_MANUAL"):
                    stats = vlm_audit.setdefault(
                        sid,
                        {"pass_total": 0, "pass_true_good": 0, "pass_true_bad": 0, "flag_total": 0, "flag_true_bad": 0},
                    )
                    is_good = m["iou"] >= 0.85 and m["recall"] >= 0.90
                    if verdict == "PASS":
                        stats["pass_total"] += 1
                        if is_good:
                            stats["pass_true_good"] += 1
                        else:
                            stats["pass_true_bad"] += 1
                    else:
                        stats["flag_total"] += 1
                        if not is_good:
                            stats["flag_true_bad"] += 1

            entry = {
                **{k: round(v, 4) for k, v in m.items()},
                "verdict": meta_info.get("verdict", ""),
                "vlmScore": meta_info.get("score", None),
                "selectedScheme": meta_info.get("selectedScheme", ""),
                "reason": meta_info.get("reason", ""),
                "rounds": meta_info.get("rounds", 1),
            }
            row["schemes"][sid] = entry
            agg[sid].append(m)
            if m["iou"] > best_iou:
                best_iou = m["iou"]
                best_sid = sid
        row["bestScheme"] = best_sid
        row["bestIou"] = round(best_iou, 4)
        per_frame.append(row)

    summary_rows: list[dict[str, Any]] = []
    for sid, label in available_schemes:
        ms = agg[sid]
        if not ms:
            continue
        ious = np.array([x["iou"] for x in ms])
        dices = np.array([x["dice"] for x in ms])
        recs = np.array([x["recall"] for x in ms])
        precs = np.array([x["precision"] for x in ms])
        bf2 = np.array([x["bf1_2px"] for x in ms])
        bf4 = np.array([x["bf1_4px"] for x in ms])

        accept_strict = int(np.sum((ious >= 0.90) & (recs >= 0.92)))
        accept_usable = int(np.sum((ious >= 0.85) & (recs >= 0.90)))
        catastrophic = int(np.sum((ious < 0.70) | (recs < 0.75)))
        win_count = sum(1 for r in per_frame if r["bestScheme"] == sid)

        summary_rows.append({
            "scheme": sid,
            "label": label,
            "count": len(ms),
            "meanIou": round(float(ious.mean()), 4),
            "medianIou": round(float(np.median(ious)), 4),
            "p10Iou": round(float(np.percentile(ious, 10)), 4),
            "minIou": round(float(ious.min()), 4),
            "meanDice": round(float(dices.mean()), 4),
            "meanRecall": round(float(recs.mean()), 4),
            "meanPrecision": round(float(precs.mean()), 4),
            "meanBf1_2px": round(float(bf2.mean()), 4),
            "meanBf1_4px": round(float(bf4.mean()), 4),
            "acceptStrictCount": accept_strict,
            "acceptStrictRate": round(accept_strict / len(ms), 4),
            "acceptUsableCount": accept_usable,
            "acceptUsableRate": round(accept_usable / len(ms), 4),
            "catastrophicCount": catastrophic,
            "catastrophicRate": round(catastrophic / len(ms), 4),
            "winCount": win_count,
            "vlmAudit": vlm_audit.get(sid, {}),
        })

    summary_rows.sort(key=lambda r: r["meanIou"], reverse=True)

    # Write CSV
    csv_path = out_dir / "summary.csv"
    with csv_path.open("w", encoding="utf-8-sig", newline="") as fh:
        writer = csv.writer(fh)
        header = ["frame", "bestScheme", "bestIou"]
        for sid, _ in available_schemes:
            header.extend([f"{sid}_iou", f"{sid}_recall", f"{sid}_precision", f"{sid}_bf1_2px"])
        writer.writerow(header)
        for r in per_frame:
            line = [r["frame"], r["bestScheme"], r["bestIou"]]
            for sid, _ in available_schemes:
                s = r["schemes"].get(sid, {})
                line.extend([s.get("iou", ""), s.get("recall", ""), s.get("precision", ""), s.get("bf1_2px", "")])
            writer.writerow(line)

    report = {
        "dataset": "TWCRPORT -> CPRSMALL Manual Ground Truth (148 frames)",
        "frameCount": len(frames),
        "schemes": [{"id": s, "label": l} for s, l in available_schemes],
        "summary": summary_rows,
        "frames": per_frame,
    }
    (out_dir / "benchmark_report.json").write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    (out_dir / "benchmark_data.js").write_text(
        "window.CUTOUT_BENCHMARK = " + json.dumps(report, ensure_ascii=False) + ";\n",
        encoding="utf-8",
    )
    _write_html_viewer(out_dir / "index.html")
    return report


def _write_html_viewer(html_path: Path) -> None:
    html = r"""<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8" />
<title>生物小头像（148帧）自动抠图方案评测报告</title>
<style>
  :root { --bg:#0f141b; --card:#171f2b; --line:#283446; --text:#e6edf6; --muted:#93a4bc; --good:#22c55e; --warn:#f59e0b; --bad:#ef4444; --accent:#38bdf8; }
  * { box-sizing: border-box; }
  body { margin:0; padding:18px 22px; background:var(--bg); color:var(--text); font-family: "Segoe UI", "Microsoft YaHei", sans-serif; font-size:13px; }
  h1 { margin:0 0 6px; font-size:20px; }
  .sub { color:var(--muted); margin-bottom:16px; }
  table { width:100%; border-collapse:collapse; background:var(--card); border:1px solid var(--line); border-radius:8px; overflow:hidden; margin-bottom:18px; }
  th, td { padding:8px 10px; border-bottom:1px solid var(--line); text-align:right; }
  th:first-child, td:first-child { text-align:left; }
  th { background:#1d2736; color:#b8c7dc; font-weight:600; }
  tr:hover td { background:#1e293b; }
  .pill { display:inline-block; padding:2px 6px; border-radius:4px; font-size:11px; font-weight:600; }
  .good { background:#14532d; color:#86efac; }
  .warn { background:#78350f; color:#fcd34d; }
  .bad { background:#7f1d1d; color:#fca5a5; }
  .toolbar { display:flex; flex-wrap:wrap; gap:10px; align-items:center; margin-bottom:14px; background:var(--card); padding:10px 12px; border:1px solid var(--line); border-radius:8px; }
  select, input { background:#0f141b; color:var(--text); border:1px solid var(--line); padding:5px 8px; border-radius:5px; }
  .legend { margin-left:auto; color:var(--muted); font-size:12px; }
  .dot-r { color:#f87171; font-weight:700; }
  .dot-c { color:#38bdf8; font-weight:700; }
  .frame-card { background:var(--card); border:1px solid var(--line); border-radius:8px; padding:10px; margin-bottom:12px; }
  .frame-head { display:flex; justify-content:space-between; align-items:center; margin-bottom:8px; }
  .grid { display:grid; grid-template-columns: repeat(auto-fill, minmax(126px, 1fr)); gap:8px; }
  .cell { background:#0f141b; border:1px solid var(--line); border-radius:6px; padding:5px; text-align:center; }
  .cell.best { border-color:var(--good); box-shadow:0 0 0 1px var(--good); }
  .cell img { width:116px; height:128px; object-fit:contain; display:block; margin:0 auto 4px; background:#090c10; }
  .cname { font-size:11px; font-weight:600; white-space:nowrap; overflow:hidden; text-overflow:ellipsis; }
  .cmeta { font-size:10px; color:var(--muted); line-height:1.35; }
  .creason { font-size:10px; color:#cbd5e1; margin-top:2px; text-align:left; max-height:28px; overflow:hidden; }
</style>
</head>
<body>
<h1>生物小头像（148 帧）手动真值 vs 自动抠图方案全量评测</h1>
<div class="sub" id="subtitle"></div>
<table id="summaryTable">
  <thead>
    <tr>
      <th>方案</th><th>均 IoU ↑</th><th>中位 IoU</th><th>P10 最差10%</th><th>均 Recall(防漏抠)</th><th>均 Precision(防残留)</th><th>边界 BF1@2px</th><th>严格可用率(≥0.90/0.92)</th><th>基本可用率(≥0.85/0.90)</th><th>严重失败(&lt;0.70)</th><th>单帧胜出</th>
    </tr>
  </thead>
  <tbody></tbody>
</table>

<div class="toolbar">
  <label>排序：
    <select id="sortBy">
      <option value="frame">按帧号升序</option>
      <option value="worstBest">按全场最优IoU最差优先（最难帧）</option>
      <option value="schemeAsc">按指定方案 IoU 最差优先</option>
      <option value="schemeRecallAsc">按指定方案漏抠最严重优先</option>
    </select>
  </label>
  <label>关注方案：<select id="focusScheme"></select></label>
  <label>筛选帧号：<input id="frameFilter" placeholder="如 8, 9, 42" style="width:120px" /></label>
  <span class="legend">差异图图例：<span class="dot-r">■ 红色 = 漏抠(FN)</span> ｜ <span class="dot-c">■ 青色 = 背景残留(FP)</span></span>
</div>

<div id="framesContainer"></div>

<script src="benchmark_data.js"></script>
<script>
const data = window.CUTOUT_BENCHMARK;
document.getElementById("subtitle").textContent =
  `${data.dataset} · 共 ${data.frameCount} 帧 · 评测方案数：${data.schemes.length}`;

const tbody = document.querySelector("#summaryTable tbody");
const pct = (v) => (v * 100).toFixed(1) + "%";
for (const s of data.summary) {
  const tr = document.createElement("tr");
  tr.innerHTML = `
    <td><strong>${s.label}</strong> <span style="color:#64748b">(${s.scheme})</span></td>
    <td><span class="pill ${s.meanIou >= 0.90 ? 'good' : s.meanIou >= 0.82 ? 'warn' : 'bad'}">${pct(s.meanIou)}</span></td>
    <td>${pct(s.medianIou)}</td>
    <td>${pct(s.p10Iou)}</td>
    <td>${pct(s.meanRecall)}</td>
    <td>${pct(s.meanPrecision)}</td>
    <td>${pct(s.meanBf1_2px)}</td>
    <td>${s.acceptStrictCount}/${s.count} (${pct(s.acceptStrictRate)})</td>
    <td>${s.acceptUsableCount}/${s.count} (${pct(s.acceptUsableRate)})</td>
    <td><span class="pill ${s.catastrophicCount <= 5 ? 'good' : s.catastrophicCount <= 20 ? 'warn' : 'bad'}">${s.catastrophicCount}</span></td>
    <td>${s.winCount}</td>
  `;
  tbody.appendChild(tr);
}

const focusSelect = document.getElementById("focusScheme");
for (const s of data.summary) {
  const opt = document.createElement("option");
  opt.value = s.scheme;
  opt.textContent = s.label;
  focusSelect.appendChild(opt);
}

const sortSelect = document.getElementById("sortBy");
const filterInput = document.getElementById("frameFilter");
const container = document.getElementById("framesContainer");

function renderFrames() {
  const mode = sortSelect.value;
  const focus = focusSelect.value;
  const q = filterInput.value.trim();
  const allowed = q ? new Set(q.split(/[\s,]+/).map(Number).filter(Number.isFinite)) : null;

  let list = data.frames.filter((r) => !allowed || allowed.has(r.frame));
  if (mode === "worstBest") list.sort((a, b) => a.bestIou - b.bestIou);
  else if (mode === "schemeAsc") list.sort((a, b) => (a.schemes[focus]?.iou ?? 0) - (b.schemes[focus]?.iou ?? 0));
  else if (mode === "schemeRecallAsc") list.sort((a, b) => (a.schemes[focus]?.recall ?? 0) - (b.schemes[focus]?.recall ?? 0));
  else list.sort((a, b) => a.frame - b.frame);

  container.innerHTML = "";
  for (const r of list) {
    const pad = String(r.frame).padStart(3, "0");
    const card = document.createElement("div");
    card.className = "frame-card";
    let cells = `
      <div class="cell"><img loading="lazy" src="thumbs/src_${pad}.png" /><div class="cname">原图 X4</div><div class="cmeta">TWCRPORT #${r.frame}</div></div>
      <div class="cell"><img loading="lazy" src="thumbs/gt_${pad}.png" /><div class="cname">人工真值 GT</div><div class="cmeta">前景 ${pct(Object.values(r.schemes)[0]?.gt_cov ?? 0)}</div></div>
    `;
    for (const s of data.summary) {
      const m = r.schemes[s.scheme];
      if (!m) continue;
      const isBest = r.bestScheme === s.scheme;
      const vBadge = m.verdict ? ` · ${m.verdict}` : "";
      cells += `
        <div class="cell ${isBest ? 'best' : ''}">
          <img loading="lazy" src="thumbs/${s.scheme}_${pad}.png" />
          <div class="cname">${s.label}</div>
          <div class="cmeta">IoU ${pct(m.iou)} · Rec ${pct(m.recall)}<br/>Prec ${pct(m.precision)} · BF2 ${pct(m.bf1_2px)}${vBadge}</div>
          ${m.reason ? `<div class="creason" title="${m.reason.replace(/"/g,'&quot;')}">${m.reason}</div>` : ""}
        </div>
      `;
    }
    card.innerHTML = `
      <div class="frame-head">
        <strong>Frame #${r.frame}</strong>
        <span style="color:#93a4bc">本帧最佳：${r.bestScheme} (IoU ${pct(r.bestIou)})</span>
      </div>
      <div class="grid">${cells}</div>
    `;
    container.appendChild(card);
  }
}

sortSelect.addEventListener("change", renderFrames);
focusSelect.addEventListener("change", renderFrames);
filterInput.addEventListener("input", renderFrames);
renderFrames();
</script>
</body>
</html>
"""
    html_path.write_text(html, encoding="utf-8")


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Benchmark auto-cutout schemes against manual GT masks.")
    parser.add_argument("--source-dir", type=Path, required=True)
    parser.add_argument("--gt-dir", type=Path, required=True)
    parser.add_argument("--out-dir", type=Path, required=True)
    parser.add_argument("--stages", default="birefnet,vlm-select,vlm-sam2,report")
    parser.add_argument("--workers", type=int, default=4)
    parser.add_argument("--max-rounds", type=int, default=2)
    parser.add_argument("--limit", type=int, default=0)
    parser.add_argument("--build-root", type=Path, default=None)
    parser.add_argument("--vlm-config", type=Path, default=None)
    parser.add_argument("--wait-gpu-free-mb", type=int, default=5500)
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    frames = [f for f in range(2, 151) if (args.gt_dir / f"0_{f}.PNG").is_file() and (args.source_dir / f"000_{f:05d}.PNG").is_file()]
    if args.limit > 0:
        frames = frames[: args.limit]
    print(f"Benchmark dataset: {len(frames)} frames ({frames[0]}..{frames[-1]})", flush=True)

    stages = [s.strip().lower() for s in args.stages.split(",") if s.strip()]
    if "birefnet" in stages:
        run_birefnet_stage(frames, args.source_dir, args.out_dir, args.build_root, args.workers)
    if "vlm-select" in stages:
        run_vlm_stage("vlm-select", frames, args.source_dir, args.out_dir, args.build_root, args.vlm_config, args.max_rounds, args.wait_gpu_free_mb)
    if "vlm-sam2" in stages:
        run_vlm_stage("vlm-sam2", frames, args.source_dir, args.out_dir, args.build_root, args.vlm_config, args.max_rounds, args.wait_gpu_free_mb)
    if "report" in stages:
        report = build_report(frames, args.source_dir, args.gt_dir, args.out_dir)
        print("\n=== BENCHMARK LEADERBOARD ===", flush=True)
        for row in report["summary"]:
            print(
                f"  {row['label']:14s} | IoU={row['meanIou']*100:5.1f}% (med={row['medianIou']*100:5.1f}%, p10={row['p10Iou']*100:5.1f}%) "
                f"| Rec={row['meanRecall']*100:5.1f}% | Prec={row['meanPrecision']*100:5.1f}% | BF2={row['meanBf1_2px']*100:5.1f}% "
                f"| Strict={row['acceptStrictCount']:3d}/{row['count']} | Usable={row['acceptUsableCount']:3d}/{row['count']} "
                f"| Fail={row['catastrophicCount']:3d} | Wins={row['winCount']:3d}",
                flush=True,
            )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

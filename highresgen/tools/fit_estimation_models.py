#!/usr/bin/env python3
"""Fit v6 physical estimation models for VCMI highresgen from generation CSV logs.

Uses timestamp-ordered inter-completion wall-clock deltas (de-queued attribution)
to avoid thread mutex queue-wait inflation in `upscale_us` and capture batched
animation contact-sheet inference gaps.
"""

from __future__ import annotations

import argparse
import csv
import datetime
import json
import math
import pathlib
import random
import re
import statistics
from collections import defaultdict
from typing import Any

import numpy as np

IDLE_GAP_LIMIT_S = 120.0
SINGLE_FRAME_UPSCALE_THRESHOLD_US = 50_000


def normalize_resource_key(resource: str) -> str:
    value = resource.strip().replace("\\", "/").upper()
    value = re.sub(r"^(DATA|SPRITES)[234]X/", r"\1/", value)
    value = re.sub(r"\.(PNG|PCX|DEF|BMP|TGA|JPG|JPEG)$", "", value)
    return value


def parse_timestamp(value: str) -> float:
    return datetime.datetime.fromisoformat(value).timestamp()


def load_csv_segments(csv_path: pathlib.Path) -> list[list[dict[str, str]]]:
    with csv_path.open("r", encoding="utf-8", errors="replace", newline="") as handle:
        rows = list(csv.DictReader(handle))
    if not rows:
        return []
    resets: list[int] = []
    prev_no = -1
    for index, row in enumerate(rows):
        raw_no = row.get("no", "")
        cur_no = int(raw_no) if raw_no.isdigit() else index + 1
        if index > 0 and cur_no <= prev_no:
            resets.append(index)
        prev_no = cur_no
    bounds = [0] + resets + [len(rows)]
    return [rows[bounds[i]:bounds[i + 1]] for i in range(len(bounds) - 1)]


def extract_segment_records(
    segment: list[dict[str, str]],
) -> tuple[list[dict[str, Any]], float, float, int, int, int]:
    """Return (records, total_wall_s, zip_wall_s, zip_bytes, zip_count, dominant_scale)."""
    timed: list[tuple[float, int, dict[str, str]]] = []
    for idx, row in enumerate(segment):
        ts = row.get("timestamp", "")
        if not ts:
            continue
        try:
            t = parse_timestamp(ts)
        except ValueError:
            continue
        timed.append((t, idx, row))
    if len(timed) < 2:
        return [], 0.0, 0.0, 0, 0, 4
    timed.sort(key=lambda item: (item[0], item[1]))
    total_wall_s = timed[-1][0] - timed[0][0]

    by_key: dict[tuple[str, str], dict[str, Any]] = defaultdict(
        lambda: {
            "wall_s": 0.0,
            "frames": 0,
            "groups": set(),
            "w": 0,
            "h": 0,
            "source_bytes": 0,
            "out_bytes": 0,
            "type": "",
            "category": "",
            "scale": 0,
            "batched_frames": 0,
            "single_frames": 0,
        }
    )
    zip_wall_s = 0.0
    zip_bytes = 0
    zip_count = 0
    scale_counts: dict[int, int] = defaultdict(int)

    for i in range(1, len(timed)):
        dt = timed[i][0] - timed[i - 1][0]
        if dt < 0.0 or dt > IDLE_GAP_LIMIT_S:
            continue
        row = timed[i][2]
        rtype = row.get("type", "") or row.get("kind", "")
        if rtype == "zip":
            zip_wall_s += dt
            zip_bytes += max(0, int(row.get("output_bytes", "0") or 0))
            zip_count += 1
            continue
        if row.get("status", "generated") not in ("generated", ""):
            continue
        resource = row.get("resource", "")
        if not resource:
            continue
        scale = int(row.get("scale", "0") or 0)
        if scale in (2, 3, 4):
            scale_counts[scale] += 1
        key = (resource, rtype)
        entry = by_key[key]
        entry["wall_s"] += dt
        entry["frames"] += 1
        entry["groups"].add(row.get("frame_group", ""))
        entry["w"] = max(entry["w"], int(row.get("width", "0") or 0))
        entry["h"] = max(entry["h"], int(row.get("height", "0") or 0))
        entry["source_bytes"] += max(0, int(row.get("source_bytes", "0") or 0))
        entry["out_bytes"] += max(0, int(row.get("output_bytes", "0") or 0))
        entry["type"] = rtype
        entry["category"] = row.get("category", "")
        entry["scale"] = scale if scale > 0 else entry["scale"]
        if rtype == "animation_frame":
            up_us = int(row.get("upscale_us", "0") or 0)
            if up_us > SINGLE_FRAME_UPSCALE_THRESHOLD_US:
                entry["single_frames"] += 1
            else:
                entry["batched_frames"] += 1

    dominant_scale = max(scale_counts, key=scale_counts.get) if scale_counts else 4
    records: list[dict[str, Any]] = []
    for (resource, rtype), entry in by_key.items():
        if entry["w"] <= 0 or entry["h"] <= 0:
            continue
        if rtype == "image":
            regime = "image"
            res_type = 8  # EResType::IMAGE
        elif rtype == "animation":
            regime = "mapping"
            res_type = 2  # EResType::ANIMATION
        elif entry["batched_frames"] > entry["single_frames"]:
            regime = "animBatched"
            res_type = 2
        else:
            regime = "animSingle"
            res_type = 2
        px = entry["w"] * entry["h"]
        frames = max(1, entry["frames"])
        groups = max(1, len(entry["groups"]))
        records.append(
            {
                "resource": resource,
                "res_type": res_type,
                "category": entry["category"],
                "regime": regime,
                "scale": entry["scale"] or dominant_scale,
                "wall_ms": entry["wall_s"] * 1000.0,
                "w": entry["w"],
                "h": entry["h"],
                "px": px,
                "frames": frames,
                "groups": groups,
                "source_bytes": entry["source_bytes"],
                "out_bytes": entry["out_bytes"],
            }
        )
    return records, total_wall_s, zip_wall_s, zip_bytes, zip_count, dominant_scale


def feature_vector(regime: str, rec: dict[str, Any]) -> list[float]:
    px5 = rec["px"] / 1e5
    f = float(rec["frames"])
    g = float(rec["groups"])
    sb_mb = rec["source_bytes"] / 1e6
    if regime == "image":
        return [1.0, px5, px5 * px5]
    if regime == "animSingle":
        return [1.0, f, f * px5, f * px5 * px5]
    if regime == "animBatched":
        return [1.0, g, f, g * px5, f * px5, sb_mb, math.sqrt(max(0.0, f * px5))]
    # mapping
    return [1.0, f, f * px5]


def fit_ridge(records: list[dict[str, Any]], regime: str) -> list[float]:
    dim = len(feature_vector(regime, {"px": 1000, "frames": 1, "groups": 1, "source_bytes": 1000}))
    if not records:
        return [0.0] * dim
    if len(records) < dim + 2:
        mean_ms = statistics.mean(r["wall_ms"] for r in records)
        out = [0.0] * dim
        out[0] = mean_ms
        return out
    X = np.array([feature_vector(regime, r) for r in records], dtype=float)
    y = np.array([r["wall_ms"] for r in records], dtype=float)
    # Scale ridge penalty by feature column energy so high-magnitude collinear
    # columns (e.g. groups vs groups*px5) cannot cancel at +/-10^4 ms.
    diag = [0.0]
    for j in range(1, dim):
        col_energy = float(X[:, j] @ X[:, j])
        diag.append(1e-3 * max(1.0, col_energy))
    reg = np.diag(diag)
    coef = np.linalg.solve(X.T @ X + reg, X.T @ y)
    return [round(float(v), 4) for v in coef]


def predict_ms(coef: list[float], regime: str, rec: dict[str, Any]) -> float:
    feat = feature_vector(regime, rec)
    val = sum(c * x for c, x in zip(coef, feat))
    return max(0.0, val)


def cross_validate(records: list[dict[str, Any]]) -> dict[str, Any]:
    rng = random.Random(42)
    indices = list(range(len(records)))
    rng.shuffle(indices)
    folds = [indices[k::5] for k in range(5)]
    oof = np.zeros(len(records), dtype=float)
    y_true = np.array([r["wall_ms"] for r in records], dtype=float)
    for fold in folds:
        te_set = set(fold)
        tr = [records[i] for i in range(len(records)) if i not in te_set]
        for regime in ("image", "animSingle", "animBatched", "mapping"):
            tr_r = [r for r in tr if r["regime"] == regime]
            te_pos = [(i, records[i]) for i in fold if records[i]["regime"] == regime]
            if not te_pos:
                continue
            coef = fit_ridge(tr_r, regime)
            for pos, rec in te_pos:
                oof[pos] = predict_ms(coef, regime, rec)
    r2 = 1.0 - float(np.sum((y_true - oof) ** 2) / max(1e-9, np.sum((y_true - y_true.mean()) ** 2)))
    full_err_pct = float((oof.sum() - y_true.sum()) / max(1e-9, y_true.sum()) * 100.0)
    cats = list({r["category"] for r in records if r["category"]})
    subset_errs: list[float] = []
    if len(cats) >= 5:
        for _ in range(50):
            chosen = set(rng.sample(cats, max(1, len(cats) // 5)))
            mask = np.array([r["category"] in chosen for r in records])
            act = float(y_true[mask].sum())
            est = float(oof[mask].sum())
            if act > 10_000.0:
                subset_errs.append(abs(est - act) / act * 100.0)
    return {
        "r2": round(r2, 4),
        "fullSumErrorPct": round(full_err_pct, 2),
        "subset20MedApePct": round(statistics.median(subset_errs), 2) if subset_errs else 0.0,
        "resourceCount": len(records),
    }


def build_physical_model(
    algorithm: str,
    records: list[dict[str, Any]],
    zip_wall_s: float,
    zip_bytes: int,
    zip_count: int,
    dominant_scale: int,
    batch_startup_ms: float,
    apply_benchmark_gpu_scale: bool,
    reference_gpu_time_scale: float,
    scale_multipliers: dict[str, float],
    source_name: str,
) -> tuple[dict[str, Any], dict[str, list[Any]], dict[str, Any]]:
    regimes: dict[str, list[dict[str, Any]]] = defaultdict(list)
    for rec in records:
        regimes[rec["regime"]].append(rec)

    coeffs = {
        reg: fit_ridge(regimes[reg], reg)
        for reg in ("image", "animSingle", "animBatched", "mapping")
    }

    # Output bytes per output pixel (pixel-weighted per regime for unbiased total size)
    bytes_per_out_px: dict[str, float] = {}
    for reg in ("image", "animSingle", "animBatched", "mapping"):
        tot_bytes = 0
        tot_out_px = 0
        for r in regimes[reg]:
            out_px = r["px"] * r["frames"] * (r["scale"] ** 2)
            if out_px > 0 and r["out_bytes"] > 0:
                tot_bytes += r["out_bytes"]
                tot_out_px += out_px
        bytes_per_out_px[reg] = round(tot_bytes / tot_out_px, 6) if tot_out_px > 0 else 0.15

    # Default frames per group for unseen batched animations
    batched_fpg = [
        r["frames"] / max(1, r["groups"])
        for r in regimes["animBatched"]
        if r["groups"] > 0
    ]
    default_fpg = round(statistics.median(batched_fpg), 2) if batched_fpg else 10.0

    # Zip packing rate: wall_ms = zipOverheadMs * zip_count + zipMsPerMb * total_MB
    total_zip_mb = zip_bytes / (1024.0 * 1024.0)
    if zip_count > 0 and total_zip_mb > 1.0:
        zip_overhead_ms = 50.0
        zip_ms_per_mb = max(0.0, (zip_wall_s * 1000.0 - zip_overhead_ms * zip_count) / total_zip_mb)
    else:
        zip_overhead_ms = 50.0
        zip_ms_per_mb = 28.0

    cv = cross_validate(records)

    # Compact resource profiles: [pixels, frames, sourceBytes, observedWallMs, groups, isBatched]
    # Use the highest-priority record per (RESOURCE|type)
    profiles: dict[str, list[Any]] = {}
    for rec in records:
        key = f"{normalize_resource_key(rec['resource'])}|{rec['res_type']}"
        pred = predict_ms(coeffs[rec["regime"]], rec["regime"], rec)
        obs = rec["wall_ms"]
        # Guard against rare single-item OS hiccups when storing exact profile observation
        if pred > 50.0 and (obs < pred * 0.2 or obs > pred * 4.0):
            stored_ms = -1
        else:
            stored_ms = int(round(obs))
        is_batched = 1 if rec["regime"] == "animBatched" else 0
        # Keep the larger frame count if both animation_frame and mapping exist
        if key in profiles and profiles[key][1] > rec["frames"]:
            continue
        profiles[key] = [
            int(rec["px"]),
            int(rec["frames"]),
            int(rec["source_bytes"]),
            stored_ms,
            int(rec["groups"]),
            is_batched,
        ]

    physical_model = {
        "source": source_name,
        "referenceScale": dominant_scale,
        "applyBenchmarkGpuScale": apply_benchmark_gpu_scale,
        "referenceGpuTimeScale": reference_gpu_time_scale,
        "batchStartupMs": batch_startup_ms,
        "zipOverheadMs": round(zip_overhead_ms, 2),
        "zipMsPerMb": round(zip_ms_per_mb, 3),
        "refineImageMs": 60000.0,
        "defaultFramesPerGroup": default_fpg,
        "scaleTimeMultipliers": scale_multipliers,
        "outputBytesPerOutputPixel": bytes_per_out_px,
        "coefficients": coeffs,
        "validation": cv,
    }
    return physical_model, profiles, cv


def empty_legacy_buckets() -> list[dict[str, Any]]:
    empty_scale = {
        "bytesPerOutputPixel": -1,
        "maskNsPerPixel": -1,
        "encodeNsPerOutputPixel": -1,
        "commitNsPerOutputPixel": -1,
    }
    scales = [dict(empty_scale, scale=s) for s in (2, 3, 4)]
    return [
        {
            "sourceReadNsPerPixel": -1,
            "decodePrepareNsPerPixel": -1,
            "backendNsPerPixel": -1,
            "scales": scales,
        }
        for _ in range(5)
    ]


def write_model_json(
    output_path: pathlib.Path,
    algorithm: str,
    physical_model: dict[str, Any],
    profiles: dict[str, list[Any]],
    preserve_existing_path: pathlib.Path | None = None,
) -> None:
    if preserve_existing_path and preserve_existing_path.is_file():
        doc = json.loads(preserve_existing_path.read_text(encoding="utf-8"))
        doc["version"] = 6
        doc["algorithm"] = algorithm
        doc["physicalModel"] = physical_model
        # Merge observed groups/batched/wallMs into existing resourceProfiles without losing entries
        existing_profiles = doc.get("resourceProfiles", {})
        for k, v in profiles.items():
            existing_profiles[k] = v
        doc["resourceProfiles"] = existing_profiles
    else:
        doc = {
            "version": 6,
            "algorithm": algorithm,
            "sourceSignature": physical_model["source"],
            "imageBuckets": empty_legacy_buckets(),
            "frameBuckets": empty_legacy_buckets(),
            "sourceDensityThresholds": {
                "image": [0.5, 1.0, 2.0],
                "animation": [0.5, 1.0, 2.0],
            },
            "predictionCorrections": {
                "outputSize": 1.0,
                "wallTime": 1.0,
            },
            "physicalModel": physical_model,
            "resourceProfiles": profiles,
        }
    # Format compactly with single-line resourceProfiles entries to keep diffs clean.
    profiles_map = doc.pop("resourceProfiles", {})
    raw = json.dumps(doc, ensure_ascii=False, indent="\t")
    assert raw.endswith("\n}") or raw.endswith("}")
    body = raw[:-1].rstrip()
    lines = [body + ",", '\t"resourceProfiles": {']
    sorted_keys = sorted(profiles_map.keys())
    for idx, key in enumerate(sorted_keys):
        comma = "," if idx + 1 < len(sorted_keys) else ""
        val = json.dumps(profiles_map[key], ensure_ascii=False)
        lines.append(f'\t\t{json.dumps(key, ensure_ascii=False)}: {val}{comma}')
    lines.append("\t}")
    lines.append("}")
    output_path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main() -> None:
    parser = argparse.ArgumentParser(description="Fit VCMI highresgen v6 estimation models from CSV logs.")
    parser.add_argument(
        "--config-dir",
        type=pathlib.Path,
        default=pathlib.Path(r"D:\DEV\src\vcmi\config"),
    )
    parser.add_argument(
        "--kandinsky-csv",
        type=pathlib.Path,
        default=pathlib.Path(r"D:\vcmi\logs\highres-generation\generation-20261222-012905-861.csv"),
    )
    parser.add_argument(
        "--seedvr2-csv",
        type=pathlib.Path,
        default=pathlib.Path(r"D:\vcmi\logs\highres-generation\generation-20261223-023729-578.csv"),
    )
    parser.add_argument(
        "--realesrgan-csv",
        type=pathlib.Path,
        default=pathlib.Path(r"D:\vcmi\logs\highres-generation\generation-20261214-180020-009.csv"),
    )
    parser.add_argument(
        "--reference-gpu-time-scale",
        type=float,
        default=0.72,
        help="Measured gpuTimeScale on the machine that generated the training CSVs (1 / benchmark_gpu_speed).",
    )
    args = parser.parse_args()

    # 1. Kandinsky-ImageSR-2.0 Flash + TerrainSeamHD (from the multi-segment 2026-12-22 CSV)
    segs_k = load_csv_segments(args.kandinsky_csv)
    if len(segs_k) >= 3:
        # Segment 1 = TerrainSeamHD, Segment 2 = Kandinsky-ImageSR-2.0 Flash
        recs_t, wall_t, zw_t, zb_t, zc_t, sc_t = extract_segment_records(segs_k[1])
        pm_t, prof_t, cv_t = build_physical_model(
            algorithm="terrain-seam-hd",
            records=recs_t,
            zip_wall_s=zw_t,
            zip_bytes=zb_t,
            zip_count=zc_t,
            dominant_scale=sc_t,
            batch_startup_ms=500.0,
            apply_benchmark_gpu_scale=True,
            reference_gpu_time_scale=args.reference_gpu_time_scale,
            scale_multipliers={"2": 1.0, "3": 1.0, "4": 1.0},
            source_name=f"{args.kandinsky_csv.stem}#seg1",
        )
        out_t = args.config_dir / "estimation-model-terrain-seam-hd.json"
        write_model_json(out_t, "terrain-seam-hd", pm_t, prof_t)
        print(f"[terrain-seam-hd] wrote {out_t} | wall={wall_t:.1f}s | CV={cv_t}")

        recs_k, wall_k, zw_k, zb_k, zc_k, sc_k = extract_segment_records(segs_k[2])
        pm_k, prof_k, cv_k = build_physical_model(
            algorithm="kandinsky-imagesr-2.0-flash",
            records=recs_k,
            zip_wall_s=zw_k,
            zip_bytes=zb_k,
            zip_count=zc_k,
            dominant_scale=sc_k,
            batch_startup_ms=12000.0,
            apply_benchmark_gpu_scale=False,
            reference_gpu_time_scale=args.reference_gpu_time_scale,
            scale_multipliers={"2": 0.45, "3": 0.85, "4": 1.0},
            source_name=f"{args.kandinsky_csv.stem}#seg2",
        )
        out_k = args.config_dir / "estimation-model-kandinsky-imagesr-2.0-flash.json"
        write_model_json(out_k, "kandinsky-imagesr-2.0-flash", pm_k, prof_k)
        print(f"[kandinsky-imagesr-2.0-flash] wrote {out_k} | wall={wall_k:.1f}s | CV={cv_k}")

    # 2. SeedVR2 3B
    if args.seedvr2_csv.is_file():
        segs_s = load_csv_segments(args.seedvr2_csv)
        recs_s, wall_s, zw_s, zb_s, zc_s, sc_s = extract_segment_records(segs_s[-1])
        pm_s, prof_s, cv_s = build_physical_model(
            algorithm="seedvr2-3b",
            records=recs_s,
            zip_wall_s=zw_s,
            zip_bytes=zb_s,
            zip_count=zc_s,
            dominant_scale=sc_s,
            batch_startup_ms=15000.0,
            apply_benchmark_gpu_scale=False,
            reference_gpu_time_scale=args.reference_gpu_time_scale,
            scale_multipliers={"2": 0.55, "3": 0.80, "4": 1.0},
            source_name=args.seedvr2_csv.stem,
        )
        out_s = args.config_dir / "estimation-model-seedvr2-3b.json"
        write_model_json(out_s, "seedvr2-3b", pm_s, prof_s)
        print(f"[seedvr2-3b] wrote {out_s} | wall={wall_s:.1f}s | CV={cv_s}")

    # 3. Real-ESRGAN (preserve existing benchmark section & legacy buckets!)
    if args.realesrgan_csv.is_file():
        segs_r = load_csv_segments(args.realesrgan_csv)
        recs_r, wall_r, zw_r, zb_r, zc_r, sc_r = extract_segment_records(segs_r[-1])
        pm_r, prof_r, cv_r = build_physical_model(
            algorithm="realesrgan",
            records=recs_r,
            zip_wall_s=zw_r,
            zip_bytes=zb_r,
            zip_count=zc_r,
            dominant_scale=sc_r,
            batch_startup_ms=3500.0,
            apply_benchmark_gpu_scale=True,
            reference_gpu_time_scale=args.reference_gpu_time_scale,
            scale_multipliers={"2": 1.0, "3": 1.05, "4": 1.10},
            source_name=args.realesrgan_csv.stem,
        )
        out_r = args.config_dir / "estimation-model-realesrgan.json"
        write_model_json(
            out_r,
            "realesrgan",
            pm_r,
            prof_r,
            preserve_existing_path=out_r,
        )
        print(f"[realesrgan] updated {out_r} | wall={wall_r:.1f}s | CV={cv_r}")


if __name__ == "__main__":
    main()

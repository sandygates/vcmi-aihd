#!/usr/bin/env python3
"""General-purpose CLI runner for the HD upscale & mapping quality evaluation toolbox."""

from __future__ import annotations

import argparse
import csv
import hashlib
import io
import json
import os
import shutil
import urllib.parse
import zipfile
from concurrent.futures import ProcessPoolExecutor, as_completed
from datetime import datetime
from pathlib import Path
from typing import Any

from PIL import Image

from .algo import (
    ManagedLocalVlmServer,
    OptionalIqaEvaluator,
    VlmConfig,
    VlmJudge,
    aggregate_summary,
    compute_basic_metrics,
    compute_face_metrics,
    compute_temporal_metrics,
    detect_face_roi,
    evaluate_item,
    infer_category,
    load_standards,
    resolve_default_vlm_config,
)
from .algo.archive_loader import H3ArchiveReader, ModZipReader, discover_common_mod_items

IMAGE_EXTS = {".png", ".webp", ".jpg", ".jpeg", ".bmp"}
UI_DIR = Path(__file__).resolve().parent / "ui"


def _parse_candidate_spec(spec: str) -> tuple[str, Path]:
    if "=" not in spec:
        raise ValueError(f"Invalid --candidate format '{spec}', expected Name=Path")
    name, raw_path = spec.split("=", 1)
    name = name.strip()
    path = Path(raw_path.strip())
    if not name or not path.exists():
        raise FileNotFoundError(f"Candidate '{name}' path does not exist: {path}")
    return name, path


def _collect_from_dirs(
    orig_dir: Path,
    cand_dirs: list[tuple[str, Path]],
    category_override: str | None = None,
) -> tuple[list[str], list[dict[str, Any]]]:
    cand_names = [n for n, _ in cand_dirs]
    raw_items: list[dict[str, Any]] = []

    def index_images(base: Path) -> dict[str, Path]:
        idx: dict[str, Path] = {}
        for p in sorted(base.rglob("*")):
            if p.is_file() and p.suffix.lower() in IMAGE_EXTS:
                rel = p.relative_to(base).with_suffix("").as_posix().lower()
                idx[rel] = p
        return idx

    orig_files = index_images(orig_dir)
    cand_indexes = {n: index_images(d) for n, d in cand_dirs}

    # Group files that share a parent subfolder if the folder contains >=2 numbered frames and --orig has subfolders.
    by_parent: dict[str, list[tuple[str, Path]]] = {}
    for rel, p in orig_files.items():
        parent = Path(rel).parent.as_posix()
        by_parent.setdefault(parent, []).append((rel, p))

    for rel, orig_path in orig_files.items():
        matched: dict[str, Path] = {}
        for name in cand_names:
            cp = cand_indexes[name].get(rel)
            if cp is not None:
                matched[name] = cp
        if not matched:
            continue
        title = orig_path.relative_to(orig_dir).as_posix()
        raw_items.append(
            {
                "id": rel.replace("/", "__"),
                "title": title,
                "category": category_override,
                "domain_hint": Path(rel).parent.as_posix(),
                "is_animation": False,
                "orig_path": orig_path,
                "candidate_paths": matched,
            }
        )
    return cand_names, raw_items


def _collect_from_manifest(manifest_path: Path) -> tuple[list[str], list[dict[str, Any]], str | None]:
    base = manifest_path.parent
    data = json.loads(manifest_path.read_text(encoding="utf-8"))
    eval_mode = data.get("eval_mode")
    cand_names: list[str] = list(data.get("candidates") or [])
    raw_items: list[dict[str, Any]] = []

    def resolve(p: str) -> Path:
        pp = Path(p)
        return pp if pp.is_absolute() else (base / pp)

    for idx, entry in enumerate(data.get("items") or []):
        is_anim = bool(entry.get("is_animation") or entry.get("frames"))
        if is_anim:
            frames = []
            for fr in entry["frames"]:
                fc = {k: resolve(v) for k, v in fr["candidates"].items() if v}
                for k in fc:
                    if k not in cand_names:
                        cand_names.append(k)
                frames.append({"orig": resolve(fr["orig"]), "candidates": fc})
            raw_items.append(
                {
                    "id": entry.get("id") or f"item-{idx + 1:04d}",
                    "title": entry.get("title") or entry.get("id") or f"Animation {idx + 1}",
                    "folder": entry.get("folder", ""),
                    "category": entry.get("category"),
                    "domain_hint": entry.get("domain", ""),
                    "is_animation": True,
                    "frames": frames,
                }
            )
        else:
            cpaths = {k: resolve(v) for k, v in entry["candidates"].items() if v}
            for k in cpaths:
                if k not in cand_names:
                    cand_names.append(k)
            raw_items.append(
                {
                    "id": entry.get("id") or f"item-{idx + 1:04d}",
                    "title": entry.get("title") or entry.get("id") or f"Item {idx + 1}",
                    "folder": entry.get("folder", ""),
                    "category": entry.get("category"),
                    "domain_hint": entry.get("domain", ""),
                    "is_animation": False,
                    "orig_path": resolve(entry["orig"]),
                    "candidate_paths": cpaths,
                }
            )
    return cand_names, raw_items, eval_mode


def _collect_from_legacy_dataset(dataset_path: Path, limit: int | None = None) -> tuple[list[str], list[dict[str, Any]], str]:
    """Import existing comparison_data.json from real-vs-seed or imagesr-mapping-compare."""
    base = dataset_path.parent
    data = json.loads(dataset_path.read_text(encoding="utf-8"))
    items_src = data.get("items") or []
    if limit is not None and limit > 0:
        items_src = items_src[:limit]

    # Detect schema: mapping-compare uses direct_path/mapped_path; multi-model uses real_path/seed_path/imagesr_path.
    sample = items_src[0] if items_src else {}
    is_mapping = "direct_path" in sample or "mapped_path" in sample
    eval_mode = "mapping" if is_mapping else "multi-model"

    cand_names: list[str] = []
    raw_items: list[dict[str, Any]] = []

    def add_name(n: str) -> None:
        if n not in cand_names:
            cand_names.append(n)

    for idx, it in enumerate(items_src):
        is_anim = bool(it.get("is_animation") and it.get("frames"))
        hint = f"{it.get('domain', '')} {it.get('domain_name', '')} {it.get('group', '')} {it.get('category', '')} {it.get('resource', '')}"
        folder = (
            it.get("folder")
            or (f"{it['group_zh']} ({it['group']})" if it.get("group_zh") and it.get("group") else "")
            or it.get("domain_name")
            or it.get("group")
            or ""
        )
        base_title = it.get("title") or it.get("resource") or (f"Anim {idx + 1}" if is_anim else f"Item {idx + 1}")
        src_label = (it.get("source_label") or "").strip()
        if is_mapping and src_label and src_label != "—" and src_label not in base_title:
            item_title = f"{base_title} ← {src_label}"
        else:
            item_title = base_title
        if is_anim:
            src_frames = it["frames"]
            if any("unique" in fr for fr in src_frames):
                uniq_frames = [fr for fr in src_frames if fr.get("unique")]
                if uniq_frames:
                    src_frames = uniq_frames
            frames = []
            for fr in src_frames:
                fc: dict[str, Path] = {}
                if is_mapping:
                    if fr.get("direct"):
                        add_name("Direct(原图直出)")
                        fc["Direct(原图直出)"] = base / fr["direct"]
                    if fr.get("mapped"):
                        add_name("Mapped(映射高清)")
                        fc["Mapped(映射高清)"] = base / fr["mapped"]
                else:
                    for field, label in (("real", "Real-ESRGAN"), ("seed", "SeedVR2"), ("imagesr", "ImageSR")):
                        if fr.get(field) and (base / fr[field]).is_file():
                            add_name(label)
                            fc[label] = base / fr[field]
                if fc and fr.get("orig") and (base / fr["orig"]).is_file():
                    frames.append({"orig": base / fr["orig"], "candidates": fc})
            if not frames:
                continue
            raw_items.append(
                {
                    "id": it.get("id") or f"anim-{idx + 1:04d}",
                    "title": item_title,
                    "folder": folder,
                    "category": None,
                    "domain_hint": hint,
                    "is_animation": True,
                    "frames": frames,
                }
            )
        else:
            orig_rel = it.get("orig_path")
            if not orig_rel or not (base / orig_rel).is_file():
                continue
            cpaths: dict[str, Path] = {}
            if is_mapping:
                if it.get("direct_path") and (base / it["direct_path"]).is_file():
                    add_name("Direct(原图直出)")
                    cpaths["Direct(原图直出)"] = base / it["direct_path"]
                if it.get("mapped_path") and (base / it["mapped_path"]).is_file():
                    add_name("Mapped(映射高清)")
                    cpaths["Mapped(映射高清)"] = base / it["mapped_path"]
            else:
                for field, label in (("real_path", "Real-ESRGAN"), ("seed_path", "SeedVR2"), ("imagesr_path", "ImageSR")):
                    if it.get(field) and (base / it[field]).is_file():
                        add_name(label)
                        cpaths[label] = base / it[field]
            if not cpaths:
                continue
            raw_items.append(
                {
                    "id": it.get("id") or f"item-{idx + 1:04d}",
                    "title": item_title,
                    "folder": folder,
                    "category": None,
                    "domain_hint": hint,
                    "is_animation": False,
                    "orig_path": base / orig_rel,
                    "candidate_paths": cpaths,
                }
            )

    return cand_names, raw_items, eval_mode


def _safe_fs_name(raw: str) -> str:
    return "".join(ch if ch.isalnum() or ch in "-_." else "_" for ch in raw).strip("._") or "item"


def _is_tileable_terrain(title: str, domain_hint: str) -> bool:
    probe = f"{domain_hint} {title}".lower()
    return any(k in probe for k in ("terrain", "grastl", "dirttl", "snowtl", "sandtl", "lavatl", "subbtl", "watrtl", "rocktl", "swmptl", "rougtl", "地形"))


def _stage_asset(src: Path, out_dir: Path, rel_target: str, link_assets: bool) -> str:
    if link_assets:
        try:
            return os.path.relpath(src.resolve(), out_dir.resolve()).replace("\\", "/")
        except ValueError:
            pass
    dest = out_dir / rel_target
    dest.parent.mkdir(parents=True, exist_ok=True)
    if not dest.exists():
        shutil.copy2(src, dest)
    return rel_target.replace("\\", "/")


def run_evaluation(
    title: str,
    eval_mode: str,
    cand_names: list[str],
    raw_items: list[dict[str, Any]],
    out_dir: Path,
    standards_path: Path | None = None,
    enable_iqa: bool = False,
    vlm_config: VlmConfig | None = None,
    vlm_mode: str = "off",
    vlm_limit: int = 20,
    link_assets: bool = False,
) -> dict[str, Any]:
    standards = load_standards(standards_path)
    iqa = OptionalIqaEvaluator(enabled=enable_iqa)
    out_dir.mkdir(parents=True, exist_ok=True)

    evaluated_items: list[dict[str, Any]] = []
    # Keep loaded PIL images for top-risk VLM triage without re-reading if small; otherwise reopen by path.
    item_source_refs: dict[str, dict[str, Any]] = {}

    for idx, raw in enumerate(raw_items):
        item_id = raw["id"]
        is_anim = bool(raw.get("is_animation"))

        if is_anim:
            frames = raw["frames"]
            orig_frames = [Image.open(fr["orig"]).convert("RGBA") for fr in frames]
            orig0 = orig_frames[0]
            has_alpha = bool(orig0.getchannel("A").getextrema()[0] < 250)
            category = raw.get("category") or infer_category(
                raw["title"], orig0.width, orig0.height, has_alpha, is_animation=True, domain_hint=raw.get("domain_hint", "")
            )

            first_cand_path = next(iter(frames[0]["candidates"].values()))
            first_cand_im = Image.open(first_cand_path).convert("RGBA")
            face_roi = detect_face_roi(first_cand_im, category)

            cand_metrics: dict[str, dict[str, Any]] = {}
            staged_frames: list[dict[str, Any]] = []
            safe_item_dir = _safe_fs_name(item_id)
            for fidx, fr in enumerate(frames):
                s_orig = _stage_asset(fr["orig"], out_dir, f"assets/{safe_item_dir}/orig_f{fidx:03d}{fr['orig'].suffix}", link_assets)
                s_cands = {}
                for cname, cpath in fr["candidates"].items():
                    safe_c = _safe_fs_name(cname)
                    s_cands[cname] = _stage_asset(cpath, out_dir, f"assets/{safe_item_dir}/{safe_c}_f{fidx:03d}{cpath.suffix}", link_assets)
                staged_frames.append({"orig": s_orig, "candidates": s_cands})

            check_seam = _is_tileable_terrain(raw["title"], raw.get("domain_hint", ""))
            for cname in cand_names:
                c_paths = [fr["candidates"].get(cname) for fr in frames]
                if not all(c_paths):
                    continue
                c_frames = [Image.open(p).convert("RGBA") for p in c_paths if p is not None]
                m = compute_basic_metrics(orig0, c_frames[0], check_seam=check_seam)
                m.update(compute_temporal_metrics(orig_frames, c_frames))
                m.update(compute_face_metrics(orig0, c_frames[0], face_roi))
                if iqa.available:
                    m.update(iqa.evaluate(orig0, c_frames[0]))
                cand_metrics[cname] = m

            if not cand_metrics:
                continue

            ev = evaluate_item(category, cand_metrics, standards, eval_mode=eval_mode)
            evaluated_items.append(
                {
                    "id": item_id,
                    "title": raw["title"],
                    "folder": raw.get("folder", ""),
                    "is_animation": True,
                    "orig_w": orig0.width,
                    "orig_h": orig0.height,
                    "cand_w": first_cand_im.width,
                    "cand_h": first_cand_im.height,
                    "face_roi": face_roi,
                    "frames": staged_frames,
                    "metrics": cand_metrics,
                    "evaluation": ev,
                }
            )
            item_source_refs[item_id] = {"orig": frames[0]["orig"], "candidates": frames[0]["candidates"]}
        else:
            orig_path: Path = raw["orig_path"]
            orig_im = Image.open(orig_path).convert("RGBA")
            has_alpha = bool(orig_im.getchannel("A").getextrema()[0] < 250)
            category = raw.get("category") or infer_category(
                raw["title"], orig_im.width, orig_im.height, has_alpha, is_animation=False, domain_hint=raw.get("domain_hint", "")
            )

            first_cand_path = next(iter(raw["candidate_paths"].values()))
            first_cand_im = Image.open(first_cand_path).convert("RGBA")
            face_roi = detect_face_roi(first_cand_im, category)

            safe_item_dir = _safe_fs_name(item_id)
            staged_orig = _stage_asset(orig_path, out_dir, f"assets/{safe_item_dir}/orig{orig_path.suffix}", link_assets)
            staged_cands: dict[str, str] = {}
            cand_metrics = {}
            check_seam = _is_tileable_terrain(raw["title"], raw.get("domain_hint", ""))
            for cname in cand_names:
                cpath = raw["candidate_paths"].get(cname)
                if cpath is None:
                    continue
                safe_c = _safe_fs_name(cname)
                staged_cands[cname] = _stage_asset(cpath, out_dir, f"assets/{safe_item_dir}/{safe_c}{cpath.suffix}", link_assets)
                cim = Image.open(cpath).convert("RGBA")
                m = compute_basic_metrics(orig_im, cim, check_seam=check_seam)
                m.update(compute_face_metrics(orig_im, cim, face_roi))
                if iqa.available:
                    m.update(iqa.evaluate(orig_im, cim))
                cand_metrics[cname] = m

            if not cand_metrics:
                continue

            ev = evaluate_item(category, cand_metrics, standards, eval_mode=eval_mode)
            evaluated_items.append(
                {
                    "id": item_id,
                    "title": raw["title"],
                    "folder": raw.get("folder", ""),
                    "is_animation": False,
                    "orig_w": orig_im.width,
                    "orig_h": orig_im.height,
                    "cand_w": first_cand_im.width,
                    "cand_h": first_cand_im.height,
                    "face_roi": face_roi,
                    "orig_path": staged_orig,
                    "candidate_paths": staged_cands,
                    "metrics": cand_metrics,
                    "evaluation": ev,
                }
            )
            item_source_refs[item_id] = {"orig": orig_path, "candidates": raw["candidate_paths"]}

    # Optional Layer 3b: Funnel VLM semantic audit on highest-risk items (or all items).
    vlm_ran = 0
    vlm_model_used = ""
    effective_vlm = vlm_config
    if vlm_mode != "off" and (effective_vlm is None or not effective_vlm.is_configured):
        effective_vlm = resolve_default_vlm_config()

    if vlm_mode != "off" and effective_vlm and effective_vlm.is_configured:
        ranked_for_vlm = sorted(evaluated_items, key=lambda x: x["evaluation"]["risk_score"], reverse=True)
        if vlm_mode == "auto":
            limit_n = max(0, vlm_limit)
            # Spread VLM audits across distinct folders/groups first so multi-group reports get broad coverage.
            folders_present = {x.get("folder") for x in ranked_for_vlm if x.get("folder")}
            if len(folders_present) > 1 and limit_n > 0:
                per_folder_cap = max(2, (limit_n + len(folders_present) - 1) // len(folders_present))
                picked: list[dict[str, Any]] = []
                seen_ids: set[str] = set()
                folder_counts: dict[str, int] = {}
                for it in ranked_for_vlm:
                    f = it.get("folder") or it["evaluation"]["category"]
                    if folder_counts.get(f, 0) < per_folder_cap:
                        picked.append(it)
                        seen_ids.add(it["id"])
                        folder_counts[f] = folder_counts.get(f, 0) + 1
                    if len(picked) >= limit_n:
                        break
                if len(picked) < limit_n:
                    for it in ranked_for_vlm:
                        if it["id"] not in seen_ids:
                            picked.append(it)
                            seen_ids.add(it["id"])
                        if len(picked) >= limit_n:
                            break
                ranked_for_vlm = picked
            else:
                ranked_for_vlm = ranked_for_vlm[:limit_n]
        if ranked_for_vlm:
            vlm_model_used = effective_vlm.model
            judge = VlmJudge(effective_vlm)
            sheet_dir = out_dir / "vlm_sheets"
            log_path = out_dir / "vlm_server.log"
            with ManagedLocalVlmServer(effective_vlm, log_path=log_path):
                for idx_v, it in enumerate(ranked_for_vlm, 1):
                    refs = item_source_refs[it["id"]]
                    orig_im = Image.open(refs["orig"]).convert("RGBA")
                    cands = [(n, Image.open(refs["candidates"][n]).convert("RGBA")) for n in cand_names if n in refs["candidates"]]
                    print(f"  [VLM {idx_v}/{len(ranked_for_vlm)}] Auditing {it['title']} ({effective_vlm.model})...", flush=True)
                    try:
                        vlm_res = judge.audit(
                            orig_im=orig_im,
                            candidates=cands,
                            title=it["title"],
                            category=it["evaluation"]["category"],
                            eval_mode=eval_mode,
                            face_roi=it["face_roi"],
                            save_sheet_path=sheet_dir / f"{_safe_fs_name(it['id'])}.png",
                        )
                    except (RuntimeError, TimeoutError, OSError) as exc:
                        print(f"  [VLM {idx_v}/{len(ranked_for_vlm)}] Skipped due to error: {exc}", flush=True)
                        continue
                    it["vlm_audit"] = vlm_res
                    it["evaluation"] = evaluate_item(
                        category=it["evaluation"]["category"],
                        candidate_metrics=it["metrics"],
                        standards=standards,
                        eval_mode=eval_mode,
                        vlm_result=vlm_res,
                    )
                    vlm_ran += 1

    summary = aggregate_summary(evaluated_items, cand_names)
    by_folder: dict[str, list[dict[str, Any]]] = {}
    for it in evaluated_items:
        if it.get("folder"):
            by_folder.setdefault(it["folder"], []).append(it)
    folder_summary = {f: aggregate_summary(flist, cand_names) for f, flist in sorted(by_folder.items())}
    report_id = hashlib.sha1(f"{title}:{eval_mode}:{','.join(cand_names)}".encode("utf-8")).hexdigest()[:12]
    report = {
        "report_id": report_id,
        "title": title,
        "eval_mode": eval_mode,
        "generated_at": datetime.now().strftime("%Y-%m-%d %H:%M"),
        "standards_version": standards.get("version", "1.0.0"),
        "iqa_backend": iqa.backend_info,
        "vlm_model": vlm_model_used,
        "vlm_audited_count": vlm_ran,
        "candidates": cand_names,
        "category_labels": {k: v["label"] for k, v in standards["categories"].items()},
        "veto_tags": standards.get("veto_tags", []),
        "summary": summary,
        "folder_summary": folder_summary,
        "items": evaluated_items,
    }

    # Write machine-readable JSON, offline-capable JS bundle, CSV summary, and reusable UI files.
    (out_dir / "eval_data.json").write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    (out_dir / "eval_data.js").write_text(
        "window.EVAL_DATA = " + json.dumps(report, ensure_ascii=False) + ";\n",
        encoding="utf-8",
    )

    with (out_dir / "summary.csv").open("w", encoding="utf-8-sig", newline="") as fh:
        writer = csv.writer(fh)
        header = ["id", "title", "folder", "category", "is_animation", "auto_winner", "risk_score", "score_spread"]
        for c in cand_names:
            header.extend([f"{c}_status", f"{c}_score", f"{c}_veto_reasons"])
        writer.writerow(header)
        for it in evaluated_items:
            ev = it["evaluation"]
            row = [it["id"], it["title"], it.get("folder", ""), ev["category"], int(it["is_animation"]), ev["auto_winner"], ev["risk_score"], ev["score_spread"]]
            for c in cand_names:
                ce = ev["candidates"].get(c)
                if ce:
                    row.extend([ce["status"], ce["final_score"], "; ".join(ce["veto_reasons"])])
                else:
                    row.extend(["", "", ""])
            writer.writerow(row)

    for ui_file in ("index.html", "styles.css", "app.js"):
        shutil.copy2(UI_DIR / ui_file, out_dir / ui_file)

    return report


_WORKER_ORIG_READER: H3ArchiveReader | None = None
_WORKER_ZIP_CACHE: dict[str, zipfile.ZipFile] = {}
_WORKER_STANDARDS: dict[str, Any] | None = None


def _init_archive_worker(data_dir_str: str, standards_path_str: str | None) -> None:
    global _WORKER_ORIG_READER, _WORKER_ZIP_CACHE, _WORKER_STANDARDS
    import cv2

    cv2.setNumThreads(1)
    _WORKER_ORIG_READER = H3ArchiveReader(data_dir_str)
    _WORKER_ZIP_CACHE = {}
    _WORKER_STANDARDS = load_standards(standards_path_str)


def _worker_read_zip_image(zp_str: str, exact_name: str) -> Image.Image:
    zf = _WORKER_ZIP_CACHE.get(zp_str)
    if zf is None:
        if len(_WORKER_ZIP_CACHE) >= 24:
            old_k = next(iter(_WORKER_ZIP_CACHE))
            _WORKER_ZIP_CACHE.pop(old_k).close()
        zf = zipfile.ZipFile(zp_str, "r")
        _WORKER_ZIP_CACHE[zp_str] = zf
    return Image.open(io.BytesIO(zf.read(exact_name))).convert("RGBA")


def _asset_url(src: str, key: str) -> str:
    return f"/api/asset?src={urllib.parse.quote(src, safe='')}&key={urllib.parse.quote(key, safe='/')}"


def _eval_archive_chunk(args_tuple: tuple[list[dict[str, Any]], list[str], str]) -> tuple[list[dict[str, Any]], int]:
    chunk, cand_names, eval_mode = args_tuple
    assert _WORKER_ORIG_READER is not None and _WORKER_STANDARDS is not None
    out_items: list[dict[str, Any]] = []
    skipped = 0

    for raw in chunk:
        is_anim = bool(raw.get("is_animation"))
        check_seam = _is_tileable_terrain(raw["title"], raw.get("domain_hint", ""))

        if is_anim:
            frame_keys: list[str] = raw["frame_keys"]
            # Evaluate up to 3 consecutive frames for true adjacent-frame flicker while preserving all frames for UI playback.
            sample_idx = list(range(min(len(frame_keys), 3)))

            orig_frames: list[Image.Image] = []
            valid_sample_keys: list[str] = []
            for si in sample_idx:
                im = _WORKER_ORIG_READER.decode_key(frame_keys[si])
                if im is not None:
                    orig_frames.append(im)
                    valid_sample_keys.append(frame_keys[si])
            if not orig_frames:
                skipped += 1
                continue

            orig0 = orig_frames[0]
            has_alpha = bool(orig0.getchannel("A").getextrema()[0] < 250)
            category = infer_category(
                raw["title"], orig0.width, orig0.height, has_alpha, is_animation=True, domain_hint=raw.get("domain_hint", "")
            )

            first_key = valid_sample_keys[0]
            first_c_loc = raw["frame_locs"][first_key][cand_names[0]]
            first_cand_im = _worker_read_zip_image(first_c_loc[0], first_c_loc[1])
            face_roi = detect_face_roi(first_cand_im, category)

            cand_metrics: dict[str, dict[str, Any]] = {}
            for cname in cand_names:
                c_frames = []
                for fk in valid_sample_keys:
                    loc = raw["frame_locs"][fk].get(cname)
                    if loc is None:
                        c_frames = []
                        break
                    c_frames.append(_worker_read_zip_image(loc[0], loc[1]))
                if not c_frames:
                    continue
                m = compute_basic_metrics(orig0, c_frames[0], check_seam=check_seam)
                if len(c_frames) >= 2:
                    m.update(compute_temporal_metrics(orig_frames, c_frames))
                m.update(compute_face_metrics(orig0, c_frames[0], face_roi))
                cand_metrics[cname] = m

            if not cand_metrics:
                skipped += 1
                continue

            ev = evaluate_item(category, cand_metrics, _WORKER_STANDARDS, eval_mode=eval_mode)
            ui_frames = [
                {"orig": _asset_url("orig", fk), "candidates": {c: _asset_url(c, fk) for c in cand_names}}
                for fk in frame_keys
            ]
            out_items.append(
                {
                    "id": raw["id"],
                    "title": raw["title"],
                    "folder": raw.get("folder", ""),
                    "is_animation": True,
                    "rep_key": first_key,
                    "orig_w": orig0.width,
                    "orig_h": orig0.height,
                    "cand_w": first_cand_im.width,
                    "cand_h": first_cand_im.height,
                    "face_roi": face_roi,
                    "frames": ui_frames,
                    "metrics": cand_metrics,
                    "evaluation": ev,
                }
            )
        else:
            mod_key: str = raw["mod_key"]
            orig_im = _WORKER_ORIG_READER.decode_key(mod_key)
            if orig_im is None:
                skipped += 1
                continue
            has_alpha = bool(orig_im.getchannel("A").getextrema()[0] < 250)
            category = infer_category(
                raw["title"], orig_im.width, orig_im.height, has_alpha, is_animation=False, domain_hint=raw.get("domain_hint", "")
            )

            first_loc = raw["locs"][cand_names[0]]
            first_cand_im = _worker_read_zip_image(first_loc[0], first_loc[1])
            face_roi = detect_face_roi(first_cand_im, category)

            cand_metrics = {}
            for cname in cand_names:
                loc = raw["locs"].get(cname)
                if loc is None:
                    continue
                cim = _worker_read_zip_image(loc[0], loc[1])
                m = compute_basic_metrics(orig_im, cim, check_seam=check_seam)
                m.update(compute_face_metrics(orig_im, cim, face_roi))
                cand_metrics[cname] = m

            if not cand_metrics:
                skipped += 1
                continue

            ev = evaluate_item(category, cand_metrics, _WORKER_STANDARDS, eval_mode=eval_mode)
            out_items.append(
                {
                    "id": raw["id"],
                    "title": raw["title"],
                    "folder": raw.get("folder", ""),
                    "is_animation": False,
                    "rep_key": mod_key,
                    "orig_w": orig_im.width,
                    "orig_h": orig_im.height,
                    "cand_w": first_cand_im.width,
                    "cand_h": first_cand_im.height,
                    "face_roi": face_roi,
                    "orig_path": _asset_url("orig", mod_key),
                    "candidate_paths": {c: _asset_url(c, mod_key) for c in cand_names},
                    "metrics": cand_metrics,
                    "evaluation": ev,
                }
            )

    return out_items, skipped


def run_aihd_mods_evaluation(
    title: str,
    data_dir: Path,
    mod_specs: list[tuple[str, Path]],
    category_jsons: list[Path],
    out_dir: Path,
    exclude_refined: bool = True,
    limit: int | None = None,
    workers: int = 8,
    standards_path: Path | None = None,
    vlm_config: VlmConfig | None = None,
    vlm_mode: str = "auto",
    vlm_limit: int = 30,
) -> dict[str, Any]:
    standards = load_standards(standards_path)
    out_dir.mkdir(parents=True, exist_ok=True)
    cand_names = [n for n, _ in mod_specs]

    items_meta, mod_indexes, excluded_refined = discover_common_mod_items(
        mod_specs=mod_specs,
        category_json_paths=category_jsons,
        exclude_refined=exclude_refined,
    )
    if limit is not None and limit > 0:
        items_meta = items_meta[:limit]

    print(
        f"Discovered {len(items_meta)} common un-refined items across {', '.join(cand_names)} "
        f"(excluded {len(excluded_refined)} refined PNGs).",
        flush=True,
    )

    # Attach exact (zip_path, entry_name) tuples so workers never re-scan zip directories.
    tasks_data: list[dict[str, Any]] = []
    for it in items_meta:
        if it["is_animation"]:
            flocs = {fk: {c: mod_indexes[c][fk] for c in cand_names} for fk in it["frame_keys"]}
            tasks_data.append({**it, "frame_locs": flocs})
        else:
            mk = it["mod_key"]
            locs = {c: mod_indexes[c][mk] for c in cand_names}
            tasks_data.append({**it, "locs": locs})

    # Stride tasks across chunks so huge DATA4X screens are evenly spread across workers instead of spiking RAM together.
    chunk_size = 32
    num_chunks = max(1, (len(tasks_data) + chunk_size - 1) // chunk_size)
    chunks = [tasks_data[i::num_chunks] for i in range(num_chunks)]
    evaluated_items: list[dict[str, Any]] = []
    skipped_total = 0

    max_workers = max(1, min(workers, len(chunks) or 1))
    print(f"Running Layer 1 + Layer 3a evaluation across {max_workers} worker processes...", flush=True)
    with ProcessPoolExecutor(
        max_workers=max_workers,
        initializer=_init_archive_worker,
        initargs=(str(data_dir), str(standards_path) if standards_path else None),
    ) as pool:
        futs = [pool.submit(_eval_archive_chunk, (ch, cand_names, "multi-model")) for ch in chunks]
        done_chunks = 0
        for fut in as_completed(futs):
            part_items, sk = fut.result()
            evaluated_items.extend(part_items)
            skipped_total += sk
            done_chunks += 1
            if done_chunks % 15 == 0 or done_chunks == len(chunks):
                print(
                    f"  [Layer1] {len(evaluated_items)}/{len(tasks_data)} items evaluated ({done_chunks}/{len(chunks)} chunks, skipped={skipped_total})",
                    flush=True,
                )

    evaluated_items.sort(key=lambda x: x["id"])

    # Optional Layer 3b: Funnel local/cloud VLM semantic audit on highest-risk / portrait / spread items.
    vlm_ran = 0
    vlm_model_used = ""
    effective_vlm = vlm_config
    if vlm_mode != "off" and (effective_vlm is None or not effective_vlm.is_configured):
        effective_vlm = resolve_default_vlm_config()

    if vlm_mode != "off" and effective_vlm and effective_vlm.is_configured and evaluated_items:
        ranked_for_vlm = sorted(evaluated_items, key=lambda x: x["evaluation"]["risk_score"], reverse=True)
        if vlm_mode == "auto":
            # Ensure VLM covers a balanced mix: top high-risk portraits + top high-risk non-portraits.
            portraits = [x for x in ranked_for_vlm if x["evaluation"]["category"] == "portrait"]
            others = [x for x in ranked_for_vlm if x["evaluation"]["category"] != "portrait"]
            p_quota = min(len(portraits), max(1, vlm_limit // 2))
            o_quota = min(len(others), max(0, vlm_limit - p_quota))
            ranked_for_vlm = portraits[:p_quota] + others[:o_quota]
            if len(ranked_for_vlm) < vlm_limit:
                seen = {x["id"] for x in ranked_for_vlm}
                for x in sorted(evaluated_items, key=lambda it: it["evaluation"]["risk_score"], reverse=True):
                    if x["id"] not in seen:
                        ranked_for_vlm.append(x)
                        seen.add(x["id"])
                    if len(ranked_for_vlm) >= vlm_limit:
                        break

        if ranked_for_vlm:
            vlm_model_used = effective_vlm.model
            judge = VlmJudge(effective_vlm)
            sheet_dir = out_dir / "vlm_sheets"
            log_path = out_dir / "vlm_server.log"
            orig_reader = H3ArchiveReader(data_dir)
            mod_readers = {n: ModZipReader(d) for n, d in mod_specs}
            try:
                with ManagedLocalVlmServer(effective_vlm, log_path=log_path):
                    for idx_v, it in enumerate(ranked_for_vlm, 1):
                        rk = it["rep_key"]
                        orig_im = orig_reader.decode_key(rk)
                        if orig_im is None:
                            continue
                        cands = []
                        for cn in cand_names:
                            cim = mod_readers[cn].read_image(rk)
                            if cim is not None:
                                cands.append((cn, cim))
                        if not cands:
                            continue
                        print(f"  [VLM {idx_v}/{len(ranked_for_vlm)}] Auditing {it['title']} ({effective_vlm.model})...", flush=True)
                        try:
                            vlm_res = judge.audit(
                                orig_im=orig_im,
                                candidates=cands,
                                title=it["title"],
                                category=it["evaluation"]["category"],
                                eval_mode="multi-model",
                                face_roi=it["face_roi"],
                                save_sheet_path=sheet_dir / f"{_safe_fs_name(it['id'])}.png",
                            )
                        except Exception as exc:
                            print(f"  [VLM WARN] Failed on {it['title']}: {exc}", flush=True)
                            continue
                        it["vlm_audit"] = vlm_res
                        it["evaluation"] = evaluate_item(
                            category=it["evaluation"]["category"],
                            candidate_metrics=it["metrics"],
                            standards=standards,
                            eval_mode="multi-model",
                            vlm_result=vlm_res,
                        )
                        vlm_ran += 1
            finally:
                for r in mod_readers.values():
                    r.close()

    # Aggregate overall and per-folder summaries.
    summary = aggregate_summary(evaluated_items, cand_names)
    by_folder: dict[str, list[dict[str, Any]]] = {}
    for it in evaluated_items:
        by_folder.setdefault(it.get("folder") or "其他", []).append(it)
    folder_summary = {f: aggregate_summary(flist, cand_names) for f, flist in sorted(by_folder.items())}

    # Strip internal rep_key before serializing.
    for it in evaluated_items:
        it.pop("rep_key", None)

    report_id = hashlib.sha1(f"{title}:aihd-mods:{','.join(cand_names)}".encode("utf-8")).hexdigest()[:12]
    report = {
        "report_id": report_id,
        "title": title,
        "eval_mode": "multi-model",
        "generated_at": datetime.now().strftime("%Y-%m-%d %H:%M"),
        "standards_version": standards.get("version", "1.0.0"),
        "iqa_backend": {"enabled": False, "available": False, "metrics": []},
        "vlm_model": vlm_model_used,
        "vlm_audited_count": vlm_ran,
        "excluded_refined_count": len(excluded_refined),
        "excluded_refined": excluded_refined,
        "archive_sources": {
            "data_dir": str(data_dir.resolve()),
            "mods": {n: str(p.resolve()) for n, p in mod_specs},
        },
        "candidates": cand_names,
        "category_labels": {k: v["label"] for k, v in standards["categories"].items()},
        "veto_tags": standards.get("veto_tags", []),
        "summary": summary,
        "folder_summary": folder_summary,
        "items": evaluated_items,
    }

    (out_dir / "eval_data.json").write_text(json.dumps(report, ensure_ascii=False), encoding="utf-8")
    (out_dir / "eval_data.js").write_text(
        "window.EVAL_DATA = " + json.dumps(report, ensure_ascii=False) + ";\n",
        encoding="utf-8",
    )
    (out_dir / "folder_summary.json").write_text(
        json.dumps({"summary": summary, "excluded_refined": excluded_refined, "folder_summary": folder_summary}, ensure_ascii=False, indent=2),
        encoding="utf-8",
    )

    with (out_dir / "summary.csv").open("w", encoding="utf-8-sig", newline="") as fh:
        writer = csv.writer(fh)
        header = ["id", "title", "folder", "category", "is_animation", "auto_winner", "risk_score", "score_spread", "vlm_summary"]
        for c in cand_names:
            header.extend([f"{c}_status", f"{c}_score", f"{c}_veto_reasons"])
        writer.writerow(header)
        for it in evaluated_items:
            ev = it["evaluation"]
            row = [
                it["id"],
                it["title"],
                it.get("folder", ""),
                ev["category"],
                int(it["is_animation"]),
                ev["auto_winner"],
                ev["risk_score"],
                ev["score_spread"],
                ev.get("vlm_summary", ""),
            ]
            for c in cand_names:
                ce = ev["candidates"].get(c)
                if ce:
                    row.extend([ce["status"], ce["final_score"], "; ".join(ce["veto_reasons"])])
                else:
                    row.extend(["", "", ""])
            writer.writerow(row)

    for ui_file in ("index.html", "styles.css", "app.js"):
        shutil.copy2(UI_DIR / ui_file, out_dir / ui_file)

    return report


def enrich_report_with_vlm(
    report_dir: Path,
    vlm_config: VlmConfig,
    vlm_limit: int = 20,
    standards_path: Path | None = None,
) -> dict[str, Any]:
    """Incrementally run Layer-3b VLM audit on an existing report without re-running Layer 1."""
    eval_json_path = report_dir / "eval_data.json"
    if not eval_json_path.is_file():
        raise FileNotFoundError(f"eval_data.json not found in {report_dir}")
    report = json.loads(eval_json_path.read_text(encoding="utf-8"))
    standards = load_standards(standards_path)
    cand_names: list[str] = list(report["candidates"])
    eval_mode: str = report.get("eval_mode", "multi-model")
    items: list[dict[str, Any]] = report["items"]

    archive_sources = report.get("archive_sources")
    if not isinstance(archive_sources, dict):
        raise ValueError("Report does not contain archive_sources metadata")

    # Select balanced Top-N items: half portraits (preferring TWCRPORT / HPL large portraits), half diverse other domains.
    unaudited = [it for it in items if not it.get("vlm_audit")]
    portraits = sorted(
        [it for it in unaudited if it["evaluation"]["category"] == "portrait"],
        key=lambda x: (1 if ("TWCRPORT" in x["id"] or "HPL" in x["id"]) else 0, x["evaluation"]["risk_score"]),
        reverse=True,
    )
    others = sorted(
        [it for it in unaudited if it["evaluation"]["category"] != "portrait"],
        key=lambda x: x["evaluation"]["risk_score"],
        reverse=True,
    )
    # Diversify others so we don't pick 10 items from the same folder.
    diverse_others: list[dict[str, Any]] = []
    seen_folders: dict[str, int] = {}
    for it in others:
        f = it.get("folder") or it["evaluation"]["category"]
        if seen_folders.get(f, 0) < 2:
            diverse_others.append(it)
            seen_folders[f] = seen_folders.get(f, 0) + 1
        if len(diverse_others) >= vlm_limit:
            break

    p_quota = min(len(portraits), max(1, vlm_limit // 2))
    o_quota = min(len(diverse_others), max(0, vlm_limit - p_quota))
    selected = portraits[:p_quota] + diverse_others[:o_quota]

    orig_reader = H3ArchiveReader(archive_sources["data_dir"])
    mod_readers = {n: ModZipReader(d) for n, d in (archive_sources.get("mods") or {}).items()}
    judge = VlmJudge(vlm_config)
    sheet_dir = report_dir / "vlm_sheets"
    log_path = report_dir / "vlm_server.log"

    def extract_key_from_url(url: str) -> str:
        qs = urllib.parse.parse_qs(urllib.parse.urlsplit(url).query)
        return (qs.get("key") or [""])[0]

    vlm_ran = int(report.get("vlm_audited_count", 0))
    try:
        with ManagedLocalVlmServer(vlm_config, log_path=log_path):
            for idx_v, it in enumerate(selected, 1):
                url = it["frames"][0]["orig"] if it.get("is_animation") else it.get("orig_path", "")
                rk = extract_key_from_url(url)
                if not rk:
                    continue
                orig_im = orig_reader.decode_key(rk)
                if orig_im is None:
                    continue
                cands = []
                for cn in cand_names:
                    cim = mod_readers[cn].read_image(rk)
                    if cim is not None:
                        cands.append((cn, cim))
                if not cands:
                    continue
                print(f"  [VLM {idx_v}/{len(selected)}] Auditing {it['title']} ({vlm_config.model})...", flush=True)
                try:
                    vlm_res = judge.audit(
                        orig_im=orig_im,
                        candidates=cands,
                        title=it["title"],
                        category=it["evaluation"]["category"],
                        eval_mode=eval_mode,
                        face_roi=it.get("face_roi"),
                        save_sheet_path=sheet_dir / f"{_safe_fs_name(it['id'])}.png",
                    )
                except Exception as exc:
                    print(f"  [VLM WARN] Failed on {it['title']}: {exc}", flush=True)
                    continue
                it["vlm_audit"] = vlm_res
                it["evaluation"] = evaluate_item(
                    category=it["evaluation"]["category"],
                    candidate_metrics=it["metrics"],
                    standards=standards,
                    eval_mode=eval_mode,
                    vlm_result=vlm_res,
                )
                vlm_ran += 1
    finally:
        for r in mod_readers.values():
            r.close()

    report["vlm_model"] = vlm_config.model
    report["vlm_audited_count"] = vlm_ran
    report["summary"] = aggregate_summary(items, cand_names)
    by_folder: dict[str, list[dict[str, Any]]] = {}
    for it in items:
        by_folder.setdefault(it.get("folder") or "其他", []).append(it)
    report["folder_summary"] = {f: aggregate_summary(flist, cand_names) for f, flist in sorted(by_folder.items())}

    eval_json_path.write_text(json.dumps(report, ensure_ascii=False), encoding="utf-8")
    (report_dir / "eval_data.js").write_text(
        "window.EVAL_DATA = " + json.dumps(report, ensure_ascii=False) + ";\n",
        encoding="utf-8",
    )
    (report_dir / "folder_summary.json").write_text(
        json.dumps(
            {
                "summary": report["summary"],
                "excluded_refined": report.get("excluded_refined", []),
                "folder_summary": report["folder_summary"],
            },
            ensure_ascii=False,
            indent=2,
        ),
        encoding="utf-8",
    )
    return report


def main() -> None:
    parser = argparse.ArgumentParser(description="General-purpose HD upscale & mapping quality evaluation toolbox.")
    parser.add_argument("--title", default="AI 高清质量评比", help="Report title shown in UI")
    parser.add_argument("--mode", choices=["multi-model", "mapping"], default=None, help="Evaluation mode")
    parser.add_argument("--orig", type=Path, help="Directory of original low-res images")
    parser.add_argument("--candidate", action="append", default=[], help="Candidate in Name=Directory format (repeatable)")
    parser.add_argument("--category", choices=["portrait", "sprite_anim", "sprite_static", "scene_bg", "ui_icon"], default=None)
    parser.add_argument("--manifest", type=Path, help="Explicit JSON manifest describing items and candidates")
    parser.add_argument("--from-dataset", type=Path, help="Import existing comparison_data.json")
    parser.add_argument("--enrich-vlm", type=Path, default=None, help="Run incremental VLM audit on an existing report directory")
    parser.add_argument("--from-aihd-mods", action="store_true", help="Directly compare AIHD Mod ZIP packages against VCMI Data/*.lod")
    parser.add_argument("--data-dir", type=Path, default=Path(r"D:\vcmi\Data"), help="VCMI Data directory containing *.lod files")
    parser.add_argument("--mod", action="append", default=[], help="AIHD Mod in Name=ModDir format (repeatable, used with --from-aihd-mods)")
    parser.add_argument("--category-json", action="append", default=[], help="category.json path(s) for folder metadata & refine exclusion")
    parser.add_argument("--exclude-refined", action="store_true", help="Exclude resources/frames with refine/frameRefines in category.json")
    parser.add_argument("--workers", type=int, default=8, help="Parallel CPU workers for --from-aihd-mods")
    parser.add_argument("--limit", type=int, default=None, help="Optional max items to evaluate")
    parser.add_argument("--standards", type=Path, default=None, help="Custom standards.json path")
    parser.add_argument("--output", type=Path, required=True, help="Output directory for report and UI")
    parser.add_argument("--link-assets", action="store_true", help="Use relative links instead of copying asset images")
    parser.add_argument("--enable-iqa", action="store_true", help="Enable optional pyiqa/lpips Layer-2 perceptual metrics")
    parser.add_argument("--vlm-mode", choices=["off", "auto", "all"], default="auto", help="Layer-3b VLM semantic audit mode (default: auto when local/env VLM is configured)")
    parser.add_argument("--vlm-limit", type=int, default=20, help="Max high-risk items sent to VLM when --vlm-mode auto")
    parser.add_argument("--vlm-config", type=Path, default=None, help="Optional local vlm_config.json path")
    parser.add_argument("--vlm-base-url", default="", help="OpenAI-compatible VLM base URL (overrides local config)")
    parser.add_argument("--vlm-model", default="", help="VLM model name (overrides local config)")
    parser.add_argument("--vlm-api-key", default="", help="Optional VLM API key (or set VLM_API_KEY env var)")
    args = parser.parse_args()

    if args.vlm_base_url and args.vlm_model:
        vlm_cfg = VlmConfig(base_url=args.vlm_base_url, model=args.vlm_model, api_key=args.vlm_api_key)
    else:
        vlm_cfg = resolve_default_vlm_config(args.vlm_config) if args.vlm_mode != "off" else None

    if args.enrich_vlm:
        if not vlm_cfg or not vlm_cfg.is_configured:
            parser.error("--enrich-vlm requires a configured local or remote VLM")
        report = enrich_report_with_vlm(
            report_dir=args.enrich_vlm,
            vlm_config=vlm_cfg,
            vlm_limit=args.vlm_limit,
            standards_path=args.standards,
        )
        eval_mode = report.get("eval_mode", "multi-model")
    elif args.from_aihd_mods:
        if not args.mod:
            parser.error("--from-aihd-mods requires at least two --mod Name=Dir arguments")
        mod_specs = [_parse_candidate_spec(m) for m in args.mod]
        cat_jsons = [Path(p) for p in args.category_json]
        eval_mode = "multi-model"
        report = run_aihd_mods_evaluation(
            title=args.title,
            data_dir=args.data_dir,
            mod_specs=mod_specs,
            category_jsons=cat_jsons,
            out_dir=args.output,
            exclude_refined=args.exclude_refined,
            limit=args.limit,
            workers=args.workers,
            standards_path=args.standards,
            vlm_config=vlm_cfg,
            vlm_mode=args.vlm_mode,
            vlm_limit=args.vlm_limit,
        )
    else:
        if args.from_dataset:
            cand_names, raw_items, detected_mode = _collect_from_legacy_dataset(args.from_dataset, limit=args.limit)
            eval_mode = args.mode or detected_mode
        elif args.manifest:
            cand_names, raw_items, detected_mode = _collect_from_manifest(args.manifest)
            if args.limit:
                raw_items = raw_items[: args.limit]
            eval_mode = args.mode or detected_mode or "multi-model"
        elif args.orig and args.candidate:
            cand_specs = [_parse_candidate_spec(c) for c in args.candidate]
            cand_names, raw_items = _collect_from_dirs(args.orig, cand_specs, category_override=args.category)
            if args.limit:
                raw_items = raw_items[: args.limit]
            eval_mode = args.mode or "multi-model"
        else:
            parser.error("Provide one of: --from-aihd-mods, --from-dataset, --manifest, or (--orig and --candidate)")

        report = run_evaluation(
            title=args.title,
            eval_mode=eval_mode,
            cand_names=cand_names,
            raw_items=raw_items,
            out_dir=args.output,
            standards_path=args.standards,
            enable_iqa=args.enable_iqa,
            vlm_config=vlm_cfg,
            vlm_mode=args.vlm_mode,
            vlm_limit=args.vlm_limit,
            link_assets=args.link_assets,
        )

    s = report["summary"]
    vlm_info = f", VLM={report['vlm_model']} ({report['vlm_audited_count']} audited)" if report.get("vlm_audited_count") else ", VLM=off"
    print(f"Evaluated {s['total_items']} items ({eval_mode}{vlm_info}) -> {args.output}")
    print(f"Status summary: PASS={s['clean_items']}, WARN={s['warn_items']}, VETO={s['veto_items']}")
    for cname, cs in s["candidates"].items():
        print(
            f"  {cname:<22} avg={cs['avg_score']:5.1f}  pass={cs['pass_count']:3d} ({cs['pass_rate_pct']:5.1f}%)  "
            f"warn={cs['warn_count']:3d}  veto={cs['veto_count']:3d}  auto_wins={cs['win_count']:3d}"
        )


if __name__ == "__main__":
    main()

"""Readers for VCMI LOD archives (PCX/DEF) and AIHD Mod ZIP packages."""

from __future__ import annotations

import io
import json
import mmap
import struct
import zipfile
import zlib
from collections import defaultdict
from functools import lru_cache
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image

# H3Palette::convert special colors matching highresgen/core/composition/H3Palette.h
SOURCE_SPECIAL = (
    (0, 255, 255),
    (255, 150, 255),
    (255, 100, 255),
    (255, 50, 255),
    (255, 0, 255),
    (255, 255, 0),
    (180, 0, 255),
    (0, 255, 0),
)
TARGET_SPECIAL = (
    (0, 0, 0, 0),
    (0, 0, 0, 64),
    (0, 0, 0, 64),
    (0, 0, 0, 128),
    (0, 0, 0, 128),
    (0, 0, 0, 0),
    (0, 0, 0, 128),
    (0, 0, 0, 64),
)

# Matches config/filesystem.json override order: SoD/Complete (H3bitmap/H3sprite) overrides AB (H3ab_*).
LOD_PRIORITY = ("H3pbitma.lod", "H3bitmap.lod", "H3sprite.lod", "h3abp_bm.lod", "H3ab_bmp.lod", "h3abp_sp.lod", "H3ab_spr.lod")


def _read_lod_index(lod_path: Path) -> tuple[Any, mmap.mmap, dict[str, tuple[int, int, int]]]:
    fh = lod_path.open("rb")
    mm = mmap.mmap(fh.fileno(), 0, access=mmap.ACCESS_READ)
    count = struct.unpack_from("<I", mm, 8)[0]
    entries: dict[str, tuple[int, int, int]] = {}
    off = 92
    for _ in range(count):
        name = mm[off : off + 16].split(b"\x00", 1)[0].decode("latin1").upper()
        offset, full_size, _, comp_size = struct.unpack_from("<IIII", mm, off + 16)
        entries[name] = (offset, full_size, comp_size)
        off += 32
    return fh, mm, entries


def _extract_lod_entry(data: mmap.mmap, info: tuple[int, int, int]) -> bytes:
    offset, full_size, comp_size = info
    stored = data[offset : offset + (comp_size or full_size)]
    return zlib.decompress(stored) if comp_size else bytes(stored[:full_size])


def decode_h3_pcx(payload: bytes) -> Image.Image:
    if len(payload) >= 12:
        full_size, width, height = struct.unpack_from("<III", payload, 0)
        pixels = payload[12:]
        if width > 0 and height > 0 and width <= 4096 and height <= 4096:
            if full_size == width * height and len(pixels) >= full_size + 768:
                idx = np.frombuffer(pixels[:full_size], dtype=np.uint8).reshape((height, width))
                pal = np.frombuffer(pixels[-768:], dtype=np.uint8).reshape((256, 3))
                rgb = pal[idx]
                return Image.fromarray(rgb, "RGB").convert("RGBA")
            if full_size == width * height * 3 and len(pixels) >= full_size:
                bgr = np.frombuffer(pixels[:full_size], dtype=np.uint8).reshape((height, width, 3))
                rgb = bgr[:, :, ::-1].copy()
                return Image.fromarray(rgb, "RGB").convert("RGBA")
    return Image.open(io.BytesIO(payload)).convert("RGBA")


def _parse_def_blocks(payload: bytes) -> dict[int, list[int]]:
    block_count = struct.unpack_from("<I", payload, 12)[0]
    pos = 16 + 768
    blocks: dict[int, list[int]] = {}
    for _ in range(block_count):
        gidx, fcnt = struct.unpack_from("<II", payload, pos)
        pos += 16 + fcnt * 13
        offs = list(struct.unpack_from(f"<{fcnt}I", payload, pos))
        pos += fcnt * 4
        blocks[gidx] = offs
    return blocks


def _build_h3_rgba_lut(palette_bytes: bytes) -> np.ndarray:
    pal = np.frombuffer(palette_bytes, dtype=np.uint8).reshape((256, 3))
    lut = np.empty((256, 4), dtype=np.uint8)
    lut[:, :3] = pal
    lut[:, 3] = 255
    for idx in range(8):
        if idx in (0, 1, 4):
            lut[idx] = TARGET_SPECIAL[idx]
        else:
            sr, sg, sb = int(pal[idx, 0]), int(pal[idx, 1]), int(pal[idx, 2])
            tr, tg, tb = SOURCE_SPECIAL[idx]
            if abs(sr - tr) < 8 and abs(sg - tg) < 8 and abs(sb - tb) < 8:
                lut[idx] = TARGET_SPECIAL[idx]
    return lut


def decode_def_frame(payload: bytes, frame_offset: int, lut: np.ndarray) -> Image.Image:
    _, fmt, full_w, full_h, w, h, left, top = struct.unpack_from("<IIIIIIii", payload, frame_offset)
    pixel_off = 32
    if fmt == 1 and w > full_w and h > full_h:
        left, top, w, h, pixel_off = 0, 0, full_w, full_h, 16
    if w == 0 or h == 0:
        return Image.new("RGBA", (max(1, full_w), max(1, full_h)), (0, 0, 0, 0))
    base = frame_offset + pixel_off
    rows: list[bytes] = []

    if fmt == 0:
        cur = base
        for _ in range(h):
            rows.append(payload[cur : cur + w])
            cur += w
    elif fmt == 1:
        row_offs = struct.unpack_from(f"<{h}I", payload, base)
        for ro in row_offs:
            cur = base + ro
            row = bytearray()
            while len(row) < w:
                seg_type = payload[cur]
                length = payload[cur + 1] + 1
                cur += 2
                if seg_type == 0xFF:
                    row.extend(payload[cur : cur + length])
                    cur += length
                else:
                    row.extend(bytes([seg_type]) * length)
            rows.append(bytes(row[:w]))
    elif fmt == 2:
        cur = base + struct.unpack_from("<H", payload, base)[0]
        for _ in range(h):
            row = bytearray()
            while len(row) < w:
                seg = payload[cur]
                cur += 1
                code = seg >> 5
                length = (seg & 31) + 1
                if code == 7:
                    row.extend(payload[cur : cur + length])
                    cur += length
                else:
                    row.extend(bytes([code]) * length)
            rows.append(bytes(row[:w]))
    elif fmt == 3:
        stride = 2 * (w // 32)
        for y in range(h):
            cur = base + struct.unpack_from("<H", payload, base + y * stride)[0]
            row = bytearray()
            while len(row) < w:
                seg = payload[cur]
                cur += 1
                code = seg >> 5
                length = (seg & 31) + 1
                if code == 7:
                    row.extend(payload[cur : cur + length])
                    cur += length
                else:
                    row.extend(bytes([code]) * length)
            rows.append(bytes(row[:w]))
    else:
        raise ValueError(f"Unsupported DEF format {fmt}")

    idx_arr = np.frombuffer(b"".join(rows), dtype=np.uint8).reshape((h, w))
    rgba_crop = lut[idx_arr]
    canvas = np.zeros((full_h, full_w, 4), dtype=np.uint8)
    y0 = max(0, top)
    x0 = max(0, left)
    y1 = min(full_h, top + h)
    x1 = min(full_w, left + w)
    if y1 > y0 and x1 > x0:
        canvas[y0:y1, x0:x1] = rgba_crop[y0 - top : y1 - top, x0 - left : x1 - left]
    return Image.fromarray(canvas, "RGBA")


class H3ArchiveReader:
    """Decodes original HoMM3 PCX images and DEF sprite frames from VCMI Data/*.lod archives."""

    def __init__(self, data_dir: Path | str) -> None:
        self.data_dir = Path(data_dir)
        self._lods: list[tuple[Any, mmap.mmap, dict[str, tuple[int, int, int]]]] = []
        for name in LOD_PRIORITY:
            p = self.data_dir / name
            if p.is_file():
                self._lods.append(_read_lod_index(p))
        self._def_cache: dict[str, tuple[bytes, dict[int, list[int]], np.ndarray] | None] = {}

    def _find_raw(self, candidates: tuple[str, ...]) -> bytes | None:
        for _, data, entries in self._lods:
            for name in candidates:
                info = entries.get(name)
                if info is not None:
                    return _extract_lod_entry(data, info)
        for name in candidates:
            loose = self.data_dir / name
            if loose.is_file():
                return loose.read_bytes()
        return None

    def _get_def(self, stem: str) -> tuple[bytes, dict[int, list[int]], np.ndarray] | None:
        key = stem.upper()
        if key not in self._def_cache:
            raw = self._find_raw((f"{key}.DEF", f"{key}.D32"))
            if raw is None or len(raw) < 16 + 768:
                self._def_cache[key] = None
            else:
                self._def_cache[key] = (raw, _parse_def_blocks(raw), _build_h3_rgba_lut(raw[16 : 16 + 768]))
                if len(self._def_cache) > 256:
                    self._def_cache.pop(next(iter(self._def_cache)))
        return self._def_cache[key]

    def decode_key(self, mod_key: str) -> Image.Image | None:
        """Decode original image corresponding to a Mod key like DATA4X/TBCSBACK.PNG or SPRITES4X/TWCRPORT/000_00000.PNG."""
        k = mod_key.replace("\\", "/").upper()
        parts = k.split("/")
        if len(parts) == 2 and parts[0] == "DATA4X":
            stem = Path(parts[1]).stem.upper()
            raw = self._find_raw((f"{stem}.PCX", f"{stem}.BMP", f"{stem}.PNG"))
            if raw is None:
                return None
            return decode_h3_pcx(raw)
        if len(parts) == 3 and parts[0] == "SPRITES4X":
            stem = parts[1].upper()
            fn_stem = Path(parts[2]).stem
            if "_" not in fn_stem:
                return None
            g_str, f_str = fn_stem.split("_", 1)
            gidx, fidx = int(g_str), int(f_str)
            parsed = self._get_def(stem)
            if parsed is None:
                return None
            raw, blocks, lut = parsed
            offs = blocks.get(gidx)
            if offs is None or fidx < 0 or fidx >= len(offs):
                return None
            return decode_def_frame(raw, offs[fidx], lut)
        return None


class ModZipReader:
    """Indexes and reads PNG entries directly out of AIHD Mod nested zip packages."""

    def __init__(self, mod_dir: Path | str) -> None:
        self.mod_dir = Path(mod_dir)
        self.index: dict[str, tuple[str, str]] = {}
        for zp in sorted(self.mod_dir.rglob("*.zip")):
            zp_str = str(zp)
            with zipfile.ZipFile(zp, "r") as zf:
                for info in zf.infolist():
                    if info.is_dir() or not info.filename.lower().endswith(".png"):
                        continue
                    key = info.filename.replace("\\", "/").upper()
                    self.index[key] = (zp_str, info.filename)
        self._open_zips: dict[str, zipfile.ZipFile] = {}

    def _get_zf(self, zp_str: str) -> zipfile.ZipFile:
        zf = self._open_zips.get(zp_str)
        if zf is None:
            if len(self._open_zips) >= 32:
                old_k = next(iter(self._open_zips))
                self._open_zips.pop(old_k).close()
            zf = zipfile.ZipFile(zp_str, "r")
            self._open_zips[zp_str] = zf
        return zf

    def read_bytes(self, mod_key: str) -> bytes | None:
        hit = self.index.get(mod_key.replace("\\", "/").upper())
        if hit is None:
            return None
        zp_str, exact = hit
        return self._get_zf(zp_str).read(exact)

    def read_image(self, mod_key: str) -> Image.Image | None:
        raw = self.read_bytes(mod_key)
        if raw is None:
            return None
        return Image.open(io.BytesIO(raw)).convert("RGBA")

    def close(self) -> None:
        for zf in self._open_zips.values():
            zf.close()
        self._open_zips.clear()


def load_category_metadata(category_json_paths: list[Path]) -> tuple[dict[str, dict[str, Any]], set[str]]:
    """Parse category.json files to collect resource folder/animation metadata and refined PNG exclusions.

    Note: frameRefines keys in category.json are 1-based UI frame numbers, which map to 0-based
    frame indices (frameNumber - 1) in SPRITES4X/<STEM>/000_<index:05d>.PNG.
    """
    meta_by_res: dict[str, dict[str, Any]] = {}
    refined_keys: set[str] = set()

    for path in category_json_paths:
        if not path.is_file():
            continue
        root = json.loads(path.read_text(encoding="utf-8"))

        def walk(node: dict[str, Any], parts: list[str]) -> None:
            name = node.get("name", "")
            cur_parts = parts + ([name] if name and name != "分类结构" else [])
            folder = "/".join(cur_parts)
            for f in node.get("files", []):
                res_id = str(f.get("name", "")).upper()
                if not res_id:
                    continue
                is_anim = f.get("animation", True)
                meta_by_res.setdefault(res_id, {"folder": folder, "animation": is_anim, "type": f.get("type", 0)})
                if f.get("refine"):
                    if res_id.startswith("DATA/"):
                        stem = res_id.split("/", 1)[1]
                        refined_keys.add(f"DATA4X/{stem}.PNG")
                    elif res_id.startswith("SPRITES/"):
                        stem = res_id.split("/", 1)[1]
                        refined_keys.add(f"SPRITES4X/{stem}/*")
                fref = f.get("frameRefines")
                if isinstance(fref, dict) and res_id.startswith("SPRITES/"):
                    stem = res_id.split("/", 1)[1]
                    for frame_num_str in fref:
                        try:
                            fnum = int(frame_num_str)
                        except ValueError:
                            continue
                        # 1-based frameNumber -> 0-based DEF frame index
                        fidx0 = max(0, fnum - 1)
                        refined_keys.add(f"SPRITES4X/{stem}/000_{fidx0:05d}.PNG")
            for child in node.get("dirs", []):
                walk(child, cur_parts)

        walk(root, [])

    return meta_by_res, refined_keys


def discover_common_mod_items(
    mod_specs: list[tuple[str, Path]],
    category_json_paths: list[Path],
    exclude_refined: bool = True,
) -> tuple[list[dict[str, Any]], dict[str, dict[str, tuple[str, str]]], list[str]]:
    """Find all common assets across AIHD Mods, optionally excluding refined images, grouped cleanly."""
    meta_by_res, refined_keys = load_category_metadata(category_json_paths)

    mod_indexes: dict[str, dict[str, tuple[str, str]]] = {}
    key_sets: list[set[str]] = []
    for mname, mdir in mod_specs:
        reader = ModZipReader(mdir)
        mod_indexes[mname] = reader.index
        key_sets.append(set(reader.index.keys()))

    common = set.intersection(*key_sets) if key_sets else set()
    excluded: list[str] = []
    if exclude_refined and refined_keys:
        wildcard_prefixes = [k[:-1] for k in refined_keys if k.endswith("*")]
        filtered = set()
        for k in common:
            if k in refined_keys or any(k.startswith(pref) for pref in wildcard_prefixes):
                excluded.append(k)
            else:
                filtered.add(k)
        common = filtered

    by_sg: dict[tuple[str, str], list[str]] = defaultdict(list)
    data_keys: list[str] = []
    for k in sorted(common):
        parts = k.split("/")
        if len(parts) == 2 and parts[0] == "DATA4X":
            data_keys.append(k)
        elif len(parts) == 3 and parts[0] == "SPRITES4X":
            stem = parts[1]
            grp = parts[2].split("_", 1)[0]
            by_sg[(stem, grp)].append(k)

    items: list[dict[str, Any]] = []
    for k in data_keys:
        stem = Path(k).stem.upper()
        meta = meta_by_res.get(f"DATA/{stem}", {})
        folder = meta.get("folder", "其他")
        items.append(
            {
                "id": f"DATA4X_{stem}",
                "title": f"{stem} ({folder})",
                "folder": folder,
                "domain_hint": f"{folder} {stem}",
                "is_animation": False,
                "mod_key": k,
            }
        )

    for (stem, grp), keys in sorted(by_sg.items()):
        keys.sort()
        meta = meta_by_res.get(f"SPRITES/{stem}", {})
        folder = meta.get("folder", "其他")
        is_anim_cfg = bool(meta.get("animation", True))
        if is_anim_cfg and len(keys) > 1:
            gnum = int(grp)
            items.append(
                {
                    "id": f"SPRITES4X_{stem}_g{gnum:03d}",
                    "title": f"{stem} g{gnum} ({len(keys)}帧 · {folder})",
                    "folder": folder,
                    "domain_hint": f"{folder} {stem}",
                    "is_animation": True,
                    "frame_keys": keys,
                }
            )
        else:
            for k in keys:
                fn_stem = Path(k).stem
                g_s, f_s = fn_stem.split("_", 1) if "_" in fn_stem else ("000", fn_stem)
                fidx = int(f_s)
                gnum = int(g_s)
                label_idx = f"#{fidx}" if gnum == 0 else f"g{gnum}:f{fidx}"
                items.append(
                    {
                        "id": f"SPRITES4X_{stem}_{fn_stem}",
                        "title": f"{stem} {label_idx} ({folder})",
                        "folder": folder,
                        "domain_hint": f"{folder} {stem}",
                        "is_animation": False,
                        "mod_key": k,
                    }
                )

    return items, mod_indexes, sorted(excluded)

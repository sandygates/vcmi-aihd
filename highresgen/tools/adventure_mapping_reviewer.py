#!/usr/bin/env python3
"""Interactive web reviewer and selector for ADVENTURE_FRAME_MAPPINGS.

Reads H3 LOD/DEF sprites directly, scores every configured mapping in
config/aihd/data/<scheme>/ADVENTURE_FRAME_MAPPINGS/MAPPING.JSON, ranks
poorly-matched entries first, and lets the user visually pick better
combat animation frames (with flipX and crop box adjustment) and save
directly back to MAPPING.JSON.
"""

from __future__ import annotations

import argparse
import hashlib
import io
import json
import math
import os
import re
import struct
import threading
import time
import urllib.parse
import webbrowser
import zlib
from collections import defaultdict
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image


REPO_ROOT = Path(__file__).resolve().parents[2]
AIHD_DATA_ROOT = REPO_ROOT / "config" / "aihd" / "data"
DIRS_JSON_PATH = REPO_ROOT / "config" / "dirs.json"
CREATURES_DIR = REPO_ROOT / "config" / "creatures"

GROUP_NAMES = [
	"MOVING",
	"MOUSEON",
	"HOLDING",
	"HITTED",
	"DEFENCE",
	"DEATH",
	"DEATH_RANGED",
	"TURN_L",
	"TURN_R",
	"UNUSED_9",
	"UNUSED_10",
	"ATTACK_UP",
	"ATTACK_FRONT",
	"ATTACK_DOWN",
	"SHOOT_UP",
	"SHOOT_FRONT",
	"SHOOT_DOWN",
	"SPECIAL_UP",
	"SPECIAL_FRONT",
	"SPECIAL_DOWN",
	"MOVE_START",
	"MOVE_END",
]

H3_SOURCE_COLORS = [
	(0, 255, 255),
	(255, 150, 255),
	(255, 100, 255),
	(255, 50, 255),
	(255, 0, 255),
	(255, 255, 0),
	(180, 0, 255),
	(0, 255, 0),
]

H3_TARGET_COLORS = [
	(0, 0, 0, 0),
	(0, 0, 0, 64),
	(0, 0, 0, 64),
	(0, 0, 0, 128),
	(0, 0, 0, 128),
	(0, 0, 0, 0),
	(0, 0, 0, 128),
	(0, 0, 0, 64),
]


def group_label(group: int) -> str:
	if 0 <= group < len(GROUP_NAMES):
		return f"{group}: {GROUP_NAMES[group]}"
	return f"{group}: GROUP_{group}"


def resolve_user_data_path() -> Path:
	if DIRS_JSON_PATH.is_file():
		try:
			cfg = json.loads(DIRS_JSON_PATH.read_text(encoding="utf-8"))
			p = cfg.get("userDataPath")
			if p and Path(p).is_dir():
				return Path(p)
		except Exception:
			pass
	for candidate in [
		Path("D:/vcmi"),
		Path.home() / "Documents" / "My Games" / "vcmi",
		REPO_ROOT,
	]:
		if (candidate / "Data").is_dir():
			return candidate
	return Path("D:/vcmi")


def find_case_insensitive_path(base: Path, rel: str) -> Path | None:
	parts = [p for p in re.split(r"[\\/]+", rel) if p]
	cur = base
	for part in parts:
		direct = cur / part
		if direct.exists():
			cur = direct
			continue
		if not cur.is_dir():
			return None
		target_lower = part.lower()
		matched = None
		for child in cur.iterdir():
			if child.name.lower() == target_lower:
				matched = child
				break
		if matched is None:
			return None
		cur = matched
	return cur if cur.is_file() else None


class LodArchive:
	def __init__(self, path: Path) -> None:
		self.path = path
		self._lock = threading.Lock()
		self._entries: dict[str, tuple[int, int, int]] = {}
		self._raw = path.read_bytes()
		self._parse_index()

	def _parse_index(self) -> None:
		data = self._raw
		if len(data) < 92 or data[:4] != b"LOD\x00":
			raise ValueError(f"Invalid LOD archive: {self.path}")
		count = struct.unpack_from("<I", data, 8)[0]
		pos = 92
		for _ in range(count):
			if pos + 32 > len(data):
				break
			raw_name = data[pos : pos + 16]
			name = raw_name.split(b"\x00", 1)[0].decode("latin1", errors="ignore").upper()
			offset, full_size, _ftype, comp_size = struct.unpack_from("<IIII", data, pos + 16)
			self._entries[name] = (offset, full_size, comp_size)
			pos += 32

	def list_defs(self) -> list[str]:
		return sorted(name for name in self._entries if name.endswith(".DEF"))

	def read_entry(self, name: str) -> bytes:
		key = name.upper()
		if key not in self._entries:
			raise KeyError(f"{name} not found in {self.path.name}")
		offset, full_size, comp_size = self._entries[key]
		if comp_size > 0:
			return zlib.decompress(self._raw[offset : offset + comp_size])
		return self._raw[offset : offset + full_size]


def build_h3_palette_lut(palette_bytes: bytes) -> np.ndarray:
	lut = np.zeros((256, 4), dtype=np.uint8)
	pal = np.frombuffer(palette_bytes, dtype=np.uint8).reshape(256, 3)
	lut[:, :3] = pal
	lut[:, 3] = 255
	for idx in range(8):
		if idx in (0, 1, 4):
			lut[idx] = H3_TARGET_COLORS[idx]
		else:
			sr, sg, sb = H3_SOURCE_COLORS[idx]
			r, g, b = int(pal[idx, 0]), int(pal[idx, 1]), int(pal[idx, 2])
			if abs(r - sr) < 8 and abs(g - sg) < 8 and abs(b - sb) < 8:
				lut[idx] = H3_TARGET_COLORS[idx]
	return lut


def decode_def_frame(
	data: bytes,
	frame_offset: int,
	lut: np.ndarray,
) -> np.ndarray | None:
	n = len(data)
	if frame_offset + 32 > n:
		return None
	(
		_size,
		fmt,
		full_w,
		full_h,
		w,
		h,
		left_margin,
		top_margin,
	) = struct.unpack_from("<IIIIIIii", data, frame_offset)
	pixel_offset = 32
	if fmt == 1 and w > full_w and h > full_h:
		left_margin = 0
		top_margin = 0
		w = full_w
		h = full_h
		pixel_offset = 16
	if full_w == 0 or full_h == 0 or w == 0 or h == 0 or full_w > 4096 or full_h > 4096:
		return None

	indices = bytearray(w * h)
	base = frame_offset
	if fmt == 0:
		start = base + pixel_offset
		end = start + w * h
		if end > n:
			return None
		indices[:] = data[start:end]
	elif fmt == 1:
		row_table_start = base + pixel_offset
		if row_table_start + h * 4 > n:
			return None
		row_offsets = struct.unpack_from(f"<{h}I", data, row_table_start)
		for y in range(h):
			cur = base + pixel_offset + row_offsets[y]
			pos = 0
			row_base = y * w
			while pos < w:
				if cur + 2 > n:
					return None
				code = data[cur]
				length = data[cur + 1] + 1
				cur += 2
				vis = min(length, w - pos)
				if code == 0xFF:
					if cur + length > n:
						return None
					indices[row_base + pos : row_base + pos + vis] = data[cur : cur + vis]
					cur += length
				else:
					indices[row_base + pos : row_base + pos + vis] = bytes([code]) * vis
				pos += length
	elif fmt == 2:
		if base + pixel_offset + 2 > n:
			return None
		rel_off = struct.unpack_from("<H", data, base + pixel_offset)[0]
		cur = base + pixel_offset + rel_off
		for y in range(h):
			pos = 0
			row_base = y * w
			while pos < w:
				if cur >= n:
					return None
				seg = data[cur]
				cur += 1
				code = seg >> 5
				length = (seg & 31) + 1
				vis = min(length, w - pos)
				if code == 7:
					if cur + length > n:
						return None
					indices[row_base + pos : row_base + pos + vis] = data[cur : cur + vis]
					cur += length
				else:
					indices[row_base + pos : row_base + pos + vis] = bytes([code]) * vis
				pos += length
	elif fmt == 3:
		row_table_w = w // 32
		if row_table_w == 0:
			return None
		for y in range(h):
			table_off = base + pixel_offset + y * row_table_w * 2
			if table_off + 2 > n:
				return None
			rel_off = struct.unpack_from("<H", data, table_off)[0]
			cur = base + pixel_offset + rel_off
			pos = 0
			row_base = y * w
			while pos < w:
				if cur >= n:
					return None
				seg = data[cur]
				cur += 1
				code = seg >> 5
				length = (seg & 31) + 1
				vis = min(length, w - pos)
				if code == 7:
					if cur + length > n:
						return None
					indices[row_base + pos : row_base + pos + vis] = data[cur : cur + vis]
					cur += length
				else:
					indices[row_base + pos : row_base + pos + vis] = bytes([code]) * vis
				pos += length
	else:
		return None

	idx_arr = np.frombuffer(indices, dtype=np.uint8).reshape(h, w)
	rgba_sub = lut[idx_arr]
	canvas = np.zeros((full_h, full_w, 4), dtype=np.uint8)
	y0 = max(0, top_margin)
	y1 = min(full_h, top_margin + h)
	x0 = max(0, left_margin)
	x1 = min(full_w, left_margin + w)
	if x0 < x1 and y0 < y1:
		canvas[y0:y1, x0:x1] = rgba_sub[y0 - top_margin : y1 - top_margin, x0 - left_margin : x1 - left_margin]
	return canvas


def decode_def_bytes(data: bytes) -> dict[int, list[np.ndarray]]:
	if len(data) < 16 + 768:
		raise ValueError("DEF header truncated")
	_def_type, _fw, _fh, total_blocks = struct.unpack_from("<IIII", data, 0)
	lut = build_h3_palette_lut(data[16 : 16 + 768])
	pos = 16 + 768
	groups: dict[int, list[np.ndarray]] = {}
	for _ in range(total_blocks):
		if pos + 16 > len(data):
			break
		group_id, entries = struct.unpack_from("<II", data, pos)
		pos += 16
		meta_bytes = entries * 13
		off_bytes = entries * 4
		if pos + meta_bytes + off_bytes > len(data):
			break
		pos += meta_bytes
		offsets = struct.unpack_from(f"<{entries}I", data, pos)
		pos += off_bytes
		frames: list[np.ndarray] = []
		for off in offsets:
			frame = decode_def_frame(data, off, lut)
			if frame is not None:
				frames.append(frame)
		if frames:
			groups[int(group_id)] = frames
	return groups


def body_bbox(rgba: np.ndarray, threshold: int = 192) -> tuple[int, int, int, int] | None:
	alpha = rgba[:, :, 3]
	ys, xs = np.where(alpha >= threshold)
	if len(xs) == 0:
		ys, xs = np.where(alpha > 0)
		if len(xs) == 0:
			return None
	x0, x1 = int(xs.min()), int(xs.max()) + 1
	y0, y1 = int(ys.min()), int(ys.max()) + 1
	return (x0, y0, x1 - x0, y1 - y0)


def compute_auto_crop(
	source_rgba: np.ndarray,
	guide_rgba: np.ndarray,
	flip_x: bool,
) -> dict[str, int] | None:
	src = source_rgba[:, ::-1, :] if flip_x else source_rgba
	src_h, src_w = src.shape[:2]
	gh, gw = guide_rgba.shape[:2]
	sbox = body_bbox(src, 192)
	gbox = body_bbox(guide_rgba, 192)
	if sbox is None or gbox is None:
		return None
	sx, sy, sw, sh = sbox
	gx, gy, gbw, gbh = gbox

	base_scale = min(gbw / max(1, sw), gbh / max(1, sh))
	if base_scale <= 1e-6:
		return None

	# Map guide canvas [0..gw, 0..gh] back into oriented source coordinates
	# using bottom-center alignment between sbox and gbox (matches special.adventure-frame).
	src_anchor_x = sx + sw / 2.0
	src_anchor_y = sy + sh
	guide_anchor_x = gx + gbw / 2.0
	guide_anchor_y = gy + gbh

	crop_w = max(1, int(round(gw / base_scale)))
	crop_h = max(1, int(round(gh / base_scale)))
	oriented_x = int(round(src_anchor_x - guide_anchor_x / base_scale))
	oriented_y = int(round(src_anchor_y - guide_anchor_y / base_scale))

	raw_x = (src_w - (oriented_x + crop_w)) if flip_x else oriented_x
	return {
		"x": int(raw_x),
		"y": int(oriented_y),
		"width": int(crop_w),
		"height": int(crop_h),
	}


def render_adventure_frame(
	source_rgba: np.ndarray,
	guide_rgba: np.ndarray,
	flip_x: bool,
	crop: dict[str, int] | None,
) -> np.ndarray:
	"""Matches SpecializedMapping.cpp::processAdventureFrame at 1x guide resolution."""
	gh, gw = guide_rgba.shape[:2]
	src = source_rgba[:, ::-1, :] if flip_x else source_rgba
	src_h, src_w = src.shape[:2]

	if crop and crop.get("width", 0) > 0 and crop.get("height", 0) > 0:
		raw_x = int(crop["x"])
		raw_y = int(crop["y"])
		cw = int(crop["width"])
		ch = int(crop["height"])
		ox = (src_w - (raw_x + cw)) if flip_x else raw_x
		oy = raw_y

		patch = np.zeros((ch, cw, 4), dtype=np.uint8)
		sx0 = max(0, ox)
		sy0 = max(0, oy)
		sx1 = min(src_w, ox + cw)
		sy1 = min(src_h, oy + ch)
		if sx0 < sx1 and sy0 < sy1:
			patch[sy0 - oy : sy1 - oy, sx0 - ox : sx1 - ox] = src[sy0:sy1, sx0:sx1]

		base_scale = min(gw / cw, gh / ch)
		out_w = max(1, int(round(cw * base_scale)))
		out_h = max(1, int(round(ch * base_scale)))
		resized = np.asarray(
			Image.fromarray(patch, "RGBA").resize((out_w, out_h), Image.Resampling.BILINEAR),
			dtype=np.uint8,
		)
		canvas = np.zeros((gh, gw, 4), dtype=np.uint8)
		dx = (gw - out_w) // 2
		dy = (gh - out_h) // 2
		x0, y0 = max(0, dx), max(0, dy)
		x1, y1 = min(gw, dx + out_w), min(gh, dy + out_h)
		if x0 < x1 and y0 < y1:
			canvas[y0:y1, x0:x1] = resized[y0 - dy : y1 - dy, x0 - dx : x1 - dx]
		return canvas

	# No explicit crop: align body bbox bottom-center
	auto_crop = compute_auto_crop(source_rgba, guide_rgba, flip_x)
	if auto_crop is None:
		return np.zeros((gh, gw, 4), dtype=np.uint8)
	return render_adventure_frame(source_rgba, guide_rgba, flip_x, auto_crop)


def score_match(guide_rgba: np.ndarray, rendered_rgba: np.ndarray) -> dict[str, float]:
	"""Returns similarity metrics (0..100) comparing rendered source against target guide."""
	g_mask = guide_rgba[:, :, 3] >= 192
	if not np.any(g_mask):
		g_mask = guide_rgba[:, :, 3] > 32
	r_mask = rendered_rgba[:, :, 3] >= 192
	if not np.any(r_mask):
		r_mask = rendered_rgba[:, :, 3] > 32

	union = np.logical_or(g_mask, r_mask)
	inter = np.logical_and(g_mask, r_mask)
	union_cnt = int(union.sum())
	inter_cnt = int(inter.sum())
	if union_cnt == 0:
		return {"score": 0.0, "iou": 0.0, "colorSim": 0.0, "bboxSim": 0.0}

	iou = inter_cnt / union_cnt

	if inter_cnt > 0:
		g_rgb = guide_rgba[:, :, :3][inter].astype(np.float32)
		r_rgb = rendered_rgba[:, :, :3][inter].astype(np.float32)
		diff = np.mean(np.abs(g_rgb - r_rgb)) / 255.0
		color_sim = max(0.0, 1.0 - diff * 1.8)
	else:
		color_sim = 0.0

	# Centroid & size agreement
	gy, gx = np.where(g_mask)
	ry, rx = np.where(r_mask)
	if len(gx) > 0 and len(rx) > 0:
		gh, gw = guide_rgba.shape[:2]
		diag = math.hypot(gw, gh)
		cdist = math.hypot(float(gx.mean() - rx.mean()), float(gy.mean() - ry.mean())) / max(1.0, diag)
		g_area = len(gx)
		r_area = len(rx)
		area_ratio = min(g_area, r_area) / max(1, max(g_area, r_area))
		bbox_sim = max(0.0, (1.0 - cdist * 2.5) * 0.5 + area_ratio * 0.5)
	else:
		bbox_sim = 0.0

	combined = (0.55 * iou + 0.30 * color_sim + 0.15 * bbox_sim) * 100.0
	return {
		"score": round(float(combined), 1),
		"iou": round(float(iou * 100.0), 1),
		"colorSim": round(float(color_sim * 100.0), 1),
		"bboxSim": round(float(bbox_sim * 100.0), 1),
	}


def parse_ref(ref: str) -> tuple[str, str, int, int]:
	archive, rest = ref.split("|", 1)
	def_name, grp, frm = rest.rsplit(":", 2)
	return archive.upper(), def_name.upper(), int(grp), int(frm)


def format_ref(archive: str, def_name: str, group: int, frame: int) -> str:
	return f"{archive.upper()}|{def_name.upper()}:{group}:{frame}"


def rgba_to_png_bytes(rgba: np.ndarray, scale: int = 1, trim: bool = False) -> bytes:
	arr = rgba
	if trim:
		box = body_bbox(arr, 1)
		if box is not None:
			x, y, w, h = box
			pad = 2
			x0 = max(0, x - pad)
			y0 = max(0, y - pad)
			x1 = min(arr.shape[1], x + w + pad)
			y1 = min(arr.shape[0], y + h + pad)
			arr = arr[y0:y1, x0:x1]
	img = Image.fromarray(arr, "RGBA")
	if scale > 1:
		img = img.resize((img.width * scale, img.height * scale), Image.Resampling.NEAREST)
	buf = io.BytesIO()
	img.save(buf, format="PNG")
	return buf.getvalue()


def strip_json_comments(text: str) -> str:
	# Strip /* */ and // comments while preserving string literals, plus trailing commas
	pattern = re.compile(r'"(?:\\.|[^"\\])*"|//[^\r\n]*|/\*[\s\S]*?\*/')
	cleaned = pattern.sub(lambda m: m.group(0) if m.group(0).startswith('"') else "", text)
	cleaned = re.sub(r",(\s*[}\]])", r"\1", cleaned)
	return cleaned


def load_creature_metadata() -> tuple[dict[str, dict[str, Any]], dict[str, dict[str, Any]]]:
	"""Returns (by_combat_def, by_avwattak_target)."""
	by_combat: dict[str, dict[str, Any]] = {}
	by_attack_target: dict[str, dict[str, Any]] = {}
	if not CREATURES_DIR.is_dir():
		return by_combat, by_attack_target
	for path in sorted(CREATURES_DIR.glob("*.json")):
		try:
			raw = json.loads(strip_json_comments(path.read_text(encoding="utf-8")))
		except Exception:
			continue
		for key, info in raw.items():
			if not isinstance(info, dict):
				continue
			gfx = info.get("graphics") or {}
			anim = Path(str(gfx.get("animation") or "")).name.upper()
			faction = str(info.get("faction") or path.stem)
			meta = {
				"key": key,
				"faction": faction,
				"combatDef": anim,
				"attackRight": str(gfx.get("mapAttackFromRight") or "").upper(),
				"attackLeft": str(gfx.get("mapAttackFromLeft") or "").upper(),
			}
			if anim:
				by_combat[anim] = meta
			for side_key in ("mapAttackFromRight", "mapAttackFromLeft"):
				val = str(gfx.get(side_key) or "").upper()
				if val:
					by_attack_target[val] = {**meta, "side": "right" if "Right" in side_key else "left"}
	return by_combat, by_attack_target


class ReviewerState:
	def __init__(self, user_data_path: Path, default_scheme: str) -> None:
		self.user_data_path = user_data_path
		self.lock = threading.RLock()
		self.archives: dict[str, LodArchive] = {}
		self.def_cache: dict[tuple[str, str], dict[int, list[np.ndarray]]] = {}
		self.by_combat_def, self.by_attack_target = load_creature_metadata()
		self.schemes = self._discover_schemes()
		self.active_scheme = default_scheme if default_scheme in self.schemes else self.schemes[0]
		self.docs: dict[str, dict[str, Any]] = {}
		self.items_cache: dict[str, list[dict[str, Any]]] = {}
		self.all_combat_defs: list[str] = []
		self._load_archive("DATA/H3SPRITE.LOD")
		self._init_combat_defs()
		self.load_scheme(self.active_scheme)

	def _discover_schemes(self) -> list[str]:
		schemes = []
		if AIHD_DATA_ROOT.is_dir():
			for child in sorted(AIHD_DATA_ROOT.iterdir()):
				if (child / "ADVENTURE_FRAME_MAPPINGS" / "MAPPING.JSON").is_file():
					schemes.append(child.name)
		return schemes or ["ImageSR-2.0-Flash"]

	def _mapping_path(self, scheme: str) -> Path:
		return AIHD_DATA_ROOT / scheme / "ADVENTURE_FRAME_MAPPINGS" / "MAPPING.JSON"

	def _load_archive(self, archive_ref: str) -> LodArchive:
		key = archive_ref.upper()
		if key in self.archives:
			return self.archives[key]
		resolved = find_case_insensitive_path(self.user_data_path, archive_ref)
		if resolved is None:
			raise FileNotFoundError(f"Cannot locate archive {archive_ref} under {self.user_data_path}")
		lod = LodArchive(resolved)
		self.archives[key] = lod
		return lod

	def _init_combat_defs(self) -> None:
		lod = self.archives["DATA/H3SPRITE.LOD"]
		defs = lod.list_defs()
		known = set(self.by_combat_def.keys())
		combat = [d for d in defs if d in known or (d.startswith("C") and not d.startswith(("CPR", "CRB", "CR", "CS")))]
		self.all_combat_defs = sorted(set(combat) | known)

	def get_def(self, archive: str, def_name: str) -> dict[int, list[np.ndarray]]:
		key = (archive.upper(), def_name.upper())
		with self.lock:
			if key in self.def_cache:
				return self.def_cache[key]
		lod = self._load_archive(archive)
		raw = lod.read_entry(def_name)
		decoded = decode_def_bytes(raw)
		with self.lock:
			self.def_cache[key] = decoded
		return decoded

	def get_frame(self, archive: str, def_name: str, group: int, frame: int) -> np.ndarray | None:
		groups = self.get_def(archive, def_name)
		frames = groups.get(group)
		if not frames or frame < 0 or frame >= len(frames):
			return None
		return frames[frame]

	def load_scheme(self, scheme: str, force: bool = False) -> list[dict[str, Any]]:
		with self.lock:
			if not force and scheme in self.items_cache:
				self.active_scheme = scheme
				return self.items_cache[scheme]

		t0 = time.time()
		path = self._mapping_path(scheme)
		doc = json.loads(path.read_text(encoding="utf-8"))
		mappings = doc.get("mapping", [])
		print(f"[reviewer] Loading & scoring {scheme} ({len(mappings)} mappings)...", flush=True)

		# Preload & score each entry; deduplicate pixel-identical target frames for AVW*!
		raw_entries: list[dict[str, Any]] = []
		frame_hash_cache: dict[tuple[str, str, int, int], str] = {}

		for idx, entry in enumerate(mappings):
			t_arch, t_def, t_grp, t_frm = parse_ref(entry["target"])
			s_arch, s_def, s_grp, s_frm = parse_ref(entry["source"])
			proc = entry.get("process") or {}
			flip_x = bool(proc.get("flipX", False))
			crop = proc.get("crop")
			if isinstance(crop, dict):
				crop = {
					"x": int(crop["x"]),
					"y": int(crop["y"]),
					"width": int(crop["width"]),
					"height": int(crop["height"]),
				}
			else:
				crop = None

			t_img = self.get_frame(t_arch, t_def, t_grp, t_frm)
			s_img = self.get_frame(s_arch, s_def, s_grp, s_frm)
			t_key = (t_arch, t_def, t_grp, t_frm)
			if t_key not in frame_hash_cache:
				frame_hash_cache[t_key] = hashlib.md5(t_img.tobytes()).hexdigest()[:12] if t_img is not None else "empty"

			if t_img is not None and s_img is not None:
				rendered = render_adventure_frame(s_img, t_img, flip_x, crop)
				metrics = score_match(t_img, rendered)
				tw, th = int(t_img.shape[1]), int(t_img.shape[0])
				sw, sh = int(s_img.shape[1]), int(s_img.shape[0])
			else:
				metrics = {"score": 0.0, "iou": 0.0, "colorSim": 0.0, "bboxSim": 0.0}
				tw = th = sw = sh = 0

			kind = "avwattak" if t_def == "AVWATTAK.DEF" else "avw"
			meta = self.by_attack_target.get(f"{t_def}:{t_grp}:{t_frm}") or self.by_combat_def.get(s_def) or {}

			raw_entries.append({
				"index": idx,
				"kind": kind,
				"target": entry["target"],
				"targetArchive": t_arch,
				"targetDef": t_def,
				"targetGroup": t_grp,
				"targetFrame": t_frm,
				"targetHash": frame_hash_cache[t_key],
				"targetSize": [tw, th],
				"source": entry["source"],
				"sourceArchive": s_arch,
				"sourceDef": s_def,
				"sourceGroup": s_grp,
				"sourceFrame": s_frm,
				"sourceSize": [sw, sh],
				"flipX": flip_x,
				"crop": crop,
				"creature": meta.get("key", ""),
				"faction": meta.get("faction", ""),
				"side": meta.get("side", ""),
				"score": metrics["score"],
				"iou": metrics["iou"],
				"colorSim": metrics["colorSim"],
				"bboxSim": metrics["bboxSim"],
			})

		# Build grouped view items:
		# - For AVWATTAK: 1 item per frame, linked to its mirror twin if present
		# - For AVW*: group identical (targetDef, targetHash, source, flipX, crop) OR identical (targetDef, targetHash)
		#   so all identical idle frames edit as one clean row while storing memberIndices!
		items: list[dict[str, Any]] = []
		avw_buckets: dict[tuple[str, str], list[dict[str, Any]]] = defaultdict(list)
		avwattak_by_ref: dict[str, dict[str, Any]] = {}

		for e in raw_entries:
			if e["kind"] == "avwattak":
				item = {
					"id": f"avwattak:{e['targetGroup']}:{e['targetFrame']}",
					**e,
					"memberIndices": [e["index"]],
					"memberFrames": [f"{e['targetGroup']}:{e['targetFrame']}"],
					"twinId": None,
				}
				items.append(item)
				avwattak_by_ref[f"{e['targetDef']}:{e['targetGroup']}:{e['targetFrame']}"] = item
			else:
				avw_buckets[(e["targetDef"], e["targetHash"])].append(e)

		# Link AVWATTAK left/right twins
		for item in items:
			if item["kind"] != "avwattak":
				continue
			meta = self.by_attack_target.get(f"{item['targetDef']}:{item['targetGroup']}:{item['targetFrame']}")
			if meta:
				other_ref = meta["attackLeft"] if meta.get("side") == "right" else meta["attackRight"]
				twin = avwattak_by_ref.get(other_ref)
				if twin and twin["id"] != item["id"]:
					item["twinId"] = twin["id"]
			if not item["twinId"]:
				# Fallback: consecutive frame with same sourceDef and opposite flipX
				f = item["targetFrame"]
				for cand_f in (f + 1 if f % 2 == 0 else f - 1, f + 1, f - 1):
					cand = avwattak_by_ref.get(f"AVWATTAK.DEF:{item['targetGroup']}:{cand_f}")
					if cand and cand["sourceDef"] == item["sourceDef"] and cand["flipX"] != item["flipX"]:
						item["twinId"] = cand["id"]
						break

		for (t_def, t_hash), members in avw_buckets.items():
			rep = members[0]
			items.append({
				"id": f"avw:{t_def}:{t_hash}",
				**rep,
				"memberIndices": [m["index"] for m in members],
				"memberFrames": [f"{m['targetGroup']}:{m['targetFrame']}" for m in members],
				"twinId": None,
			})

		print(
			f"[reviewer] Loaded {scheme}: {len(items)} review items "
			f"({sum(1 for x in items if x['kind']=='avwattak')} AVWATTAK, "
			f"{sum(1 for x in items if x['kind']=='avw')} unique AVW poses) in {time.time() - t0:.2f}s",
			flush=True,
		)

		with self.lock:
			self.docs[scheme] = doc
			self.items_cache[scheme] = items
			self.active_scheme = scheme
		return items

	def get_item(self, scheme: str, item_id: str) -> dict[str, Any] | None:
		items = self.load_scheme(scheme)
		for it in items:
			if it["id"] == item_id:
				return it
		return None

	def evaluate_candidates(
		self,
		scheme: str,
		item_id: str,
		source_def_override: str | None = None,
		flip_x_override: bool | None = None,
	) -> dict[str, Any]:
		item = self.get_item(scheme, item_id)
		if item is None:
			raise KeyError(f"Unknown item {item_id}")

		t_img = self.get_frame(
			item["targetArchive"],
			item["targetDef"],
			item["targetGroup"],
			item["targetFrame"],
		)
		if t_img is None:
			raise ValueError("Target frame could not be decoded")

		src_arch = item["sourceArchive"]
		src_def = (source_def_override or item["sourceDef"]).upper()
		def_groups = self.get_def(src_arch, src_def)

		current_flip = bool(item["flipX"]) if flip_x_override is None else bool(flip_x_override)
		groups_out: list[dict[str, Any]] = []
		all_scored: list[dict[str, Any]] = []

		for grp_id in sorted(def_groups.keys()):
			frames = def_groups[grp_id]
			grp_frames_out: list[dict[str, Any]] = []
			for frm_idx, s_img in enumerate(frames):
				# Evaluate both current flipX and opposite flipX so we catch mirrored mistakes!
				best_for_frame = None
				for fx in (current_flip, not current_flip):
					auto_crop = compute_auto_crop(s_img, t_img, fx)
					rendered = render_adventure_frame(s_img, t_img, fx, auto_crop)
					metrics = score_match(t_img, rendered)
					cand = {
						"sourceDef": src_def,
						"group": grp_id,
						"frame": frm_idx,
						"groupName": group_label(grp_id),
						"flipX": fx,
						"autoCrop": auto_crop,
						**metrics,
					}
					all_scored.append(cand)
					if fx == current_flip:
						best_for_frame = cand
				grp_frames_out.append(best_for_frame)
			groups_out.append({
				"group": grp_id,
				"name": group_label(grp_id),
				"frames": grp_frames_out,
			})

		all_scored.sort(key=lambda c: (-c["score"], c["flipX"] != current_flip, c["group"], c["frame"]))
		top_candidates = all_scored[:12]

		return {
			"item": item,
			"sourceDef": src_def,
			"topCandidates": top_candidates,
			"groups": groups_out,
		}

	def save_changes(
		self,
		schemes_to_save: list[str],
		changes: list[dict[str, Any]],
	) -> dict[str, Any]:
		if not changes:
			return {"ok": True, "updatedSchemes": [], "updatedEntries": 0}
		valid_schemes = [s for s in schemes_to_save if s in self.schemes]
		if not valid_schemes:
			raise ValueError("No valid target schemes specified")

		# Build map from target ref string -> new (source, process)
		target_updates: dict[str, tuple[str, dict[str, Any]]] = {}
		for ch in changes:
			targets = ch.get("targets") or []
			src_ref = format_ref(
				ch.get("sourceArchive", "DATA/H3SPRITE.LOD"),
				ch["sourceDef"],
				int(ch["sourceGroup"]),
				int(ch["sourceFrame"]),
			)
			proc: dict[str, Any] = {}
			crop = ch.get("crop")
			if isinstance(crop, dict) and int(crop.get("width", 0)) > 0 and int(crop.get("height", 0)) > 0:
				proc["crop"] = {
					"x": int(round(crop["x"])),
					"y": int(round(crop["y"])),
					"width": int(round(crop["width"])),
					"height": int(round(crop["height"])),
				}
			if ch.get("flipX"):
				proc["flipX"] = True
			for t in targets:
				target_updates[t.upper()] = (src_ref, proc)

		total_updated = 0
		saved_schemes: list[str] = []

		with self.lock:
			for scheme in valid_schemes:
				path = self._mapping_path(scheme)
				doc = json.loads(path.read_text(encoding="utf-8"))
				mappings = doc.get("mapping", [])
				scheme_hits = 0
				for entry in mappings:
					t_key = entry["target"].upper()
					if t_key in target_updates:
						new_src, new_proc = target_updates[t_key]
						entry["source"] = new_src
						if new_proc:
							entry["process"] = dict(new_proc)
						else:
							entry.pop("process", None)
						scheme_hits += 1
				tmp_path = path.with_suffix(".JSON.tmp")
				tmp_path.write_text(
					json.dumps(doc, indent=4, ensure_ascii=False) + "\n",
					encoding="utf-8",
				)
				os.replace(tmp_path, path)
				self.docs[scheme] = doc
				# Invalidate cached items for this scheme so next load re-scores cleanly
				self.items_cache.pop(scheme, None)
				total_updated += scheme_hits
				saved_schemes.append(scheme)

			# Reload active scheme cache
			refreshed = self.load_scheme(self.active_scheme, force=True)

		return {
			"ok": True,
			"updatedSchemes": saved_schemes,
			"updatedEntries": total_updated,
			"items": refreshed,
		}


HTML_PAGE = r"""<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ADVENTURE_FRAME_MAPPINGS 映射筛选器</title>
<style>
:root {
  --bg: #11161d;
  --panel: #171e27;
  --panel-2: #1d2632;
  --border: #2b3748;
  --text: #e6edf5;
  --muted: #8ea0b5;
  --accent: #4c9aff;
  --accent-bg: rgba(76, 154, 255, 0.16);
  --good: #3fb950;
  --warn: #d29922;
  --bad: #f85149;
  --dirty: #a371f7;
}
* { box-sizing: border-box; }
html, body {
  margin: 0;
  height: 100%;
  background: var(--bg);
  color: var(--text);
  font-family: "Segoe UI", "Microsoft YaHei", sans-serif;
  font-size: 13px;
  overflow: hidden;
}
.app {
  display: flex;
  flex-direction: column;
  height: 100vh;
}
.topbar {
  display: flex;
  align-items: center;
  gap: 12px;
  padding: 8px 14px;
  background: var(--panel);
  border-bottom: 1px solid var(--border);
  flex-shrink: 0;
  flex-wrap: wrap;
}
.topbar h1 {
  margin: 0;
  font-size: 15px;
  font-weight: 600;
  letter-spacing: 0.2px;
}
.topbar .sep {
  width: 1px;
  height: 20px;
  background: var(--border);
}
select, input[type="text"], input[type="number"], input[type="search"] {
  background: #0d1218;
  color: var(--text);
  border: 1px solid var(--border);
  border-radius: 5px;
  padding: 4px 8px;
  font-size: 12px;
}
select:focus, input:focus {
  outline: none;
  border-color: var(--accent);
}
button {
  background: var(--panel-2);
  color: var(--text);
  border: 1px solid var(--border);
  border-radius: 5px;
  padding: 5px 10px;
  font-size: 12px;
  cursor: pointer;
  transition: background 0.12s, border-color 0.12s;
}
button:hover:not(:disabled) {
  background: #263344;
  border-color: #465a74;
}
button:disabled {
  opacity: 0.45;
  cursor: default;
}
button.primary {
  background: #2563eb;
  border-color: #3b82f6;
  color: #fff;
  font-weight: 600;
}
button.primary:hover:not(:disabled) {
  background: #1d4ed8;
}
button.danger {
  border-color: rgba(248, 81, 73, 0.5);
  color: #ff9490;
}
.scheme-checks {
  display: flex;
  align-items: center;
  gap: 8px;
  font-size: 12px;
  color: var(--muted);
}
.scheme-checks label {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  cursor: pointer;
  color: var(--text);
}
.stats {
  margin-left: auto;
  display: flex;
  align-items: center;
  gap: 10px;
  color: var(--muted);
  font-size: 12px;
}
.badge {
  display: inline-flex;
  align-items: center;
  padding: 1px 6px;
  border-radius: 10px;
  font-size: 11px;
  font-weight: 600;
}
.badge.bad { background: rgba(248, 81, 73, 0.2); color: #ff8b85; }
.badge.warn { background: rgba(210, 153, 34, 0.2); color: #f0c056; }
.badge.good { background: rgba(63, 185, 80, 0.2); color: #6ee27e; }
.badge.dirty { background: rgba(163, 113, 247, 0.25); color: #d2b3ff; }
.badge.info { background: rgba(76, 154, 255, 0.2); color: #8ec1ff; }

.main {
  display: flex;
  flex: 1;
  min-height: 0;
}
.sidebar {
  width: 390px;
  min-width: 300px;
  max-width: 520px;
  display: flex;
  flex-direction: column;
  background: var(--panel);
  border-right: 1px solid var(--border);
}
.sidebar-controls {
  padding: 10px;
  border-bottom: 1px solid var(--border);
  display: flex;
  flex-direction: column;
  gap: 8px;
}
.pill-row {
  display: flex;
  gap: 4px;
  flex-wrap: wrap;
}
.pill {
  padding: 4px 8px;
  font-size: 11px;
  border-radius: 999px;
  background: #0f151c;
  border: 1px solid var(--border);
  color: var(--muted);
}
.pill.active {
  background: var(--accent-bg);
  border-color: var(--accent);
  color: #b4d5ff;
  font-weight: 600;
}
.filter-row {
  display: flex;
  gap: 6px;
  align-items: center;
}
.filter-row input[type="search"] {
  flex: 1;
  min-width: 0;
}
.item-list {
  flex: 1;
  overflow-y: auto;
  padding: 6px;
  display: flex;
  flex-direction: column;
  gap: 4px;
}
.item-card {
  display: grid;
  grid-template-columns: 44px 44px 1fr auto;
  gap: 8px;
  align-items: center;
  padding: 6px 8px;
  border-radius: 6px;
  border: 1px solid transparent;
  background: #131921;
  cursor: pointer;
}
.item-card:hover {
  background: #1a2330;
  border-color: #2c3b4f;
}
.item-card.selected {
  background: #1c2b40;
  border-color: var(--accent);
}
.item-card.is-dirty {
  border-left: 3px solid var(--dirty);
}
.thumb-box {
  width: 44px;
  height: 44px;
  border-radius: 4px;
  border: 1px solid #283445;
  display: flex;
  align-items: center;
  justify-content: center;
  overflow: hidden;
  background: repeating-conic-gradient(#262d38 0% 25%, #1c222b 0% 50%) 50% / 10px 10px;
}
.thumb-box img {
  max-width: 100%;
  max-height: 100%;
  image-rendering: pixelated;
}
.item-meta {
  min-width: 0;
  display: flex;
  flex-direction: column;
  gap: 2px;
}
.item-title {
  font-weight: 600;
  font-size: 12px;
  white-space: nowrap;
  overflow: hidden;
  text-overflow: ellipsis;
}
.item-sub {
  font-size: 11px;
  color: var(--muted);
  white-space: nowrap;
  overflow: hidden;
  text-overflow: ellipsis;
}

.workspace {
  flex: 1;
  min-width: 0;
  display: flex;
  flex-direction: column;
  overflow: hidden;
}
.preview-pane {
  padding: 12px 16px;
  border-bottom: 1px solid var(--border);
  background: #131922;
  display: flex;
  flex-direction: column;
  gap: 10px;
  flex-shrink: 0;
}
.preview-header {
  display: flex;
  align-items: center;
  gap: 10px;
  flex-wrap: wrap;
}
.preview-header h2 {
  margin: 0;
  font-size: 15px;
}
.preview-grid {
  display: flex;
  gap: 14px;
  align-items: flex-start;
  flex-wrap: wrap;
}
.stage-card {
  display: flex;
  flex-direction: column;
  gap: 5px;
  background: var(--panel);
  border: 1px solid var(--border);
  border-radius: 8px;
  padding: 8px;
}
.stage-card .stage-label {
  display: flex;
  justify-content: space-between;
  align-items: center;
  font-size: 11px;
  color: var(--muted);
  gap: 8px;
}
.stage-canvas-wrap {
  position: relative;
  display: flex;
  align-items: center;
  justify-content: center;
  border-radius: 4px;
  overflow: hidden;
  border: 1px solid #2a3647;
  background: repeating-conic-gradient(#343c48 0% 25%, #232933 0% 50%) 50% / 14px 14px;
}
.stage-canvas-wrap img, .stage-canvas-wrap canvas {
  image-rendering: pixelated;
  display: block;
}
.overlay-top {
  position: absolute;
  inset: 0;
  width: 100%;
  height: 100%;
  pointer-events: none;
}
.crop-editor-wrap {
  position: relative;
  user-select: none;
  touch-action: none;
}
.controls-panel {
  flex: 1;
  min-width: 280px;
  display: flex;
  flex-direction: column;
  gap: 8px;
  background: var(--panel);
  border: 1px solid var(--border);
  border-radius: 8px;
  padding: 10px 12px;
}
.ctrl-row {
  display: flex;
  align-items: center;
  gap: 8px;
  flex-wrap: wrap;
}
.ctrl-row label {
  display: inline-flex;
  align-items: center;
  gap: 4px;
  font-size: 12px;
}
.crop-inputs input[type="number"] {
  width: 62px;
}

.candidates-pane {
  flex: 1;
  overflow-y: auto;
  padding: 12px 16px 24px;
  display: flex;
  flex-direction: column;
  gap: 16px;
}
.cand-section-title {
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 10px;
  margin-bottom: 8px;
}
.cand-section-title h3 {
  margin: 0;
  font-size: 13px;
  color: #cfe1f7;
}
.cand-grid {
  display: grid;
  grid-template-columns: repeat(auto-fill, minmax(112px, 1fr));
  gap: 8px;
}
.cand-card {
  display: flex;
  flex-direction: column;
  align-items: center;
  gap: 5px;
  padding: 7px 6px;
  border-radius: 7px;
  border: 1px solid var(--border);
  background: var(--panel);
  cursor: pointer;
  transition: border-color 0.12s, transform 0.08s, background 0.12s;
}
.cand-card:hover {
  border-color: var(--accent);
  background: #1d2838;
}
.cand-card.active {
  border-color: #3fb950;
  background: rgba(63, 185, 80, 0.14);
  box-shadow: 0 0 0 1px rgba(63, 185, 80, 0.5);
}
.cand-thumb {
  width: 84px;
  height: 84px;
  display: flex;
  align-items: center;
  justify-content: center;
  border-radius: 5px;
  border: 1px solid #263242;
  background: repeating-conic-gradient(#2d3540 0% 25%, #1e242d 0% 50%) 50% / 12px 12px;
  overflow: hidden;
}
.cand-thumb img {
  max-width: 100%;
  max-height: 100%;
  image-rendering: pixelated;
}
.cand-caption {
  width: 100%;
  display: flex;
  justify-content: space-between;
  align-items: center;
  font-size: 11px;
  gap: 4px;
}
.cand-group-label {
  font-size: 10px;
  color: var(--muted);
  white-space: nowrap;
  overflow: hidden;
  text-overflow: ellipsis;
  max-width: 100%;
}
.group-block {
  border: 1px solid var(--border);
  border-radius: 8px;
  background: rgba(23, 30, 39, 0.55);
  overflow: hidden;
}
.group-header {
  display: flex;
  align-items: center;
  justify-content: space-between;
  padding: 7px 10px;
  background: var(--panel-2);
  cursor: pointer;
  user-select: none;
  font-weight: 600;
  font-size: 12px;
}
.group-body {
  padding: 8px;
}
.toast {
  position: fixed;
  right: 18px;
  bottom: 18px;
  padding: 10px 14px;
  border-radius: 7px;
  background: #1f2a38;
  border: 1px solid var(--accent);
  color: #fff;
  box-shadow: 0 8px 24px rgba(0, 0, 0, 0.45);
  z-index: 999;
  display: none;
}
.toast.show { display: block; }
.toast.error { border-color: var(--bad); background: #361b1e; }
.hint {
  font-size: 11px;
  color: var(--muted);
}
</style>
</head>
<body>
<div class="app">
  <header class="topbar">
    <h1>ADVENTURE_FRAME_MAPPINGS 映射筛选器</h1>
    <div class="sep"></div>
    <label>当前读取方案:
      <select id="scheme-select"></select>
    </label>
    <div class="sep"></div>
    <div class="scheme-checks" id="save-schemes-box">
      <span>保存同步到:</span>
    </div>
    <button id="select-all-schemes" type="button">全选方案</button>
    <div class="stats">
      <span id="stat-summary">加载中...</span>
      <span id="dirty-badge" class="badge dirty" style="display:none">0 项未保存</span>
      <button id="save-btn" class="primary" type="button" disabled>保存修改 (Ctrl+S)</button>
    </div>
  </header>

  <div class="main">
    <aside class="sidebar">
      <div class="sidebar-controls">
        <div class="pill-row" id="filter-pills">
          <button class="pill active" data-filter="all" type="button">全部</button>
          <button class="pill" data-filter="avwattak" type="button">AVWATTAK</button>
          <button class="pill" data-filter="avw" type="button">AVW* 动画</button>
          <button class="pill" data-filter="low" type="button">低分 (&lt;55)</button>
          <button class="pill" data-filter="dirty" type="button">已修改</button>
        </div>
        <div class="filter-row">
          <input id="search-input" type="search" placeholder="搜索生物 / DEF / 帧号...">
          <select id="sort-select" title="排序方式">
            <option value="score_asc">最不匹配优先</option>
            <option value="score_desc">最匹配优先</option>
            <option value="name_asc">按名称/帧号</option>
          </select>
        </div>
        <div class="hint">快捷键：↑/↓ 切换条目 · Space 闪烁对比 · F 翻转 · Ctrl+S 保存</div>
      </div>
      <div class="item-list" id="item-list"></div>
    </aside>

    <section class="workspace" id="workspace">
      <div class="preview-pane" id="preview-pane">
        <div class="preview-header">
          <h2 id="cur-title">请从左侧选择条目</h2>
          <span id="cur-score-badge" class="badge info"></span>
          <span id="cur-member-badge" class="badge info" style="display:none"></span>
          <span id="cur-twin-badge" class="badge info" style="display:none"></span>
          <span style="margin-left:auto" class="ctrl-row">
            <label>缩放:
              <select id="zoom-select">
                <option value="2">2x</option>
                <option value="3" selected>3x</option>
                <option value="4">4x</option>
                <option value="6">6x</option>
              </select>
            </label>
            <label>候选图显示:
              <select id="cand-mode-select">
                <option value="rendered" selected>渲染到Target对比</option>
                <option value="source">原始战斗帧</option>
              </select>
            </label>
          </span>
        </div>

        <div class="preview-grid">
          <div class="stage-card">
            <div class="stage-label"><strong>Target 原图</strong><span id="lbl-target-size"></span></div>
            <div class="stage-canvas-wrap" id="wrap-target"><img id="img-target" alt=""></div>
          </div>

          <div class="stage-card">
            <div class="stage-label"><strong>当前映射效果</strong><span id="lbl-cur-src"></span></div>
            <div class="stage-canvas-wrap" id="wrap-rendered"><img id="img-rendered" alt=""></div>
          </div>

          <div class="stage-card">
            <div class="stage-label">
              <strong>叠图对比</strong>
              <label style="display:inline-flex;align-items:center;gap:4px">
                <input id="overlay-opacity" type="range" min="0" max="100" value="55" style="width:72px">
                <span id="overlay-pct">55%</span>
              </label>
              <button id="blink-btn" type="button" style="padding:2px 6px">闪烁</button>
            </div>
            <div class="stage-canvas-wrap" id="wrap-overlay">
              <img id="img-ov-target" alt="">
              <img id="img-ov-rendered" class="overlay-top" alt="">
            </div>
          </div>

          <div class="stage-card">
            <div class="stage-label">
              <strong>源图裁剪框 (拖动调整)</strong>
              <span id="lbl-crop-info"></span>
            </div>
            <div class="stage-canvas-wrap crop-editor-wrap" id="wrap-crop">
              <canvas id="crop-canvas" width="200" height="200"></canvas>
            </div>
          </div>

          <div class="controls-panel">
            <div class="ctrl-row">
              <label>源战斗 DEF:
                <select id="source-def-select" style="max-width:170px"></select>
              </label>
              <label><input id="flipx-check" type="checkbox"> 水平翻转 (flipX)</label>
              <label><input id="auto-crop-on-pick" type="checkbox" checked> 选帧时自动计算 Crop</label>
            </div>
            <div class="ctrl-row crop-inputs">
              <span>Crop:</span>
              <label>X <input id="crop-x" type="number" step="1"></label>
              <label>Y <input id="crop-y" type="number" step="1"></label>
              <label>W <input id="crop-w" type="number" step="1" min="1"></label>
              <label>H <input id="crop-h" type="number" step="1" min="1"></label>
              <button id="auto-crop-btn" type="button">自动适配 Crop</button>
              <button id="clear-crop-btn" type="button">清除 Crop</button>
            </div>
            <div class="ctrl-row">
              <label id="sync-twin-wrap" style="display:none">
                <input id="sync-twin-check" type="checkbox" checked>
                同步修改镜像对帧 (AVWATTAK 左右对称)
              </label>
              <button id="jump-twin-btn" type="button" style="display:none">跳到镜像对帧</button>
              <button id="sync-avw-crop-btn" type="button" style="display:none" title="将当前 Crop 同步到同生物(AVW*)所有姿态帧">统一同生物全部帧 Crop</button>
              <button id="filter-same-creature-btn" type="button" title="在左侧列表仅显示当前生物的所有帧">仅看当前生物</button>
              <button id="revert-btn" class="danger" type="button" disabled>撤销本条修改</button>
            </div>
            <div class="hint" id="cur-metrics-detail"></div>
          </div>
        </div>
      </div>

      <div class="candidates-pane" id="candidates-pane">
        <div id="top-candidates-section">
          <div class="cand-section-title">
            <h3>⭐ 智能推荐候选帧 (按与 Target 贴合度排序，点击直接应用)</h3>
            <span class="hint" id="cand-status"></span>
          </div>
          <div class="cand-grid" id="top-cand-grid"></div>
        </div>
        <div id="all-groups-section">
          <div class="cand-section-title">
            <h3>全部战斗动画分组候选帧</h3>
            <span class="hint">点击任意帧立即切换映射并预览</span>
          </div>
          <div id="groups-container" style="display:flex;flex-direction:column;gap:10px"></div>
        </div>
      </div>
    </section>
  </div>
</div>
<div class="toast" id="toast"></div>

<script>
const state = {
  schemes: [],
  activeScheme: "",
  saveSchemes: new Set(),
  allCombatDefs: [],
  items: [],
  itemMap: new Map(),
  edits: new Map(), // itemId -> { sourceArchive, sourceDef, sourceGroup, sourceFrame, flipX, crop, score, iou, colorSim, bboxSim }
  selectedId: null,
  filter: "all",
  sort: "score_asc",
  search: "",
  zoom: 3,
  candMode: "rendered",
  blinkTimer: null,
  blinkOn: false,
  candidatesData: null,
  cropImg: null,
  cropDrag: null,
};

const $ = (id) => document.getElementById(id);

function showToast(msg, isError = false) {
  const el = $("toast");
  el.textContent = msg;
  el.className = "toast show" + (isError ? " error" : "");
  clearTimeout(showToast._t);
  showToast._t = setTimeout(() => { el.className = "toast"; }, 3000);
}

function scoreClass(score) {
  if (score < 45) return "bad";
  if (score < 65) return "warn";
  return "good";
}

function effectiveItem(item) {
  const ed = state.edits.get(item.id);
  return ed ? { ...item, ...ed, _dirty: true } : { ...item, _dirty: false };
}

function renderUrl(item, opts = {}) {
  const params = new URLSearchParams({
    tArch: item.targetArchive,
    tDef: item.targetDef,
    tGrp: String(item.targetGroup),
    tFrm: String(item.targetFrame),
    sArch: opts.sourceArchive || item.sourceArchive,
    sDef: opts.sourceDef || item.sourceDef,
    sGrp: String(opts.sourceGroup ?? item.sourceGroup),
    sFrm: String(opts.sourceFrame ?? item.sourceFrame),
    flipX: (opts.flipX ?? item.flipX) ? "1" : "0",
    scale: String(opts.scale || 1),
  });
  const crop = opts.crop !== undefined ? opts.crop : item.crop;
  if (crop && crop.width > 0 && crop.height > 0) {
    params.set("cx", String(crop.x));
    params.set("cy", String(crop.y));
    params.set("cw", String(crop.width));
    params.set("ch", String(crop.height));
  }
  return "/api/render?" + params.toString();
}

function frameUrl(arch, defName, grp, frm, opts = {}) {
  const params = new URLSearchParams({
    arch,
    def: defName,
    grp: String(grp),
    frm: String(frm),
    scale: String(opts.scale || 1),
    trim: opts.trim ? "1" : "0",
    flipX: opts.flipX ? "1" : "0",
  });
  return "/api/frame?" + params.toString();
}

function filteredItems() {
  const q = state.search.trim().toLowerCase();
  let list = state.items.map(effectiveItem);
  if (state.filter === "avwattak") list = list.filter(x => x.kind === "avwattak");
  else if (state.filter === "avw") list = list.filter(x => x.kind === "avw");
  else if (state.filter === "low") list = list.filter(x => x.score < 55);
  else if (state.filter === "dirty") list = list.filter(x => x._dirty);

  if (q) {
    list = list.filter(x =>
      x.targetDef.toLowerCase().includes(q) ||
      x.sourceDef.toLowerCase().includes(q) ||
      (x.creature || "").toLowerCase().includes(q) ||
      (x.faction || "").toLowerCase().includes(q) ||
      x.memberFrames.some(f => f.includes(q)) ||
      `${x.sourceGroup}:${x.sourceFrame}`.includes(q)
    );
  }

  if (state.sort === "score_asc") {
    list.sort((a, b) => a.score - b.score || a.targetDef.localeCompare(b.targetDef) || a.targetFrame - b.targetFrame);
  } else if (state.sort === "score_desc") {
    list.sort((a, b) => b.score - a.score || a.targetDef.localeCompare(b.targetDef) || a.targetFrame - b.targetFrame);
  } else {
    list.sort((a, b) => a.targetDef.localeCompare(b.targetDef) || a.targetGroup - b.targetGroup || a.targetFrame - b.targetFrame);
  }
  return list;
}

function updateStats() {
  const lowCount = state.items.filter(x => effectiveItem(x).score < 55).length;
  $("stat-summary").textContent = `共 ${state.items.length} 项 · 低分(<55): ${lowCount} 项`;
  const dirtyCount = state.edits.size;
  const badge = $("dirty-badge");
  if (dirtyCount > 0) {
    badge.style.display = "inline-flex";
    badge.textContent = `${dirtyCount} 项未保存`;
    $("save-btn").disabled = false;
  } else {
    badge.style.display = "none";
    $("save-btn").disabled = true;
  }
}

function renderSidebar() {
  const list = filteredItems();
  const el = $("item-list");
  el.innerHTML = "";
  const frag = document.createDocumentFragment();
  for (const item of list) {
    const card = document.createElement("div");
    card.className = "item-card" + (item.id === state.selectedId ? " selected" : "") + (item._dirty ? " is-dirty" : "");
    card.dataset.id = item.id;
    const frameTag = item.memberFrames.length > 1
      ? `${item.targetGroup}:${item.targetFrame} (+${item.memberFrames.length - 1}同帧)`
      : `${item.targetGroup}:${item.targetFrame}`;
    const title = item.creature
      ? `${item.creature} · ${item.targetDef.replace(".DEF", "")} [${frameTag}]`
      : `${item.targetDef.replace(".DEF", "")} [${frameTag}]`;
    const sub = `${item.sourceDef.replace(".DEF", "")} ${item.sourceGroup}:${item.sourceFrame}${item.flipX ? " [翻转]" : ""}`;

    card.innerHTML = `
      <div class="thumb-box"><img loading="lazy" src="${frameUrl(item.targetArchive, item.targetDef, item.targetGroup, item.targetFrame, {trim: false})}" alt=""></div>
      <div class="thumb-box"><img loading="lazy" src="${renderUrl(item)}" alt=""></div>
      <div class="item-meta">
        <div class="item-title" title="${title}">${title}</div>
        <div class="item-sub" title="${sub}">${sub}</div>
      </div>
      <span class="badge ${scoreClass(item.score)}">${item.score.toFixed(0)}</span>
    `;
    card.addEventListener("click", () => selectItem(item.id));
    frag.appendChild(card);
  }
  el.appendChild(frag);
  updateStats();
}

async function selectItem(itemId, sourceDefOverride = null) {
  state.selectedId = itemId;
  const raw = state.itemMap.get(itemId);
  if (!raw) return;
  const item = effectiveItem(raw);

  // Highlight in sidebar without full re-render
  for (const node of $("item-list").children) {
    node.classList.toggle("selected", node.dataset.id === itemId);
  }
  const activeCard = $("item-list").querySelector(`.item-card[data-id="${CSS.escape(itemId)}"]`);
  if (activeCard) activeCard.scrollIntoView({ block: "nearest" });

  updatePreviewPane(item);
  await loadCandidates(item, sourceDefOverride || item.sourceDef);
}

function updatePreviewPane(item) {
  const z = state.zoom;
  const [tw, th] = item.targetSize;
  const stageW = Math.max(96, tw * z);
  const stageH = Math.max(96, th * z);

  const frameDesc = item.memberFrames.length > 1
    ? `${item.targetGroup}:${item.targetFrame} (共 ${item.memberFrames.length} 个相同帧)`
    : `${item.targetGroup}:${item.targetFrame}`;
  $("cur-title").textContent = `${item.creature ? item.creature + " — " : ""}${item.targetDef} [${frameDesc}]`;

  const sb = $("cur-score-badge");
  sb.className = "badge " + scoreClass(item.score);
  sb.textContent = `匹配度 ${item.score.toFixed(1)}%`;

  const mb = $("cur-member-badge");
  if (item.memberFrames.length > 1) {
    mb.style.display = "inline-flex";
    mb.textContent = `修改将同步 ${item.memberFrames.length} 个相同目标帧`;
  } else {
    mb.style.display = "none";
  }

  const tb = $("cur-twin-badge");
  if (item.twinId) {
    tb.style.display = "inline-flex";
    tb.textContent = `有镜像对帧 (${item.side || "twin"})`;
    $("sync-twin-wrap").style.display = "inline-flex";
    $("jump-twin-btn").style.display = "inline-block";
  } else {
    tb.style.display = "none";
    $("sync-twin-wrap").style.display = "none";
    $("jump-twin-btn").style.display = "none";
  }
  $("sync-avw-crop-btn").style.display = item.kind === "avw" ? "inline-block" : "none";

  $("lbl-target-size").textContent = `${tw}×${th}`;
  $("lbl-cur-src").textContent = `${item.sourceDef}:${item.sourceGroup}:${item.sourceFrame}${item.flipX ? " [flipX]" : ""}`;

  const tUrl = frameUrl(item.targetArchive, item.targetDef, item.targetGroup, item.targetFrame, { scale: 1 });
  const rUrl = renderUrl(item, { scale: 1 });

  for (const wrapId of ["wrap-target", "wrap-rendered", "wrap-overlay"]) {
    const w = $(wrapId);
    w.style.width = stageW + "px";
    w.style.height = stageH + "px";
  }
  for (const imgId of ["img-target", "img-ov-target"]) {
    const im = $(imgId);
    im.src = tUrl;
    im.style.width = (tw * z) + "px";
    im.style.height = (th * z) + "px";
  }
  for (const imgId of ["img-rendered", "img-ov-rendered"]) {
    const im = $(imgId);
    im.src = rUrl;
    im.style.width = (tw * z) + "px";
    im.style.height = (th * z) + "px";
  }
  applyOverlayOpacity();

  // Controls
  $("source-def-select").value = item.sourceDef;
  $("flipx-check").checked = Boolean(item.flipX);
  $("crop-x").value = item.crop ? item.crop.x : "";
  $("crop-y").value = item.crop ? item.crop.y : "";
  $("crop-w").value = item.crop ? item.crop.width : "";
  $("crop-h").value = item.crop ? item.crop.height : "";
  $("lbl-crop-info").textContent = item.crop
    ? `${item.crop.x},${item.crop.y} ${item.crop.width}×${item.crop.height}`
    : "自动(无显式Crop)";
  $("revert-btn").disabled = !state.edits.has(item.id);
  $("cur-metrics-detail").textContent = `轮廓 IoU: ${item.iou.toFixed(1)}% · 色彩相似度: ${item.colorSim.toFixed(1)}% · 位置/尺寸匹配: ${item.bboxSim.toFixed(1)}%`;

  drawCropCanvas(item);
}

function applyOverlayOpacity() {
  const val = state.blinkTimer ? (state.blinkOn ? 100 : 0) : Number($("overlay-opacity").value);
  $("img-ov-rendered").style.opacity = String(val / 100);
  $("overlay-pct").textContent = val + "%";
}

function drawCropCanvas(item) {
  const canvas = $("crop-canvas");
  const ctx = canvas.getContext("2d");
  const img = new Image();
  img.onload = () => {
    state.cropImg = img;
    const maxDim = 210;
    const scale = Math.min(maxDim / img.width, maxDim / img.height, 1.5);
    canvas.width = Math.max(120, Math.round(img.width * scale));
    canvas.height = Math.max(120, Math.round(img.height * scale));
    canvas._scale = scale;
    canvas._item = item;
    redrawCropOverlay();
  };
  // Draw oriented (flipped if flipX) so dragging matches what user sees in preview!
  img.src = frameUrl(item.sourceArchive, item.sourceDef, item.sourceGroup, item.sourceFrame, {
    flipX: item.flipX,
  });
}

function redrawCropOverlay() {
  const canvas = $("crop-canvas");
  const ctx = canvas.getContext("2d");
  const img = state.cropImg;
  const item = canvas._item;
  if (!img || !item) return;
  const s = canvas._scale || 1;
  ctx.clearRect(0, 0, canvas.width, canvas.height);
  ctx.imageSmoothingEnabled = false;
  ctx.drawImage(img, 0, 0, img.width * s, img.height * s);
  if (item.crop && item.crop.width > 0 && item.crop.height > 0) {
    const ox = item.flipX ? (img.width - (item.crop.x + item.crop.width)) : item.crop.x;
    const oy = item.crop.y;
    ctx.strokeStyle = "#38bdf8";
    ctx.lineWidth = 2;
    ctx.strokeRect(ox * s, oy * s, item.crop.width * s, item.crop.height * s);
    ctx.fillStyle = "rgba(56, 189, 248, 0.12)";
    ctx.fillRect(ox * s, oy * s, item.crop.width * s, item.crop.height * s);
  }
}

async function loadCandidates(item, srcDef) {
  $("cand-status").textContent = "正在计算全部候选帧相似度...";
  const params = new URLSearchParams({
    scheme: state.activeScheme,
    id: item.id,
    sourceDef: srcDef,
    flipX: item.flipX ? "1" : "0",
  });
  const resp = await fetch("/api/candidates?" + params.toString());
  if (!resp.ok) {
    $("cand-status").textContent = "加载候选帧失败";
    return;
  }
  const data = await resp.json();
  if (state.selectedId !== item.id) return;
  state.candidatesData = data;
  $("cand-status").textContent = `已分析 ${srcDef} 共 ${data.groups.reduce((a, g) => a + g.frames.length, 0)} 帧`;
  renderCandidates(effectiveItem(state.itemMap.get(item.id)), data);
}

function buildCandidateCard(item, cand, showFlipTag) {
  const isCurrent =
    item.sourceDef === cand.sourceDef &&
    item.sourceGroup === cand.group &&
    item.sourceFrame === cand.frame &&
    Boolean(item.flipX) === Boolean(cand.flipX);

  const card = document.createElement("div");
  card.className = "cand-card" + (isCurrent ? " active" : "");
  const imgSrc = state.candMode === "rendered"
    ? renderUrl(item, {
        sourceDef: cand.sourceDef,
        sourceGroup: cand.group,
        sourceFrame: cand.frame,
        flipX: cand.flipX,
        crop: cand.autoCrop,
      })
    : frameUrl(item.sourceArchive, cand.sourceDef, cand.group, cand.frame, {
        trim: true,
        flipX: cand.flipX,
      });

  card.innerHTML = `
    <div class="cand-thumb"><img loading="lazy" src="${imgSrc}" alt=""></div>
    <div class="cand-caption">
      <strong>${cand.group}:${cand.frame}${showFlipTag && cand.flipX ? " ↔" : ""}</strong>
      <span class="badge ${scoreClass(cand.score)}">${cand.score.toFixed(0)}</span>
    </div>
    <div class="cand-group-label" title="${cand.groupName}">${cand.groupName}</div>
  `;
  card.addEventListener("click", () => applyCandidate(item, cand));
  return card;
}

function renderCandidates(item, data) {
  const topGrid = $("top-cand-grid");
  topGrid.innerHTML = "";
  for (const cand of data.topCandidates) {
    topGrid.appendChild(buildCandidateCard(item, cand, true));
  }

  const gc = $("groups-container");
  gc.innerHTML = "";
  for (const grp of data.groups) {
    const block = document.createElement("div");
    block.className = "group-block";
    const bestInGroup = Math.max(...grp.frames.map(f => f.score));
    const header = document.createElement("div");
    header.className = "group-header";
    header.innerHTML = `<span>${grp.name} (${grp.frames.length} 帧)</span><span class="badge ${scoreClass(bestInGroup)}">最高 ${bestInGroup.toFixed(0)}</span>`;
    const body = document.createElement("div");
    body.className = "group-body";
    const grid = document.createElement("div");
    grid.className = "cand-grid";
    for (const f of grp.frames) {
      grid.appendChild(buildCandidateCard(item, f, false));
    }
    body.appendChild(grid);
    header.addEventListener("click", () => {
      body.style.display = body.style.display === "none" ? "" : "none";
    });
    block.appendChild(header);
    block.appendChild(body);
    gc.appendChild(block);
  }
}

async function recomputeScoreAndCommit(itemId, patch, syncTwin = false) {
  const raw = state.itemMap.get(itemId);
  if (!raw) return;
  const cur = effectiveItem(raw);
  const next = {
    sourceArchive: patch.sourceArchive ?? cur.sourceArchive,
    sourceDef: patch.sourceDef ?? cur.sourceDef,
    sourceGroup: patch.sourceGroup ?? cur.sourceGroup,
    sourceFrame: patch.sourceFrame ?? cur.sourceFrame,
    flipX: patch.flipX !== undefined ? Boolean(patch.flipX) : Boolean(cur.flipX),
    crop: patch.crop !== undefined ? patch.crop : cur.crop,
  };

  const resp = await fetch("/api/score", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({
      targetArchive: raw.targetArchive,
      targetDef: raw.targetDef,
      targetGroup: raw.targetGroup,
      targetFrame: raw.targetFrame,
      ...next,
    }),
  });
  const metrics = await resp.json();
  state.edits.set(itemId, { ...next, ...metrics });

  // Optionally sync AVWATTAK mirror twin
  if (syncTwin && raw.twinId && $("sync-twin-check").checked) {
    const twinRaw = state.itemMap.get(raw.twinId);
    if (twinRaw) {
      const twinFlip = !next.flipX;
      // Compute auto crop for twin on the same chosen source frame
      const acResp = await fetch("/api/auto-crop", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({
          targetArchive: twinRaw.targetArchive,
          targetDef: twinRaw.targetDef,
          targetGroup: twinRaw.targetGroup,
          targetFrame: twinRaw.targetFrame,
          sourceArchive: next.sourceArchive,
          sourceDef: next.sourceDef,
          sourceGroup: next.sourceGroup,
          sourceFrame: next.sourceFrame,
          flipX: twinFlip,
        }),
      });
      const acData = await acResp.json();
      await recomputeScoreAndCommit(
        raw.twinId,
        {
          sourceArchive: next.sourceArchive,
          sourceDef: next.sourceDef,
          sourceGroup: next.sourceGroup,
          sourceFrame: next.sourceFrame,
          flipX: twinFlip,
          crop: acData.crop,
        },
        false
      );
    }
  }

  if (state.selectedId === itemId) {
    const updated = effectiveItem(raw);
    updatePreviewPane(updated);
    if (state.candidatesData && state.candidatesData.sourceDef === updated.sourceDef) {
      renderCandidates(updated, state.candidatesData);
    }
  }
  updateSidebarCard(itemId);
  updateStats();
}

function updateSidebarCard(itemId) {
  const raw = state.itemMap.get(itemId);
  if (!raw) return;
  const item = effectiveItem(raw);
  const card = $("item-list").querySelector(`.item-card[data-id="${CSS.escape(itemId)}"]`);
  if (!card) return;
  card.classList.toggle("is-dirty", item._dirty);
  const imgs = card.querySelectorAll("img");
  if (imgs[1]) imgs[1].src = renderUrl(item);
  const sub = card.querySelector(".item-sub");
  if (sub) sub.textContent = `${item.sourceDef.replace(".DEF", "")} ${item.sourceGroup}:${item.sourceFrame}${item.flipX ? " [翻转]" : ""}`;
  const badge = card.querySelector(".badge");
  if (badge) {
    badge.className = "badge " + scoreClass(item.score);
    badge.textContent = item.score.toFixed(0);
  }
}

async function applyCandidate(item, cand) {
  const useAutoCrop = $("auto-crop-on-pick").checked;
  const crop = useAutoCrop ? cand.autoCrop : item.crop;
  await recomputeScoreAndCommit(
    item.id,
    {
      sourceDef: cand.sourceDef,
      sourceGroup: cand.group,
      sourceFrame: cand.frame,
      flipX: cand.flipX,
      crop,
    },
    true
  );
}

async function saveAll() {
  if (state.edits.size === 0) return;
  const schemes = [...state.saveSchemes];
  if (schemes.length === 0) {
    showToast("请至少勾选一个要保存的方案", true);
    return;
  }
  const changes = [];
  for (const [id, ed] of state.edits.entries()) {
    const raw = state.itemMap.get(id);
    if (!raw) continue;
    const targets = raw.memberFrames.map(mf => `${raw.targetArchive}|${raw.targetDef}:${mf}`);
    changes.push({
      targets,
      sourceArchive: ed.sourceArchive,
      sourceDef: ed.sourceDef,
      sourceGroup: ed.sourceGroup,
      sourceFrame: ed.sourceFrame,
      flipX: ed.flipX,
      crop: ed.crop,
    });
  }
  $("save-btn").disabled = true;
  try {
    const resp = await fetch("/api/save", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ schemes, changes }),
    });
    const res = await resp.json();
    if (!resp.ok || !res.ok) {
      throw new Error(res.error || "保存失败");
    }
    state.edits.clear();
    state.items = res.items;
    state.itemMap = new Map(state.items.map(x => [x.id, x]));
    renderSidebar();
    if (state.selectedId && state.itemMap.has(state.selectedId)) {
      await selectItem(state.selectedId);
    }
    showToast(`已保存 ${res.updatedEntries} 条映射记录到: ${res.updatedSchemes.join(", ")}`);
  } catch (err) {
    showToast(String(err), true);
  } finally {
    updateStats();
  }
}

async function loadScheme(scheme) {
  $("stat-summary").textContent = `正在加载 ${scheme}...`;
  const resp = await fetch("/api/items?scheme=" + encodeURIComponent(scheme));
  const data = await resp.json();
  state.activeScheme = data.scheme;
  state.schemes = data.schemes;
  state.allCombatDefs = data.allCombatDefs;
  state.items = data.items;
  state.itemMap = new Map(state.items.map(x => [x.id, x]));
  state.edits.clear();

  // Populate selects
  const ss = $("scheme-select");
  ss.innerHTML = state.schemes.map(s => `<option value="${s}" ${s === state.activeScheme ? "selected" : ""}>${s}</option>`).join("");

  if (state.saveSchemes.size === 0) {
    state.saveSchemes.add(state.activeScheme);
  }
  const box = $("save-schemes-box");
  box.innerHTML = "<span>保存同步到:</span>";
  for (const s of state.schemes) {
    const lbl = document.createElement("label");
    const cb = document.createElement("input");
    cb.type = "checkbox";
    cb.checked = state.saveSchemes.has(s);
    cb.addEventListener("change", () => {
      if (cb.checked) state.saveSchemes.add(s);
      else state.saveSchemes.delete(s);
    });
    lbl.appendChild(cb);
    lbl.appendChild(document.createTextNode(s));
    box.appendChild(lbl);
  }

  const sd = $("source-def-select");
  sd.innerHTML = state.allCombatDefs.map(d => `<option value="${d}">${d}</option>`).join("");

  renderSidebar();
  const visible = filteredItems();
  if (visible.length > 0) {
    await selectItem(visible[0].id);
  }
}

// Crop canvas interactive drag
const cropCanvas = $("crop-canvas");
cropCanvas.addEventListener("pointerdown", (e) => {
  const item = cropCanvas._item;
  const img = state.cropImg;
  const s = cropCanvas._scale || 1;
  if (!item || !img) return;
  const rect = cropCanvas.getBoundingClientRect();
  const x = (e.clientX - rect.left) / s;
  const y = (e.clientY - rect.top) / s;
  cropCanvas.setPointerCapture(e.pointerId);
  if (item.crop && item.crop.width > 0) {
    const ox = item.flipX ? (img.width - (item.crop.x + item.crop.width)) : item.crop.x;
    const oy = item.crop.y;
    const inside = x >= ox && x <= ox + item.crop.width && y >= oy && y <= oy + item.crop.height;
    if (inside) {
      state.cropDrag = { mode: "move", startX: x, startY: y, origOx: ox, origOy: oy, w: item.crop.width, h: item.crop.height };
      return;
    }
  }
  state.cropDrag = { mode: "draw", startX: x, startY: y };
});
cropCanvas.addEventListener("pointermove", (e) => {
  if (!state.cropDrag) return;
  const item = cropCanvas._item;
  const img = state.cropImg;
  const s = cropCanvas._scale || 1;
  const rect = cropCanvas.getBoundingClientRect();
  const x = (e.clientX - rect.left) / s;
  const y = (e.clientY - rect.top) / s;
  let ox, oy, cw, ch;
  if (state.cropDrag.mode === "move") {
    ox = Math.round(state.cropDrag.origOx + (x - state.cropDrag.startX));
    oy = Math.round(state.cropDrag.origOy + (y - state.cropDrag.startY));
    cw = state.cropDrag.w;
    ch = state.cropDrag.h;
  } else {
    const [tw, th] = item.targetSize;
    const aspect = tw / Math.max(1, th);
    cw = Math.max(8, Math.round(Math.abs(x - state.cropDrag.startX)));
    ch = Math.max(8, Math.round(cw / aspect));
    ox = Math.round(Math.min(x, state.cropDrag.startX));
    oy = Math.round(Math.min(y, state.cropDrag.startY));
  }
  const rawX = item.flipX ? (img.width - (ox + cw)) : ox;
  item.crop = { x: rawX, y: oy, width: cw, height: ch };
  redrawCropOverlay();
});
cropCanvas.addEventListener("pointerup", async () => {
  if (!state.cropDrag) return;
  const item = cropCanvas._item;
  state.cropDrag = null;
  if (item && item.crop) {
    await recomputeScoreAndCommit(item.id, { crop: { ...item.crop } }, false);
  }
});

// Event bindings
$("scheme-select").addEventListener("change", (e) => {
  if (state.edits.size > 0 && !confirm("切换方案将丢失当前未保存修改，确认切换？")) {
    e.target.value = state.activeScheme;
    return;
  }
  state.saveSchemes = new Set([e.target.value]);
  loadScheme(e.target.value);
});
$("select-all-schemes").addEventListener("click", () => {
  state.saveSchemes = new Set(state.schemes);
  for (const cb of $("save-schemes-box").querySelectorAll("input[type=checkbox]")) cb.checked = true;
});
$("save-btn").addEventListener("click", saveAll);

for (const btn of $("filter-pills").querySelectorAll(".pill")) {
  btn.addEventListener("click", () => {
    for (const b of $("filter-pills").querySelectorAll(".pill")) b.classList.remove("active");
    btn.classList.add("active");
    state.filter = btn.dataset.filter;
    renderSidebar();
  });
}
$("search-input").addEventListener("input", (e) => {
  state.search = e.target.value;
  renderSidebar();
});
$("sort-select").addEventListener("change", (e) => {
  state.sort = e.target.value;
  renderSidebar();
});
$("zoom-select").addEventListener("change", (e) => {
  state.zoom = Number(e.target.value);
  if (state.selectedId) updatePreviewPane(effectiveItem(state.itemMap.get(state.selectedId)));
});
$("cand-mode-select").addEventListener("change", (e) => {
  state.candMode = e.target.value;
  if (state.selectedId && state.candidatesData) {
    renderCandidates(effectiveItem(state.itemMap.get(state.selectedId)), state.candidatesData);
  }
});
$("overlay-opacity").addEventListener("input", () => {
  if (state.blinkTimer) { clearInterval(state.blinkTimer); state.blinkTimer = null; $("blink-btn").textContent = "闪烁"; }
  applyOverlayOpacity();
});
$("blink-btn").addEventListener("click", () => {
  if (state.blinkTimer) {
    clearInterval(state.blinkTimer);
    state.blinkTimer = null;
    $("blink-btn").textContent = "闪烁";
    applyOverlayOpacity();
  } else {
    state.blinkOn = true;
    $("blink-btn").textContent = "停止";
    applyOverlayOpacity();
    state.blinkTimer = setInterval(() => {
      state.blinkOn = !state.blinkOn;
      applyOverlayOpacity();
    }, 380);
  }
});
$("source-def-select").addEventListener("change", async (e) => {
  if (!state.selectedId) return;
  const item = effectiveItem(state.itemMap.get(state.selectedId));
  await loadCandidates(item, e.target.value);
});
$("flipx-check").addEventListener("change", async (e) => {
  if (!state.selectedId) return;
  const raw = state.itemMap.get(state.selectedId);
  const cur = effectiveItem(raw);
  const newFlip = e.target.checked;
  let crop = cur.crop;
  if ($("auto-crop-on-pick").checked) {
    const r = await fetch("/api/auto-crop", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({
        targetArchive: raw.targetArchive, targetDef: raw.targetDef,
        targetGroup: raw.targetGroup, targetFrame: raw.targetFrame,
        sourceArchive: cur.sourceArchive, sourceDef: cur.sourceDef,
        sourceGroup: cur.sourceGroup, sourceFrame: cur.sourceFrame,
        flipX: newFlip,
      }),
    });
    crop = (await r.json()).crop;
  }
  await recomputeScoreAndCommit(raw.id, { flipX: newFlip, crop }, false);
  await loadCandidates(effectiveItem(raw), cur.sourceDef);
});

for (const id of ["crop-x", "crop-y", "crop-w", "crop-h"]) {
  $(id).addEventListener("change", async () => {
    if (!state.selectedId) return;
    const x = Number($("crop-x").value);
    const y = Number($("crop-y").value);
    const w = Number($("crop-w").value);
    const h = Number($("crop-h").value);
    if (Number.isFinite(x) && Number.isFinite(y) && w > 0 && h > 0) {
      await recomputeScoreAndCommit(state.selectedId, { crop: { x, y, width: w, height: h } }, false);
    }
  });
}
$("auto-crop-btn").addEventListener("click", async () => {
  if (!state.selectedId) return;
  const raw = state.itemMap.get(state.selectedId);
  const cur = effectiveItem(raw);
  const r = await fetch("/api/auto-crop", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({
      targetArchive: raw.targetArchive, targetDef: raw.targetDef,
      targetGroup: raw.targetGroup, targetFrame: raw.targetFrame,
      sourceArchive: cur.sourceArchive, sourceDef: cur.sourceDef,
      sourceGroup: cur.sourceGroup, sourceFrame: cur.sourceFrame,
      flipX: cur.flipX,
    }),
  });
  const data = await r.json();
  await recomputeScoreAndCommit(raw.id, { crop: data.crop }, false);
});
$("clear-crop-btn").addEventListener("click", async () => {
  if (!state.selectedId) return;
  await recomputeScoreAndCommit(state.selectedId, { crop: null }, false);
});
$("jump-twin-btn").addEventListener("click", () => {
  const raw = state.itemMap.get(state.selectedId);
  if (raw && raw.twinId) selectItem(raw.twinId);
});
$("sync-avw-crop-btn").addEventListener("click", async () => {
  if (!state.selectedId) return;
  const cur = effectiveItem(state.itemMap.get(state.selectedId));
  const siblings = state.items.filter(x => x.kind === "avw" && x.targetDef === cur.targetDef && x.id !== cur.id);
  for (const sib of siblings) {
    await recomputeScoreAndCommit(sib.id, { crop: cur.crop ? { ...cur.crop } : null }, false);
  }
  showToast(`已将当前 Crop 同步到 ${cur.targetDef} 的其余 ${siblings.length} 个姿态组`);
});
$("filter-same-creature-btn").addEventListener("click", () => {
  if (!state.selectedId) return;
  const cur = effectiveItem(state.itemMap.get(state.selectedId));
  const term = cur.creature || cur.sourceDef.replace(".DEF", "");
  state.search = term;
  $("search-input").value = term;
  renderSidebar();
});
$("revert-btn").addEventListener("click", () => {
  if (!state.selectedId) return;
  state.edits.delete(state.selectedId);
  const item = effectiveItem(state.itemMap.get(state.selectedId));
  updatePreviewPane(item);
  updateSidebarCard(state.selectedId);
  updateStats();
  if (state.candidatesData) renderCandidates(item, state.candidatesData);
});

window.addEventListener("keydown", (e) => {
  if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === "s") {
    e.preventDefault();
    saveAll();
    return;
  }
  if (["INPUT", "SELECT", "TEXTAREA"].includes(document.activeElement?.tagName)) return;
  if (e.key === "ArrowDown" || e.key === "j") {
    e.preventDefault();
    const list = filteredItems();
    const idx = list.findIndex(x => x.id === state.selectedId);
    if (idx >= 0 && idx + 1 < list.length) selectItem(list[idx + 1].id);
  } else if (e.key === "ArrowUp" || e.key === "k") {
    e.preventDefault();
    const list = filteredItems();
    const idx = list.findIndex(x => x.id === state.selectedId);
    if (idx > 0) selectItem(list[idx - 1].id);
  } else if (e.key === " ") {
    e.preventDefault();
    $("blink-btn").click();
  } else if (e.key.toLowerCase() === "f") {
    e.preventDefault();
    $("flipx-check").click();
  }
});

loadScheme(new URLSearchParams(location.search).get("scheme") || "");
</script>
</body>
</html>
"""


def make_handler(state: ReviewerState):
	class Handler(BaseHTTPRequestHandler):
		def log_message(self, fmt: str, *args: Any) -> None:
			pass

		def _send_bytes(self, data: bytes, content_type: str, status: int = 200, cache: str = "no-cache") -> None:
			self.send_response(status)
			self.send_header("Content-Type", content_type)
			self.send_header("Content-Length", str(len(data)))
			self.send_header("Cache-Control", cache)
			self.end_headers()
			self.wfile.write(data)

		def _send_json(self, obj: Any, status: int = 200) -> None:
			raw = json.dumps(obj, ensure_ascii=False).encode("utf-8")
			self._send_bytes(raw, "application/json; charset=utf-8", status=status)

		def _read_json(self) -> dict[str, Any]:
			length = int(self.headers.get("Content-Length", "0"))
			body = self.rfile.read(length) if length > 0 else b"{}"
			return json.loads(body.decode("utf-8"))

		def do_GET(self) -> None:
			parsed = urllib.parse.urlparse(self.path)
			path = parsed.path
			qs = urllib.parse.parse_qs(parsed.query)
			get1 = lambda k, default="": (qs.get(k) or [default])[0]

			try:
				if path in ("/", "/index.html"):
					self._send_bytes(HTML_PAGE.encode("utf-8"), "text/html; charset=utf-8")
					return

				if path == "/api/items":
					scheme = get1("scheme") or state.active_scheme
					if scheme not in state.schemes:
						scheme = state.active_scheme
					items = state.load_scheme(scheme)
					self._send_json({
						"scheme": scheme,
						"schemes": state.schemes,
						"allCombatDefs": state.all_combat_defs,
						"items": items,
					})
					return

				if path == "/api/candidates":
					scheme = get1("scheme") or state.active_scheme
					item_id = get1("id")
					src_def = get1("sourceDef") or None
					fx_str = get1("flipX")
					fx_override = None if fx_str == "" else (fx_str == "1")
					res = state.evaluate_candidates(scheme, item_id, src_def, fx_override)
					self._send_json(res)
					return

				if path == "/api/frame":
					arch = get1("arch", "DATA/H3SPRITE.LOD")
					def_name = get1("def")
					grp = int(get1("grp", "0"))
					frm = int(get1("frm", "0"))
					scale = max(1, min(8, int(get1("scale", "1"))))
					trim = get1("trim", "0") == "1"
					flip_x = get1("flipX", "0") == "1"
					img = state.get_frame(arch, def_name, grp, frm)
					if img is None:
						self._send_bytes(b"", "text/plain", status=HTTPStatus.NOT_FOUND)
						return
					if flip_x:
						img = img[:, ::-1, :]
					png = rgba_to_png_bytes(img, scale=scale, trim=trim)
					self._send_bytes(png, "image/png", cache="public, max-age=3600")
					return

				if path == "/api/render":
					t_arch = get1("tArch", "DATA/H3SPRITE.LOD")
					t_def = get1("tDef")
					t_grp = int(get1("tGrp", "0"))
					t_frm = int(get1("tFrm", "0"))
					s_arch = get1("sArch", "DATA/H3SPRITE.LOD")
					s_def = get1("sDef")
					s_grp = int(get1("sGrp", "0"))
					s_frm = int(get1("sFrm", "0"))
					flip_x = get1("flipX", "0") == "1"
					scale = max(1, min(8, int(get1("scale", "1"))))
					crop = None
					if get1("cw") and get1("ch"):
						crop = {
							"x": int(get1("cx", "0")),
							"y": int(get1("cy", "0")),
							"width": int(get1("cw")),
							"height": int(get1("ch")),
						}
					t_img = state.get_frame(t_arch, t_def, t_grp, t_frm)
					s_img = state.get_frame(s_arch, s_def, s_grp, s_frm)
					if t_img is None or s_img is None:
						self._send_bytes(b"", "text/plain", status=HTTPStatus.NOT_FOUND)
						return
					rendered = render_adventure_frame(s_img, t_img, flip_x, crop)
					png = rgba_to_png_bytes(rendered, scale=scale)
					self._send_bytes(png, "image/png", cache="public, max-age=600")
					return

				self._send_json({"error": f"Not found: {path}"}, status=404)
			except Exception as exc:
				self._send_json({"error": str(exc)}, status=500)

		def do_POST(self) -> None:
			parsed = urllib.parse.urlparse(self.path)
			path = parsed.path
			try:
				body = self._read_json()
				if path == "/api/score":
					t_img = state.get_frame(
						body["targetArchive"],
						body["targetDef"],
						int(body["targetGroup"]),
						int(body["targetFrame"]),
					)
					s_img = state.get_frame(
						body["sourceArchive"],
						body["sourceDef"],
						int(body["sourceGroup"]),
						int(body["sourceFrame"]),
					)
					if t_img is None or s_img is None:
						self._send_json({"score": 0.0, "iou": 0.0, "colorSim": 0.0, "bboxSim": 0.0})
						return
					rendered = render_adventure_frame(s_img, t_img, bool(body.get("flipX")), body.get("crop"))
					self._send_json(score_match(t_img, rendered))
					return

				if path == "/api/auto-crop":
					t_img = state.get_frame(
						body["targetArchive"],
						body["targetDef"],
						int(body["targetGroup"]),
						int(body["targetFrame"]),
					)
					s_img = state.get_frame(
						body["sourceArchive"],
						body["sourceDef"],
						int(body["sourceGroup"]),
						int(body["sourceFrame"]),
					)
					crop = compute_auto_crop(s_img, t_img, bool(body.get("flipX"))) if (t_img is not None and s_img is not None) else None
					self._send_json({"crop": crop})
					return

				if path == "/api/save":
					res = state.save_changes(body.get("schemes") or [], body.get("changes") or [])
					self._send_json(res)
					return

				self._send_json({"error": f"Not found: {path}"}, status=404)
			except Exception as exc:
				self._send_json({"ok": False, "error": str(exc)}, status=500)

	return Handler


def main() -> None:
	parser = argparse.ArgumentParser(description="Interactive ADVENTURE_FRAME_MAPPINGS reviewer UI.")
	parser.add_argument("--port", type=int, default=8788, help="Local HTTP port (default: 8788)")
	parser.add_argument("--scheme", default="ImageSR-2.0-Flash", help="Initial AIHD scheme")
	parser.add_argument("--data-dir", type=Path, default=None, help="VCMI userDataPath containing Data/H3sprite.lod")
	parser.add_argument("--no-browser", action="store_true", help="Do not open browser automatically")
	args = parser.parse_args()

	user_data = args.data_dir or resolve_user_data_path()
	state = ReviewerState(user_data, args.scheme)
	server = ThreadingHTTPServer(("127.0.0.1", args.port), make_handler(state))
	url = f"http://127.0.0.1:{args.port}/"
	print(f"[reviewer] Serving at {url}", flush=True)
	if not args.no_browser:
		threading.Timer(0.4, lambda: webbrowser.open(url)).start()
	try:
		server.serve_forever()
	except KeyboardInterrupt:
		pass
	finally:
		server.server_close()


if __name__ == "__main__":
	main()

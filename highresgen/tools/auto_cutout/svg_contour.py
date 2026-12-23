"""Exact pixel-edge contour tracer + closed Douglas-Peucker SVG serializer for batch CLI."""

from __future__ import annotations

import math
from collections import deque
from typing import Iterable

import numpy as np
from PIL import Image


def _remove_small_components(binary: np.ndarray, min_pixels: int) -> np.ndarray:
    if min_pixels <= 1:
        return binary
    h, w = binary.shape
    visited = np.zeros((h, w), dtype=np.uint8)
    cleaned = np.zeros((h, w), dtype=np.uint8)
    neighbors = ((-1, -1), (0, -1), (1, -1), (-1, 0), (1, 0), (-1, 1), (0, 1), (1, 1))
    ys, xs = np.nonzero(binary)
    for sy, sx in zip(ys.tolist(), xs.tolist()):
        if visited[sy, sx]:
            continue
        comp = [(sx, sy)]
        visited[sy, sx] = 1
        idx = 0
        while idx < len(comp):
            cx, cy = comp[idx]
            idx += 1
            for dx, dy in neighbors:
                nx, ny = cx + dx, cy + dy
                if 0 <= nx < w and 0 <= ny < h and not visited[ny, nx] and binary[ny, nx]:
                    visited[ny, nx] = 1
                    comp.append((nx, ny))
        if len(comp) >= min_pixels:
            for cx, cy in comp:
                cleaned[cy, cx] = 1
    return cleaned


def _fill_small_holes(binary: np.ndarray, max_pixels: int) -> np.ndarray:
    if max_pixels <= 0:
        return binary
    h, w = binary.shape
    visited = np.zeros((h, w), dtype=np.uint8)
    out = binary.copy()
    for sy in range(h):
        for sx in range(w):
            if visited[sy, sx] or out[sy, sx]:
                continue
            comp = [(sx, sy)]
            visited[sy, sx] = 1
            touches = False
            idx = 0
            while idx < len(comp):
                cx, cy = comp[idx]
                idx += 1
                if cx == 0 or cx == w - 1 or cy == 0 or cy == h - 1:
                    touches = True
                for nx, ny in ((cx - 1, cy), (cx + 1, cy), (cx, cy - 1), (cx, cy + 1)):
                    if 0 <= nx < w and 0 <= ny < h and not visited[ny, nx] and not out[ny, nx]:
                        visited[ny, nx] = 1
                        comp.append((nx, ny))
            if not touches and len(comp) <= max_pixels:
                for cx, cy in comp:
                    out[cy, cx] = 1
    return out


def _twice_signed_area(pts: list[tuple[int, int]]) -> int:
    area = 0
    n = len(pts)
    for i in range(n):
        x0, y0 = pts[i]
        x1, y1 = pts[(i + 1) % n]
        area += x0 * y1 - x1 * y0
    return area


def _remove_collinear(pts: list[tuple[int, int]]) -> list[tuple[int, int]]:
    n = len(pts)
    if n < 3:
        return pts
    out: list[tuple[int, int]] = []
    for i in range(n):
        px, py = pts[(i - 1) % n]
        cx, cy = pts[i]
        nx, ny = pts[(i + 1) % n]
        if (cx - px) * (ny - cy) - (cy - py) * (nx - cx) != 0:
            out.append((cx, cy))
    return out


def _point_seg_dist(pt: tuple[int, int], a: tuple[int, int], b: tuple[int, int]) -> float:
    dx = b[0] - a[0]
    dy = b[1] - a[1]
    len_sq = dx * dx + dy * dy
    if len_sq <= 1e-12:
        return math.hypot(pt[0] - a[0], pt[1] - a[1])
    t = max(0.0, min(1.0, ((pt[0] - a[0]) * dx + (pt[1] - a[1]) * dy) / len_sq))
    return math.hypot(pt[0] - (a[0] + t * dx), pt[1] - (a[1] + t * dy))


def _rdp_open(pts: list[tuple[int, int]], eps: float) -> list[tuple[int, int]]:
    n = len(pts)
    if n <= 2:
        return pts
    keep = [False] * n
    keep[0] = True
    keep[-1] = True
    stack = [(0, n - 1)]
    while stack:
        first, last = stack.pop()
        max_d = -1.0
        far = first
        for i in range(first + 1, last):
            d = _point_seg_dist(pts[i], pts[first], pts[last])
            if d > max_d:
                max_d = d
                far = i
        if max_d > eps and first < far < last:
            keep[far] = True
            stack.append((first, far))
            stack.append((far, last))
    return [pts[i] for i in range(n) if keep[i]]


def _simplify_closed(ring: list[tuple[int, int]], eps: float) -> list[tuple[int, int]]:
    n = len(ring)
    if n <= 4 or eps <= 0.0:
        return ring
    stride = max(1, n // 64)
    best_d2 = -1
    a, b = 0, n // 2
    for i in range(0, n, stride):
        xi, yi = ring[i]
        for j in range(i + 1, n, stride):
            dx = xi - ring[j][0]
            dy = yi - ring[j][1]
            d2 = dx * dx + dy * dy
            if d2 > best_d2:
                best_d2 = d2
                a, b = i, j
    c1 = [ring[i] for i in range(a, b + 1)]
    c2 = ring[b:] + ring[: a + 1]
    s1 = _rdp_open(c1, eps)
    s2 = _rdp_open(c2, eps)
    merged = s1[:-1] + s2[:-1]
    if len(merged) < 3 or _twice_signed_area(merged) <= 0:
        return ring
    return merged


def _format_svg_path(poly: list[tuple[int, int]]) -> str:
    if not poly:
        return ""
    parts = [f"M{poly[0][0]} {poly[0][1]}"]
    cmd = ""
    vals: list[str] = []

    def flush() -> None:
        nonlocal cmd, vals
        if cmd:
            parts.append(f"{cmd}{' '.join(vals)}")
            cmd = ""
            vals = []

    def append(c: str, vs: Iterable[str]) -> None:
        nonlocal cmd
        if cmd and cmd != c:
            flush()
        cmd = c
        vals.extend(vs)

    px, py = poly[0]
    for x, y in poly[1:]:
        dx, dy = x - px, y - py
        if dx == 0 and dy == 0:
            continue
        if dx == 0:
            append("v", (str(dy),))
        elif dy == 0:
            append("h", (str(dx),))
        else:
            append("l", (str(dx), str(dy)))
        px, py = x, y
    flush()
    parts.append("z")
    return "".join(parts)


def mask_to_svg_contours(
    mask: Image.Image,
    threshold: int = 128,
    min_component_pixels: int = 24,
    max_filled_hole_pixels: int = 64,
    simplify_epsilon: float = 1.25,
    max_paths: int = 8,
) -> tuple[str, int, int]:
    """Convert Grayscale8 mask to Contour Editor SVG string; returns (svg, path_count, point_count)."""
    gray = np.asarray(mask.convert("L"), dtype=np.uint8)
    h, w = gray.shape
    binary = (gray >= threshold).astype(np.uint8)
    binary = _remove_small_components(binary, min_component_pixels)
    binary = _fill_small_holes(binary, max_filled_hole_pixels)
    if not np.any(binary):
        return "", 0, 0

    edges: list[list[int]] = []  # [x0, y0, x1, y1, dir, used]
    outgoing: dict[int, list[int]] = {}
    stride = w + 1

    def add_edge(x0: int, y0: int, x1: int, y1: int, d: int) -> None:
        idx = len(edges)
        edges.append([x0, y0, x1, y1, d, 0])
        outgoing.setdefault(y0 * stride + x0, []).append(idx)

    for y in range(h):
        for x in range(w):
            if not binary[y, x]:
                continue
            if y == 0 or not binary[y - 1, x]:
                add_edge(x, y, x + 1, y, 0)
            if x == w - 1 or not binary[y, x + 1]:
                add_edge(x + 1, y, x + 1, y + 1, 1)
            if y == h - 1 or not binary[y + 1, x]:
                add_edge(x + 1, y + 1, x, y + 1, 2)
            if x == 0 or not binary[y, x - 1]:
                add_edge(x, y + 1, x, y, 3)

    loops: list[tuple[int, list[tuple[int, int]]]] = []
    for start_idx in range(len(edges)):
        if edges[start_idx][5]:
            continue
        ring: list[tuple[int, int]] = []
        cur = start_idx
        while cur >= 0 and not edges[cur][5]:
            e = edges[cur]
            e[5] = 1
            ring.append((e[0], e[1]))
            cands = outgoing.get(e[3] * stride + e[2], ())
            nxt = -1
            d = e[4]
            for pref in ((d + 3) % 4, d, (d + 1) % 4, (d + 2) % 4):
                for ci in cands:
                    if not edges[ci][5] and edges[ci][4] == pref:
                        nxt = ci
                        break
                if nxt >= 0:
                    break
            cur = nxt
        ring = _remove_collinear(ring)
        if len(ring) < 3:
            continue
        area = _twice_signed_area(ring)
        if area <= 0:
            continue
        simp = _simplify_closed(ring, simplify_epsilon)
        loops.append((area, simp))

    loops.sort(key=lambda item: item[0], reverse=True)
    loops = loops[:max_paths]
    if not loops:
        return "", 0, 0

    lines = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="-1 -1 {w + 2} {h + 2}">']
    total_pts = 0
    for _, poly in loops:
        total_pts += len(poly)
        lines.append(f'  <path d="{_format_svg_path(poly)}"/>')
    lines.append("</svg>")
    lines.append("")
    return "\n".join(lines), len(loops), total_pts

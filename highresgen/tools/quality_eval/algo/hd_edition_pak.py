"""Reader for official Heroes III HD Edition sprite/bitmap PAK archives (bitmap_DXT_*.pak, sprite_DXT_*.pak).

Mirrors client/render/hdEdition/PakLoader.cpp + HdImageLoader.cpp: each archive entry holds a text metadata table
followed by zlib-compressed DDS (DXT1/DXT5) sheets; every image is a sub-rectangle of one sheet, optionally rotated.
"""

from __future__ import annotations

import io
import mmap
import struct
import zlib
from dataclasses import dataclass, field
from pathlib import Path

from PIL import Image


@dataclass
class HdImage:
    name: str
    sheet: int
    sprite_x: int
    sprite_y: int
    sheet_x: int
    sheet_y: int
    width: int
    height: int
    rotation: int
    shadow: tuple[int, int, int, int, int, int] | None  # sheet, x, y, w, h, rotation


@dataclass
class HdEntry:
    pak: Path
    name: str
    metadata_offset: int
    metadata_size: int
    sheet_sizes: list[tuple[int, int]] = field(default_factory=list)  # (compressed, full) per sheet

    def sheet_offset(self, index: int) -> int:
        return self.metadata_offset + self.metadata_size + sum(c for c, _ in self.sheet_sizes[:index])


class HdEditionPak:
    """Indexes HD Edition PAK archives of one scale and decodes images by name (DEF frame name or bitmap stem)."""

    def __init__(self, pak_paths: list[Path]) -> None:
        self.images: dict[str, tuple[HdEntry, HdImage]] = {}
        self._maps: dict[Path, tuple[object, mmap.mmap]] = {}
        self._sheet_cache: dict[tuple[str, str, int], Image.Image] = {}
        for p in pak_paths:
            self._load(Path(p))

    def _load(self, path: Path) -> None:
        fh = path.open("rb")
        mm = mmap.mmap(fh.fileno(), 0, access=mmap.ACCESS_READ)
        self._maps[path] = (fh, mm)
        magic, header = struct.unpack_from("<II", mm, 0)
        if magic != 4:
            raise RuntimeError(f"{path}: unexpected PAK magic {magic}")
        count = struct.unpack_from("<I", mm, header)[0]
        pos = header + 4
        entries: list[HdEntry] = []
        for _ in range(count):
            name = mm[pos : pos + 20].split(b"\x00", 1)[0].decode("latin1").upper()
            meta_off, meta_size, n_sheets, _, _ = struct.unpack_from("<5I", mm, pos + 20)
            pos += 40
            comp = struct.unpack_from(f"<{n_sheets}I", mm, pos)
            pos += 4 * n_sheets
            full = struct.unpack_from(f"<{n_sheets}I", mm, pos)
            pos += 4 * n_sheets
            entries.append(HdEntry(path, name, meta_off, meta_size, list(zip(comp, full))))
        for e in entries:
            text = mm[e.metadata_offset : e.metadata_offset + e.metadata_size].split(b"\x00", 1)[0].decode("latin1")
            for line in text.splitlines():
                t = line.split()
                if len(t) not in (12, 18):
                    continue
                v = [int(x) for x in t[1:]]
                img = HdImage(
                    name=t[0].upper(),
                    sheet=v[0],
                    sprite_x=v[1],
                    sprite_y=v[3],
                    sheet_x=v[5],
                    sheet_y=v[6],
                    width=v[7],
                    height=v[8],
                    rotation=v[9],
                    shadow=tuple(v[11:17]) if v[10] and len(v) >= 17 else None,  # type: ignore[arg-type]
                )
                self.images.setdefault(img.name, (e, img))

    def _sheet(self, entry: HdEntry, index: int) -> Image.Image:
        key = (str(entry.pak), entry.name, index)
        cached = self._sheet_cache.get(key)
        if cached is None:
            _, mm = self._maps[entry.pak]
            off = entry.sheet_offset(index)
            comp, _ = entry.sheet_sizes[index]
            dds = zlib.decompress(mm[off : off + comp])
            cached = Image.open(io.BytesIO(dds)).convert("RGBA")
            if len(self._sheet_cache) >= 8:
                self._sheet_cache.pop(next(iter(self._sheet_cache)))
            self._sheet_cache[key] = cached
        return cached

    def _crop(self, entry: HdEntry, sheet: int, x: int, y: int, w: int, h: int, rotation: int) -> Image.Image:
        im = self._sheet(entry, sheet).crop((x, y, x + w, y + h))
        # HdImageLoader uses CSDL_Ext::Rotate90 (clockwise) for rotated sheet rects.
        return im.transpose(Image.Transpose.ROTATE_270) if rotation else im

    def has(self, name: str) -> bool:
        return name.upper() in self.images

    def decode(self, name: str) -> tuple[Image.Image, Image.Image | None, HdImage] | None:
        """Return (image, shadow_or_None, metadata) for an image name."""
        hit = self.images.get(name.upper())
        if hit is None:
            return None
        entry, img = hit
        main = self._crop(entry, img.sheet, img.sheet_x, img.sheet_y, img.width, img.height, img.rotation)
        shadow = None
        if img.shadow:
            s_sheet, s_x, s_y, s_w, s_h, s_rot = img.shadow
            shadow = self._crop(entry, s_sheet, s_x, s_y, s_w, s_h, s_rot)
        return main, shadow, img

    def close(self) -> None:
        for fh, mm in self._maps.values():
            mm.close()
            fh.close()  # type: ignore[attr-defined]
        self._maps.clear()

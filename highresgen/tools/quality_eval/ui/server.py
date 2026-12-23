#!/usr/bin/env python3
"""Lightweight local HTTP server for the quality evaluation UI with review persistence
and optional on-the-fly asset serving directly from VCMI LODs & AIHD Mod ZIPs."""

from __future__ import annotations

import argparse
import io
import json
import os
import tempfile
import threading
from datetime import datetime, timezone
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

from ..algo.archive_loader import H3ArchiveReader, ModZipReader

WRITE_LOCK = threading.Lock()
ASSET_LOCK = threading.Lock()
MAX_BODY_BYTES = 20_000_000


class _ArchiveAssetProvider:
    """Serves PNG bytes on demand from VCMI Data/*.lod or AIHD Mod ZIP archives."""

    def __init__(self, archive_sources: dict) -> None:
        self.orig_reader = H3ArchiveReader(archive_sources["data_dir"]) if archive_sources.get("data_dir") else None
        self.mod_readers: dict[str, ModZipReader] = {}
        for name, mod_dir in (archive_sources.get("mods") or {}).items():
            self.mod_readers[name] = ModZipReader(mod_dir)

    def get_png_bytes(self, src: str, key: str) -> bytes | None:
        with ASSET_LOCK:
            if src == "orig":
                if self.orig_reader is None:
                    return None
                im = self.orig_reader.decode_key(key)
                if im is None:
                    return None
                buf = io.BytesIO()
                im.save(buf, format="PNG")
                return buf.getvalue()
            reader = self.mod_readers.get(src)
            if reader is None:
                return None
            return reader.read_bytes(key)


def _make_handler(root_dir: Path):
    review_path = root_dir / "review_decisions.json"
    asset_provider: _ArchiveAssetProvider | None = None
    eval_json_path = root_dir / "eval_data.json"
    if eval_json_path.is_file():
        meta = json.loads(eval_json_path.read_text(encoding="utf-8"))
        if isinstance(meta.get("archive_sources"), dict):
            asset_provider = _ArchiveAssetProvider(meta["archive_sources"])

    class EvalUiHandler(SimpleHTTPRequestHandler):
        def __init__(self, *args, **kwargs):
            super().__init__(*args, directory=str(root_dir), **kwargs)

        def log_message(self, format: str, *args) -> None:
            # Keep console quiet during rapid image scrolling.
            pass

        def end_headers(self) -> None:
            if not self.path.startswith("/api/asset"):
                self.send_header("Cache-Control", "no-store")
            super().end_headers()

        def _send_json(self, status: int, payload: dict) -> None:
            data = json.dumps(payload, ensure_ascii=False, indent=2).encode("utf-8")
            self.send_response(status)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

        def do_GET(self) -> None:
            parsed = urlsplit(self.path)
            if parsed.path == "/api/reviews":
                if review_path.is_file():
                    payload = json.loads(review_path.read_text(encoding="utf-8"))
                else:
                    payload = {"updated_at": None, "reviews": {}}
                self._send_json(200, payload)
                return

            if parsed.path == "/api/asset" and asset_provider is not None:
                qs = parse_qs(parsed.query)
                src = (qs.get("src") or [""])[0]
                key = (qs.get("key") or [""])[0]
                png = asset_provider.get_png_bytes(src, key)
                if png is None:
                    self.send_error(404, f"Asset not found: src={src} key={key}")
                    return
                self.send_response(200)
                self.send_header("Content-Type", "image/png")
                self.send_header("Cache-Control", "public, max-age=3600")
                self.send_header("Content-Length", str(len(png)))
                self.end_headers()
                self.wfile.write(png)
                return

            super().do_GET()

        def do_POST(self) -> None:
            path = urlsplit(self.path).path
            if path != "/api/reviews":
                self._send_json(404, {"error": "not found"})
                return
            length = int(self.headers.get("Content-Length", "0"))
            if length <= 0 or length > MAX_BODY_BYTES:
                self._send_json(400, {"error": "invalid content length"})
                return
            body = self.rfile.read(length)
            payload = json.loads(body.decode("utf-8"))
            payload["updated_at"] = datetime.now(timezone.utc).isoformat()
            with WRITE_LOCK:
                fd, tmp = tempfile.mkstemp(dir=str(root_dir), prefix=".review_", suffix=".tmp")
                try:
                    with os.fdopen(fd, "w", encoding="utf-8") as fh:
                        json.dump(payload, fh, ensure_ascii=False, indent=2)
                    os.replace(tmp, review_path)
                except Exception:
                    if os.path.exists(tmp):
                        os.unlink(tmp)
                    raise
            self._send_json(200, {"ok": True, "updated_at": payload["updated_at"]})

    return EvalUiHandler


def main() -> None:
    parser = argparse.ArgumentParser(description="Serve a quality evaluation report UI with persistent reviews.")
    parser.add_argument("--dir", required=True, help="Report output directory containing index.html and eval_data.js")
    parser.add_argument("--bind", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8790)
    args = parser.parse_args()

    root = Path(args.dir).resolve()
    if not (root / "index.html").is_file():
        raise FileNotFoundError(f"index.html not found in {root}")

    server = ThreadingHTTPServer((args.bind, args.port), _make_handler(root))
    print(f"Serving quality evaluation workbench at http://{args.bind}:{args.port}/index.html", flush=True)
    server.serve_forever()


if __name__ == "__main__":
    main()

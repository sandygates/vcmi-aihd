"""Layer 3b: OpenAI-compatible Vision-Language Model (VLM) semantic auditor.

Supports both managed local llama.cpp VLM servers (auto-started on demand and
stopped on exit so 0 MB VRAM stays occupied) and external OpenAI-compatible
local/cloud vision endpoints.
"""

from __future__ import annotations

import base64
import io
import json
import os
import re
import subprocess
import time
import urllib.error
import urllib.request
from dataclasses import dataclass, field
from difflib import SequenceMatcher
from pathlib import Path
from typing import Any

import cv2
import numpy as np
from PIL import Image, ImageDraw, ImageFont

DEFAULT_LOCAL_VLM_CONFIG = Path(r"D:\AI\local-vlm\vlm_config.json")


@dataclass
class VlmConfig:
    base_url: str = ""
    model: str = ""
    api_key: str = ""
    timeout_sec: int = 120
    temperature: float = 0.0
    # Optional managed local llama-server parameters
    server_exe: str = ""
    model_path: str = ""
    mmproj_path: str = ""
    host: str = "127.0.0.1"
    port: int = 8795
    n_gpu_layers: int = 99
    ctx_size: int = 6144
    extra_args: list[str] = field(default_factory=list)

    @property
    def is_configured(self) -> bool:
        return bool(self.base_url and self.model)

    @property
    def can_auto_start(self) -> bool:
        return bool(
            self.server_exe
            and self.model_path
            and self.mmproj_path
            and Path(self.server_exe).is_file()
            and Path(self.model_path).is_file()
            and Path(self.mmproj_path).is_file()
        )


def resolve_default_vlm_config(config_path: Path | str | None = None) -> VlmConfig | None:
    """Resolve VLM configuration from environment variables or local vlm_config.json."""
    env_url = os.environ.get("VLM_BASE_URL", "").strip()
    env_model = os.environ.get("VLM_MODEL", "").strip()
    if env_url and env_model:
        return VlmConfig(
            base_url=env_url,
            model=env_model,
            api_key=os.environ.get("VLM_API_KEY") or os.environ.get("OPENAI_API_KEY") or "",
        )

    candidates: list[Path] = []
    if config_path:
        candidates.append(Path(config_path))
    env_cfg = os.environ.get("VCMI_LOCAL_VLM_CONFIG", "").strip()
    if env_cfg:
        candidates.append(Path(env_cfg))
    candidates.append(DEFAULT_LOCAL_VLM_CONFIG)

    for path in candidates:
        if not path.is_file():
            continue
        data = json.loads(path.read_text(encoding="utf-8"))
        cfg = VlmConfig(
            base_url=data.get("base_url", f"http://{data.get('host', '127.0.0.1')}:{data.get('port', 8795)}/v1"),
            model=data.get("model", "local-vlm"),
            api_key=data.get("api_key", ""),
            server_exe=data.get("server_exe", ""),
            model_path=data.get("model_path", ""),
            mmproj_path=data.get("mmproj_path", ""),
            host=data.get("host", "127.0.0.1"),
            port=int(data.get("port", 8795)),
            n_gpu_layers=int(data.get("n_gpu_layers", 99)),
            ctx_size=int(data.get("ctx_size", 6144)),
            extra_args=list(data.get("extra_args") or []),
        )
        if cfg.can_auto_start or _probe_server_ready(cfg.base_url, timeout=1.5):
            return cfg
    return None


def _health_url_for(base_url: str) -> str:
    clean = base_url.rstrip("/")
    if clean.endswith("/v1"):
        return clean[:-3] + "/health"
    return clean + "/health"


def _probe_server_ready(base_url: str, timeout: float = 2.0) -> bool:
    for url in (_health_url_for(base_url), base_url.rstrip("/") + "/models"):
        try:
            with urllib.request.urlopen(url, timeout=timeout) as resp:
                if resp.status == 200:
                    return True
        except Exception:
            continue
    return False


class ManagedLocalVlmServer:
    """Context manager that launches llama-server on demand and stops it on exit to free VRAM."""

    def __init__(self, config: VlmConfig, startup_timeout_sec: int = 120, log_path: Path | None = None) -> None:
        self.config = config
        self.startup_timeout_sec = startup_timeout_sec
        self.log_path = log_path
        self._proc: subprocess.Popen[bytes] | None = None
        self._log_fh = None

    def __enter__(self) -> "ManagedLocalVlmServer":
        if _probe_server_ready(self.config.base_url, timeout=2.0):
            return self
        if not self.config.can_auto_start:
            return self

        cmd = [
            self.config.server_exe,
            "-m",
            self.config.model_path,
            "--mmproj",
            self.config.mmproj_path,
            "--host",
            self.config.host,
            "--port",
            str(self.config.port),
            "-ngl",
            str(self.config.n_gpu_layers),
            "-c",
            str(self.config.ctx_size),
            "--alias",
            self.config.model,
            *self.config.extra_args,
        ]
        if self.log_path is not None:
            self.log_path.parent.mkdir(parents=True, exist_ok=True)
            self._log_fh = self.log_path.open("wb")
            stdout_dst = self._log_fh
            stderr_dst = subprocess.STDOUT
        else:
            stdout_dst = subprocess.DEVNULL
            stderr_dst = subprocess.DEVNULL

        creationflags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
        self._proc = subprocess.Popen(
            cmd,
            stdout=stdout_dst,
            stderr=stderr_dst,
            creationflags=creationflags,
        )

        deadline = time.monotonic() + self.startup_timeout_sec
        while time.monotonic() < deadline:
            if self._proc.poll() is not None:
                code = self._proc.returncode
                self._cleanup()
                raise RuntimeError(f"Local llama-server exited prematurely with code {code}")
            if _probe_server_ready(self.config.base_url, timeout=2.0):
                return self
            time.sleep(1.0)

        self._cleanup()
        raise RuntimeError(f"Timed out waiting for local llama-server at {self.config.base_url}")

    def _cleanup(self) -> None:
        if self._proc is not None:
            try:
                self._proc.terminate()
                self._proc.wait(timeout=10)
            except Exception:
                try:
                    self._proc.kill()
                except Exception:
                    pass
            self._proc = None
        if self._log_fh is not None:
            try:
                self._log_fh.close()
            except Exception:
                pass
            self._log_fh = None

    def __exit__(self, exc_type, exc_val, exc_tb) -> None:
        self._cleanup()


def _checker(size: tuple[int, int], tile: int = 10) -> Image.Image:
    im = Image.new("RGBA", size, (46, 51, 59, 255))
    draw = ImageDraw.Draw(im)
    for y in range(0, size[1], tile):
        for x in range(0, size[0], tile):
            if ((x // tile) + (y // tile)) % 2 == 0:
                draw.rectangle((x, y, min(size[0] - 1, x + tile - 1), min(size[1] - 1, y + tile - 1)), fill=(62, 68, 78, 255))
    return im


def _fit_panel(im: Image.Image, box_size: tuple[int, int], nearest: bool = False) -> Image.Image:
    rgba = im.convert("RGBA")
    bw, bh = box_size
    scale = min(bw / max(1, rgba.width), bh / max(1, rgba.height))
    nw = max(1, int(round(rgba.width * scale)))
    nh = max(1, int(round(rgba.height * scale)))
    res = rgba.resize((nw, nh), Image.Resampling.NEAREST if nearest else Image.Resampling.LANCZOS)
    canvas = _checker(box_size)
    canvas.alpha_composite(res, ((bw - nw) // 2, (bh - nh) // 2))
    return canvas.convert("RGB")


def _find_disagreement_hotspot_roi(
    orig_im: Image.Image,
    candidates: list[tuple[str, Image.Image]],
) -> dict[str, float] | None:
    """Locate the highest inter-candidate local disagreement/overshoot crop for zoomed VLM inspection."""
    if len(candidates) < 2:
        return None
    w, h = candidates[0][1].size
    if max(w, h) < 360:
        return None
    try:
        orig_rgba = np.asarray(orig_im.convert("RGBA"), dtype=np.float32)
        orig_up = cv2.resize(orig_rgba, (w, h), interpolation=cv2.INTER_CUBIC)
        orig_luma = 0.2126 * orig_up[:, :, 0] + 0.7152 * orig_up[:, :, 1] + 0.0722 * orig_up[:, :, 2]
        k5 = np.ones((5, 5), dtype=np.uint8)
        lmax, lmin = cv2.dilate(orig_luma, k5), cv2.erode(orig_luma, k5)

        lumas: list[np.ndarray] = []
        overs: list[np.ndarray] = []
        for _, im in candidates:
            arr = np.asarray(im.convert("RGBA"), dtype=np.float32)
            if arr.shape[1] != w or arr.shape[0] != h:
                arr = cv2.resize(arr, (w, h), interpolation=cv2.INTER_AREA)
            lu = 0.2126 * arr[:, :, 0] + 0.7152 * arr[:, :, 1] + 0.0722 * arr[:, :, 2]
            lumas.append(lu)
            ov = np.maximum(0.0, lu - lmax - 5.0) + np.maximum(0.0, lmin - lu - 5.0)
            overs.append(ov)

        stack_l = np.stack(lumas, axis=0)
        stack_o = np.stack(overs, axis=0)
        spread_l = np.max(stack_l, axis=0) - np.min(stack_l, axis=0)
        spread_o = np.max(stack_o, axis=0) - np.min(stack_o, axis=0)
        heat = cv2.GaussianBlur(spread_l * 0.5 + spread_o * 1.4, (0, 0), 16.0)
        alpha_mask = (orig_up[:, :, 3] > 64).astype(np.float32)
        heat *= alpha_mask

        win = max(128, int(min(w, h) * 0.42))
        win = min(win, w, h)
        step = max(16, win // 8)
        best_val = -1.0
        best_xy = (0, 0)
        for y in range(0, max(1, h - win + 1), step):
            for x in range(0, max(1, w - win + 1), step):
                v = float(np.mean(heat[y : y + win, x : x + win]))
                if v > best_val:
                    best_val = v
                    best_xy = (x, y)
        if best_val <= 1.0:
            return None
        bx, by = best_xy
        return {
            "x": bx / max(1.0, float(w)),
            "y": by / max(1.0, float(h)),
            "w": win / max(1.0, float(w)),
            "h": win / max(1.0, float(h)),
        }
    except Exception:
        return None


def build_vlm_audit_sheet(
    orig_im: Image.Image,
    candidates: list[tuple[str, Image.Image]],
    title: str,
    face_roi: dict[str, Any] | None = None,
) -> Image.Image:
    """Compose a labeled multi-column audit sheet (Original 4x Nearest + Candidates + Face/Hotspot Zoom)."""
    cols = 1 + len(candidates)
    cell_w, cell_h = 360, 360
    header_h = 40
    label_h = 24
    zoom_roi = face_roi
    zoom_tag = "Face ROI Zoom"
    if zoom_roi is None:
        zoom_roi = _find_disagreement_hotspot_roi(orig_im, candidates)
        zoom_tag = "Detail Hotspot Zoom"
    has_zoom_row = zoom_roi is not None
    rows = 2 if has_zoom_row else 1
    margin = 10
    total_w = margin * (cols + 1) + cols * cell_w
    total_h = header_h + rows * (label_h + cell_h + margin) + margin

    sheet = Image.new("RGB", (total_w, total_h), (22, 25, 31))
    draw = ImageDraw.Draw(sheet)
    font = ImageFont.load_default()
    draw.text((margin, 12), f"VLM Quality Audit: {title}", fill=(240, 244, 248), font=font)

    panels: list[tuple[str, Image.Image, bool]] = [("ORIGINAL (Nearest)", orig_im, True)]
    for name, im in candidates:
        panels.append((name, im, False))

    for idx, (label, im, is_orig) in enumerate(panels):
        x0 = margin + idx * (cell_w + margin)
        y0 = header_h
        draw.text((x0, y0 + 4), label, fill=(230, 236, 245), font=font)
        tile = _fit_panel(im, (cell_w, cell_h), nearest=is_orig)
        sheet.paste(tile, (x0, y0 + label_h))

        if has_zoom_row and zoom_roi:
            y1 = header_h + label_h + cell_h + margin
            draw.text((x0, y1 + 4), f"{label} [{zoom_tag}]", fill=(255, 205, 112), font=font)
            w, h = im.size
            cx0 = max(0, int(round(zoom_roi["x"] * w)))
            cy0 = max(0, int(round(zoom_roi["y"] * h)))
            cx1 = max(cx0 + 1, min(w, int(round((zoom_roi["x"] + zoom_roi["w"]) * w))))
            cy1 = max(cy0 + 1, min(h, int(round((zoom_roi["y"] + zoom_roi["h"]) * h))))
            crop = im.crop((cx0, cy0, cx1, cy1))
            zoom_tile = _fit_panel(crop, (cell_w, cell_h), nearest=is_orig)
            sheet.paste(zoom_tile, (x0, y1 + label_h))

    return sheet


def _encode_png_data_url(im: Image.Image) -> str:
    buf = io.BytesIO()
    im.save(buf, format="PNG", optimize=True)
    b64 = base64.b64encode(buf.getvalue()).decode("ascii")
    return f"data:image/png;base64,{b64}"


def _extract_json(text: str) -> dict[str, Any]:
    text = text.strip()
    # Strip optional <think>...</think> tags if a reasoning model emits them.
    text = re.sub(r"<think>.*?</think>", "", text, flags=re.DOTALL).strip()
    fence = re.search(r"```(?:json)?\s*(\{.*?\})\s*```", text, re.DOTALL)
    if fence:
        text = fence.group(1)
    else:
        start = text.find("{")
        end = text.rfind("}")
        if start != -1 and end != -1 and end > start:
            text = text[start : end + 1]
    return json.loads(text)


def _normalize_vlm_result(parsed: dict[str, Any], candidate_names: list[str]) -> dict[str, Any]:
    """Repair minor VLM typos in candidate names (e.g. 'Seedr2-3B' or 'ImageSR-2-<flash>')."""
    if not isinstance(parsed, dict):
        return {}

    def _clean(s: str) -> str:
        return re.sub(r"[^a-z0-9]", "", s.lower())

    def _match_name(raw_key: str) -> str | None:
        if raw_key in candidate_names:
            return raw_key
        ck = _clean(raw_key)
        if not ck:
            return None
        for cn in candidate_names:
            if _clean(cn) == ck:
                return cn
        best_cn = None
        best_ratio = 0.0
        for cn in candidate_names:
            ratio = SequenceMatcher(None, ck, _clean(cn)).ratio()
            if ratio > best_ratio:
                best_ratio = ratio
                best_cn = cn
        return best_cn if best_ratio >= 0.65 else None

    raw_cands = parsed.get("candidates")
    if isinstance(raw_cands, dict):
        norm_cands: dict[str, Any] = {}
        for k, v in raw_cands.items():
            matched = _match_name(str(k))
            if matched and matched not in norm_cands:
                norm_cands[matched] = v
        parsed["candidates"] = norm_cands

    win = parsed.get("winner")
    if isinstance(win, str) and win not in ("tie", "none_acceptable"):
        matched_win = _match_name(win)
        if matched_win:
            parsed["winner"] = matched_win

    return parsed


SYSTEM_PROMPT_MULTI = (
    "你是资深游戏美术质检专家，专门对比《英雄无敌3》像素素材经不同 AI 模型 4x 高清化后的画质优劣。"
    "请严格按视觉事实横向对比候选方案，拉开差距打分（0~100）。"
    "人眼对【人脸/五官】与【文字/字符条带】极其敏感，一旦出现极度违和，请给予最高权重严厉扣分："
    "1) 人脸/五官畸变或怪脸幻觉（face_anomaly）：包括肖像五官错位/融化，以及在乱石、树木、盔甲上意外长出诡异人脸/眼睛；"
    "2) 伪文字/乱码/文字条带幻觉（text_hallucination）：包括把乱石、裂纹、树叶、墙砖、云彩等非文字区域脑补成类似文字、阿拉伯文/拉丁字母/汉字笔画、书法条带或符文乱码，或把原有文字画成扭曲乱码；"
    "3) 材质语义错乱（material_hallucination，如羽毛变皮肤、建筑窗格融化）、涂抹糊化、过锐颗粒噪点、透明边缘黑边。"
    "只输出合法 JSON，不要输出多余说明。"
)

SYSTEM_PROMPT_MAPPING = (
    "你是资深游戏美术质检专家，专门评估《英雄无敌3》低清素材【原图直出高清】与【用更清晰源图映射替换后高清】的效果优劣。"
    "请严格按视觉事实打分（0~100），重点检查：1) 映射后是否保持原角色身份、朝向、姿态与画风协调；"
    "2) 映射后五官与装备细节是否比原图直出更清晰自然；"
    "3) 人眼极敏感红线：是否存在人脸/五官畸变（face_anomaly）或伪文字/乱码/文字条带幻觉（text_hallucination），以及材质错乱、黑边或错位。"
    "只输出合法 JSON，不要输出多余说明。"
)


def _build_user_prompt(
    title: str,
    category: str,
    candidate_names: list[str],
    eval_mode: str,
) -> str:
    mode_desc = (
        "这是一次【映射替换对比】（对比原图直出高清 vs 更清晰源图映射替换后的高清），请重点判断映射是否带来真实清晰度跃升且不穿帮。"
        if eval_mode == "mapping"
        else "这是一次【多模型 X4 高清横评】，请横向对比各候选模型相对左一原图的真实细节提升与视觉缺陷，不要给所有模型打相同分数。"
    )
    cand_template = ",\n".join(
        f'    "{name}": {{"face_anomaly": <0-3>, "text_hallucination": <0-3>, "material_hallucination": <0-3>, "mapping_mismatch": <0-3>, "artifact_severity": <0-3>, "visual_score": <0-100>, "pros": ["<具体提升点>"], "cons": ["<具体缺陷点>"]}}'
        for name in candidate_names
    )
    return (
        f"素材名称：{title}\n"
        f"素材类别：{category}\n"
        f"{mode_desc}\n"
        f"图中从左到右分别是 ORIGINAL 以及候选方案：{', '.join(candidate_names)}。\n"
        "严重度定义：0=无问题，1=轻微可疑/局部违和（大幅扣分），2=明显违和（如清晰可见的怪脸/五官变形，或把岩石/纹饰画成文字条带/伪字符，触发强红线否决），3=严重不可接受。\n"
        "特别提醒：请逐一仔细检查所有岩石、建筑、地面、阴影和边缘，若某方案把乱石/纹理画成类似字母、书法笔画或文字条带，必须将 text_hallucination 标为 2 或 3，并大幅压低 visual_score！\n"
        "严格按照下面 JSON 结构返回真实数值（不要保留尖括号占位符，不要修改候选键名，不要输出额外文本）：\n"
        "{\n"
        '  "winner": "<最优候选名称或 tie>",\n'
        '  "summary": "<一句话总结主要胜负差异（中文）>",\n'
        '  "candidates": {\n'
        f"{cand_template}\n"
        "  }\n"
        "}"
    )


class VlmJudge:
    """Client for OpenAI-compatible vision chat completions."""

    def __init__(self, config: VlmConfig) -> None:
        self.config = config

    def audit(
        self,
        orig_im: Image.Image,
        candidates: list[tuple[str, Image.Image]],
        title: str,
        category: str,
        eval_mode: str = "multi-model",
        face_roi: dict[str, Any] | None = None,
        save_sheet_path: Path | None = None,
    ) -> dict[str, Any]:
        if not self.config.is_configured:
            raise RuntimeError("VLM judge is not configured (missing base_url or model)")

        sheet = build_vlm_audit_sheet(orig_im, candidates, title=title, face_roi=face_roi)
        if save_sheet_path is not None:
            save_sheet_path.parent.mkdir(parents=True, exist_ok=True)
            sheet.save(save_sheet_path)
        data_url = _encode_png_data_url(sheet)
        names = [name for name, _ in candidates]
        prompt = _build_user_prompt(title, category, names, eval_mode)

        sys_prompt = SYSTEM_PROMPT_MAPPING if eval_mode == "mapping" else SYSTEM_PROMPT_MULTI
        endpoint = self.config.base_url.rstrip("/") + "/chat/completions"
        payload = {
            "model": self.config.model,
            "temperature": self.config.temperature,
            "max_tokens": 900,
            "messages": [
                {"role": "system", "content": sys_prompt},
                {
                    "role": "user",
                    "content": [
                        {"type": "text", "text": prompt},
                        {"type": "image_url", "image_url": {"url": data_url}},
                    ],
                },
            ],
        }
        headers = {"Content-Type": "application/json"}
        api_key = self.config.api_key or os.environ.get("VLM_API_KEY") or os.environ.get("OPENAI_API_KEY") or ""
        if api_key:
            headers["Authorization"] = f"Bearer {api_key}"

        req = urllib.request.Request(
            endpoint,
            data=json.dumps(payload).encode("utf-8"),
            headers=headers,
            method="POST",
        )
        try:
            with urllib.request.urlopen(req, timeout=self.config.timeout_sec) as resp:
                raw = json.loads(resp.read().decode("utf-8"))
        except urllib.error.URLError as exc:
            raise RuntimeError(f"VLM request failed ({endpoint}): {exc}") from exc

        content = raw["choices"][0]["message"]["content"]
        if isinstance(content, list):
            content = "\n".join(part.get("text", "") for part in content if isinstance(part, dict))
        parsed = _normalize_vlm_result(_extract_json(str(content)), names)
        parsed["model"] = self.config.model
        return parsed

"""Runtime loaders for BiRefNet (ONNX), SAM 2.1 (PyTorch CUDA), and Qwen3-VL-8B (HTTP)."""

from __future__ import annotations

import base64
import importlib.util
import io
import json
import os
import re
import sys
import urllib.error
import urllib.request
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image

REPO_ROOT = Path(__file__).resolve().parents[3]


def _load_vlm_judge_module():
    vlm_judge_path = REPO_ROOT / "highresgen" / "tools" / "quality_eval" / "algo" / "vlm_judge.py"
    spec = importlib.util.spec_from_file_location("_vcmi_vlm_judge", vlm_judge_path)
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


_vlm_judge = _load_vlm_judge_module()
ManagedLocalVlmServer = _vlm_judge.ManagedLocalVlmServer
VlmConfig = _vlm_judge.VlmConfig
resolve_default_vlm_config = _vlm_judge.resolve_default_vlm_config
DEFAULT_MATTING_MODEL_DIRS = (
    Path(os.environ["VCMI_HD_MATTING_MODELS_DIR"])
    if os.environ.get("VCMI_HD_MATTING_MODELS_DIR")
    else None,
    REPO_ROOT / "build" / "ai-matting-models",
    Path(r"D:\DEV\src\vcmi\build\ai-matting-models"),
)
EXTRA_ORT_SITE_PACKAGES = (
    Path(r"D:\AI\matting-rembg\.venv\Lib\site-packages"),
)


def _ensure_onnxruntime():
    try:
        import onnxruntime as ort  # type: ignore

        return ort
    except ImportError:
        for site_dir in EXTRA_ORT_SITE_PACKAGES:
            if site_dir.is_dir() and str(site_dir) not in sys.path:
                sys.path.append(str(site_dir))
        import onnxruntime as ort  # type: ignore

        return ort


def find_matting_model(relative_candidates: tuple[str, ...], build_root: Path | None = None) -> Path | None:
    roots: list[Path] = []
    if build_root is not None:
        roots.append(build_root / "ai-matting-models")
    for candidate_root in DEFAULT_MATTING_MODEL_DIRS:
        if candidate_root is not None and candidate_root not in roots:
            roots.append(candidate_root)
    for root in roots:
        if not root.is_dir():
            continue
        for rel in relative_candidates:
            p = root / rel
            if p.exists():
                return p.resolve()
    return None


def find_birefnet_model(variant: str, build_root: Path | None = None) -> Path | None:
    if variant == "portrait":
        return find_matting_model(
            (
                "birefnet-portrait/birefnet-portrait-fp16.onnx",
                "birefnet-portrait/birefnet-portrait.onnx",
                "birefnet-portrait-fp16.onnx",
            ),
            build_root=build_root,
        )
    if variant == "general":
        return find_matting_model(
            (
                "birefnet-general/birefnet-general-fp16.onnx",
                "birefnet-general/birefnet-general.onnx",
                "birefnet-general-fp16.onnx",
                "birefnet-general-lite/birefnet-general-lite.onnx",
            ),
            build_root=build_root,
        )
    return None


def find_sam2_model_dir(build_root: Path | None = None) -> Path | None:
    found = find_matting_model(
        (
            "sam2.1-hiera-small/model.safetensors",
            "sam2.1-hiera-base-plus/model.safetensors",
            "sam2.1-hiera-tiny/model.safetensors",
        ),
        build_root=build_root,
    )
    return found.parent if found is not None else None


class BiRefNetRunner:
    """Single-active-session ONNX Runtime BiRefNet runner with bounded memory."""

    MEAN = np.array([0.485, 0.456, 0.406], dtype=np.float32).reshape(3, 1, 1)
    STD = np.array([0.229, 0.224, 0.225], dtype=np.float32).reshape(3, 1, 1)

    def __init__(self, build_root: Path | None = None) -> None:
        self.build_root = build_root
        self._active_path: Path | None = None
        self._session = None
        self._input_name: str = ""
        self._input_hw: tuple[int, int] = (1024, 1024)

    def _get_session(self, model_path: Path):
        resolved = model_path.resolve()
        if self._session is not None and self._active_path == resolved:
            return self._session
        self._session = None
        self._active_path = None

        ort = _ensure_onnxruntime()
        so = ort.SessionOptions()
        so.graph_optimization_level = ort.GraphOptimizationLevel.ORT_ENABLE_BASIC
        so.enable_cpu_mem_arena = False
        so.enable_mem_pattern = False
        so.intra_op_num_threads = max(4, min(10, (os.cpu_count() or 8) // 2))
        so.inter_op_num_threads = 1
        so.log_severity_level = 3

        sess = ort.InferenceSession(str(resolved), sess_options=so, providers=["CPUExecutionProvider"])
        inp = sess.get_inputs()[0]
        self._input_name = inp.name
        shape = inp.shape
        if len(shape) == 4 and isinstance(shape[2], int) and isinstance(shape[3], int):
            self._input_hw = (shape[2], shape[3])
        else:
            self._input_hw = (1024, 1024)
        self._session = sess
        self._active_path = resolved
        return sess

    def predict(self, image: Image.Image, variant: str) -> Image.Image | None:
        model_path = find_birefnet_model(variant, self.build_root)
        if model_path is None:
            return None
        sess = self._get_session(model_path)
        rgb = image.convert("RGB")
        h, w = self._input_hw
        resized = rgb.resize((w, h), Image.Resampling.BILINEAR)
        arr = np.asarray(resized, dtype=np.float32) / 255.0
        chw = np.transpose(arr, (2, 0, 1))
        norm = (chw - self.MEAN) / self.STD
        tensor = np.expand_dims(norm, axis=0).astype(np.float32)

        logits = sess.run(None, {self._input_name: tensor})[0]
        logits = np.squeeze(logits).astype(np.float32)
        logits = np.where(np.isfinite(logits), logits, -60.0)
        logits = np.clip(logits, -60.0, 60.0)
        probs = 1.0 / (1.0 + np.exp(-logits))
        p_min = float(probs.min())
        p_max = float(probs.max())
        if p_max - p_min > 1e-6:
            probs = (probs - p_min) / (p_max - p_min)
        mask_u8 = np.clip(np.rint(probs * 255.0), 0, 255).astype(np.uint8)
        mask_im = Image.fromarray(mask_u8, mode="L")
        if mask_im.size != rgb.size:
            mask_im = mask_im.resize(rgb.size, Image.Resampling.LANCZOS)
        return mask_im

    def release(self) -> None:
        self._session = None
        self._active_path = None


class Sam2Runner:
    """HuggingFace Transformers SAM 2.1 prompted segmenter (CUDA FP16, ~253 MB VRAM)."""

    def __init__(self, build_root: Path | None = None) -> None:
        self.build_root = build_root
        self._model = None
        self._processor = None
        self._device: str = "cpu"
        self._model_dir: Path | None = None

    @property
    def device(self) -> str:
        return self._device

    def _ensure_loaded(self) -> None:
        if self._model is not None:
            return
        model_dir = find_sam2_model_dir(self.build_root)
        if model_dir is None:
            raise FileNotFoundError(
                "SAM 2.1 model was not found under build/ai-matting-models/sam2.1-hiera-small/"
            )
        import torch  # type: ignore
        from transformers import Sam2Model, Sam2Processor  # type: ignore

        # Keep 8 GB VRAM exclusively for local Qwen3-VL-8B (~6 GB) so WDDM never spills to shared RAM;
        # SAM 2.1 Hiera-Small runs in ~1.4s on 8-thread CPU (opt-in CUDA via VCMI_HD_SAM2_DEVICE=cuda).
        req_dev = os.environ.get("VCMI_HD_SAM2_DEVICE", "cpu").strip().lower()
        if req_dev == "cuda" and torch.cuda.is_available():
            self._device = "cuda"
            dtype = torch.float16
        else:
            self._device = "cpu"
            dtype = torch.float32
            torch.set_num_threads(max(4, min(10, (os.cpu_count() or 8) // 2)))
        self._processor = Sam2Processor.from_pretrained(str(model_dir))
        self._model = Sam2Model.from_pretrained(str(model_dir), dtype=dtype).to(self._device).eval()
        self._model_dir = model_dir

    def predict(
        self,
        image: Image.Image,
        bbox: list[float] | None = None,
        positive_points: list[list[float]] | None = None,
        negative_points: list[list[float]] | None = None,
        prefer_whole_object: bool = True,
    ) -> tuple[Image.Image, float]:
        self._ensure_loaded()
        import torch  # type: ignore

        rgb = image.convert("RGB")
        kwargs: dict[str, Any] = {"images": rgb, "return_tensors": "pt"}
        if bbox is not None and len(bbox) == 4:
            x1, y1, x2, y2 = [float(v) for v in bbox]
            if x2 > x1 + 2 and y2 > y1 + 2:
                kwargs["input_boxes"] = [[[x1, y1, x2, y2]]]

        pts: list[list[float]] = []
        lbls: list[int] = []
        for p in positive_points or []:
            if len(p) >= 2:
                pts.append([float(p[0]), float(p[1])])
                lbls.append(1)
        for p in negative_points or []:
            if len(p) >= 2:
                pts.append([float(p[0]), float(p[1])])
                lbls.append(0)
        if pts:
            kwargs["input_points"] = [[pts]]
            kwargs["input_labels"] = [[lbls]]

        inputs = self._processor(**kwargs).to(self._device)
        with torch.no_grad():
            outputs = self._model(**inputs, multimask_output=True)

        masks = self._processor.post_process_masks(
            outputs.pred_masks.cpu(),
            inputs["original_sizes"],
        )[0]
        scores = outputs.iou_scores.cpu().numpy()[0, 0]
        if prefer_whole_object and len(scores) >= 3:
            # SAM 2.1 multimask outputs [sub-part, part, whole-object]; avoid picking a tiny face/helmet
            # sub-mask when a larger whole-object mask has comparable predicted IoU.
            max_score = float(np.max(scores))
            best_idx = int(np.argmax(scores))
            best_area = -1
            for cand_idx in range(len(scores)):
                if float(scores[cand_idx]) < max_score - 0.14:
                    continue
                cand_bin = masks[0, cand_idx].numpy() > 0.5
                area = int(cand_bin.sum())
                cov = area / max(1, cand_bin.size)
                if cov <= 0.94 and area > best_area:
                    best_area = area
                    best_idx = cand_idx
        else:
            best_idx = int(np.argmax(scores))
        best_score = float(scores[best_idx])
        binary = (masks[0, best_idx].numpy() > 0.5).astype(np.uint8) * 255
        return Image.fromarray(binary, mode="L"), best_score

    def release(self) -> None:
        self._model = None
        self._processor = None
        try:
            import torch  # type: ignore

            if torch.cuda.is_available():
                torch.cuda.empty_cache()
        except Exception:
            pass


def _extract_json_object(text: str) -> dict[str, Any]:
    cleaned = text.strip()
    # Strip Qwen3 thinking blocks if any
    cleaned = re.sub(r"<think>.*?</think>", "", cleaned, flags=re.S).strip()
    fence = re.search(r"```(?:json)?\s*(\{.*?\})\s*```", cleaned, flags=re.S)
    if fence:
        cleaned = fence.group(1)
    else:
        start = cleaned.find("{")
        end = cleaned.rfind("}")
        if start >= 0 and end > start:
            cleaned = cleaned[start : end + 1]
    return json.loads(cleaned)


def vlm_chat_json(
    config: VlmConfig,
    system_prompt: str,
    user_prompt: str,
    image: Image.Image,
    max_tokens: int = 512,
) -> dict[str, Any]:
    """Send an image + prompt to the local OpenAI-compatible VLM and parse JSON output."""
    buf = io.BytesIO()
    image.convert("RGB").save(buf, format="PNG")
    b64 = base64.b64encode(buf.getvalue()).decode("ascii")

    payload = {
        "model": config.model,
        "temperature": 0.0,
        "max_tokens": max_tokens,
        "chat_template_kwargs": {"enable_thinking": False},
        "messages": [
            {"role": "system", "content": system_prompt},
            {
                "role": "user",
                "content": [
                    {"type": "text", "text": user_prompt},
                    {"type": "image_url", "image_url": {"url": f"data:image/png;base64,{b64}"}},
                ],
            },
        ],
    }

    url = config.base_url.rstrip("/") + "/chat/completions"
    headers = {"Content-Type": "application/json"}
    if config.api_key:
        headers["Authorization"] = f"Bearer {config.api_key}"

    req = urllib.request.Request(
        url,
        data=json.dumps(payload).encode("utf-8"),
        headers=headers,
        method="POST",
    )
    try:
        with urllib.request.urlopen(req, timeout=config.timeout_sec) as resp:
            raw = json.loads(resp.read().decode("utf-8"))
    except urllib.error.HTTPError as exc:
        detail = exc.read().decode("utf-8", errors="replace")[:400]
        raise RuntimeError(f"VLM HTTP {exc.code}: {detail}") from exc

    content = raw["choices"][0]["message"]["content"]
    if isinstance(content, list):
        content = "".join(part.get("text", "") for part in content if isinstance(part, dict))
    return _extract_json_object(str(content))


__all__ = [
    "BiRefNetRunner",
    "ManagedLocalVlmServer",
    "Sam2Runner",
    "VlmConfig",
    "find_birefnet_model",
    "find_sam2_model_dir",
    "resolve_default_vlm_config",
    "vlm_chat_json",
]

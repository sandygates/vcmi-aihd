"""Runtime loaders for BiRefNet (ONNX), BEN2 (ONNX), ViTMatte (PyTorch), SAM 2.1, and Qwen3-VL-8B (HTTP)."""

from __future__ import annotations

import base64
import gc
import importlib.util
import io
import json
import os
import re
import sys
import urllib.error
import urllib.request
from collections import OrderedDict
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image

REPO_ROOT = Path(__file__).resolve().parents[3]


def _load_vlm_judge_module():
    vlm_judge_path = REPO_ROOT / "highresgen" / "tools" / "quality_eval" / "algo" / "vlm_judge.py"
    if not vlm_judge_path.is_file():
        return None
    try:
        spec = importlib.util.spec_from_file_location("_vcmi_vlm_judge", vlm_judge_path)
        if spec is None or spec.loader is None:
            return None
        module = importlib.util.module_from_spec(spec)
        sys.modules[spec.name] = module
        spec.loader.exec_module(module)
        return module
    except Exception:
        sys.modules.pop("_vcmi_vlm_judge", None)
        return None


_vlm_judge = _load_vlm_judge_module()
if _vlm_judge is not None:
    ManagedLocalVlmServer = _vlm_judge.ManagedLocalVlmServer
    VlmConfig = _vlm_judge.VlmConfig
    resolve_default_vlm_config = _vlm_judge.resolve_default_vlm_config
else:
    import subprocess
    import time
    from dataclasses import dataclass, field

    _DEFAULT_LOCAL_VLM_CONFIG = Path(r"D:\AI\local-vlm\vlm_config.json")

    @dataclass
    class VlmConfig:  # type: ignore[no-redef]
        base_url: str = ""
        model: str = ""
        api_key: str = ""
        timeout_sec: int = 120
        temperature: float = 0.0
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

    def _probe_vlm_ready(base_url: str, timeout: float = 2.0) -> bool:
        clean = base_url.rstrip("/")
        health = (clean[:-3] if clean.endswith("/v1") else clean) + "/health"
        for url in (health, clean + "/models"):
            try:
                with urllib.request.urlopen(url, timeout=timeout) as resp:
                    if resp.status == 200:
                        return True
            except Exception:
                continue
        return False

    def resolve_default_vlm_config(config_path: Path | str | None = None) -> VlmConfig | None:  # type: ignore[no-redef]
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
        candidates.append(_DEFAULT_LOCAL_VLM_CONFIG)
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
            if cfg.can_auto_start or _probe_vlm_ready(cfg.base_url, timeout=1.5):
                return cfg
        return None

    class ManagedLocalVlmServer:  # type: ignore[no-redef]
        def __init__(self, config: VlmConfig, startup_timeout_sec: int = 120, log_path: Path | None = None) -> None:
            self.config = config
            self.startup_timeout_sec = startup_timeout_sec
            self.log_path = log_path
            self._proc: subprocess.Popen[bytes] | None = None
            self._log_fh = None

        def __enter__(self) -> "ManagedLocalVlmServer":
            if _probe_vlm_ready(self.config.base_url, timeout=2.0) or not self.config.can_auto_start:
                return self
            cmd = [
                self.config.server_exe,
                "-m", self.config.model_path,
                "--mmproj", self.config.mmproj_path,
                "--host", self.config.host,
                "--port", str(self.config.port),
                "-ngl", str(self.config.n_gpu_layers),
                "-c", str(self.config.ctx_size),
                "--alias", self.config.model,
                *self.config.extra_args,
            ]
            stdout_dst = subprocess.DEVNULL
            if self.log_path is not None:
                self.log_path.parent.mkdir(parents=True, exist_ok=True)
                self._log_fh = self.log_path.open("wb")
                stdout_dst = self._log_fh
            kwargs: dict[str, Any] = {"stdout": stdout_dst, "stderr": subprocess.STDOUT}
            if os.name == "nt":
                kwargs["creationflags"] = getattr(subprocess, "CREATE_NO_WINDOW", 0)
            self._proc = subprocess.Popen(cmd, **kwargs)
            deadline = time.monotonic() + self.startup_timeout_sec
            while time.monotonic() < deadline:
                if self._proc.poll() is not None:
                    raise RuntimeError(f"Local VLM server exited early with code {self._proc.returncode}")
                if _probe_vlm_ready(self.config.base_url, timeout=1.5):
                    return self
                time.sleep(0.5)
            self.__exit__(None, None, None)
            raise TimeoutError(f"Local VLM server failed to become ready within {self.startup_timeout_sec}s")

        def __exit__(self, exc_type, exc, tb) -> None:
            if self._proc is not None:
                try:
                    self._proc.terminate()
                    self._proc.wait(timeout=10)
                except Exception:
                    try:
                        self._proc.kill()
                        self._proc.wait(timeout=5)
                    except Exception:
                        pass
                self._proc = None
            if self._log_fh is not None:
                try:
                    self._log_fh.close()
                except Exception:
                    pass
                self._log_fh = None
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


_DLL_DIR_HANDLES: list[Any] = []
_CUDA_DLLS_PREPARED = False


def _ensure_cuda_dll_paths() -> None:
    """Expose bundled PyTorch CUDA 12 / cuDNN 9 DLLs to onnxruntime-gpu on Windows without importing torch."""
    global _CUDA_DLLS_PREPARED
    if _CUDA_DLLS_PREPARED or sys.platform != "win32":
        return
    _CUDA_DLLS_PREPARED = True

    candidate_dirs: list[Path] = []
    try:
        spec = importlib.util.find_spec("torch")
        if spec is not None and spec.origin:
            candidate_dirs.append(Path(spec.origin).resolve().parent / "lib")
    except Exception:
        pass
    candidate_dirs.append(Path(sys.prefix) / "Lib" / "site-packages" / "torch" / "lib")

    current_path = os.environ.get("PATH", "")
    path_entries = [p.lower() for p in current_path.split(os.pathsep) if p]
    prepend: list[str] = []
    for d in candidate_dirs:
        if not d.is_dir():
            continue
        resolved = str(d.resolve())
        if hasattr(os, "add_dll_directory"):
            try:
                _DLL_DIR_HANDLES.append(os.add_dll_directory(resolved))
            except OSError:
                pass
        if resolved.lower() not in path_entries:
            prepend.append(resolved)
            path_entries.append(resolved.lower())
    if prepend:
        os.environ["PATH"] = os.pathsep.join(prepend) + (os.pathsep + current_path if current_path else "")


def _ensure_onnxruntime():
    _ensure_cuda_dll_paths()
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


def find_ben2_model(build_root: Path | None = None) -> Path | None:
    return find_matting_model(
        (
            "ben2-base/BEN2_Base.onnx",
            "ben2-base/ben2_base.onnx",
            "BEN2_Base.onnx",
        ),
        build_root=build_root,
    )


def find_vitmatte_model_dir(build_root: Path | None = None) -> Path | None:
    found = find_matting_model(
        (
            "vitmatte-small/model.safetensors",
            "vitmatte-small/pytorch_model.bin",
            "vitmatte-base/model.safetensors",
        ),
        build_root=build_root,
    )
    return found.parent if found is not None else None


class BiRefNetRunner:
    """ONNX Runtime BiRefNet runner preferring CUDA (when available) with multi-session LRU caching."""

    MEAN = np.array([0.485, 0.456, 0.406], dtype=np.float32).reshape(3, 1, 1)
    STD = np.array([0.229, 0.224, 0.225], dtype=np.float32).reshape(3, 1, 1)

    def __init__(
        self,
        build_root: Path | None = None,
        max_sessions: int = 2,
        prefer_gpu: bool = True,
    ) -> None:
        self.build_root = build_root
        self.max_sessions = max(1, int(max_sessions))
        self.prefer_gpu = bool(prefer_gpu)
        self._sessions: OrderedDict[tuple[Path, str], dict[str, Any]] = OrderedDict()
        self._last_provider: str = "CPU"

    @property
    def last_provider(self) -> str:
        return self._last_provider

    def _want_cuda(self, force_cpu: bool) -> bool:
        if force_cpu or not self.prefer_gpu:
            return False
        env_dev = os.environ.get("VCMI_HD_MATTING_DEVICE", "auto").strip().lower()
        if env_dev == "cpu":
            return False
        ort = _ensure_onnxruntime()
        return "CUDAExecutionProvider" in ort.get_available_providers()

    def _create_session(self, resolved: Path, use_cuda: bool) -> dict[str, Any]:
        ort = _ensure_onnxruntime()
        so = ort.SessionOptions()
        so.log_severity_level = 3

        if use_cuda:
            so.graph_optimization_level = ort.GraphOptimizationLevel.ORT_ENABLE_ALL
            so.enable_mem_pattern = True
            cuda_opts = {
                "device_id": 0,
                "arena_extend_strategy": "kSameAsRequested",
                "cudnn_conv_algo_search": "HEURISTIC",
                "cudnn_conv_use_max_workspace": "0",
            }
            sess = ort.InferenceSession(
                str(resolved),
                sess_options=so,
                providers=[("CUDAExecutionProvider", cuda_opts), "CPUExecutionProvider"],
            )
            provider = "CUDA" if "CUDAExecutionProvider" in sess.get_providers() else "CPU"
            run_options = ort.RunOptions()
            if provider == "CUDA":
                # Shrink GPU BFC arena after each run so each resident session holds ~580 MB instead of ~7 GB.
                run_options.add_run_config_entry("memory.enable_memory_arena_shrinkage", "gpu:0")
        else:
            so.graph_optimization_level = ort.GraphOptimizationLevel.ORT_ENABLE_BASIC
            so.enable_cpu_mem_arena = False
            so.enable_mem_pattern = False
            so.intra_op_num_threads = max(4, min(16, (os.cpu_count() or 8) // 2))
            so.inter_op_num_threads = 1
            sess = ort.InferenceSession(
                str(resolved),
                sess_options=so,
                providers=["CPUExecutionProvider"],
            )
            provider = "CPU"
            run_options = None

        inp = sess.get_inputs()[0]
        shape = inp.shape
        if len(shape) == 4 and isinstance(shape[2], int) and isinstance(shape[3], int):
            input_hw = (shape[2], shape[3])
        else:
            input_hw = (1024, 1024)
        return {
            "session": sess,
            "input_name": inp.name,
            "input_hw": input_hw,
            "provider": provider,
            "run_options": run_options,
        }

    def _get_session(self, model_path: Path, force_cpu: bool = False) -> dict[str, Any]:
        resolved = model_path.resolve()
        use_cuda = self._want_cuda(force_cpu)
        mode_tag = "cuda" if use_cuda else "cpu"
        cache_key = (resolved, mode_tag)

        if cache_key in self._sessions:
            self._sessions.move_to_end(cache_key)
            return self._sessions[cache_key]

        while len(self._sessions) >= self.max_sessions:
            self._sessions.popitem(last=False)
            gc.collect()

        try:
            entry = self._create_session(resolved, use_cuda)
        except Exception:
            if not use_cuda:
                raise
            # Fallback cleanly to CPU when CUDA EP initialization fails (e.g. OOM or driver error).
            gc.collect()
            entry = self._create_session(resolved, False)
            cache_key = (resolved, "cpu")

        self._sessions[cache_key] = entry
        return entry

    def _run_entry(self, entry: dict[str, Any], rgb: Image.Image) -> Image.Image:
        h, w = entry["input_hw"]
        resized = rgb if rgb.size == (w, h) else rgb.resize((w, h), Image.Resampling.BILINEAR)
        arr = np.asarray(resized, dtype=np.float32) / 255.0
        chw = np.transpose(arr, (2, 0, 1))
        norm = (chw - self.MEAN) / self.STD
        tensor = np.expand_dims(norm, axis=0).astype(np.float32)

        logits = entry["session"].run(
            None,
            {entry["input_name"]: tensor},
            run_options=entry.get("run_options"),
        )[0]
        logits = np.squeeze(logits).astype(np.float32)
        finite_mask = np.isfinite(logits)
        if not np.any(finite_mask):
            raise RuntimeError("BiRefNet produced non-finite output.")
        logits = np.where(finite_mask, logits, -60.0)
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

    def predict(
        self,
        image: Image.Image,
        variant: str,
        *,
        force_cpu: bool = False,
    ) -> Image.Image | None:
        model_path = find_birefnet_model(variant, self.build_root)
        if model_path is None:
            return None
        rgb = image.convert("RGB")
        entry = self._get_session(model_path, force_cpu=force_cpu)
        try:
            mask_im = self._run_entry(entry, rgb)
            self._last_provider = entry["provider"]
            return mask_im
        except Exception:
            if entry["provider"] != "CUDA":
                raise
            # Evict failing CUDA session and retry once on CPU.
            self._sessions.pop((model_path.resolve(), "cuda"), None)
            gc.collect()
            cpu_entry = self._get_session(model_path, force_cpu=True)
            mask_im = self._run_entry(cpu_entry, rgb)
            self._last_provider = cpu_entry["provider"]
            return mask_im

    def release(self) -> None:
        self._sessions.clear()
        gc.collect()
        if "torch" in sys.modules:
            try:
                torch = sys.modules["torch"]
                if torch.cuda.is_available():
                    torch.cuda.empty_cache()
            except Exception:
                pass


class Ben2Runner:
    """ONNX Runtime BEN2 (MIT) foreground matting runner with CUDA EP and CPU fallback."""

    def __init__(self, build_root: Path | None = None, prefer_gpu: bool = True) -> None:
        self.build_root = build_root
        self.prefer_gpu = bool(prefer_gpu)
        self._entry: dict[str, Any] | None = None
        self._model_path: Path | None = None
        self._last_provider: str = "CPU"

    @property
    def last_provider(self) -> str:
        return self._last_provider

    def _want_cuda(self, force_cpu: bool) -> bool:
        if force_cpu or not self.prefer_gpu:
            return False
        env_dev = os.environ.get("VCMI_HD_MATTING_DEVICE", "auto").strip().lower()
        if env_dev == "cpu":
            return False
        ort = _ensure_onnxruntime()
        return "CUDAExecutionProvider" in ort.get_available_providers()

    def _create_session(self, resolved: Path, use_cuda: bool) -> dict[str, Any]:
        ort = _ensure_onnxruntime()
        so = ort.SessionOptions()
        so.log_severity_level = 3

        if use_cuda:
            so.graph_optimization_level = ort.GraphOptimizationLevel.ORT_ENABLE_ALL
            so.enable_mem_pattern = True
            cuda_opts = {
                "device_id": 0,
                "arena_extend_strategy": "kSameAsRequested",
                "cudnn_conv_algo_search": "HEURISTIC",
                "cudnn_conv_use_max_workspace": "0",
            }
            sess = ort.InferenceSession(
                str(resolved),
                sess_options=so,
                providers=[("CUDAExecutionProvider", cuda_opts), "CPUExecutionProvider"],
            )
            provider = "CUDA" if "CUDAExecutionProvider" in sess.get_providers() else "CPU"
            run_options = ort.RunOptions()
            if provider == "CUDA":
                run_options.add_run_config_entry("memory.enable_memory_arena_shrinkage", "gpu:0")
        else:
            so.graph_optimization_level = ort.GraphOptimizationLevel.ORT_ENABLE_BASIC
            so.enable_cpu_mem_arena = False
            so.enable_mem_pattern = False
            so.intra_op_num_threads = max(4, min(16, (os.cpu_count() or 8) // 2))
            so.inter_op_num_threads = 1
            sess = ort.InferenceSession(
                str(resolved),
                sess_options=so,
                providers=["CPUExecutionProvider"],
            )
            provider = "CPU"
            run_options = None

        inp = sess.get_inputs()[0]
        shape = inp.shape
        if len(shape) == 4 and isinstance(shape[2], int) and isinstance(shape[3], int):
            input_hw = (shape[2], shape[3])
        else:
            input_hw = (1024, 1024)
        return {
            "session": sess,
            "input_name": inp.name,
            "input_hw": input_hw,
            "provider": provider,
            "run_options": run_options,
        }

    def _ensure_session(self, model_path: Path, force_cpu: bool = False) -> dict[str, Any]:
        resolved = model_path.resolve()
        want_cuda = self._want_cuda(force_cpu)
        if (
            self._entry is not None
            and self._model_path == resolved
            and ((self._entry["provider"] == "CUDA") == want_cuda or force_cpu)
        ):
            return self._entry
        self.release()
        try:
            entry = self._create_session(resolved, want_cuda)
        except Exception:
            if not want_cuda:
                raise
            gc.collect()
            entry = self._create_session(resolved, False)
        self._entry = entry
        self._model_path = resolved
        return entry

    def _run_entry(self, entry: dict[str, Any], rgb: Image.Image) -> Image.Image:
        h, w = entry["input_hw"]
        resized = rgb if rgb.size == (w, h) else rgb.resize((w, h), Image.Resampling.BILINEAR)
        # BEN2 ONNX expects [0, 1] RGB without ImageNet mean/std normalization.
        arr = np.asarray(resized, dtype=np.float32) / 255.0
        tensor = np.expand_dims(np.transpose(arr, (2, 0, 1)), axis=0).astype(np.float32)

        raw_out = entry["session"].run(
            None,
            {entry["input_name"]: tensor},
            run_options=entry.get("run_options"),
        )[0]
        alpha = np.squeeze(raw_out).astype(np.float32)
        finite_mask = np.isfinite(alpha)
        if not np.any(finite_mask):
            raise RuntimeError("BEN2 produced non-finite output.")
        alpha = np.where(finite_mask, alpha, 0.0)
        lo = float(alpha.min())
        hi = float(alpha.max())
        if hi - lo > 1e-6:
            alpha = (alpha - lo) / (hi - lo)
        else:
            alpha = np.clip(alpha, 0.0, 1.0)
        mask_u8 = np.clip(np.rint(alpha * 255.0), 0, 255).astype(np.uint8)
        mask_im = Image.fromarray(mask_u8, mode="L")
        if mask_im.size != rgb.size:
            mask_im = mask_im.resize(rgb.size, Image.Resampling.BILINEAR)
        return mask_im

    def predict(self, image: Image.Image, *, force_cpu: bool = False) -> Image.Image | None:
        model_path = find_ben2_model(self.build_root)
        if model_path is None:
            return None
        rgb = image.convert("RGB")
        entry = self._ensure_session(model_path, force_cpu=force_cpu)
        try:
            mask_im = self._run_entry(entry, rgb)
            self._last_provider = entry["provider"]
            return mask_im
        except Exception:
            if entry["provider"] != "CUDA":
                raise
            self.release()
            cpu_entry = self._ensure_session(model_path, force_cpu=True)
            mask_im = self._run_entry(cpu_entry, rgb)
            self._last_provider = cpu_entry["provider"]
            return mask_im

    def release(self) -> None:
        self._entry = None
        self._model_path = None
        gc.collect()
        if "torch" in sys.modules:
            try:
                torch = sys.modules["torch"]
                if torch.cuda.is_available():
                    torch.cuda.empty_cache()
            except Exception:
                pass


def build_trimap_from_mask(mask: Image.Image, radius: int | None = None) -> Image.Image:
    """Build a 3-level (0/128/255) trimap from a coarse foreground mask."""
    from PIL import ImageFilter

    gray = mask.convert("L")
    w, h = gray.size
    if radius is None:
        radius = max(3, min(14, int(round(min(w, h) * 0.028))))
    r = max(1, int(radius))

    arr = np.asarray(gray, dtype=np.uint8)
    bin_im = Image.fromarray(np.where(arr >= 128, 255, 0).astype(np.uint8), mode="L")
    k = r * 2 + 1
    fg_eroded = np.asarray(bin_im.filter(ImageFilter.MinFilter(k)), dtype=np.uint8)
    fg_dilated = np.asarray(bin_im.filter(ImageFilter.MaxFilter(k)), dtype=np.uint8)

    if int((fg_eroded >= 128).sum()) == 0 and r > 1:
        k_small = max(3, (r // 2) * 2 + 1)
        fg_eroded = np.asarray(bin_im.filter(ImageFilter.MinFilter(k_small)), dtype=np.uint8)

    trimap = np.full((h, w), 128, dtype=np.uint8)
    trimap[fg_dilated < 128] = 0
    trimap[fg_eroded >= 128] = 255
    # Preserve soft/ambiguous pixels in the original alpha inside the unknown band.
    soft_band = (arr > 12) & (arr < 243)
    trimap[soft_band] = 128
    return Image.fromarray(trimap, mode="L")


class VitMatteRunner:
    """HuggingFace Transformers ViTMatte-Small (Apache-2.0) trimap soft-edge alpha refiner."""

    def __init__(self, build_root: Path | None = None, prefer_gpu: bool = True) -> None:
        self.build_root = build_root
        self.prefer_gpu = bool(prefer_gpu)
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
        model_dir = find_vitmatte_model_dir(self.build_root)
        if model_dir is None:
            raise FileNotFoundError(
                "ViTMatte model was not found under build/ai-matting-models/vitmatte-small/"
            )
        import torch  # type: ignore
        from transformers import VitMatteForImageMatting, VitMatteImageProcessor  # type: ignore

        env_dev = os.environ.get("VCMI_HD_MATTING_DEVICE", "auto").strip().lower()
        use_cuda = self.prefer_gpu and env_dev != "cpu" and torch.cuda.is_available()
        self._device = "cuda" if use_cuda else "cpu"
        dtype = torch.float16 if use_cuda else torch.float32
        if not use_cuda:
            torch.set_num_threads(max(4, min(10, (os.cpu_count() or 8) // 2)))

        self._processor = VitMatteImageProcessor.from_pretrained(str(model_dir))
        self._model = (
            VitMatteForImageMatting.from_pretrained(str(model_dir), dtype=dtype)
            .to(self._device)
            .eval()
        )
        self._model_dir = model_dir

    def predict(
        self,
        image: Image.Image,
        mask_or_trimap: Image.Image,
        *,
        is_trimap: bool = False,
        trimap_radius: int | None = None,
    ) -> Image.Image:
        self._ensure_loaded()
        import torch  # type: ignore

        rgb = image.convert("RGB")
        w, h = rgb.size
        coarse = mask_or_trimap.convert("L")
        if coarse.size != (w, h):
            coarse = coarse.resize((w, h), Image.Resampling.BILINEAR)
        trimap = coarse if is_trimap else build_trimap_from_mask(coarse, radius=trimap_radius)

        inputs = self._processor(images=rgb, trimaps=trimap, return_tensors="pt")
        dtype = next(self._model.parameters()).dtype
        inputs = {
            k: v.to(device=self._device, dtype=dtype if v.is_floating_point() else v.dtype)
            for k, v in inputs.items()
        }
        with torch.no_grad():
            outputs = self._model(**inputs)

        alpha = outputs.alphas[0, 0].detach().float().cpu().numpy()
        alpha = alpha[:h, :w]
        alpha = np.clip(alpha, 0.0, 1.0)
        mask_u8 = np.clip(np.rint(alpha * 255.0), 0, 255).astype(np.uint8)
        return Image.fromarray(mask_u8, mode="L")

    def release(self) -> None:
        self._model = None
        self._processor = None
        gc.collect()
        if "torch" in sys.modules:
            try:
                torch = sys.modules["torch"]
                if torch.cuda.is_available():
                    torch.cuda.empty_cache()
            except Exception:
                pass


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
    "Ben2Runner",
    "BiRefNetRunner",
    "ManagedLocalVlmServer",
    "Sam2Runner",
    "VitMatteRunner",
    "VlmConfig",
    "build_trimap_from_mask",
    "find_ben2_model",
    "find_birefnet_model",
    "find_sam2_model_dir",
    "find_vitmatte_model_dir",
    "resolve_default_vlm_config",
    "vlm_chat_json",
]

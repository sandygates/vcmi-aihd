/*
 * HighResSchemeManager.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "../StdInc.h"

#include "HighResSchemeManager.h"

#include "../../core/generation/HighResAlgorithmCatalog.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTimer>

#include <algorithm>

namespace
{
constexpr qint64 storageReserveBytes = 64ll * 1024 * 1024;

HighResSchemeManager::SchemeFile modelMirrorFile(
	const QString & fileName,
	const QString & repositoryId,
	const QString & repositoryPath,
	qint64 bytes,
	const QString & sha256
)
{
	const QString encodedPath = QString::fromLatin1(
		QUrl::toPercentEncoding(repositoryPath, QByteArrayLiteral("/"))
	);
	return {
		fileName,
		QUrl(QStringLiteral(
			"https://modelscope.cn/models/%1/resolve/master/%2"
		).arg(repositoryId, encodedPath)),
		QUrl(QStringLiteral(
			"https://hf-mirror.com/%1/resolve/main/%2"
		).arg(repositoryId, encodedPath)),
		sha256,
		bytes,
	};
}

HighResSchemeManager::SchemeFile seedVr2File(
	const QString & fileName,
	const QString & repositoryPath,
	qint64 bytes,
	const QString & sha256
)
{
	return modelMirrorFile(
		fileName,
		QStringLiteral("Comfy-Org/SeedVR2"),
		repositoryPath,
		bytes,
		sha256
	);
}

HighResSchemeManager::SchemeFile bundledFile(const QString & fileName)
{
	return {fileName, {}, {}, {}, 0};
}

HighResSchemeManager::SchemeFile faceEnhancementFile()
{
	return {
		QStringLiteral("GFPGANv1.4.onnx"),
		QUrl(QStringLiteral(
			"https://github.com/harisreedhar/Face-Upscalers-ONNX/releases/download/Models/GFPGANv1.4.onnx"
		)),
		{},
		QStringLiteral("6548e54cbcf248af385248f0c1193b359c37a0f98b836282b09cf48af4fd2b73"),
		340256690,
	};
}

bool prepareWritableDirectory(const QString & path)
{
	QDir directory(path);
	if(!directory.mkpath(QStringLiteral(".")))
		return false;
	const QFileInfo probe(directory.filePath(QStringLiteral(".write-test")));
	QFile file(probe.absoluteFilePath());
	if(!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
		return false;
	file.close();
	file.remove();
	return true;
}

QString findPythonExecutable()
{
	const QString environmentPython = qEnvironmentVariable("VCMI_PYTHON").trimmed();
	if(QFileInfo(environmentPython).isFile())
		return QFileInfo(environmentPython).absoluteFilePath();

	const QDir applicationDir(QCoreApplication::applicationDirPath());
	for(const QString & executable :
		{
			applicationDir.filePath(QStringLiteral("python.exe")),
			applicationDir.filePath(QStringLiteral("python3.exe")),
		})
	{
		if(QFileInfo(executable).isFile())
			return QFileInfo(executable).absoluteFilePath();
	}

	const QDir localPrograms(
		qEnvironmentVariable("LOCALAPPDATA") + QStringLiteral("/Programs/Python")
	);
	for(const QString & version :
		{
			QStringLiteral("Python313"),
			QStringLiteral("Python312"),
			QStringLiteral("Python311"),
		})
	{
		const QString executable = localPrograms.filePath(version + QStringLiteral("/python.exe"));
		if(QFileInfo(executable).isFile())
			return QFileInfo(executable).absoluteFilePath();
	}

	for(const QString & executable :
		{
			QStringLiteral("python"),
			QStringLiteral("python3"),
		})
	{
		const QString resolved = QStandardPaths::findExecutable(executable);
		if(!resolved.isEmpty())
			return resolved;
	}
	return {};
}

QString findSeedVr2WorkerScript()
{
	const QDir applicationDir(QCoreApplication::applicationDirPath());
	for(const QString & relative :
		{
			QStringLiteral("seedvr2/vcmi_seedvr2_worker.py"),
			QStringLiteral("highresgen/seedvr2/vcmi_seedvr2_worker.py"),
		})
	{
		const QFileInfo candidate(applicationDir.filePath(relative));
		if(candidate.isFile())
			return candidate.absoluteFilePath();
	}
	return {};
}

bool seedVr2RuntimeDirectoryReady(const QString & modelsDirectory)
{
	const QDir runtimeDirectory(QDir(modelsDirectory).filePath(QStringLiteral("seedvr2-runtime")));
	return QFileInfo(runtimeDirectory.filePath(QStringLiteral("ready.json"))).isFile()
		&& QFileInfo(runtimeDirectory.filePath(QStringLiteral("venv/Scripts/python.exe"))).isFile()
		&& QFileInfo(runtimeDirectory.filePath(QStringLiteral("backend/inference_cli.py"))).isFile();
}

bool kandinskyRuntimeDirectoryReady(const QString & modelsDirectory)
{
	const QDir runtimeDirectory(QDir(modelsDirectory).filePath(QStringLiteral("kandinsky-runtime")));
	return QFileInfo(runtimeDirectory.filePath(QStringLiteral("ready.json"))).isFile()
		&& QFileInfo(runtimeDirectory.filePath(QStringLiteral("venv/Scripts/python.exe"))).isFile()
		&& QFileInfo(
			runtimeDirectory.filePath(
				QStringLiteral("backend/kandinsky_image_sr/__init__.py")
			)
		).isFile();
}

HighResSchemeManager::SchemeFile huggingFaceFile(
	const QString & fileName,
	const QString & repositoryId,
	const QString & repositoryPath,
	qint64 bytes,
	const QString & sha256
)
{
	const QString encodedPath = QString::fromLatin1(
		QUrl::toPercentEncoding(repositoryPath, QByteArrayLiteral("/"))
	);
	return {
		fileName,
		QUrl(QStringLiteral(
			"https://huggingface.co/%1/resolve/main/%2"
		).arg(repositoryId, encodedPath)),
		QUrl(QStringLiteral(
			"https://hf-mirror.com/%1/resolve/main/%2"
		).arg(repositoryId, encodedPath)),
		sha256,
		bytes,
	};
}

QString kandinskyBootstrapScript()
{
	return QStringLiteral(R"PY(
import argparse
import json
import os
import shutil
import subprocess
import sys
import time
import urllib.request
import zipfile
from pathlib import Path

BACKEND_URL = "https://github.com/kandinskylab/kandinsky-image-sr/archive/refs/heads/main.zip"


def emit(stage, message):
    print(f"VCMI_STAGE|{stage}|{message}", flush=True)


def write_log(log_path, text):
    with log_path.open("a", encoding="utf-8") as stream:
        stream.write(text.rstrip() + "\n")


def run_command(log_path, command, cwd=None):
    command = [str(part) for part in command]
    write_log(log_path, "+ " + subprocess.list2cmdline(command))
    environment = os.environ.copy()
    environment["PIP_DISABLE_PIP_VERSION_CHECK"] = "1"
    environment["PYTHONUTF8"] = "1"
    environment["PYTHONIOENCODING"] = "utf-8"
    with log_path.open("ab") as log_stream:
        completed = subprocess.run(
            command,
            cwd=str(cwd) if cwd is not None else None,
            env=environment,
            stdout=log_stream,
            stderr=subprocess.STDOUT,
        )
    if completed.returncode != 0:
        raise RuntimeError(
            f"Command failed with exit code {completed.returncode}: "
            + subprocess.list2cmdline(command)
        )


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--models-dir", required=True)
    args = parser.parse_args()

    models_dir = Path(args.models_dir)
    runtime_dir = models_dir / "kandinsky-runtime"
    runtime_dir.mkdir(parents=True, exist_ok=True)
    log_path = runtime_dir / "install.log"
    venv_dir = runtime_dir / "venv"
    venv_python = venv_dir / "Scripts" / "python.exe"
    backend_dir = runtime_dir / "backend"

    if not venv_python.is_file():
        emit("venv", "Creating Kandinsky Python virtual environment...")
        run_command(log_path, [sys.executable, "-m", "venv", str(venv_dir)])

    emit("pytorch", "Installing CUDA PyTorch for Kandinsky-ImageSR-2.0 Flash...")
    run_command(
        log_path,
        [
            venv_python,
            "-m",
            "pip",
            "install",
            "--prefer-binary",
            "--index-url",
            "https://download.pytorch.org/whl/cu126",
            "torch",
        ],
    )
    emit("dependencies", "Installing Kandinsky diffusers and GGUF dependencies...")
    run_command(
        log_path,
        [
            venv_python,
            "-m",
            "pip",
            "install",
            "--prefer-binary",
            "diffusers>=0.41.0",
            "transformers>=5.20,<6",
            "accelerate>=0.31.0",
            "safetensors>=0.8.0",
            "gguf>=0.19,<1",
            "huggingface-hub>=1.0",
            "numpy>=1.26",
            "Pillow>=10.0",
        ],
    )
    if not (backend_dir / "kandinsky_image_sr" / "__init__.py").is_file():
        emit("backend", "Downloading Kandinsky-ImageSR runtime sources...")
        archive = runtime_dir / "kandinsky-image-sr.zip"
        request = urllib.request.Request(
            BACKEND_URL,
            headers={"User-Agent": "VCMI-HighResGenerator/1.0"},
        )
        with urllib.request.urlopen(request, timeout=120) as resp, archive.open("wb") as out:
            shutil.copyfileobj(resp, out, 1024 * 1024)
        extract_dir = runtime_dir / "_extract"
        if extract_dir.exists():
            shutil.rmtree(extract_dir)
        with zipfile.ZipFile(archive, "r") as zf:
            zf.extractall(extract_dir)
        src_pkg = next(extract_dir.glob("*/src/kandinsky_image_sr"))
        backend_dir.mkdir(parents=True, exist_ok=True)
        target_pkg = backend_dir / "kandinsky_image_sr"
        if target_pkg.exists():
            shutil.rmtree(target_pkg)
        shutil.copytree(src_pkg, target_pkg)
        shutil.rmtree(extract_dir, ignore_errors=True)
        archive.unlink(missing_ok=True)

    emit("verify", "Verifying Kandinsky-ImageSR-2.0 Flash CUDA runtime...")
    env = os.environ.copy()
    env["PYTHONPATH"] = str(backend_dir)
    check = subprocess.run(
        [
            str(venv_python),
            "-c",
            "import torch, diffusers, gguf, kandinsky_image_sr; assert torch.cuda.is_available()",
        ],
        env=env,
        capture_output=True,
        text=True,
    )
    if check.returncode != 0:
        raise RuntimeError(check.stderr or check.stdout or "Verification failed")
    (runtime_dir / "ready.json").write_text(
        json.dumps({"ready": True, "timestamp": time.time()}, indent=2),
        encoding="utf-8",
    )
    emit("done", "Kandinsky-ImageSR-2.0 Flash environment ready.")


if __name__ == "__main__":
    main()
)PY");
}

bool flux2RuntimeDirectoryReady(const QString & modelsDirectory)
{
	const QDir runtimeDirectory(QDir(modelsDirectory).filePath(QStringLiteral("flux2-runtime")));
	return QFileInfo(runtimeDirectory.filePath(QStringLiteral("ready.json"))).isFile()
		&& QFileInfo(runtimeDirectory.filePath(QStringLiteral("venv/Scripts/python.exe"))).isFile()
		&& QFileInfo(runtimeDirectory.filePath(QStringLiteral("comfyui/nodes.py"))).isFile()
		&& QFileInfo(
			runtimeDirectory.filePath(
				QStringLiteral("comfyui/custom_nodes/ComfyUI-GGUF/__init__.py")
			)
		).isFile();
}

QString seedVr2BootstrapScript()
{
	return QStringLiteral(R"PY(
import argparse
import json
import os
import shutil
import subprocess
import sys
import time
import urllib.request
import zipfile
from pathlib import Path

BACKEND_URL = "https://github.com/numz/ComfyUI-SeedVR2_VideoUpscaler/archive/f7362118d67db1045f4374428a0f5c814c7d0b7a.zip"
BACKEND_COMMIT = "f7362118d67db1045f4374428a0f5c814c7d0b7a"


def emit(stage, message):
    print(f"VCMI_STAGE|{stage}|{message}", flush=True)


def write_log(log_path, text):
    with log_path.open("a", encoding="utf-8") as stream:
        stream.write(text.rstrip() + "\n")


def run_command(log_path, command, cwd=None):
    command = [str(part) for part in command]
    write_log(log_path, "+ " + subprocess.list2cmdline(command))
    environment = os.environ.copy()
    environment["PIP_DISABLE_PIP_VERSION_CHECK"] = "1"
    environment["PYTHONUTF8"] = "1"
    environment["PYTHONIOENCODING"] = "utf-8"
    with log_path.open("ab") as log_stream:
        completed = subprocess.run(
            command,
            cwd=str(cwd) if cwd is not None else None,
            env=environment,
            stdout=log_stream,
            stderr=subprocess.STDOUT,
        )
    if completed.returncode != 0:
        raise RuntimeError(
            f"Command failed with exit code {completed.returncode}: "
            + subprocess.list2cmdline(command)
        )


def download_file(log_path, url, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    last_error = None
    for attempt in range(3):
        partial = target.with_name(target.name + ".part")
        try:
            write_log(log_path, f"Downloading {url} (attempt {attempt + 1}/3)")
            request = urllib.request.Request(
                url,
                headers={"User-Agent": "VCMI-HighResGenerator/1.0"},
            )
            with urllib.request.urlopen(request, timeout=120) as response, partial.open("wb") as output:
                shutil.copyfileobj(response, output, 1024 * 1024)
            os.replace(partial, target)
            return
        except Exception as exc:
            last_error = exc
            if partial.exists():
                partial.unlink()
            time.sleep(2 * (attempt + 1))
    raise RuntimeError(f"Failed to download {url}: {last_error}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--models-dir", required=True)
    parser.add_argument("--worker-script", default="")
    cli = parser.parse_args()

    models_dir = Path(cli.models_dir).resolve()
    runtime_dir = models_dir / "seedvr2-runtime"
    backend_dir = runtime_dir / "backend"
    venv_dir = runtime_dir / "venv"
    log_path = runtime_dir / "install.log"
    runtime_dir.mkdir(parents=True, exist_ok=True)
    write_log(log_path, "\n=== VCMI SeedVR2 environment setup ===")

    marker_path = backend_dir / ".vcmi_backend_commit"
    marker_matches = (
        marker_path.is_file()
        and marker_path.read_text(encoding="utf-8").strip() == BACKEND_COMMIT
        and (backend_dir / "inference_cli.py").is_file()
    )
    if not marker_matches:
        emit("backend", "Downloading SeedVR2 backend source...")
        archive_path = runtime_dir / "seedvr2-backend.zip"
        if not archive_path.is_file() or not zipfile.is_zipfile(archive_path):
            download_file(log_path, BACKEND_URL, archive_path)
        extract_dir = runtime_dir / "backend-extract"
        if extract_dir.exists():
            shutil.rmtree(extract_dir)
        with zipfile.ZipFile(archive_path) as archive:
            archive.extractall(extract_dir)
        roots = [entry for entry in extract_dir.iterdir() if entry.is_dir()]
        if len(roots) != 1:
            raise RuntimeError("The SeedVR2 backend archive has an unexpected layout.")
        if backend_dir.exists():
            shutil.rmtree(backend_dir)
        shutil.move(str(roots[0]), str(backend_dir))
        shutil.rmtree(extract_dir, ignore_errors=True)
        marker_path.write_text(BACKEND_COMMIT + "\n", encoding="utf-8")

    if cli.worker_script:
        worker_source = Path(cli.worker_script)
        if worker_source.is_file():
            shutil.copy2(worker_source, backend_dir / "vcmi_seedvr2_worker.py")

    venv_python = venv_dir / "Scripts" / "python.exe"
    if not venv_python.is_file():
        emit("venv", "Creating the SeedVR2 Python environment...")
        run_command(log_path, [sys.executable, "-m", "venv", venv_dir])

    emit("torch", "Installing CUDA PyTorch (this can take several minutes)...")
    run_command(
        log_path,
        [
            venv_python,
            "-m",
            "pip",
            "install",
            "--retries",
            "10",
            "--timeout",
            "300",
            "torch==2.9.1",
            "torchvision==0.24.1",
            "--index-url",
            "https://download.pytorch.org/whl/cu126",
        ],
    )

    emit("dependencies", "Installing SeedVR2 Python dependencies...")
    run_command(
        log_path,
        [
            venv_python,
            "-m",
            "pip",
            "install",
            "--retries",
            "10",
            "--timeout",
            "300",
            "safetensors==0.8.0",
            "tqdm==4.67.1",
            "psutil==7.2.2",
            "einops==0.8.2",
            "omegaconf==2.3.0",
            "diffusers==0.36.0",
            "rotary_embedding_torch==0.6.5",
            "opencv-python==4.11.0.86",
        ],
    )

    emit("verify", "Verifying the SeedVR2 CUDA runtime...")
    run_command(
        log_path,
        [
            venv_python,
            "-c",
            "import cv2, safetensors, inference_cli, diffusers, torchvision, torch; assert torch.cuda.is_available(), 'CUDA is not available'; print(torch.__version__)",
        ],
        cwd=backend_dir,
    )

    ready = {
        "backendCommit": BACKEND_COMMIT,
        "torch": "2.9.1+cu126",
        "torchvision": "0.24.1+cu126",
    }
    (runtime_dir / "ready.json").write_text(
        json.dumps(ready, indent=2) + "\n",
        encoding="utf-8",
    )
    emit("done", "SeedVR2 environment ready.")


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        print(f"SeedVR2 environment setup failed: {error}", file=sys.stderr, flush=True)
        sys.exit(1)
)PY");
}

QString flux2BootstrapScript()
{
	return QStringLiteral(R"PY(
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import time
import urllib.request
import zipfile
from pathlib import Path

COMFY_COMMIT = "8b0f107157b58f9ec79a19fb3182e78cb30f0a23"
COMFY_URL = f"https://github.com/comfyanonymous/ComfyUI/archive/{COMFY_COMMIT}.zip"
GGUF_COMMIT = "ff8d48666758866bcc9e93b22e1e07cb636e084f"
GGUF_URL = f"https://github.com/city96/ComfyUI-GGUF/archive/{GGUF_COMMIT}.zip"

SKIP_PACKAGES = {
    "torch",
    "torchvision",
    "torchaudio",
    "comfyui-frontend-package",
    "comfyui-workflow-templates",
    "comfyui-embedded-docs",
    "pyopengl",
    "comfy-angle",
}


def emit(stage, message):
    print(f"VCMI_STAGE|{stage}|{message}", flush=True)


def write_log(log_path, text):
    with log_path.open("a", encoding="utf-8") as stream:
        stream.write(text.rstrip() + "\n")


def run_command(log_path, command, cwd=None):
    command = [str(part) for part in command]
    write_log(log_path, "+ " + subprocess.list2cmdline(command))
    environment = os.environ.copy()
    environment["PIP_DISABLE_PIP_VERSION_CHECK"] = "1"
    environment["PYTHONUTF8"] = "1"
    environment["PYTHONIOENCODING"] = "utf-8"
    with log_path.open("ab") as log_stream:
        completed = subprocess.run(
            command,
            cwd=str(cwd) if cwd is not None else None,
            env=environment,
            stdout=log_stream,
            stderr=subprocess.STDOUT,
        )
    if completed.returncode != 0:
        raise RuntimeError(
            f"Command failed with exit code {completed.returncode}: "
            + subprocess.list2cmdline(command)
        )


def download_file(log_path, url, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    last_error = None
    for attempt in range(3):
        partial = target.with_name(target.name + ".part")
        try:
            write_log(log_path, f"Downloading {url} (attempt {attempt + 1}/3)")
            request = urllib.request.Request(
                url,
                headers={"User-Agent": "VCMI-HighResGenerator/1.0"},
            )
            with urllib.request.urlopen(request, timeout=120) as response, partial.open("wb") as output:
                shutil.copyfileobj(response, output, 1024 * 1024)
            os.replace(partial, target)
            return
        except Exception as exc:
            last_error = exc
            if partial.exists():
                partial.unlink()
            time.sleep(2 * (attempt + 1))
    raise RuntimeError(f"Failed to download {url}: {last_error}")


def extract_github_archive(log_path, url, archive_path, extract_dir, target_dir, marker_name, commit, stage_label):
    marker_path = target_dir / marker_name
    if marker_path.is_file() and marker_path.read_text(encoding="utf-8").strip() == commit:
        return
    emit("backend", stage_label)
    if not archive_path.is_file() or not zipfile.is_zipfile(archive_path):
        download_file(log_path, url, archive_path)
    if extract_dir.exists():
        shutil.rmtree(extract_dir)
    with zipfile.ZipFile(archive_path) as archive:
        archive.extractall(extract_dir)
    roots = [entry for entry in extract_dir.iterdir() if entry.is_dir()]
    if len(roots) != 1:
        raise RuntimeError(f"Archive {archive_path.name} has an unexpected layout.")
    if target_dir.exists():
        shutil.rmtree(target_dir)
    target_dir.parent.mkdir(parents=True, exist_ok=True)
    shutil.move(str(roots[0]), str(target_dir))
    shutil.rmtree(extract_dir, ignore_errors=True)
    marker_path.write_text(commit + "\n", encoding="utf-8")


def collect_comfy_requirements(requirements_path):
    packages = []
    for raw_line in requirements_path.read_text(encoding="utf-8").splitlines():
        line = raw_line.split("#", 1)[0].strip()
        if not line or line.startswith("-"):
            continue
        name = re.split(r"[<>=!~;\[\s]", line, maxsplit=1)[0].strip().lower()
        if name in SKIP_PACKAGES:
            continue
        packages.append(line)
    for extra in ("gguf>=0.13.0", "sentencepiece", "protobuf"):
        extra_name = re.split(r"[<>=!~;\[\s]", extra, maxsplit=1)[0].strip().lower()
        if not any(
            re.split(r"[<>=!~;\[\s]", item, maxsplit=1)[0].strip().lower() == extra_name
            for item in packages
        ):
            packages.append(extra)
    return packages


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--models-dir", required=True)
    cli = parser.parse_args()

    models_dir = Path(cli.models_dir).resolve()
    runtime_dir = models_dir / "flux2-runtime"
    comfy_dir = runtime_dir / "comfyui"
    gguf_dir = comfy_dir / "custom_nodes" / "ComfyUI-GGUF"
    venv_dir = runtime_dir / "venv"
    log_path = runtime_dir / "install.log"
    runtime_dir.mkdir(parents=True, exist_ok=True)
    write_log(log_path, "\n=== VCMI FLUX.2-Klein environment setup ===")

    extract_github_archive(
        log_path,
        COMFY_URL,
        runtime_dir / "comfyui.zip",
        runtime_dir / "comfyui-extract",
        comfy_dir,
        ".vcmi_comfy_commit",
        COMFY_COMMIT,
        "Downloading ComfyUI backend source...",
    )
    extract_github_archive(
        log_path,
        GGUF_URL,
        runtime_dir / "comfyui-gguf.zip",
        runtime_dir / "gguf-extract",
        gguf_dir,
        ".vcmi_gguf_commit",
        GGUF_COMMIT,
        "Downloading ComfyUI-GGUF loader...",
    )

    venv_python = venv_dir / "Scripts" / "python.exe"
    if not venv_python.is_file():
        emit("venv", "Creating the FLUX.2 Python environment...")
        run_command(log_path, [sys.executable, "-m", "venv", venv_dir])

    emit("torch", "Installing CUDA PyTorch (this can take several minutes)...")
    run_command(
        log_path,
        [
            venv_python,
            "-m",
            "pip",
            "install",
            "--retries",
            "10",
            "--timeout",
            "300",
            "torch==2.9.1",
            "torchvision==0.24.1",
            "--index-url",
            "https://download.pytorch.org/whl/cu126",
        ],
    )

    emit("dependencies", "Installing FLUX.2 and ComfyUI Python dependencies...")
    packages = collect_comfy_requirements(comfy_dir / "requirements.txt")
    run_command(
        log_path,
        [
            venv_python,
            "-m",
            "pip",
            "install",
            "--retries",
            "10",
            "--timeout",
            "300",
            *packages,
        ],
    )

    emit("verify", "Verifying the shared ComfyUI CUDA runtime...")
    verify_code = (
        "import sys, torch, folder_paths, comfy.options; "
        "assert torch.cuda.is_available(), 'CUDA is not available'; "
        "sys.argv = ['main.py', '--lowvram']; "
        "comfy.options.enable_args_parsing(); "
        "import comfy_kitchen, nodes; "
        "from comfy_extras.nodes_flux import EmptyFlux2LatentImage, Flux2Scheduler; "
        "from comfy_extras.nodes_custom_sampler import CFGGuider, KSamplerSelect, RandomNoise, SamplerCustomAdvanced; "
        "from comfy_extras.nodes_edit_model import ReferenceLatent; "
        "from comfy_extras.nodes_qwen import TextEncodeQwenImage21, QwenImage21Cache; "
        "from comfy_extras.nodes_bg_removal import LoadBackgroundRemovalModel, RemoveBackground; "
        "sys.path.insert(0, 'custom_nodes'); "
        "gguf_pkg = __import__('ComfyUI-GGUF'); "
        "assert 'UnetLoaderGGUF' in gguf_pkg.NODE_CLASS_MAPPINGS; "
        "print(torch.__version__)"
    )
    run_command(log_path, [venv_python, "-c", verify_code], cwd=comfy_dir)

    ready = {
        "comfyCommit": COMFY_COMMIT,
        "ggufCommit": GGUF_COMMIT,
        "torch": "2.9.1+cu126",
        "torchvision": "0.24.1+cu126",
    }
    (runtime_dir / "ready.json").write_text(
        json.dumps(ready, indent=2) + "\n",
        encoding="utf-8",
    )
    emit("done", "FLUX.2 environment ready.")


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        print(f"FLUX.2 environment setup failed: {error}", file=sys.stderr, flush=True)
        sys.exit(1)
)PY");
}
}

qint64 HighResSchemeManager::Scheme::downloadBytes() const
{
	qint64 result = 0;
	for(const SchemeFile & file : files)
		result += std::max<qint64>(0, file.bytes);
	return result;
}

HighResSchemeManager::HighResSchemeManager(QObject * parent)
	: QObject(parent)
	, progressTimer(new QTimer(this))
{
	buildCatalog();
	progressTimer->setInterval(100);
	connect(
		progressTimer,
		&QTimer::timeout,
		this,
		&HighResSchemeManager::updateActiveProgress
	);

	QSettings settings(QStringLiteral("VCMI"), QStringLiteral("HighResGenerator"));
	QString configured = settings.value(QStringLiteral("schemes/modelDirectory")).toString();
	if(configured.trimmed().isEmpty() || !prepareWritableDirectory(configured))
		configured = defaultModelDirectory();
	if(!prepareWritableDirectory(configured))
		configured = QDir(QStandardPaths::writableLocation(
			QStandardPaths::AppLocalDataLocation
		)).filePath(QStringLiteral("models"));
	prepareWritableDirectory(configured);
	modelsDirectory = QDir::cleanPath(QDir(configured).absolutePath());
	refreshBundledSchemeState();
}

HighResSchemeManager::~HighResSchemeManager()
{
	abortActiveDownload();
}

void HighResSchemeManager::retranslateCatalog()
{
	catalog.clear();
	buildCatalog();
	refreshBundledSchemeState();
	emit schemesChanged();
}

void HighResSchemeManager::buildCatalog()
{
	auto addScheme = [this](
		HighResModGenerator::EAlgorithm algorithm,
		const QString & id,
		const QString & name,
		const QString & summary,
		const QString & tags,
		const QString & sourceUrl,
		const QString & licenseNote,
		bool builtIn,
		QVector<SchemeFile> files
	) -> Scheme &
	{
		Scheme scheme;
		scheme.algorithm = algorithm;
		scheme.id = id;
		scheme.name = name;
		scheme.summary = summary;
		scheme.tags = tags;
		scheme.modelName = HighResGeneration::algorithmModelName(algorithm);
		scheme.sourceUrl = sourceUrl;
		scheme.licenseNote = licenseNote;
		scheme.builtIn = builtIn;
		scheme.files = std::move(files);
		catalog.push_back(std::move(scheme));
		return catalog.back();
	};

	const QString realEsrganSource = QStringLiteral("https://github.com/xinntao/Real-ESRGAN");
	Scheme & realEsrgan = addScheme(
		HighResModGenerator::EAlgorithm::REALESRGAN,
		QStringLiteral("realesrgan"),
		tr("Real-ESRGAN x4plus"),
		tr("Balanced general-purpose model for towns, buildings, and adventure map art."),
		tr("Built-in | General"),
		realEsrganSource,
		tr("BSD-3-Clause"),
		true,
		{bundledFile(QStringLiteral("realesrgan-x4plus.param")), bundledFile(QStringLiteral("realesrgan-x4plus.bin"))}
	);
	realEsrgan.requirements = tr("Built in. Runs locally with the ncnn backend on CPU or a compatible GPU; no separate model or Python runtime.");
	realEsrgan.features = tr("General-purpose 4x upscaling with clean edges and balanced texture across buildings, maps, portraits, and icons.");
	realEsrgan.speed = tr("Fastest available scheme; best throughput for large batches.");
	realEsrgan.quality = tr("Good, balanced quality. Clean shapes and edges; very fine texture may stay softer than SeedVR2.");

	Scheme & terrainSeam = addScheme(
		HighResModGenerator::EAlgorithm::TERRAIN_SEAM_HD,
		QStringLiteral("terrain-seam-hd"),
		tr("Terrain Seam HD"),
		tr("Built-in terrain-tile pipeline with xBRZ, fine grain, and edge seam blending."),
		tr("Built-in | Terrain"),
		QStringLiteral("https://github.com/vcmi/vcmi"),
		tr("GPL-2.0-or-later (VCMI)"),
		true,
		{}
	);
	terrainSeam.requirements = tr("Built in. No model download or GPU is required.");
	terrainSeam.features = tr("Dedicated to terrain tiles: xBRZ upscaling, target-resolution fine grain on grass, dirt, and swamp, per-frame tone normalization, and symmetric edge blending. Decorations and transparent overlay tiles retain plain xBRZ.");
	terrainSeam.speed = tr("Fast CPU-only generation.");
	terrainSeam.quality = tr("Produces HD Edition-like fine grain while preserving the original palette and reducing visible tile seams.");

	Scheme & gfpgan = addScheme(
		HighResModGenerator::EAlgorithm::GFPGAN,
		QStringLiteral("gfpgan"),
		tr("GFPGAN"),
		tr("Face enhancement pass after Real-ESRGAN x4plus. Detected faces are restored; other images are left unchanged."),
		tr("Face enhancement | Real-ESRGAN + GFPGAN"),
		QStringLiteral("https://github.com/TencentARC/GFPGAN"),
		tr("Apache-2.0 (GFPGAN); ONNX conversion by Face-Upscalers-ONNX"),
		false,
		{faceEnhancementFile()}
	);
	gfpgan.requirements = tr("Built in when bundled. Requires Real-ESRGAN x4plus; uses DirectML GPU when available with CPU fallback.");
	gfpgan.features = tr("Face-only restoration pass. Improves eyes, mouths, and facial structure; non-face areas stay as Real-ESRGAN output and alpha is preserved.");
	gfpgan.speed = tr("Fast on DirectML GPU, slower on CPU. Face detection runs on every image; restoration runs only when faces are found.");
	gfpgan.quality = tr("Best for hero and creature faces. Clearer facial detail; does not improve non-face textures.");

	const QString seedVr2Source = QStringLiteral("https://github.com/ByteDance-Seed/SeedVR");
	Scheme & seedVr2 = addScheme(
		HighResModGenerator::EAlgorithm::SEEDVR2_3B,
		QStringLiteral("seedvr2-3b"),
		tr("SeedVR2-3B INT8"),
		tr("One-step diffusion restoration environment for detailed buildings, maps, and portraits."),
		tr("Download | Detailed | Python worker"),
		seedVr2Source,
		tr("Apache-2.0 (SeedVR2); Comfy-Org repackaged weights"),
		false,
		{
			seedVr2File(
				QStringLiteral("seedvr2_3b_int8.safetensors"),
				QStringLiteral("diffusion_models/seedvr2_3b_int8_convrot.safetensors"),
				3458259704,
				QStringLiteral("c3dec8bcc5916843a8a858572970597462e1f2dc598d6dfd818f6cd40f53a157")
			),
			seedVr2File(
				QStringLiteral("ema_vae_fp16.safetensors"),
				QStringLiteral("vae/ema_vae_fp16.safetensors"),
				501324814,
				QStringLiteral("20678548f420d98d26f11442d3528f8b8c94e57ee046ef93dbb7633da8612ca1")
			),
		}
	);
	seedVr2.requirements = tr("Installs a local Python runtime with CUDA PyTorch, the SeedVR2 backend sources, and about 3.69 GiB of model weights. Requires a compatible NVIDIA GPU.");
	seedVr2.features = tr("One-step diffusion reconstruction that generates natural texture and structure instead of only sharpening edges.");
	seedVr2.speed = tr("Slowest available scheme; best for small, high-value batches.");
	seedVr2.quality = tr("Highest detail and texture recovery; strongest for buildings, maps, and portraits.");

	const QString kandinskySource = QStringLiteral("https://github.com/kandinskylab/kandinsky-image-sr");
	Scheme & kandinskyFlash = addScheme(
		HighResModGenerator::EAlgorithm::KANDINSKY_IMAGESR_20_FLASH,
		QStringLiteral("kandinsky-imagesr-2.0-flash"),
		tr("Kandinsky-ImageSR-2.0 Flash"),
		tr("One-step 2B diffusion super-resolution with wavelet color preservation and low VRAM usage."),
		tr("Download | Detailed & Fast | Python worker"),
		kandinskySource,
		tr("MIT (Kandinsky-ImageSR-2.0 Flash); Apache-2.0 (FLUX.1-schnell VAE)"),
		false,
		{
			huggingFaceFile(
				QStringLiteral("kandinsky-imagesr-2.0-flash/Kandinsky-ImageSR-2.0-Flash-Q8_0.gguf"),
				QStringLiteral("kandinskylab/Kandinsky-ImageSR-2.0-Flash-GGUF"),
				QStringLiteral("Kandinsky-ImageSR-2.0-Flash-Q8_0.gguf"),
				2198999776ll,
				QStringLiteral("44cc74a132d8f06a570b2ec6954d8542772bf0b54e9314bf576a871991af80b9")
			),
			huggingFaceFile(
				QStringLiteral("kandinsky-imagesr-2.0-flash/vae/diffusion_pytorch_model.safetensors"),
				QStringLiteral("kandinskylab/Kandinsky-ImageSR-2.0-Flash"),
				QStringLiteral("vae/diffusion_pytorch_model.safetensors"),
				167666902ll,
				QStringLiteral("f5b59a26851551b67ae1fe58d32e76486e1e812def4696a4bea97f16604d40a3")
			),
			huggingFaceFile(
				QStringLiteral("kandinsky-imagesr-2.0-flash/model_index.json"),
				QStringLiteral("kandinskylab/Kandinsky-ImageSR-2.0-Flash"),
				QStringLiteral("model_index.json"),
				477ll,
				QStringLiteral("30b0f0c5820935680b243b3b1e388cc57db06f2cfa2d41f091ebcb99b29bbab7")
			),
			huggingFaceFile(
				QStringLiteral("kandinsky-imagesr-2.0-flash/transformer/config.json"),
				QStringLiteral("kandinskylab/Kandinsky-ImageSR-2.0-Flash"),
				QStringLiteral("transformer/config.json"),
				2346ll,
				QStringLiteral("4e42214c8fc8bf9e7f6a394a28148d3a375089e03c7c1810d1b72ee8713e1837")
			),
			huggingFaceFile(
				QStringLiteral("kandinsky-imagesr-2.0-flash/vae/config.json"),
				QStringLiteral("kandinskylab/Kandinsky-ImageSR-2.0-Flash"),
				QStringLiteral("vae/config.json"),
				824ll,
				QStringLiteral("d37d708148a6d63f00080f2e9ab67904de8a52cb75b2601b1ca9dbd3674850a1")
			),
		}
	);
	kandinskyFlash.requirements = tr("Installs a local Python CUDA runtime with Diffusers >= 0.41, GGUF, and about 2.20 GiB of model weights (2B Q8_0 transformer + FLUX VAE). Fits fully inside 8 GiB VRAM without shared-memory spill.");
	kandinskyFlash.features = tr("Prompt-free one-step 2B diffusion upscaler with shared latent grid and wavelet low-frequency color preservation.");
	kandinskyFlash.speed = tr("2-3x faster than SeedVR2-3B on 8 GiB GPUs (about 0.6s per sprite/portrait, 14s per 3200x1496 town background).");
	kandinskyFlash.quality = tr("Top overall quality: sharp architecture, faithful hero/creature portraits, and clean battle sprites without facial artifacts.");

	Scheme & flux2 = addScheme(
		HighResModGenerator::EAlgorithm::SEEDVR2_3B,
		flux2SchemeId(),
		tr("FLUX.2-Klein 4B (AI Refine)"),
		tr("Post-upscale semantic refinement for full images or polygon-masked regions with automatic tiling."),
		tr("Download | AI Refine | Python worker"),
		QStringLiteral("https://huggingface.co/black-forest-labs/FLUX.2-klein-4B"),
		tr("Apache-2.0 (FLUX.2-Klein 4B, Qwen3-4B); GGUF by Unsloth; ComfyUI GPL-3.0"),
		false,
		{
			modelMirrorFile(
				QStringLiteral("flux2/diffusion_models/flux-2-klein-4b-Q4_K_M.gguf"),
				QStringLiteral("unsloth/FLUX.2-klein-4B-GGUF"),
				QStringLiteral("flux-2-klein-4b-Q4_K_M.gguf"),
				2604311104ll,
				QStringLiteral("0b25d143c8469b342bc5af3bce92b783bf6b0636d285f7b2f75e38af63af9a15")
			),
			modelMirrorFile(
				QStringLiteral("flux2/text_encoders/qwen_3_4b_fp8_mixed.safetensors"),
				QStringLiteral("Comfy-Org/Z-Image-Turbo"),
				QStringLiteral("split_files/text_encoders/qwen_3_4b_fp8_mixed.safetensors"),
				5631994051ll,
				QStringLiteral("72450b19758172c5a7273cf7de729d1c17e7f434a104a00167624cba94f68f15")
			),
			modelMirrorFile(
				QStringLiteral("flux2/vae/flux2-vae.safetensors"),
				QStringLiteral("Comfy-Org/flux2-dev"),
				QStringLiteral("split_files/vae/flux2-vae.safetensors"),
				336213556ll,
				QStringLiteral("d64f3a68e1cc4f9f4e29b6e0da38a0204fe9a49f2d4053f0ec1fa1ca02f9c4b5")
			),
		}
	);
	flux2.isRefineAddon = true;
	flux2.modelName = QStringLiteral("flux-2-klein-4b-Q4_K_M");
	flux2.requirements = tr("Installs or shares the local Python CUDA runtime (ComfyUI + ComfyUI-GGUF) and about 7.98 GiB of model weights (FLUX.2-Klein 4B Q4_K_M, Qwen3-4B FP8 text encoder, FLUX.2 VAE). Requires a compatible NVIDIA GPU.");
	flux2.features = tr("Semantic post-processing pass on full images or polygon-masked contours with automatic tiling and feathered blending.");
	flux2.speed = tr("Runs after upscaling only for resources with refine rules; typically 4-15s per tile on a compatible NVIDIA GPU.");
	flux2.quality = tr("Repairs localized upscaling artifacts such as distorted vegetation or dithering patterns while preserving surrounding pixels.");

	Scheme & qwen21 = addScheme(
		HighResModGenerator::EAlgorithm::SEEDVR2_3B,
		qwen21SchemeId(),
		tr("Qwen-Image-2.1 Turbo (AI Refine)"),
		tr("Multi-reference and single-image semantic editing model with strong silhouette alignment and texture transfer."),
		tr("Download | AI Refine | Shared ComfyUI runtime"),
		QStringLiteral("https://huggingface.co/Comfy-Org/Qwen-Image-2.1"),
		tr("Apache-2.0 (Qwen-Image-2.1, Qwen3-VL); GGUF by Unsloth; ComfyUI GPL-3.0"),
		false,
		{
			modelMirrorFile(
				QStringLiteral("flux2/diffusion_models/qwen-image-2.1-turbo-Q4_K_M.gguf"),
				QStringLiteral("unsloth/Qwen-Image-2.1-Turbo-GGUF"),
				QStringLiteral("qwen-image-2.1-turbo-Q4_K_M.gguf"),
				4199565120ll,
				QStringLiteral("8940e8b522af886e0c0f5afddf720e82dd223cb9a43580b5f61c4d740452ac20")
			),
			modelMirrorFile(
				QStringLiteral("flux2/text_encoders/qwen3vl_8b_w4a8.safetensors"),
				QStringLiteral("Comfy-Org/Qwen-Image-2.1"),
				QStringLiteral("text_encoders/qwen3vl_8b_w4a8.safetensors"),
				6312105364ll,
				QStringLiteral("7754425e55e7bea2bfde4dde59a4cc236cb44e5ee9c215ea66ef8d47012824eb")
			),
			modelMirrorFile(
				QStringLiteral("flux2/vae/qwen_image_2.1_vae_bf16.safetensors"),
				QStringLiteral("Comfy-Org/Qwen-Image-2.1"),
				QStringLiteral("vae/qwen_image_2.1_vae_bf16.safetensors"),
				675509688ll,
				QStringLiteral("bb21f7473051e1ac368515dd3f2e15cd44d7a11748ee8823e1ddca3e4876b7c9")
			),
		}
	);
	qwen21.isRefineAddon = true;
	qwen21.modelName = QStringLiteral("qwen-image-2.1-turbo-Q4_K_M");
	qwen21.requirements = tr("Shares the local ComfyUI + ComfyUI-GGUF CUDA Python runtime with FLUX.2-Klein 4B and installs about 10.42 GiB of model weights (Qwen-Image-2.1 Turbo Q4_K_M, Qwen3-VL 8B W4A8 text encoder, Qwen-Image-2.1 VAE). Requires a compatible NVIDIA GPU.");
	qwen21.features = tr("8-step semantic refine and dual-reference texture transfer (locks target silhouette/pose while transferring high-res reference appearance).");
	qwen21.speed = tr("Typically 25-35s per 512x512 image (warm) on an 8 GiB NVIDIA GPU after model load.");
	qwen21.quality = tr("High silhouette fidelity and material transfer across adventure sprites, creatures, and complex scene edits.");

	Scheme & birefnet = addScheme(
		HighResModGenerator::EAlgorithm::SEEDVR2_3B,
		birefnetSchemeId(),
		tr("BiRefNet (AI Matting)"),
		tr("High-resolution foreground alpha matting model for clean cutout edges after AI refinement."),
		tr("Download | AI Matting | Shared ComfyUI runtime"),
		QStringLiteral("https://huggingface.co/Comfy-Org/BiRefNet"),
		tr("MIT (BiRefNet); Comfy-Org safetensors conversion"),
		false,
		{
			modelMirrorFile(
				QStringLiteral("flux2/background_removal/birefnet.safetensors"),
				QStringLiteral("Comfy-Org/BiRefNet"),
				QStringLiteral("background_removal/birefnet.safetensors"),
				444473596ll,
				QStringLiteral("9ab37426bf4de0567af6b5d21b16151357149139362e6e8992021b8ce356a154")
			),
		}
	);
	birefnet.isRefineAddon = true;
	birefnet.modelName = QStringLiteral("birefnet.safetensors");
	birefnet.requirements = tr("Shares the local ComfyUI CUDA Python runtime with FLUX.2-Klein 4B and Qwen-Image-2.1 Turbo, and downloads about 424 MiB of BiRefNet weights.");
	birefnet.features = tr("Extracts clean anti-aliased foreground masks for refined sprites and transparent assets.");
	birefnet.speed = tr("Fast post-processing pass, typically under 1 second per image on GPU.");
	birefnet.quality = tr("Preserves thin weapon silhouettes and crisp edges without stair-stepped low-res alpha masks.");
}

const QVector<HighResSchemeManager::Scheme> & HighResSchemeManager::schemes() const
{
	return catalog;
}

const HighResSchemeManager::Scheme * HighResSchemeManager::schemeForAlgorithm(
	HighResModGenerator::EAlgorithm algorithm
) const
{
	for(const Scheme & scheme : catalog)
	{
		if(!scheme.isRefineAddon && scheme.algorithm == algorithm)
			return &scheme;
	}
	return nullptr;
}

const HighResSchemeManager::Scheme * HighResSchemeManager::schemeById(
	const QString & id
) const
{
	for(const Scheme & scheme : catalog)
	{
		if(scheme.id == id)
			return &scheme;
	}
	return nullptr;
}

void HighResSchemeManager::refreshBundledSchemeState()
{
	for(Scheme & scheme : catalog)
	{
		if(scheme.algorithm != HighResModGenerator::EAlgorithm::GFPGAN)
			continue;
		const QDir directory(builtInModelDirectory(scheme.algorithm));
		scheme.builtIn = !scheme.files.empty()
			&& std::all_of(
				scheme.files.begin(),
				scheme.files.end(),
				[&directory](const SchemeFile & file)
				{
					return fileMatches(
						directory.filePath(file.fileName),
						file
					);
				}
			);
	}
}

QString HighResSchemeManager::builtInModelDirectory(
	HighResModGenerator::EAlgorithm algorithm
) const
{
	const QDir applicationDirectory(QCoreApplication::applicationDirPath());
	if(algorithm == HighResModGenerator::EAlgorithm::GFPGAN)
		return applicationDirectory.filePath(QStringLiteral("highres/gfpgan/models"));
	return applicationDirectory.filePath(QStringLiteral("highres/realesrgan/models"));
}

QString HighResSchemeManager::defaultModelDirectory()
{
	const QString environment = qEnvironmentVariable("VCMI_HIGH_RES_MODEL_DIR").trimmed();
	if(!environment.isEmpty())
		return QDir::cleanPath(QDir(environment).absolutePath());

	const QString systemDrive = qEnvironmentVariable("SystemDrive").toUpper()
		+ QStringLiteral("/");
	QString existingPopulatedDir;
	int existingEntryCount = 0;
	QStorageInfo selected;
	qint64 selectedScore = -1;
	for(const QStorageInfo & storage : QStorageInfo::mountedVolumes())
	{
		if(!storage.isValid() || !storage.isReady() || storage.isReadOnly())
			continue;
		const QString candidate = QDir::cleanPath(
			QDir(storage.rootPath()).filePath(QStringLiteral("VCMI/highresgen/models"))
		);
		const QDir candidateDir(candidate);
		if(candidateDir.exists())
		{
			const int count = candidateDir.entryList(
				QDir::NoDotAndDotDot | QDir::Files | QDir::Dirs
			).size();
			if(count > existingEntryCount)
			{
				existingEntryCount = count;
				existingPopulatedDir = candidate;
			}
		}
		if(storage.bytesAvailable() < 512ll * 1024 * 1024)
			continue;
		const QString root = QDir::fromNativeSeparators(storage.rootPath());
		qint64 score = storage.bytesAvailable();
		if(!root.startsWith(systemDrive, Qt::CaseInsensitive))
			score += 1ll << 50;
		if(score > selectedScore)
		{
			selected = storage;
			selectedScore = score;
		}
	}
	if(!existingPopulatedDir.isEmpty())
		return existingPopulatedDir;
	if(selected.isValid())
	{
		return QDir::cleanPath(
			QDir(selected.rootPath()).filePath(QStringLiteral("VCMI/highresgen/models"))
		);
	}
	return QDir::cleanPath(
		QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
			.filePath(QStringLiteral("models"))
	);
}

bool HighResSchemeManager::fileMatches(
	const QString & path,
	const SchemeFile & file
)
{
	const QFileInfo info(path);
	if(!info.isFile())
		return false;
	return file.bytes <= 0 || info.size() == file.bytes;
}

HighResSchemeManager::Status HighResSchemeManager::computeStatus(
	const Scheme & scheme
) const
{
	Status status;
	status.scheme = scheme;
	status.totalFiles = static_cast<int>(scheme.files.size());
	status.downloadBytes = scheme.downloadBytes();
	const QDir directory(
		scheme.builtIn
			? builtInModelDirectory(scheme.algorithm)
			: modelsDirectory
	);
	for(const SchemeFile & file : scheme.files)
	{
		const QFileInfo info(directory.filePath(file.fileName));
		if(fileMatches(info.absoluteFilePath(), file))
		{
			++status.installedFiles;
			status.installedBytes += std::max<qint64>(0, info.size());
		}
	}

	if(scheme.builtIn)
	{
		status.state = status.installedFiles == status.totalFiles
			? EState::BUILT_IN
			: EState::MISSING_FILES;
		status.message = status.state == EState::BUILT_IN
			? tr("Built-in and ready")
			: tr("Bundled model files are missing. Reinstall the application.");
		return status;
	}

	if(activeId == scheme.id)
	{
		status.state = EState::DOWNLOADING;
		status.progress = !installingRuntime && activeTotalBytes > 0
			? static_cast<int>(
				std::clamp(
					(activeCompletedBytes + activeCurrentBytes) * 100 / activeTotalBytes,
				0LL,
					100LL
				)
			)
			: installingRuntime ? -1 : 0;
		status.message = installingRuntime && !runtimeStatusMessage.isEmpty()
			? runtimeStatusMessage
			: tr("Downloading (%1%)").arg(std::max(0, status.progress));
		return status;
	}

	if(errors.contains(scheme.id))
	{
		status.state = EState::ERROR;
		status.message = errors.value(scheme.id);
		return status;
	}

	if(requiresPythonRuntime(scheme)
		&& status.installedFiles == status.totalFiles
		&& !runtimeReadyFor(scheme))
	{
		status.state = EState::NOT_INSTALLED;
		status.message = tr("Model files installed; Python environment missing");
	}
	else if(status.installedFiles == status.totalFiles)
	{
		status.state = EState::READY;
		status.message = tr("Ready");
	}
	else
	{
		status.state = EState::NOT_INSTALLED;
		status.message = status.installedFiles > 0
			? tr("Incomplete (%1/%2 files)").arg(status.installedFiles).arg(status.totalFiles)
			: tr("Not installed");
	}
	return status;
}

bool HighResSchemeManager::seedVr2RuntimeReady() const
{
	return seedVr2RuntimeDirectoryReady(modelsDirectory);
}

bool HighResSchemeManager::kandinskyRuntimeReady() const
{
	return kandinskyRuntimeDirectoryReady(modelsDirectory);
}

bool HighResSchemeManager::flux2RuntimeReady() const
{
	return flux2RuntimeDirectoryReady(modelsDirectory);
}

bool HighResSchemeManager::usesComfyRuntime(const Scheme & scheme)
{
	return scheme.id == flux2SchemeId()
		|| scheme.id == qwen21SchemeId()
		|| scheme.id == birefnetSchemeId();
}

bool HighResSchemeManager::hasAnyComfySchemeReady() const
{
	return isSchemeReady(flux2SchemeId())
		|| isSchemeReady(qwen21SchemeId())
		|| isSchemeReady(birefnetSchemeId());
}

bool HighResSchemeManager::requiresPythonRuntime(const Scheme & scheme)
{
	return usesComfyRuntime(scheme)
		|| (!scheme.isRefineAddon
			&& (scheme.algorithm == HighResModGenerator::EAlgorithm::SEEDVR2_3B
				|| scheme.algorithm
					== HighResModGenerator::EAlgorithm::KANDINSKY_IMAGESR_20_FLASH));
}

QString HighResSchemeManager::runtimeDirectoryName(const Scheme & scheme)
{
	if(usesComfyRuntime(scheme))
		return QStringLiteral("flux2-runtime");
	if(!scheme.isRefineAddon
		&& scheme.algorithm
			== HighResModGenerator::EAlgorithm::KANDINSKY_IMAGESR_20_FLASH)
	{
		return QStringLiteral("kandinsky-runtime");
	}
	return QStringLiteral("seedvr2-runtime");
}

bool HighResSchemeManager::runtimeReadyFor(const Scheme & scheme) const
{
	if(usesComfyRuntime(scheme))
		return flux2RuntimeReady();
	if(!scheme.isRefineAddon
		&& scheme.algorithm
			== HighResModGenerator::EAlgorithm::KANDINSKY_IMAGESR_20_FLASH)
	{
		return kandinskyRuntimeReady();
	}
	if(!scheme.isRefineAddon
		&& scheme.algorithm == HighResModGenerator::EAlgorithm::SEEDVR2_3B)
	{
		return seedVr2RuntimeReady();
	}
	return true;
}

HighResSchemeManager::Status HighResSchemeManager::statusForAlgorithm(
	HighResModGenerator::EAlgorithm algorithm
) const
{
	const Scheme * scheme = schemeForAlgorithm(algorithm);
	if(scheme == nullptr)
	{
		Status missing;
		missing.message = tr("Unknown scheme");
		return missing;
	}
	return computeStatus(*scheme);
}

HighResSchemeManager::Status HighResSchemeManager::statusById(
	const QString & id
) const
{
	const Scheme * scheme = schemeById(id);
	if(scheme == nullptr)
	{
		Status missing;
		missing.message = tr("Unknown scheme");
		return missing;
	}
	return computeStatus(*scheme);
}

QVector<HighResSchemeManager::Status> HighResSchemeManager::statuses() const
{
	QVector<Status> result;
	result.reserve(catalog.size());
	for(const Scheme & scheme : catalog)
		result.push_back(computeStatus(scheme));
	return result;
}

bool HighResSchemeManager::isReady(
	HighResModGenerator::EAlgorithm algorithm
) const
{
	const Status status = statusForAlgorithm(algorithm);
	return status.state == EState::BUILT_IN || status.state == EState::READY;
}

bool HighResSchemeManager::isSchemeReady(const QString & schemeId) const
{
	const Status status = statusById(schemeId);
	return status.state == EState::BUILT_IN || status.state == EState::READY;
}

QString HighResSchemeManager::flux2SchemeId()
{
	return QStringLiteral("flux2-klein-4b");
}

QString HighResSchemeManager::qwen21SchemeId()
{
	return QStringLiteral("qwen-image-2.1-turbo");
}

QString HighResSchemeManager::birefnetSchemeId()
{
	return QStringLiteral("birefnet");
}

QString HighResSchemeManager::modelDirectoryFor(
	HighResModGenerator::EAlgorithm algorithm
) const
{
	const Scheme * scheme = schemeForAlgorithm(algorithm);
	if(scheme != nullptr && scheme->builtIn)
		return QDir::cleanPath(
			QDir(builtInModelDirectory(algorithm)).absolutePath()
		);
	return modelsDirectory;
}

QString HighResSchemeManager::modelDirectoryForScheme(
	const QString & schemeId
) const
{
	const Scheme * scheme = schemeById(schemeId);
	if(scheme != nullptr && scheme->builtIn)
		return QDir::cleanPath(
			QDir(builtInModelDirectory(scheme->algorithm)).absolutePath()
		);
	return modelsDirectory;
}

QString HighResSchemeManager::flux2ModelsDirectory() const
{
	return QDir::cleanPath(
		QDir(modelsDirectory).filePath(QStringLiteral("flux2"))
	);
}

QString HighResSchemeManager::flux2ComfyDirectory() const
{
	return QDir::cleanPath(
		QDir(modelsDirectory).filePath(QStringLiteral("flux2-runtime/comfyui"))
	);
}

QString HighResSchemeManager::flux2PythonExecutable() const
{
	return QDir::cleanPath(
		QDir(modelsDirectory).filePath(
			QStringLiteral("flux2-runtime/venv/Scripts/python.exe")
		)
	);
}

QString HighResSchemeManager::modelDirectory() const
{
	return modelsDirectory;
}

bool HighResSchemeManager::setModelDirectory(
	const QString & path,
	QString & error
)
{
	if(isDownloading())
	{
		error = tr("Cancel the active download before changing the storage folder.");
		return false;
	}
	const QString normalized = QDir::cleanPath(QDir(path.trimmed()).absolutePath());
	if(path.trimmed().isEmpty() || !prepareWritableDirectory(normalized))
	{
		error = tr("The selected folder is not writable: %1").arg(normalized);
		return false;
	}
	modelsDirectory = normalized;
	errors.clear();
	QSettings(QStringLiteral("VCMI"), QStringLiteral("HighResGenerator"))
		.setValue(QStringLiteral("schemes/modelDirectory"), modelsDirectory);
	emit modelDirectoryChanged(modelsDirectory);
	emit schemesChanged();
	return true;
}

bool HighResSchemeManager::checkDiskSpace(
	const Scheme & scheme,
	QString & error
) const
{
	QStorageInfo storage(modelsDirectory);
	if(!storage.isValid() || !storage.isReady())
		storage = QStorageInfo(QFileInfo(modelsDirectory).absolutePath());
	if(!storage.isValid() || !storage.isReady())
		return true;

	qint64 required = scheme.downloadBytes() + storageReserveBytes;
	if(requiresPythonRuntime(scheme) && !runtimeReadyFor(scheme))
	{
		required += 8ll * 1024 * 1024 * 1024;
	}
	if(storage.bytesAvailable() >= required)
		return true;

	const QLocale locale;
	error = tr("Not enough disk space in %1. Need %2, available %3.")
		.arg(
			QDir::toNativeSeparators(modelsDirectory),
			locale.formattedDataSize(required),
			locale.formattedDataSize(storage.bytesAvailable())
		);
	return false;
}

QString HighResSchemeManager::partPath(const SchemeFile & file) const
{
	return QDir(modelsDirectory).filePath(file.fileName + QStringLiteral(".part"));
}

QString HighResSchemeManager::hashFile(const QString & path)
{
	QFile file(path);
	if(!file.open(QIODevice::ReadOnly))
		return {};
	QCryptographicHash hash(QCryptographicHash::Sha256);
	while(!file.atEnd())
	{
		const QByteArray chunk = file.read(1024 * 1024);
		if(!chunk.isEmpty())
			hash.addData(chunk);
	}
	return QString::fromLatin1(hash.result().toHex());
}

bool HighResSchemeManager::install(const QString & schemeId, QString & error)
{
	if(isDownloading())
	{
		error = tr("Another scheme is downloading. Wait for it to finish or cancel it first.");
		return false;
	}
	const Scheme * scheme = schemeById(schemeId);
	if(scheme == nullptr)
	{
		error = tr("The selected scheme was not found.");
		return false;
	}
	if(scheme->builtIn)
	{
		error = tr("This scheme is bundled with the application.");
		return false;
	}
	if(!prepareWritableDirectory(modelsDirectory))
	{
		error = tr("The model folder is not writable: %1").arg(modelsDirectory);
		return false;
	}
	if(!checkDiskSpace(*scheme, error))
		return false;

	const bool modelsInstalled = std::all_of(
		scheme->files.begin(),
		scheme->files.end(),
		[this](const SchemeFile & file)
		{
			return fileMatches(
				QDir(modelsDirectory).filePath(file.fileName),
				file
			);
		}
	);
	if(modelsInstalled
		&& (!requiresPythonRuntime(*scheme) || runtimeReadyFor(*scheme)))
	{
		error = tr("This scheme is already installed.");
		return false;
	}

	errors.remove(schemeId);
	activeId = schemeId;
	activeFileIndex = 0;
	activeUrlAttempt = 0;
	activeCompletedBytes = 0;
	activeCurrentBytes = 0;
	activeTotalBytes = 0;
	installingRuntime = false;
	runtimeStatusMessage.clear();
	runtimeStdoutBuffer.clear();
	for(const SchemeFile & file : scheme->files)
	{
		const QString targetPath = QDir(modelsDirectory).filePath(file.fileName);
		if(fileMatches(targetPath, file))
		{
			activeCompletedBytes += std::max<qint64>(0, file.bytes);
			++activeFileIndex;
		}
		else
		{
			break;
		}
	}
	activeTotalBytes = scheme->downloadBytes();
	emit schemesChanged();
	if(activeFileIndex >= scheme->files.size())
	{
		if(requiresPythonRuntime(*scheme)
			&& !runtimeReadyFor(*scheme)
			&& startPythonRuntimeSetup(*scheme))
		{
			return true;
		}
		if(activeId == schemeId)
			finishSchemeInstall();
		return true;
	}
	startFileRequest();
	return true;
}

void HighResSchemeManager::startFileRequest()
{
	const Scheme * scheme = schemeById(activeId);
	if(scheme == nullptr
		|| activeFileIndex < 0
		|| activeFileIndex >= scheme->files.size())
	{
		failActiveDownload(tr("The scheme file list is invalid."));
		return;
	}
	const SchemeFile & file = scheme->files.at(activeFileIndex);
	const QUrl url = activeUrlAttempt == 0 ? file.primaryUrl : file.fallbackUrl;
	if(!url.isValid())
	{
		failActiveDownload(tr("The download URL for %1 is invalid.").arg(file.fileName));
		return;
	}

	const QString partialPath = partPath(file);
	if(!QDir().mkpath(QFileInfo(partialPath).absolutePath()))
	{
		failActiveDownload(
			tr("Failed to create folder for %1.").arg(file.fileName)
		);
		return;
	}
	QFile::remove(partialPath);

	QString curlExecutable = QStandardPaths::findExecutable(QStringLiteral("curl.exe"));
	if(curlExecutable.isEmpty())
	{
		const QString systemRoot = qEnvironmentVariable(
			"SystemRoot",
			QStringLiteral("C:\\Windows")
		);
		const QString candidate = QDir(systemRoot).filePath(
			QStringLiteral("System32/curl.exe")
		);
		if(QFileInfo(candidate).isFile())
			curlExecutable = QFileInfo(candidate).absoluteFilePath();
	}
	if(curlExecutable.isEmpty())
	{
		failActiveDownload(
			tr("HTTPS download support is unavailable: Windows curl.exe was not found.")
		);
		return;
	}
	activeCurrentBytes = 0;

	QStringList arguments{
		QStringLiteral("--fail"),
		QStringLiteral("--location"),
		QStringLiteral("--silent"),
		QStringLiteral("--show-error"),
		QStringLiteral("--connect-timeout"),
		QStringLiteral("20"),
		QStringLiteral("--retry"),
		QStringLiteral("2"),
		QStringLiteral("--retry-delay"),
		QStringLiteral("1"),
		QStringLiteral("--user-agent"),
		QStringLiteral("VCMI-HighResGenerator/1.0"),
		QStringLiteral("--output"),
		partialPath,
		url.toString(QUrl::FullyEncoded),
	};
	auto * process = new QProcess(this);
	process->setProcessChannelMode(QProcess::SeparateChannels);
	activeProcess = process;
	connect(
		process,
		QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
		this,
		[this, process](int exitCode, QProcess::ExitStatus exitStatus)
		{
			finishProcess(
				process,
				exitCode,
				exitStatus == QProcess::NormalExit
			);
		}
	);
	connect(
		process,
		&QProcess::errorOccurred,
		this,
		[this, process](QProcess::ProcessError processError)
		{
			if(processError == QProcess::FailedToStart)
				finishProcess(process, -1, false);
		}
	);
	process->start(curlExecutable, arguments);
	if(activeProcess == process)
		progressTimer->start();
}

QString HighResSchemeManager::partPathForActive() const
{
	const Scheme * scheme = schemeById(activeId);
	if(scheme == nullptr
		|| activeFileIndex < 0
		|| activeFileIndex >= scheme->files.size())
	{
		return modelsDirectory;
	}
	return partPath(scheme->files.at(activeFileIndex));
}

void HighResSchemeManager::updateActiveProgress()
{
	if(activeProcess == nullptr || activeId.isEmpty() || installingRuntime)
		return;
	const QFileInfo partial(partPathForActive());
	activeCurrentBytes = partial.isFile() ? partial.size() : 0;
	emit downloadProgress(
		activeId,
		activeCompletedBytes + activeCurrentBytes,
		activeTotalBytes
	);
}

void HighResSchemeManager::finishProcess(
	QProcess * process,
	int exitCode,
	bool normalExit
)
{
	if(process != activeProcess)
	{
		process->deleteLater();
		return;
	}
	progressTimer->stop();
	if(installingRuntime)
	{
		appendPythonRuntimeOutput();
		const QString errorOutput = QString::fromLocal8Bit(
			process->readAllStandardError()
		).trimmed();
		activeProcess = nullptr;
		process->deleteLater();
		finishPythonRuntimeSetup(exitCode, normalExit, errorOutput);
		return;
	}

	const Scheme * scheme = schemeById(activeId);
	if(scheme == nullptr
		|| activeFileIndex < 0
		|| activeFileIndex >= scheme->files.size())
	{
		activeProcess = nullptr;
		process->deleteLater();
		failActiveDownload(tr("The scheme file list is invalid."));
		return;
	}
	const SchemeFile & file = scheme->files.at(activeFileIndex);
	const QString partialPath = partPath(file);
	const QString errorOutput = QString::fromLocal8Bit(
		process->readAllStandardError()
	).trimmed();
	activeProcess = nullptr;
	process->deleteLater();

	const QFileInfo downloaded(partialPath);
	if(downloaded.isFile())
		activeCurrentBytes = downloaded.size();
	if(!normalExit || exitCode != 0)
	{
		QFile::remove(partialPath);
		if(activeUrlAttempt == 0 && file.fallbackUrl.isValid())
		{
			activeUrlAttempt = 1;
			startFileRequest();
			return;
		}
		failActiveDownload(
			errorOutput.isEmpty()
				? tr("Download failed with exit code %1.").arg(exitCode)
				: tr("Download failed: %1").arg(errorOutput)
		);
		return;
	}

	const QString validationError = !downloaded.isFile()
		? tr("The downloaded file is missing.")
		: file.bytes > 0 && downloaded.size() != file.bytes
			? tr("The downloaded file has an unexpected size (%1 instead of %2 bytes).")
				.arg(downloaded.size())
				.arg(file.bytes)
			: QString();
	if(!validationError.isEmpty())
	{
		QFile::remove(partialPath);
		if(activeUrlAttempt == 0 && file.fallbackUrl.isValid())
		{
			activeUrlAttempt = 1;
			startFileRequest();
			return;
		}
		failActiveDownload(validationError);
		return;
	}

	const QString actualHash = hashFile(partialPath);
	if(actualHash.compare(file.sha256, Qt::CaseInsensitive) != 0)
	{
		QFile::remove(partialPath);
		if(activeUrlAttempt == 0 && file.fallbackUrl.isValid())
		{
			activeUrlAttempt = 1;
			startFileRequest();
			return;
		}
		failActiveDownload(tr("SHA-256 verification failed for %1.").arg(file.fileName));
		return;
	}

	const QString targetPath = QDir(modelsDirectory).filePath(file.fileName);
	QDir().mkpath(QFileInfo(targetPath).absolutePath());
	QFile::remove(targetPath);
	if(!QFile::rename(partialPath, targetPath))
	{
		QFile::remove(partialPath);
		failActiveDownload(tr("Unable to install %1.").arg(targetPath));
		return;
	}
	completeFile();
}

void HighResSchemeManager::completeFile()
{
	const Scheme * scheme = schemeById(activeId);
	if(scheme == nullptr)
		return;
	const SchemeFile & file = scheme->files.at(activeFileIndex);
	activeCompletedBytes += file.bytes;
	activeCurrentBytes = 0;
	activeUrlAttempt = 0;
	++activeFileIndex;
	if(activeFileIndex >= scheme->files.size())
	{
		if(requiresPythonRuntime(*scheme) && !runtimeReadyFor(*scheme))
		{
			emit downloadProgress(activeId, activeCompletedBytes, activeTotalBytes);
			if(!startPythonRuntimeSetup(*scheme) && activeId == scheme->id)
				finishSchemeInstall();
			return;
		}
		finishSchemeInstall();
		return;
	}
	emit downloadProgress(activeId, activeCompletedBytes, activeTotalBytes);
	startFileRequest();
}

void HighResSchemeManager::finishSchemeInstall()
{
	const QString completedId = activeId;
	activeId.clear();
	activeFileIndex = -1;
	activeUrlAttempt = 0;
	activeCompletedBytes = 0;
	activeCurrentBytes = 0;
	activeTotalBytes = 0;
	installingRuntime = false;
	runtimeStatusMessage.clear();
	runtimeStdoutBuffer.clear();
	emit schemesChanged();
	if(!completedId.isEmpty())
		emit downloadFinished(completedId);
}

bool HighResSchemeManager::startPythonRuntimeSetup(const Scheme & scheme)
{
	const QString pythonExecutable = findPythonExecutable();
	if(pythonExecutable.isEmpty())
	{
		failActiveDownload(
			tr("Python 3 was not found. Install Python 3.11 or newer and try again.")
		);
		return false;
	}

	const bool isComfyRuntime = usesComfyRuntime(scheme);
	const bool isKandinskyRuntime = !isComfyRuntime
		&& !scheme.isRefineAddon
		&& scheme.algorithm
			== HighResModGenerator::EAlgorithm::KANDINSKY_IMAGESR_20_FLASH;
	const QString runtimeName = runtimeDirectoryName(scheme);
	const QDir runtimeDirectory(QDir(modelsDirectory).filePath(runtimeName));
	if(!QDir().mkpath(runtimeDirectory.absolutePath()))
	{
		failActiveDownload(
			tr("Failed to create the %1 runtime directory: %2")
				.arg(scheme.name, runtimeDirectory.absolutePath())
		);
		return false;
	}

	installingRuntime = true;
	runtimeStatusMessage = isComfyRuntime
		? tr("Preparing shared ComfyUI Python environment...")
		: isKandinskyRuntime
			? tr("Preparing Kandinsky-ImageSR-2.0 Flash Python environment...")
			: tr("Preparing SeedVR2 Python environment...");
	runtimeStdoutBuffer.clear();
	activeCompletedBytes = 0;
	activeCurrentBytes = 0;
	activeTotalBytes = 0;
	emit schemesChanged();

	QStringList arguments{
		QStringLiteral("-u"),
		QStringLiteral("-c"),
		isComfyRuntime
			? flux2BootstrapScript()
			: isKandinskyRuntime
				? kandinskyBootstrapScript()
				: seedVr2BootstrapScript(),
		QStringLiteral("--models-dir"),
		modelsDirectory,
	};
	if(!isComfyRuntime && !isKandinskyRuntime)
	{
		const QString workerScript = findSeedVr2WorkerScript();
		if(!workerScript.isEmpty())
		{
			arguments.push_back(QStringLiteral("--worker-script"));
			arguments.push_back(workerScript);
		}
	}

	auto * process = new QProcess(this);
	process->setProcessChannelMode(QProcess::SeparateChannels);
	process->setWorkingDirectory(modelsDirectory);
	activeProcess = process;
	connect(
		process,
		&QProcess::readyReadStandardOutput,
		this,
		&HighResSchemeManager::appendPythonRuntimeOutput
	);
	connect(
		process,
		QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
		this,
		[this, process](int exitCode, QProcess::ExitStatus exitStatus)
		{
			finishProcess(
				process,
				exitCode,
				exitStatus == QProcess::NormalExit
			);
		}
	);
	connect(
		process,
		&QProcess::errorOccurred,
		this,
		[this, process](QProcess::ProcessError processError)
		{
			if(processError == QProcess::FailedToStart)
				finishProcess(process, -1, false);
		}
	);
	process->start(pythonExecutable, arguments);
	if(!process->waitForStarted(5000))
	{
		if(activeProcess == process)
			finishProcess(process, -1, false);
		return false;
	}
	return true;
}

void HighResSchemeManager::appendPythonRuntimeOutput()
{
	if(activeProcess == nullptr)
		return;
	runtimeStdoutBuffer += QString::fromUtf8(
		activeProcess->readAllStandardOutput()
	);
	while(true)
	{
		const int newline = runtimeStdoutBuffer.indexOf(QLatin1Char('\n'));
		if(newline < 0)
			break;
		QString line = runtimeStdoutBuffer.left(newline).trimmed();
		runtimeStdoutBuffer.remove(0, newline + 1);
		if(line.startsWith(QStringLiteral("VCMI_STAGE|")))
		{
			const QStringList parts = line.split(QLatin1Char('|'));
			if(parts.size() >= 3)
			{
				runtimeStatusMessage = parts.mid(2).join(QLatin1Char('|')).trimmed();
				if(!runtimeStatusMessage.isEmpty())
					emit schemesChanged();
			}
		}
	}
}

void HighResSchemeManager::finishPythonRuntimeSetup(
	int exitCode,
	bool normalExit,
	const QString & errorOutput
)
{
	const Scheme * scheme = schemeById(activeId);
	const QString label = scheme != nullptr ? scheme->name : activeId;
	const QString runtimeName = scheme != nullptr
		? runtimeDirectoryName(*scheme)
		: QStringLiteral("seedvr2-runtime");
	if(!normalExit || exitCode != 0)
	{
		QString details = errorOutput.trimmed();
		if(details.isEmpty())
		{
			const QFileInfo logFile(
				QDir(modelsDirectory)
					.filePath(runtimeName + QStringLiteral("/install.log"))
			);
			if(logFile.isFile())
			{
				QFile file(logFile.absoluteFilePath());
				if(file.open(QIODevice::ReadOnly))
					details = QString::fromUtf8(file.readAll()).trimmed();
			}
		}
		if(details.size() > 4000)
			details = details.right(4000);
		failActiveDownload(
			details.isEmpty()
				? tr("%1 environment setup failed with exit code %2.")
					.arg(label)
					.arg(exitCode)
				: tr("%1 environment setup failed:\n%2").arg(label, details)
		);
		return;
	}
	if(scheme == nullptr || !runtimeReadyFor(*scheme))
	{
		failActiveDownload(
			tr("%1 environment setup finished, but the runtime is incomplete.")
				.arg(label)
		);
		return;
	}
	finishSchemeInstall();
}

void HighResSchemeManager::failActiveDownload(const QString & error)
{
	const QString failedId = activeId;
	abortActiveDownload();
	if(!failedId.isEmpty())
	{
		errors.insert(failedId, error);
		emit downloadFailed(failedId, error);
	}
	emit schemesChanged();
}

void HighResSchemeManager::abortActiveDownload()
{
	progressTimer->stop();
	if(activeProcess != nullptr)
	{
		activeProcess->disconnect(this);
		activeProcess->kill();
		activeProcess->waitForFinished(2000);
		activeProcess->deleteLater();
		activeProcess = nullptr;
	}
	if(!activeId.isEmpty())
	{
		const Scheme * scheme = schemeById(activeId);
		if(scheme != nullptr
			&& activeFileIndex >= 0
			&& activeFileIndex < scheme->files.size())
		{
			QFile::remove(partPath(scheme->files.at(activeFileIndex)));
		}
	}
	activeId.clear();
	activeFileIndex = -1;
	activeUrlAttempt = 0;
	activeCompletedBytes = 0;
	activeCurrentBytes = 0;
	activeTotalBytes = 0;
	installingRuntime = false;
	runtimeStatusMessage.clear();
	runtimeStdoutBuffer.clear();
}

void HighResSchemeManager::cancel(const QString & schemeId)
{
	if(activeId != schemeId)
		return;
	abortActiveDownload();
	emit schemesChanged();
}

bool HighResSchemeManager::remove(const QString & schemeId, QString & error)
{
	if(isDownloading())
	{
		error = tr("Cancel the active download before removing a scheme.");
		return false;
	}
	const Scheme * scheme = schemeById(schemeId);
	if(scheme == nullptr || scheme->builtIn)
	{
		error = tr("Built-in schemes cannot be removed.");
		return false;
	}
	for(const SchemeFile & file : scheme->files)
		QFile::remove(QDir(modelsDirectory).filePath(file.fileName));
	if(usesComfyRuntime(*scheme))
	{
		// Only remove shared ComfyUI directories when no other ComfyUI scheme keeps installed files.
		const bool otherComfySchemeInstalled = std::any_of(
			catalog.begin(),
			catalog.end(),
			[this, &schemeId](const Scheme & other)
			{
				if(other.id == schemeId || !usesComfyRuntime(other))
					return false;
				return std::any_of(
					other.files.begin(),
					other.files.end(),
					[this](const SchemeFile & file)
					{
						return QFileInfo(QDir(modelsDirectory).filePath(file.fileName)).isFile();
					}
				);
			}
		);
		if(!otherComfySchemeInstalled)
		{
			QDir flux2Directory(flux2ModelsDirectory());
			if(flux2Directory.exists())
				flux2Directory.removeRecursively();
			QDir runtimeDirectory(
				QDir(modelsDirectory).filePath(runtimeDirectoryName(*scheme))
			);
			if(runtimeDirectory.exists()
				&& !runtimeDirectory.removeRecursively())
			{
				error = tr("Failed to remove the %1 runtime: %2")
					.arg(scheme->name, runtimeDirectory.absolutePath());
				return false;
			}
		}
	}
	else if(requiresPythonRuntime(*scheme))
	{
		QDir runtimeDirectory(
			QDir(modelsDirectory).filePath(runtimeDirectoryName(*scheme))
		);
		if(runtimeDirectory.exists()
			&& !runtimeDirectory.removeRecursively())
		{
			error = tr("Failed to remove the %1 runtime: %2")
				.arg(scheme->name, runtimeDirectory.absolutePath());
			return false;
		}
	}
	errors.remove(schemeId);
	emit schemesChanged();
	return true;
}

bool HighResSchemeManager::isDownloading() const
{
	return !activeId.isEmpty();
}

QString HighResSchemeManager::activeSchemeId() const
{
	return activeId;
}

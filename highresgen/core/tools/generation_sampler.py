#!/usr/bin/env python3
"""Sample HD graphics generation records and emit planning statistics."""

from __future__ import annotations

import argparse
import csv
import ctypes
import hashlib
import json
import math
import os
import platform
import random
import re
import shutil
import subprocess
import sys
import tempfile
import time
from collections import Counter, defaultdict
from pathlib import Path
from typing import Any, Dict, Iterable, List, Mapping, Optional, Sequence, Tuple

try:
    from PIL import Image, ImageFilter, ImageStat
except ImportError:
    Image = None
    ImageFilter = None
    ImageStat = None


NUMERIC_FIELDS = (
    "scale",
    "width",
    "height",
    "frames",
    "source_bytes",
    "output_bytes",
    "prepare_ms",
    "backend_ms",
    "finalize_ms",
    "duration_ms",
    "source_read_ms",
    "source_decode_ms",
    "prepare_cpu_ms",
    "input_write_ms",
    "backend_read_ms",
    "resize_ms",
    "mask_ms",
    "encode_ms",
    "commit_ms",
    "total_ns",
    "total_us",
    "source_read_us",
    "decode_prepare_us",
    "backend_x4_us",
    "scale_mask_us",
    "encode_us",
    "commit_us",
    "worker_count",
    "memory_total_bytes",
    "memory_available_bytes",
    "disk_free_bytes",
)

PHASE_FIELDS = (
    "prepare_ms",
    "backend_ms",
    "finalize_ms",
    "duration_ms",
    "source_read_ms",
    "source_decode_ms",
    "prepare_cpu_ms",
    "input_write_ms",
    "backend_read_ms",
    "resize_ms",
    "mask_ms",
    "encode_ms",
    "commit_ms",
)

IMAGE_METRIC_FIELDS = (
    "actual_width",
    "actual_height",
    "dimensions_match",
    "image_alpha_coverage",
    "image_entropy",
    "image_edge_density",
    "image_unique_color_ratio",
)


def parse_int(value: Any) -> int:
    try:
        return int(float(str(value).strip()))
    except (TypeError, ValueError):
        return 0


def parse_float(value: Any) -> Optional[float]:
    try:
        result = float(str(value).strip())
    except (TypeError, ValueError):
        return None
    return result if math.isfinite(result) else None


def percentile(values: Sequence[float], fraction: float) -> Optional[float]:
    if not values:
        return None
    ordered = sorted(values)
    if len(ordered) == 1:
        return ordered[0]
    position = (len(ordered) - 1) * fraction
    lower = int(math.floor(position))
    upper = int(math.ceil(position))
    if lower == upper:
        return ordered[lower]
    weight = position - lower
    return ordered[lower] * (1 - weight) + ordered[upper] * weight


def json_safe(value: Any) -> Any:
    if isinstance(value, Path):
        return str(value)
    if isinstance(value, dict):
        return {str(key): json_safe(item) for key, item in value.items()}
    if isinstance(value, (list, tuple)):
        return [json_safe(item) for item in value]
    return value


def stable_seed(value: str, seed: int) -> int:
    digest = hashlib.sha256(f"{seed}|{value}".encode("utf-8")).digest()
    return int.from_bytes(digest[:8], "little")


def read_generation_records(csv_path: Path) -> Tuple[List[Dict[str, Any]], Dict[str, int]]:
    latest: Dict[Tuple[int, str], Dict[str, Any]] = {}
    counts: Counter[str] = Counter()

    with csv_path.open("r", encoding="utf-8-sig", newline="") as handle:
        reader = csv.DictReader(handle)
        if not reader.fieldnames:
            raise RuntimeError(f"No header found in {csv_path}")
        new_format = "kind" in reader.fieldnames and (
            "total_ns" in reader.fieldnames or "total_us" in reader.fieldnames
        )

        for raw in reader:
            counts["csv_rows"] += 1
            event = (raw.get("event") or "").strip()
            if event and event != "file":
                continue

            output = (raw.get("output") or "").replace("\\", "/").strip()
            lower_output = output.lower()
            kind = (raw.get("kind") or "").strip()
            if kind == "animation_decode":
                continue
            if new_format:
                if not output and kind not in ("image", "animation_frame"):
                    continue
            elif not lower_output.endswith((".png", ".json")):
                continue

            row: Dict[str, Any] = dict(raw)
            for field in NUMERIC_FIELDS:
                row[field] = parse_int(raw.get(field))
            if new_format:
                duration_ns = (
                    parse_int(raw.get("total_us")) * 1_000
                    if "total_us" in raw
                    else parse_int(raw.get("total_ns"))
                )
                row["total_ns"] = duration_ns
                row["duration_ms"] = duration_ns / 1_000_000
                for source, target in (
                    ("source_read", "source_read_ms"),
                    ("decode_prepare", "source_decode_ms"),
                    ("backend_x4", "backend_ms"),
                    ("scale_mask", "resize_ms"),
                    ("encode", "encode_ms"),
                    ("commit", "commit_ms"),
                ):
                    micro_field = f"{source}_us"
                    nano_field = f"{source}_ns"
                    if micro_field in raw:
                        value_ns = parse_int(raw.get(micro_field)) * 1_000
                    elif nano_field in raw:
                        value_ns = parse_int(raw.get(nano_field))
                    else:
                        continue
                    row[target] = -1 if value_ns < 0 else value_ns / 1_000_000
            row["output"] = output
            row["timestamp"] = (raw.get("timestamp") or "").strip()
            row["no"] = parse_int(raw.get("no", raw.get("call_seq")))
            row["resource"] = (raw.get("resource") or "").strip()
            row["kind"] = kind
            row["category"] = (raw.get("category") or "unknown").strip() or "unknown"
            row["gpu"] = (raw.get("gpu") or "").strip()
            row["scale"] = parse_int(raw.get("scale"))

            if row["duration_ms"] <= 0:
                counts["zero_duration_rows"] += 1
                continue
            if row["scale"] <= 0 or not row["resource"] or not row["output"]:
                counts["invalid_rows"] += 1
                continue

            key = (row["scale"], row["output"])
            previous = latest.get(key)
            if previous is not None:
                counts["duplicate_rows"] += 1
                if row["timestamp"] < previous["timestamp"]:
                    continue
            latest[key] = row

    records = list(latest.values())
    animation_resources = {
        row["resource"]
        for row in records
        if row["output"].lower().endswith(".json")
        or row.get("kind") in ("animation_frame", "animation_layout")
    }
    frames_by_resource: Dict[Tuple[str, int], int] = {}
    for row in records:
        if row["output"].lower().endswith(".json"):
            key = (row["resource"], row["scale"])
            frames_by_resource[key] = max(frames_by_resource.get(key, 0), row["frames"])

    for row in records:
        if row.get("kind") == "animation_layout":
            row["output_kind"] = "layout"
        elif row.get("kind") == "animation_frame":
            row["output_kind"] = "image"
        else:
            row["output_kind"] = "layout" if row["output"].lower().endswith(".json") else "image"
        row["animation"] = row["resource"] in animation_resources or row.get("kind") in (
            "animation_frame",
            "animation_layout",
        )
        row["resource_frames"] = max(
            frames_by_resource.get((row["resource"], row["scale"]), 0),
            row["frames"],
            1,
        )
        row["source_pixels"] = max(0, row["width"] * row["height"])
        row["output_pixels"] = max(0, row["source_pixels"] * row["scale"] * row["scale"])
        if row["output_pixels"] > 0:
            row["output_bytes_per_pixel"] = row["output_bytes"] / row["output_pixels"]
        else:
            row["output_bytes_per_pixel"] = None
        row["size_bucket"] = size_bucket(row["source_pixels"])
        row["frame_bucket"] = frame_bucket(row["resource_frames"])
        if row["worker_count"] and row["memory_total_bytes"]:
            hardware_key = "|".join(
                [
                    str(row["worker_count"]),
                    str(row["memory_total_bytes"]),
                    row["gpu"],
                ]
            )
            row["recorded_hardware_profile_id"] = hashlib.sha256(
                hardware_key.encode("utf-8")
            ).hexdigest()[:12]
        else:
            row["recorded_hardware_profile_id"] = ""

    counts["usable_rows"] = len(records)
    counts["animation_resources"] = len(animation_resources)
    return records, dict(counts)


def size_bucket(pixels: int) -> str:
    if pixels <= 0:
        return "none"
    if pixels < 4096:
        return "tiny"
    if pixels < 16384:
        return "small"
    if pixels < 65536:
        return "medium"
    if pixels < 180000:
        return "large"
    return "huge"


def frame_bucket(frames: int) -> str:
    if frames <= 1:
        return "1"
    if frames < 10:
        return "2-9"
    if frames < 50:
        return "10-49"
    if frames < 200:
        return "50-199"
    return "200+"


def allocate_group_samples(
    groups: Mapping[Tuple[Any, ...], Sequence[Dict[str, Any]]],
    target: int,
) -> Dict[Tuple[Any, ...], int]:
    if target <= 0 or not groups:
        return {key: 0 for key in groups}
    total = sum(len(rows) for rows in groups.values())
    if target >= total:
        return {key: len(rows) for key, rows in groups.items()}

    allocation = {key: 1 for key in groups}
    remaining = target - len(groups)
    if remaining <= 0:
        ordered = sorted(groups, key=lambda key: (len(groups[key]), str(key)), reverse=True)
        return {key: int(key in ordered[:target]) for key in groups}

    weights = {key: math.sqrt(len(rows)) for key, rows in groups.items()}
    weight_total = sum(weights.values())
    exact = {key: remaining * weights[key] / weight_total for key in groups}
    for key, value in exact.items():
        allocation[key] += int(math.floor(value))

    allocated = sum(allocation.values())
    remainders = sorted(
        groups,
        key=lambda key: (exact[key] - math.floor(exact[key]), len(groups[key]), str(key)),
        reverse=True,
    )
    for key in remainders:
        if allocated >= target:
            break
        if allocation[key] < len(groups[key]):
            allocation[key] += 1
            allocated += 1

    for key in groups:
        allocation[key] = min(allocation[key], len(groups[key]))
    return allocation


def sample_quantiles(
    rows: Sequence[Dict[str, Any]],
    wanted: int,
    seed: int,
    key: str,
) -> List[Dict[str, Any]]:
    if wanted >= len(rows):
        return list(rows)
    if wanted <= 0:
        return []

    ordered = sorted(
        rows,
        key=lambda row: (
            row["output_bytes"],
            row["duration_ms"],
            row["output"],
        ),
    )
    rng = random.Random(stable_seed(key, seed))
    result: List[Dict[str, Any]] = []
    for bucket in range(wanted):
        begin = bucket * len(ordered) // wanted
        end = (bucket + 1) * len(ordered) // wanted
        result.append(ordered[rng.randrange(begin, end)])
    return result


def select_samples(records: Sequence[Dict[str, Any]], target: int, seed: int) -> List[Dict[str, Any]]:
    grouped: Dict[Tuple[Any, ...], List[Dict[str, Any]]] = defaultdict(list)
    for row in records:
        key = (
            row["category"],
            row["scale"],
            row["output_kind"],
            row["animation"],
            row["size_bucket"],
            row["frame_bucket"],
        )
        grouped[key].append(row)

    allocation = allocate_group_samples(grouped, target)
    selected: List[Dict[str, Any]] = []
    for key in sorted(grouped, key=str):
        selected.extend(sample_quantiles(grouped[key], allocation[key], seed, str(key)))
    return selected


def powershell_json(script: str, timeout: int = 8) -> Optional[Any]:
    if os.name != "nt":
        return None
    try:
        result = subprocess.run(
            [
                "powershell.exe",
                "-NoProfile",
                "-NonInteractive",
                "-Command",
                script,
            ],
            check=False,
            capture_output=True,
            text=True,
            timeout=timeout,
            encoding="utf-8",
            errors="replace",
        )
    except (OSError, subprocess.SubprocessError):
        return None
    if result.returncode != 0 or not result.stdout.strip():
        return None
    try:
        return json.loads(result.stdout)
    except json.JSONDecodeError:
        return None


def memory_info() -> Dict[str, Optional[int]]:
    if os.name == "nt":
        class MemoryStatus(ctypes.Structure):
            _fields_ = [
                ("length", ctypes.c_ulong),
                ("memory_load", ctypes.c_ulong),
                ("total_physical", ctypes.c_ulonglong),
                ("available_physical", ctypes.c_ulonglong),
                ("total_page_file", ctypes.c_ulonglong),
                ("available_page_file", ctypes.c_ulonglong),
                ("total_virtual", ctypes.c_ulonglong),
                ("available_virtual", ctypes.c_ulonglong),
                ("available_extended_virtual", ctypes.c_ulonglong),
            ]

        status = MemoryStatus()
        status.length = ctypes.sizeof(MemoryStatus)
        if ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status)):
            return {
                "total_bytes": int(status.total_physical),
                "available_bytes": int(status.available_physical),
                "load_percent": int(status.memory_load),
            }

    meminfo = Path("/proc/meminfo")
    if meminfo.is_file():
        values: Dict[str, int] = {}
        for line in meminfo.read_text(encoding="ascii", errors="ignore").splitlines():
            match = re.match(r"^(MemTotal|MemAvailable|MemFree):\s+(\d+)\s+kB$", line)
            if match:
                values[match.group(1)] = int(match.group(2)) * 1024
        total = values.get("MemTotal")
        available = values.get("MemAvailable", values.get("MemFree"))
        return {
            "total_bytes": total,
            "available_bytes": available,
            "load_percent": round(100 * (1 - available / total)) if total and available else None,
        }

    return {"total_bytes": None, "available_bytes": None, "load_percent": None}


def cpu_info() -> Dict[str, Any]:
    result: Dict[str, Any] = {
        "architecture": platform.machine(),
        "model": platform.processor() or platform.uname().processor,
        "logical_cores": os.cpu_count(),
        "physical_cores": None,
    }
    processor = powershell_json(
        "Get-CimInstance Win32_Processor | "
        "Select-Object Name,NumberOfCores,NumberOfLogicalProcessors | ConvertTo-Json -Compress"
    )
    if isinstance(processor, dict):
        result["model"] = processor.get("Name") or result["model"]
        result["physical_cores"] = processor.get("NumberOfCores")
        result["logical_cores"] = (
            processor.get("NumberOfLogicalProcessors") or result["logical_cores"]
        )
    return result


def gpu_info() -> List[Dict[str, Any]]:
    controllers = powershell_json(
        "Get-CimInstance Win32_VideoController | "
        "Select-Object Name,AdapterRAM,DriverVersion | ConvertTo-Json -Compress",
        timeout=20,
    )
    if controllers is None:
        return []
    if isinstance(controllers, dict):
        controllers = [controllers]
    result = []
    for controller in controllers:
        if not isinstance(controller, dict):
            continue
        result.append(
            {
                "name": controller.get("Name"),
                "memory_bytes": controller.get("AdapterRAM"),
                "driver_version": controller.get("DriverVersion"),
            }
        )
    return result


def disk_info(path: Path) -> Dict[str, Any]:
    try:
        usage = shutil.disk_usage(path)
    except OSError:
        return {
            "path": str(path),
            "total_bytes": None,
            "free_bytes": None,
        }
    return {
        "path": str(path),
        "total_bytes": usage.total,
        "free_bytes": usage.free,
    }


def benchmark_disk(path: Path, size_mib: int) -> Optional[Dict[str, Any]]:
    if size_mib <= 0:
        return None
    path.mkdir(parents=True, exist_ok=True)
    chunk = bytes(range(256)) * 4096
    size_bytes = size_mib * 1024 * 1024
    temp_path: Optional[Path] = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="wb",
            prefix=".vcmi-generation-sampler-",
            dir=path,
            delete=False,
        ) as handle:
            temp_path = Path(handle.name)
            start = time.perf_counter()
            written = 0
            while written < size_bytes:
                amount = min(len(chunk), size_bytes - written)
                handle.write(chunk[:amount])
                written += amount
            handle.flush()
            os.fsync(handle.fileno())
            write_seconds = time.perf_counter() - start

        start = time.perf_counter()
        read_bytes = 0
        with temp_path.open("rb") as handle:
            while True:
                block = handle.read(1024 * 1024)
                if not block:
                    break
                read_bytes += len(block)
        read_seconds = time.perf_counter() - start
        return {
            "size_mib": size_mib,
            "write_mib_per_second": round(size_mib / max(write_seconds, 1e-9), 2),
            "read_mib_per_second": round(
                (read_bytes / (1024 * 1024)) / max(read_seconds, 1e-9), 2
            ),
        }
    except OSError as error:
        return {"error": str(error)}
    finally:
        if temp_path is not None:
            try:
                temp_path.unlink()
            except OSError:
                pass


def hardware_profile(work_dir: Path, io_benchmark_mib: int) -> Dict[str, Any]:
    profile = {
        "captured_at": time.strftime("%Y-%m-%dT%H:%M:%S%z"),
        "platform": platform.platform(),
        "cpu": cpu_info(),
        "gpu": gpu_info(),
        "memory": memory_info(),
        "disk": disk_info(work_dir),
        "disk_benchmark": benchmark_disk(work_dir, io_benchmark_mib),
        "tool": {
            "python": platform.python_version(),
            "pillow": getattr(Image, "__version__", None) if Image is not None else None,
        },
    }
    return profile


def assign_profile_id(profile: Dict[str, Any]) -> None:
    profile.pop("profile_id", None)
    serialized = json.dumps(json_safe(profile), sort_keys=True).encode("utf-8")
    profile["profile_id"] = hashlib.sha256(serialized).hexdigest()[:12]


def image_metrics(
    path: Path,
    expected_width: int,
    expected_height: int,
    max_dimension: int,
) -> Dict[str, Any]:
    if Image is None:
        return {"image_metric_error": "Pillow is not installed"}
    try:
        with Image.open(path) as source:
            actual_size = source.size
            rgba = source.convert("RGBA")
            thumbnail = rgba.copy()
            thumbnail.thumbnail((max_dimension, max_dimension), Image.Resampling.BILINEAR)

            alpha_histogram = thumbnail.getchannel("A").histogram()
            alpha_total = max(1, sum(alpha_histogram))
            alpha_coverage = sum(alpha_histogram[3:]) / alpha_total

            grayscale = thumbnail.convert("L")
            histogram = grayscale.histogram()
            total = max(1, sum(histogram))
            entropy = 0.0
            for count in histogram:
                if count:
                    probability = count / total
                    entropy -= probability * math.log2(probability)

            edges = grayscale.filter(ImageFilter.FIND_EDGES)
            edge_density = ImageStat.Stat(edges).mean[0] / 255.0

            pixel_count = max(1, thumbnail.width * thumbnail.height)
            colors = thumbnail.getcolors(maxcolors=pixel_count)
            unique_ratio = len(colors) / pixel_count if colors is not None else 1.0
            expected = (expected_width, expected_height)
            return {
                "actual_width": actual_size[0],
                "actual_height": actual_size[1],
                "dimensions_match": expected_width > 0
                and expected_height > 0
                and actual_size == expected,
                "image_alpha_coverage": alpha_coverage,
                "image_entropy": entropy,
                "image_edge_density": edge_density,
                "image_unique_color_ratio": unique_ratio,
            }
    except (OSError, ValueError) as error:
        return {"image_metric_error": str(error)}


def attach_image_metrics(
    samples: Sequence[Dict[str, Any]],
    content_dir: Path,
    max_dimension: int,
) -> int:
    decoded = 0
    for row in samples:
        if row["output_kind"] != "image" or not row["output"]:
            continue
        path = content_dir.joinpath(*row["output"].split("/"))
        metrics = image_metrics(
            path,
            row["width"] * row["scale"],
            row["height"] * row["scale"],
            max_dimension,
        )
        row.update(metrics)
        if "image_metric_error" not in metrics:
            decoded += 1
    return decoded


def parse_gpu_names(log: str) -> List[str]:
    names = []
    for match in re.finditer(r"^\[(\d+)\s+(.+?)\]\s+", log, re.MULTILINE):
        name = match.group(2).strip()
        if name and name not in names:
            names.append(name)
    return names


def backend_benchmark(
    executable: Path,
    models: Optional[Path],
    records: Sequence[Dict[str, Any]],
    content_dir: Path,
    work_dir: Path,
    image_count: int,
    seed: int,
) -> Optional[Dict[str, Any]]:
    if image_count <= 0:
        return None

    candidates = []
    for row in records:
        if row["output_kind"] != "image" or row["scale"] != 2:
            continue
        path = content_dir.joinpath(*row["output"].split("/"))
        if path.is_file():
            candidates.append((row, path))
    if not candidates:
        return {"error": "No x2 images are available for the backend benchmark"}

    rng = random.Random(stable_seed("backend-benchmark", seed))
    selected: List[Tuple[Dict[str, Any], Path]] = []
    used_dimensions = set()
    for row, path in candidates:
        dimension = (row["width"], row["height"])
        if dimension in used_dimensions:
            continue
        selected.append((row, path))
        used_dimensions.add(dimension)
        if len(selected) >= image_count:
            break
    remaining = [
        item
        for item in candidates
        if all(item[1] != selected_item[1] for selected_item in selected)
    ]
    if remaining and len(selected) < min(image_count, len(candidates)):
        selected.extend(
            rng.sample(
                remaining,
                min(len(remaining), min(image_count, len(candidates)) - len(selected)),
            )
        )

    with tempfile.TemporaryDirectory(prefix="vcmi-esrgan-sample-", dir=work_dir) as temp_name:
        temp_dir = Path(temp_name)
        input_dir = temp_dir / "input"
        output_dir = temp_dir / "output"
        input_dir.mkdir()
        output_dir.mkdir()
        total_input_pixels = 0
        for index, (row, source_path) in enumerate(selected):
            shutil.copyfile(source_path, input_dir / f"{index:04d}.png")
            total_input_pixels += row["source_pixels"]

        command = [
            str(executable),
            "-i",
            str(input_dir),
            "-o",
            str(output_dir),
            "-s",
            "4",
            "-f",
            "png",
            "-n",
            "realesrgan-x4plus",
            "-v",
        ]
        if models is not None:
            command.extend(["-m", str(models)])

        start = time.perf_counter()
        try:
            result = subprocess.run(
                command,
                check=False,
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
                timeout=600,
            )
        except (OSError, subprocess.SubprocessError) as error:
            return {"error": str(error), "command": command}
        elapsed = time.perf_counter() - start
        output_files = list(output_dir.glob("*.png"))
        output_bytes = sum(path.stat().st_size for path in output_files)
        log = (result.stdout or "") + (result.stderr or "")
        return {
            "images": len(selected),
            "input_pixels": total_input_pixels,
            "elapsed_ms": round(elapsed * 1000.0, 2),
            "input_megapixels_per_second": round(
                (total_input_pixels / 1_000_000.0) / max(elapsed, 1e-9), 4
            ),
            "output_bytes": output_bytes,
            "output_files": len(output_files),
            "exit_code": result.returncode,
            "gpu_names_reported_by_backend": parse_gpu_names(log),
            "log_tail": log[-4000:],
            "command": command,
        }


def summarize_values(rows: Sequence[Dict[str, Any]], field: str) -> Dict[str, Any]:
    values = [
        float(row[field])
        for row in rows
        if isinstance(row.get(field), (int, float)) and row[field] is not None
    ]
    return {
        f"{field}_count": len(values),
        f"{field}_p50": percentile(values, 0.5),
        f"{field}_p90": percentile(values, 0.9),
    }


def build_groups(samples: Sequence[Dict[str, Any]]) -> List[Dict[str, Any]]:
    grouped: Dict[Tuple[Any, ...], List[Dict[str, Any]]] = defaultdict(list)
    for row in samples:
        key = (
            row["category"],
            row["scale"],
            row["output_kind"],
            row["animation"],
            row["width"],
            row["height"],
            row["frame_bucket"],
        )
        grouped[key].append(row)

    result = []
    for key, rows in sorted(grouped.items(), key=lambda item: (item[0][0], item[0][1], item[0][4], item[0][5])):
        category, scale, output_kind, animation, width, height, frames = key
        item: Dict[str, Any] = {
            "category": category,
            "scale": scale,
            "output_kind": output_kind,
            "animation": animation,
            "width": width,
            "height": height,
            "frame_bucket": frames,
            "samples": len(rows),
        }
        for field in (
            "duration_ms",
            "prepare_ms",
            "backend_ms",
            "finalize_ms",
            "source_read_ms",
            "source_decode_ms",
            "prepare_cpu_ms",
            "input_write_ms",
            "backend_read_ms",
            "resize_ms",
            "mask_ms",
            "encode_ms",
            "commit_ms",
            "source_bytes",
            "output_bytes",
            "output_bytes_per_pixel",
            "image_alpha_coverage",
            "image_entropy",
            "image_edge_density",
            "image_unique_color_ratio",
        ):
            values = [
                float(row[field])
                for row in rows
                if isinstance(row.get(field), (int, float)) and row[field] is not None
            ]
            if values:
                item[f"{field}_p50"] = percentile(values, 0.5)
                item[f"{field}_p90"] = percentile(values, 0.9)
        result.append(item)
    return result


def write_csv(path: Path, rows: Sequence[Dict[str, Any]], preferred: Sequence[str]) -> None:
    fields: List[str] = []
    for field in preferred:
        if any(field in row for row in rows):
            fields.append(field)
    for row in rows:
        for field in row:
            if field not in fields:
                fields.append(field)
    with path.open("w", encoding="utf-8", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=fields, extrasaction="ignore")
        writer.writeheader()
        writer.writerows(rows)


def pipeline_summary(records: Sequence[Dict[str, Any]]) -> Dict[str, Any]:
    result: Dict[str, Any] = {}
    for scale in sorted({row["scale"] for row in records}):
        scale_rows = [row for row in records if row["scale"] == scale]
        phases = {}
        for field in PHASE_FIELDS:
            values = [row[field] for row in scale_rows if row[field] > 0]
            phases[field] = {
                "count": len(values),
                "sum": sum(values),
                "p50": percentile(values, 0.5),
                "p90": percentile(values, 0.9),
            }
        result[str(scale)] = {
            "records": len(scale_rows),
            "output_bytes": sum(row["output_bytes"] for row in scale_rows),
            "phases": phases,
        }
    return result


def parse_args(argv: Optional[Sequence[str]] = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=(
            "Sample generation-log.csv, inspect output images, benchmark current hardware, "
            "and emit group statistics for size and stage-time estimates."
        )
    )
    parser.add_argument("--mod-dir", type=Path, required=True)
    parser.add_argument("--csv", type=Path)
    parser.add_argument("--content-dir", type=Path)
    parser.add_argument("--output-dir", type=Path, required=True)
    parser.add_argument("--samples", type=int, default=2000)
    parser.add_argument("--seed", type=int, default=20261115)
    parser.add_argument("--max-image-dimension", type=int, default=256)
    parser.add_argument("--skip-image-metrics", action="store_true")
    parser.add_argument("--io-benchmark-mib", type=int, default=16)
    parser.add_argument("--backend-exe", type=Path)
    parser.add_argument("--backend-models", type=Path)
    parser.add_argument("--backend-benchmark-images", type=int, default=0)
    return parser.parse_args(argv)


def main(argv: Optional[Sequence[str]] = None) -> int:
    args = parse_args(argv)
    mod_dir = args.mod_dir.expanduser().resolve()
    csv_path = (args.csv or (mod_dir / "generation-log.csv")).expanduser().resolve()
    content_dir = (args.content_dir or (mod_dir / "content")).expanduser().resolve()
    output_dir = args.output_dir.expanduser().resolve()

    if not csv_path.is_file():
        print(f"generation CSV not found: {csv_path}", file=sys.stderr)
        return 2

    records, input_counts = read_generation_records(csv_path)
    if not records:
        print(f"no usable timed rows found in {csv_path}", file=sys.stderr)
        return 2

    output_dir.mkdir(parents=True, exist_ok=True)
    profile = hardware_profile(output_dir, max(0, args.io_benchmark_mib))

    benchmark = None
    if args.backend_exe is not None:
        benchmark = backend_benchmark(
            args.backend_exe.expanduser().resolve(),
            args.backend_models.expanduser().resolve() if args.backend_models else None,
            records,
            content_dir,
            output_dir,
            max(0, args.backend_benchmark_images),
            args.seed,
        )
        reported_gpus = (benchmark or {}).get("gpu_names_reported_by_backend", [])
        if reported_gpus:
            known_gpus = {
                item.get("name")
                for item in profile["gpu"]
                if isinstance(item, dict) and item.get("name")
            }
            for name in reported_gpus:
                if name not in known_gpus:
                    profile["gpu"].append({"name": name, "source": "backend"})
                    known_gpus.add(name)

    assign_profile_id(profile)
    samples = select_samples(records, max(1, args.samples), args.seed)
    for row in samples:
        row["hardware_profile_id"] = (
            row.get("recorded_hardware_profile_id")
            or row.get("hardware_profile_id")
            or profile["profile_id"]
        )

    decoded_images = 0
    if not args.skip_image_metrics:
        decoded_images = attach_image_metrics(
            samples,
            content_dir,
            max(1, args.max_image_dimension),
        )

    groups = build_groups(samples)
    summary = {
        "csv": str(csv_path),
        "mod_dir": str(mod_dir),
        "content_dir": str(content_dir),
        "input_counts": input_counts,
        "sample": {
            "requested": args.samples,
            "selected": len(samples),
            "decoded_images": decoded_images,
            "seed": args.seed,
            "skip_image_metrics": args.skip_image_metrics,
        },
        "hardware": profile,
        "hardware_attribution": (
            "Samples use hardware fields recorded in each CSV row when available. "
            "Rows without those fields use the current analysis-host profile."
        ),
        "recorded_hardware_profiles": sorted(
            {
                row["recorded_hardware_profile_id"]
                for row in records
                if row.get("recorded_hardware_profile_id")
            }
        ),
        "sessions": [csv_path.name],
        "pipeline": pipeline_summary(records),
        "backend_benchmark": benchmark,
    }

    sample_fields = [
        "hardware_profile_id",
        "no",
        "timestamp",
        "resource",
        "category",
        "gpu",
        "kind",
        "status",
        "frame_group",
        "frame_index",
        "output_kind",
        "animation",
        "scale",
        "width",
        "height",
        "resource_frames",
        "frame_bucket",
        "source_bytes",
        "output_bytes",
        "output",
        *PHASE_FIELDS,
        "source_pixels",
        "output_pixels",
        "output_bytes_per_pixel",
        *IMAGE_METRIC_FIELDS,
        "image_metric_error",
    ]
    group_fields = [
        "category",
        "scale",
        "output_kind",
        "animation",
        "width",
        "height",
        "frame_bucket",
        "samples",
    ]
    for field in (
        "duration_ms",
        "prepare_ms",
        "backend_ms",
        "finalize_ms",
        "source_read_ms",
        "source_decode_ms",
        "prepare_cpu_ms",
        "input_write_ms",
        "backend_read_ms",
        "resize_ms",
        "mask_ms",
        "encode_ms",
        "commit_ms",
        "source_bytes",
        "output_bytes",
        "output_bytes_per_pixel",
        "image_alpha_coverage",
        "image_entropy",
        "image_edge_density",
        "image_unique_color_ratio",
    ):
        group_fields.extend([f"{field}_p50", f"{field}_p90"])

    write_csv(output_dir / "samples.csv", samples, sample_fields)
    write_csv(output_dir / "groups.csv", groups, group_fields)
    (output_dir / "hardware.json").write_text(
        json.dumps(json_safe(profile), indent=2, ensure_ascii=False) + "\n",
        encoding="utf-8",
    )
    (output_dir / "summary.json").write_text(
        json.dumps(json_safe(summary), indent=2, ensure_ascii=False) + "\n",
        encoding="utf-8",
    )

    print(f"sampled {len(samples)} of {len(records)} timed records")
    print(f"decoded images: {decoded_images}")
    print(f"hardware profile: {profile['profile_id']}")
    print(f"output: {output_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

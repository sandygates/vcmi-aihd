# Real-ESRGAN Generator

This directory contains two programs built on `highresgen/pipeline_next`:

- `highres_realesrgan_mvp`: single-image command-line pipeline.
- `highres_realesrgan_core`: batch image and DEF animation generator with in-memory cache and mod output.

Both run the packaged Real-ESRGAN ncnn Vulkan model in-process through the registered pipeline:

The versioned JSON manifest contract is defined in `manifest/MANIFEST.md`, with a JSON Schema and a complete example in the same directory.
The typed in-process API and process adapter contract are documented in
`API.md`.

```text
Decode -> Prepare -> Real-ESRGAN -> Reconstruct(no-op)
       -> Postprocess(no-op) -> Downscale -> Encode(PNG) -> Commit
```

Real-ESRGAN runs once at X4. X2 and X3 outputs are produced by the pipeline's area downscaler and the in-memory X4 cache is reused.

## Requirements

- Windows.
- A Vulkan-capable GPU supported by Real-ESRGAN ncnn.
- CMake 3.20 or newer.
- A C++20 compiler.

The build extracts the required model files from:

```text
highresgen/core/realesrgan-ncnn-vulkan-20220424-windows.zip
```

The models are copied beside the built executable under `realesrgan/models/`.

## Build

```powershell
cmake -S highresgen/realesrgan_mvp -B build-realesrgan-mvp -G "Visual Studio 17 2022" -A x64
cmake --build build-realesrgan-mvp --config Release
```

## Run

### Single image

```powershell
build-realesrgan-mvp/Release/highres_realesrgan_mvp.exe `
  --input input.png `
  --output output.png `
  --scale 4
```

### Core batch generation

```powershell
build-realesrgan-mvp/Release/highres_realesrgan_core.exe `
  --input content/Data `
  --input content/Sprites `
  --output-mod generated-mod `
  --scales 2,3,4
```

`--input` may be repeated. A file input processes only that file. A directory input processes supported files from that directory; directories are the only inputs that expand recursively.

### Manifest generation

```powershell
build-realesrgan-mvp/Release/highres_realesrgan_core.exe `
  --manifest path/to/job.json
```

The manifest supports ordered categories, one algorithm per category, optional
deterministic ZIP packs,
filesystem and `.lod` inputs, recursive directory expansion, output path
templates with `{scale}`, per-file scale overrides, mappings, cancellation, and
the command-line Real-ESRGAN/model/GPU overrides. Relative paths are resolved
from the manifest directory.

See `manifest/MANIFEST.md`, `manifest/manifest.schema.json`, and
`manifest/realesrgan-full.example.json`.

The process adapter uses one duplex named pipe. The GUI starts the worker with
`--control-pipe`; the job, cancellation, progress, and terminal result all use
that pipe. The worker and GUI exchange protocol version and capability
handshakes before `submit`. Overall run progress includes an estimated
remaining time when available. See `API.md`.

The session CSV uses relative paths. `path` is relative to the manifest base
directory, except for ZIP pack rows where it names the staged content directory
relative to the output directory. `output` is relative to the output directory.
`resource` remains the logical output resource name. `source_path` is not
written separately because `path` and `entry` already identify the source.
For ZIP rows, `source_bytes` is the total uncompressed size of the packed
entries and `commit_us` is the complete pack duration.

For standalone tooling, `--progress-json` with `--manifest` remains available:

```powershell
highres_realesrgan_core.exe --manifest job.json --progress-json
```

The batch generator supports:

- Recursive file discovery for PNG, JPEG, BMP, TGA, and H3 PCX.
- H3 DEF frame decoding for raw, row-RLE, RLE, and format-3 lamb atlas frames.
- Alpha-mask preservation for transparent static images and DEF frames.
- SHA-256 content hashing and in-memory X4 inference cache reuse.
- X2, X3, and X4 outputs from one X4 inference.
- Existing-output detection and resume.
- Per-channel H3-style bit quantization based on source PCX precision.
- `DATA{scale}X` and `SPRITES{scale}X` mod output paths.
- DEF frame PNGs and animation JSON layouts.
- `content/` and `mod.json` generation.
- Atomic output commit and Ctrl+C cancellation.
- Manifest-driven category and ZIP pack output.
- Generic resource, frame, composition, cutout, mask, and metadata mappings.
- H3 LOD entry extraction for stored and zlib-compressed entries.
- Deterministic zlib DEFLATE ZIP output with stored entries when compression
  would increase the entry size.
- Persistent in-process Real-ESRGAN inference.
- DiffBIR 10-step reconstruction through a configured Python environment.

The batch command accepts `--force` to regenerate completed outputs and the same
`--model`, `--model-dir`, `--gpu`, `--diffbir`, and `--diffbir-python`
overrides as the single-image command.

The current core scope supports Real-ESRGAN upscaling and DiffBIR 10-step
reconstruction. It does not implement GFPGAN, DiffBIR stable, XBRZ, foreground
composition, hero-interface rules, castle creature composition, or flags.
Categories select files and configure one algorithm for the group; they do not
imply hidden category-specific processing.

Options:

```text
--input <path>               Single-image input path.
--manifest <path>            Run a versioned JSON generation manifest.
--control-pipe <name>        Run a job submitted over a duplex named pipe.
--output <path>              Single-image output PNG path.
--scale <2|3|4>              Single-image output scale. Default: 4.
--model <name>               Real-ESRGAN model name.
--model-dir <path>           Directory containing Real-ESRGAN model files.
--gpu <index>                Optional Vulkan GPU index.
--diffbir <path>             DiffBIR directory containing inference.py.
--diffbir-python <path>      Python executable used by DiffBIR.
--diffbir-steps <n>          DiffBIR sampling steps. Default: 10.
--diffbir-device <device>    cuda, cpu, or mps. Default: cuda.
--diffbir-precision <mode>   fp32, fp16, or bf16. Default: fp32.
--help                       Show command help.
```

The default model is `realesrgan-x4plus`. Real-ESRGAN runs once at X4, then the `Downscale` pipeline stage resizes the in-memory cached X4 image to X2, X3, or X4.
The in-process backend keeps the model and GPU instance resident across images.

Pipeline utilization logs report each stage independently. The percentage is
the stage's accumulated busy time divided by the span from its first task start
to its last task completion. Values below 100% show waiting or scheduling idle.
GPU monitoring samples `utilization.gpu` and `utilization.memory` in the
background and reports both average and peak values. `gpu_vram_used` is
allocated VRAM capacity, not memory bandwidth.

DiffBIR is selected per category with `"algorithm": "diffbir-10-step"`, or as
the global pipeline with `upscale` set to `none` and `reconstruct` set to
`diffbir-10-step`. The core auto-detects common Python environments near the
DiffBIR directory. Developer builds also search the executable ancestors for
`tools/DiffBIR` and `out/diffbir-src2`. `VCMI_DIFFBIR_DIR` and
`VCMI_DIFFBIR_PYTHON` can override discovery.

See `manifest/diffbir-10-step.example.json` for a complete category and
pipeline selection.
See `manifest/generic-mapping.example.json` for composition and cutout mappings.

RGBA decoding and alpha-aware area resizing are supported. The Real-ESRGAN model itself still operates on RGB image content.

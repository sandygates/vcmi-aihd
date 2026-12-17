# Standalone high-resolution generator

This directory owns the high-resolution graphics generator application.

Targets:

- `vcmihighresgen_gui` is the Qt Widgets front end.
- `highres_realesrgan_core` performs generation in a separate process.
- `vcmihighresgen_worker` is the legacy worker retained for compatibility.
- `vcmiHighResImageCore` contains image processing, composition, and segmentation.
- `vcmiHighResGeneration` contains generator orchestration and inference.
- `vcmiHighResEditors` contains the browser editor backends.
- `vcmiHighResGeneratorCore` is the aggregate target used by both executables.

Layout:

- `core/generation/` owns the public generator API and its private shared dependencies.
- `core/generation/animation/` owns animation catalogs and mapping review data.
- `core/generation/backend/` owns external backend process orchestration.
- `core/generation/catalog/` owns resource discovery and category classification.
- `core/generation/estimation/` owns resource workload and output-size estimation.
- `core/generation/inference/` owns the Real-ESRGAN and GFPGAN backends.
- `core/generation/internal/` owns helpers shared by generation pipelines.
- `core/generation/legacy/` owns the native DEF decoder.
- `core/generation/lifecycle/` owns generator startup, cancellation, completion, and cleanup.
- `core/generation/output/` owns output paths, mod state, finalization, and manifest writing.
- `core/generation/pipeline/` owns direct-pipeline runtime queues, execution, animation-source preparation, image stages, and backend benchmarks.
- `core/generation/preparation/` owns source decoding and inference preparation.
- `core/generation/reporting/` owns progress, ETA, timing statistics, logs, and run summaries.
- `core/composition/` owns asset-specific composition and palette logic.
- `core/imaging/` owns shared image processing helpers.
- `core/segmentation/` owns mask refinement and cutout algorithms.
- `core/resources/` owns resource metadata and frame-mapping tables.
- `core/editors/animation-mapping/` owns the animation mapping editor.
- `core/editors/cutout-boundary/` owns the cutout boundary editor.
- `core/tools/` owns offline analysis scripts.
- `core/ncnn/`, `core/facedetection/`, and `core/gfpgan/` contain third-party code.
- `dependencies/` owns ncnn and ONNX Runtime discovery.

Public generation options and result types live in
`core/generation/HighResGenerationTypes.h`; the generator class API lives in
`HighResModGenerator.h`. Its implementation is divided by responsibility rather
than kept in one translation unit. Shared private dependencies are in
`internal/HighResGenerationCommon.h`.
- `gui/dialog/` owns the main window and its lifecycle.
- `gui/generation/` owns generation state and worker process control.
- `gui/resources/` owns resource discovery, tree persistence, tree interaction, and list presentation.
- `gui/preview/` owns preview state and rendering.
- `gui/widgets/` owns reusable Qt widgets.
- `gui/common/` owns shared formatting, resource keys, and application helpers.
- `gui/mappings/` converts legacy mapping JSON and owns the mapping selector.
- `realesrgan_mvp/` owns the current low-dependency generation core.
- `worker/` owns the legacy command-line generation process.
- `runtime/` owns Real-ESRGAN and GFPGAN packaging.

Application and library directories define their own `CMakeLists.txt`. Internal
source groups are listed by the target that owns them.

The ncnn submodule is pinned to release `20261020`
(`7e36d25cb153092ba87a60530455c7376fedf452`). The nested `glslang`
submodule follows the commit recorded by that ncnn release.

The GUI locates `highres_realesrgan_core.exe` beside itself. The core path can
be overridden with `VCMI_HIGH_RES_REALESRGAN_CORE` or the
`VCMI/HighResGenerator/coreExecutable` setting. The launcher locates
`vcmihighresgen_gui.exe` beside itself and can use
`VCMI_HIGH_RES_GENERATOR_GUI` as an override.

The GUI sends a typed `GenerationJob` through `GenerationWorkerClient`. The
client starts `highres_realesrgan_core.exe` with `--control-pipe` and exchanges
framed JSON messages over one duplex named pipe. The protocol includes a
versioned capability handshake, submission, progress with remaining time,
resource events, cancellation, and terminal events.

The default GUI is the full resource-selection window. Run
`vcmihighresgen_gui.exe --simple` to open the compact generation window.
Both windows start and cancel generation through the same new core adapter.

Each selected configuration directory can define output processing in
`processing.json`. `config/aihd/data/Real-ESRGAN/processing.json` contains the
default source-depth quantization and bilateral denoise settings. SeedVR2
configurations intentionally have no processing file and bypass both
quantization and denoise, writing full 8-bit color directly.

The core still accepts `--manifest` for external JSON input. Generation output
is written directly by the core; the GUI consumes status events and writes its
session log. Archive-backed inputs are passed as archive path plus entry, so
the core reads them directly without creating a GUI input staging directory.
Generated-image caches live in memory for the current job.

The advanced GUI lists configured mappings, including
`ADVENTURE_FRAME_MAPPINGS`, with per-group checkboxes. Checked groups are
converted to generic manifest mappings, and their source animations are passed
as `skip` category inputs. Configured `process` entries support `fit`,
`cutout`, `flipX`, `trim`, and `crop` without a separate animation mapping
format. Cutout polygons are listed as foreground cutout mappings. Each
configured foreground source is expanded to its concrete targets, with the
reviewed contours converted to generic mask operations. The mapping window
previews both the target original and the generic mapping result.

Build with:

```powershell
cmake --build build --config Debug --target vcmihighresgen_gui
```

The GUI target depends on `highres_realesrgan_core`. Use Debug for the
standalone GUI build when the Qt dependency package only provides Debug
artifacts.

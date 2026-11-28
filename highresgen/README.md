# Standalone high-resolution generator

This directory owns the high-resolution graphics generator application.

Targets:

- `vcmihighresgen_gui` is the Qt Widgets front end.
- `vcmihighresgen_worker` performs generation in a separate process.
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
- `worker/` owns the command-line generation process.
- `runtime/` owns Real-ESRGAN and GFPGAN packaging.

Application and library directories define their own `CMakeLists.txt`. Internal
source groups are listed by the target that owns them.

The ncnn submodule is pinned to release `20261020`
(`7e36d25cb153092ba87a60530455c7376fedf452`). The nested `glslang`
submodule follows the commit recorded by that ncnn release.

The GUI locates `vcmihighresgen_worker.exe` beside itself. The worker path can be
overridden in the GUI or with `VCMI_HIGH_RES_GENERATOR_WORKER`. The launcher
locates `vcmihighresgen_gui.exe` beside itself and can use
`VCMI_HIGH_RES_GENERATOR_GUI` as an override.

The worker accepts a JSON resource list and emits one JSON event per line when
`--progress-json` is set. Generation output is written directly by the worker;
the GUI only consumes status events and the generated logs.

Build with:

```powershell
cmake --build build --config Debug --target vcmihighresgen_gui
```

The GUI target depends on the worker target.

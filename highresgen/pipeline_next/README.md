# High-resolution generation pipeline

This directory is an independent pipeline skeleton for the high-resolution generator. It does not include or modify the existing generator, GUI, worker, Qt code, or image-processing libraries.

The core library only requires C++20 and the standard threading library. Decoding, local inference, remote inference, image resizing, encoding, and file output are attached by the caller.

See `DESIGN.md` for the core architecture, contracts, lifecycle, and tradeoffs. See `batching/DESIGN.md` for the batching scheduler and remote processing model.

The project is split into:

```text
core/       Pipeline data model, stage contract, and runner
batching/   Optional grouped execution adapter
```

## Registration and composition

`PipelineRegistry` maps implementation names to stage factories for each pipeline slot. A `PipelinePlan` selects one implementation for every slot, and `build()` converts that plan into a runnable `PipelineRecipe` in the fixed stage order.

```cpp
#include "highresgen/pipeline/PipelineRegistry.h"

HighResPipeline::PipelineRegistry registry;
registerApplicationStages(registry);

const HighResPipeline::PipelinePlan plan{
    .name = "realesrgan-x4",
    .decode = "decode.pcx",
    .prepare = "prepare.h3",
    .upscale = "upscale.realesrgan",
    .reconstruct = "reconstruct.identity",
    .postprocess = "postprocess.identity",
    .downscale = "downscale.lanczos",
    .encode = "encode.png",
    .commit = "commit.mod",
};

HighResPipeline::Result<HighResPipeline::PipelineRecipe> recipe = registry.build(plan);
if(!recipe)
    return recipe.error();
```

Registration is process-local and does not load dynamic libraries. Duplicate names within the same slot are rejected. An unknown implementation returns a `Result` error naming the missing slot and implementation. Every call to `build()` invokes the factories again, so each generation run receives fresh stage objects.

## Stage order

```text
Decode -> Prepare -> Upscale -> Reconstruct -> Postprocess -> Downscale -> Encode -> Commit
```

`PipelineRecipe` has one replaceable `Stage` for each position.

| Stage | Input -> output | Intended implementation |
| --- | --- | --- |
| `Decode` | `AssetRequest` -> `AssetPayload` | Read PCX, DEF frame, PNG, or another source. Set `sourceExtent`, `currentExtent`, and `targetScale`. |
| `Prepare` | `AssetPayload` -> `AssetPayload` | Palette conversion, alpha/mask preparation, orientation, tiling, or cache lookup. |
| `Upscale` | `AssetPayload` -> `AssetPayload` | Real-ESRGAN x4, xSRZ, or another local upscaler. `IdentityTransformStage` is a valid no-op. |
| `Reconstruct` | `AssetPayload` -> `AssetPayload` | Optional diffusion/model reconstruction such as SEEDVR2. This stage may change `currentExtent`. `IdentityTransformStage` skips it. |
| `Postprocess` | `AssetPayload` -> `AssetPayload` | Face repair, masks, compositing, denoising, or detail repair. It must preserve frame count, `sourceExtent`, and `currentExtent`; the runner enforces this. It does not perform the final output-scale reduction. |
| `Downscale` | `AssetPayload` -> `ScaledAsset` | The only final output-scale step. Use `scaledExtent(frame.sourceExtent, targetScale)` and set `ScaledFrame::scale`. |
| `Encode` | `ScaledAsset` -> `EncodedAsset` | Encode PNG or another target format. |
| `Commit` | `EncodedAsset` -> `CommittedAsset` | Write output atomically, update a manifest, and return committed paths. |

`AssetRequest::targetScale` and `AssetPayload::targetScale` carry the selected x2, x3, or x4 output multiplier. Intermediate stages may work at any size. `Reconstruct` may return a larger or smaller working image; `Downscale` resolves the final extent from the original source extent and requested output multiplier.

## Assembly

`Upscale` can be omitted for a particular recipe:

```cpp
recipe.upscale = std::make_shared<HighResPipeline::IdentityTransformStage>("Upscale");
recipe.reconstruct = std::make_shared<HighResPipeline::IdentityTransformStage>("Reconstruct");
```

A concrete implementation is attached with `CallbackStage`:

```cpp
recipe.upscale = std::make_shared<HighResPipeline::CallbackStage<
    HighResPipeline::AssetPayload,
    HighResPipeline::AssetPayload>>(
    "Real-ESRGAN",
    [&realEsrgan](HighResPipeline::AssetPayload && input, HighResPipeline::StageContext & context)
    {
        return realEsrgan.upscale(std::move(input), context);
    }
);
```

The callback owns the adapter to the concrete library or process. The pipeline core does not include Qt, VCMI, Real-ESRGAN, CUDA, or networking headers.

`CallbackStage` evaluates lazily when its future is consumed. Use `BatchingTransformStage` from `highresgen/pipeline/batching/BatchingTransformStage.h`, or a custom `Stage`, when a step needs worker threads, concurrent local jobs, or grouped remote calls.

## Batched remote workers

`BatchingTransformStage` implements batch collection without putting batch policy into `PipelineRunner`:

- New tasks enter an open group.
- A group is sealed when `maxItems` is reached, `maxWait` expires, or `closeInput()` is called.
- Up to `maxConcurrentGroups` sealed groups run at once.
- While the first group is in flight, later tasks still enter the next open group.
- When a running group finishes, the next sealed group starts immediately.
- `closeInput()` flushes a partial group, so a short final group is not lost.

The `BatchProcessor` is the business implementation. It receives one vector and can make one local call or one remote API request:

```cpp
auto reconstruct = std::make_shared<HighResPipeline::BatchingTransformStage>(
    "SEEDVR2",
    HighResPipeline::BatchOptions{
        .maxItems = 4,
        .maxWait = std::chrono::seconds(2),
        .maxConcurrentGroups = 2,
        .maxPendingItems = 32,
    },
    [&remote](const std::vector<HighResPipeline::AssetPayload> & inputs,
              HighResPipeline::StageContext & context)
    {
        return remote.reconstructBatch(inputs, context.cancellation);
    }
);
recipe.reconstruct = reconstruct;
```

The processor must return exactly one result per input, in the same order. Batching is therefore a stage implementation detail, not a pipeline stage or a special pipeline mode.

`StageContext`, the referenced cancellation token, and the progress sink must remain alive until all stage futures and in-flight groups have drained. A progress sink used by concurrent groups must be thread-safe. A blocking remote call must observe cancellation itself; a batcher can stop dispatching new groups but cannot interrupt a call already blocked inside the processor.

A stage object is intended for one pipeline run. `closeInput()` is part of its lifecycle; construct fresh stage instances for each new generation job.

## Runner behavior

`PipelineRunner` drains one stage before submitting the next stage. This keeps the core simple and makes batching observable across all assets of a stage. Batch groups can overlap inside `BatchingTransformStage`, but different pipeline stages do not stream concurrently.

Failures are recorded per asset in `RunReport::failures`. Successful assets continue through later stages. A missing stage with pending input, a processor result-count mismatch, and a Postprocess extent change are reported as stage failures.

## Build and test

This directory is a standalone CMake project and is not added to the root VCMI build.

```powershell
cmake -S highresgen/pipeline_next -B build-pipeline-next -G "Visual Studio 17 2022" -A x64
cmake --build build-pipeline-next --config Debug
ctest --test-dir build-pipeline-next -C Debug --output-on-failure
```

The core tests cover stage order, no-op stages, resize through `Reconstruct`, the Postprocess extent invariant, x2/x3/x4 target extents, failures, cancellation, registry composition, duplicate registration, unknown implementations, and fresh factories per build. The batching tests cover full groups, partial-group flush, cross-group collection, the concurrent-group limit, and cancellation.

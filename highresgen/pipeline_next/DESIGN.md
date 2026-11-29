# High-Resolution Pipeline Design

## 1. Purpose

This document describes the independent pipeline in `highresgen/pipeline_next`.

The design has four goals:

1. Make the full generation flow explicit and deterministic.
2. Keep the pipeline core independent of Qt, VCMI, image libraries, inference runtimes, remote services, and the file system.
3. Allow each concrete implementation to be assembled later.
4. Allow stage implementations to use grouped remote inference without making batching a special mode of the pipeline core.

The existing generator, worker, GUI, and image-processing code are not part of this design and are not modified by it.

## 2. Stage Flow

```text
AssetRequest
    -> Decode
    -> Prepare
    -> Upscale
    -> Reconstruct
    -> Postprocess
    -> Downscale
    -> Encode
    -> Commit
    -> CommittedAsset
```

The stage order is fixed by `PipelineRecipe`. Each position holds a replaceable `Stage` instance.

The fixed order provides a stable contract for implementations and tests. Optional work is represented by no-op stages instead of conditional branching inside the runner.

## 3. Architecture

The implementation is split into two libraries:

```text
highres_pipeline_next
    Pipeline contract
    Pipeline recipe
    Result and error types
    Asset data model
    Runner

highres_pipeline_next_batching
    Generic asynchronous group collection
    Batch scheduling and backpressure
    Calls a caller-provided BatchProcessor
```

The physical layout follows the library boundary:

```text
pipeline_next/
    core/
    batching/
    CMakeLists.txt
    README.md
    DESIGN.md
```

The core library does not include the batching adapter. It has no dependency on the batching implementation, remote APIs, Qt, VCMI, Real-ESRGAN, CUDA, or networking.

This separation is intentional:

- The pipeline core owns data flow and stage ordering.
- A stage implementation owns execution strategy.
- Batching belongs to a stage implementation because only the concrete stage knows whether one call can process several images.
- The remote API adapter owns request construction, response mapping, retries, and service-specific error handling.

## 4. Data Model

### 4.1 AssetRequest

`AssetRequest` describes an input job:

```cpp
struct AssetRequest
{
    AssetId id;
    AssetKind kind = AssetKind::IMAGE;
    int targetScale = 4;
};
```

`targetScale` is the requested final output multiplier, such as 2, 3, or 4.

### 4.2 AssetPayload

`AssetPayload` is the shared working representation for all intermediate stages:

```cpp
struct AssetPayload
{
    AssetId id;
    AssetKind kind;
    int targetScale;
    std::vector<FrameData> frames;
    std::shared_ptr<const void> layout;
    std::map<std::string, std::string> attributes;
};
```

Keeping one payload type through the middle stages makes stage assembly simple. A stage can be replaced without changing the runner or the neighboring stage signatures.

### 4.3 Frame Geometry

Each frame records two independent dimensions:

- `sourceExtent`: the original source image size.
- `currentExtent`: the current working image size.

`currentExtent` can change when `Upscale` or `Reconstruct` changes resolution. `sourceExtent` remains the authoritative source geometry for the final scale calculation.

The final expected output extent is:

```cpp
scaledExtent(frame.sourceExtent, payload.targetScale)
```

This means an implementation may produce an arbitrary intermediate size. `Downscale` is responsible for producing the requested final size.

`nominalScale` records the current working scale relative to the source for statistics and diagnostics. It does not determine the final output size.

### 4.4 Image Ownership

`ImageBuffer` contains:

- Pixel extent.
- Row stride.
- Pixel format.
- A `shared_ptr<const void>` pixel owner.

The shared owner keeps image memory alive while it is passed between stages. The pipeline core never inspects pixel data.

### 4.5 Output Types

The output flow is separated into three types:

- `ScaledAsset`: final-scale image data and masks.
- `EncodedAsset`: encoded artifacts and their relative paths.
- `CommittedAsset`: the final paths that were successfully committed.

`Downscale` does not encode. `Encode` does not write to persistent storage. `Commit` owns atomic output and manifest updates.

## 5. Stage Contract

All stages use the same interface:

```cpp
template<typename Input, typename Output>
class Stage
{
public:
    virtual std::string name() const = 0;
    virtual std::future<Result<Output>> submit(Input input, StageContext & context) = 0;
    virtual void closeInput() = 0;
    virtual void cancel() = 0;
};
```

### 5.1 submit

`submit()` accepts one input and returns a future result.

An implementation may:

- Execute immediately.
- Queue the task.
- Group the task with other tasks.
- Call a local process.
- Call a remote inference service.

### 5.2 closeInput

`closeInput()` tells the stage that no more inputs will be submitted for this run.

For a batching stage, this seals the current partial group and guarantees that the final group is processed.

### 5.3 cancel

`cancel()` prevents new work from being accepted or dispatched.

The cancellation token in `StageContext` is the cooperative cancellation mechanism for work already submitted. A blocking remote call must observe that token itself.

### 5.4 Result and Errors

`Result<T>` contains either a value or a `StageError`.

`StageError` records:

- Error kind.
- Stage name.
- Asset ID.
- Human-readable diagnostic message.

Exceptions from a stage are caught by the runner and converted into failures. They are not silently ignored.

### 5.5 CallbackStage

`CallbackStage` provides a low-dependency way to attach a function:

```cpp
recipe.upscale = std::make_shared<CallbackStage<AssetPayload, AssetPayload>>(
    "Real-ESRGAN",
    [&realEsrgan](AssetPayload && input, StageContext & context)
    {
        return realEsrgan.upscale(std::move(input), context);
    }
);
```

`CallbackStage` executes lazily when its future is consumed. It does not create one thread per asset.

Use a batching stage or a custom `Stage` when the implementation needs worker threads, concurrent local jobs, or grouped remote calls.

### 5.6 IdentityTransformStage

`IdentityTransformStage` returns the payload unchanged.

It is used for:

- `Upscale` when local upscaling is skipped.
- `Reconstruct` when model reconstruction is skipped.
- `Prepare` or `Postprocess` when no work is required.

## 6. Registry and Composition

`PipelineRegistry` provides a process-local registration mechanism for stage implementations. It does not load shared libraries and does not depend on any plugin framework.

The registry has typed factory maps:

- One map for `Decode`.
- Separate transform maps for `Prepare`, `Upscale`, `Reconstruct`, and `Postprocess`.
- One map for `Downscale`.
- One map for `Encode`.
- One map for `Commit`.

Factories are registered by string name:

```cpp
registry.registerDecode("decode.pcx", []()
{
    return std::make_shared<PcxDecodeStage>();
});

registry.registerTransform(
    PipelineSlot::Upscale,
    "upscale.realesrgan",
    [&realEsrgan]()
    {
        return std::make_shared<RealEsrganStage>(realEsrgan);
    }
);
```

`registerTransform()` only accepts the four `AssetPayload` transform slots. Decode, Downscale, Encode, and Commit use their own registration methods, preventing incompatible stage types from being registered in the wrong slot.

`PipelinePlan` selects one registered implementation for every slot:

```cpp
const PipelinePlan plan{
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
```

`PipelineRegistry::build()` resolves the plan in fixed pipeline order and returns `Result<PipelineRecipe>`.

- An unknown implementation returns `ErrorKind::INVALID_INPUT`.
- A factory exception returns `ErrorKind::FATAL`.
- A null factory result returns `ErrorKind::FATAL`.
- Duplicate registration throws `std::invalid_argument`.
- Empty implementation names and empty factories throw `std::invalid_argument`.

Factories are invoked on every `build()` call. This is required because stages have a one-run lifecycle. The same selection plan can therefore create independent recipes for separate generation jobs.

Factory captures must outlive the stages and pipeline runs they create. Registration should be completed before concurrent use; concurrent `build()` calls are safe after registration maps are no longer modified.

## 7. Pipeline Runner

`PipelineRunner` drains one stage before starting the next:

```text
submit all current-stage inputs
closeInput()
wait for all current-stage futures
collect successful outputs
submit successful outputs to the next stage
```

This is a barrier-style runner.

Advantages:

- Deterministic stage order.
- Simple failure isolation.
- Batching sees all assets belonging to a stage.
- No simultaneous residency of images in every stage.

Tradeoff:

- Different stages do not stream concurrently.
- While some assets are in `Reconstruct`, no remaining assets are still in `Upscale`.

Batch groups may run concurrently inside a batching stage. Cross-stage streaming would require a separate task-driven runner.

### 7.1 Ordering

The runner stores futures in submission order and consumes them in that order. Successful outputs therefore retain deterministic asset order even if individual jobs finish out of order.

### 7.2 Failure Isolation

Failures are recorded in `RunReport::failures`.

Successful assets continue to later stages. An asset that fails in one stage is not submitted to the next stage.

### 7.3 Missing Stages

If a stage is required for pending input but is not configured, the runner records a configuration failure for that stage.

### 7.4 Postprocess Geometry Invariant

`Reconstruct` may change `currentExtent`.

`Postprocess` may not change:

- Frame count.
- `sourceExtent`.
- `currentExtent`.

The runner captures frame geometry before `Postprocess` and compares it afterward. A changed asset is rejected before `Downscale`.

This keeps repair and compositing separate from output scaling.

## 8. Stage Responsibilities

| Stage | Input to output | Responsibility |
| --- | --- | --- |
| `Decode` | `AssetRequest` to `AssetPayload` | Decode PCX, DEF frames, PNG, or other input and initialize frame geometry. |
| `Prepare` | `AssetPayload` to `AssetPayload` | Palette conversion, alpha and mask preparation, orientation, tiling, or cache lookup. |
| `Upscale` | `AssetPayload` to `AssetPayload` | Real-ESRGAN, xSRZ, or another local upscaler. It may be a no-op. |
| `Reconstruct` | `AssetPayload` to `AssetPayload` | SEEDVR2 or another reconstruction model. It may change resolution. It may be a no-op. |
| `Postprocess` | `AssetPayload` to `AssetPayload` | Face repair, masks, compositing, denoising, and detail repair. Geometry must not change. |
| `Downscale` | `AssetPayload` to `ScaledAsset` | Resolve the requested final output scale from `sourceExtent` and `targetScale`. |
| `Encode` | `ScaledAsset` to `EncodedAsset` | Encode PNG or another game-ready format. |
| `Commit` | `EncodedAsset` to `CommittedAsset` | Write artifacts atomically and update output metadata. |

## 9. Batching Extension

Batching is deliberately outside the core library.

The core only defines the `Stage` contract, including `closeInput()` as the signal that no more input will arrive. A batching stage may use that signal to flush a partial group, but `PipelineRunner` has no batch state and no batch configuration.

See [`batching/DESIGN.md`](batching/DESIGN.md) for group scheduling, concurrency, backpressure, processor contracts, cancellation, and remote service integration.

## 10. Runtime Lifecycle

A stage object is intended for one pipeline run.

For each generation job:

1. Create fresh stage instances.
2. Assemble a `PipelineRecipe`.
3. Create a `CancellationToken`, `ProgressSink`, and `StageContext`.
4. Run the pipeline.
5. Drain all returned futures.
6. Destroy stages after all in-flight work has completed.

`closeInput()` is part of stage lifecycle. Reusing a closed stage for a second run is not supported.

## 11. Assembly Examples

### 11.1 Current Real-ESRGAN Pipeline

```text
Decode
Prepare
Real-ESRGAN x4
Reconstruct no-op
Postprocess
Downscale to targetScale
Encode
Commit
```

Assembly:

```cpp
recipe.upscale = realEsrganStage;
recipe.reconstruct = std::make_shared<IdentityTransformStage>("Reconstruct");
```

### 11.2 Optional Reconstruction Model

```text
Decode
Prepare
Upscale no-op
SEEDVR2 Reconstruct
Postprocess
Downscale to targetScale
Encode
Commit
```

Assembly:

```cpp
recipe.upscale = std::make_shared<IdentityTransformStage>("Upscale");
recipe.reconstruct = seedVr2Stage;
```

### 11.3 Batched Remote Reconstruction

Use the optional adapter in [`batching/DESIGN.md`](batching/DESIGN.md). The assembled object still implements `Stage<AssetPayload, AssetPayload>`, so the core recipe does not change.

## 12. Extension Points

The following implementations can be added without changing the runner:

- Source decoders.
- Palette and alpha preparation.
- Real-ESRGAN process or library adapter.
- xSRZ adapter.
- SEEDVR2 local or remote adapter.
- Mask and compositing operations.
- High-quality image resizers.
- PNG encoders.
- Atomic output and manifest writers.

Remote batching, byte limits, authentication, retries, and rate limiting belong in a stage adapter rather than the core pipeline.

## 13. Tradeoffs

- The fixed stage order is explicit but less flexible than a general graph. The expected generation workflow fits this linear model.
- The barrier runner is simple and batch-friendly, but it does not overlap different stages.
- In-memory `ImageBuffer` ownership avoids copies, but large jobs may still require memory-aware stage implementations.
- Cancellation is cooperative. A blocking stage implementation must observe the token itself.

## 14. Testing

The core test suite covers:

- X2, X3, and X4 target extent calculation.
- Full stage ordering.
- No-op upscale and reconstruction.
- Resolution change in `Reconstruct`.
- Postprocess geometry enforcement.
- Stage failure and cancellation.
- Registry composition, duplicate registration, unknown implementations, and fresh factories per build.

The batching test suite covers:

- Full-batch execution.
- Partial-group flush through `closeInput()`.
- Collection of a second group while the first is blocked.
- Sequential execution with `maxConcurrentGroups = 1`.
- Batch cancellation.
- Invalid batch options.

Build and test:

```powershell
cmake -S highresgen/pipeline_next -B build-pipeline-next -G "Visual Studio 17 2022" -A x64
cmake --build build-pipeline-next --config Debug
ctest --test-dir build-pipeline-next -C Debug --output-on-failure
```

## 15. File Map

```text
highresgen/pipeline_next/
    CMakeLists.txt
    README.md
    DESIGN.md
    core/
        CMakeLists.txt
        include/highresgen/pipeline/
            Pipeline.h
            PipelineRegistry.h
            Result.h
            Stage.h
            Types.h
        src/
            Pipeline.cpp
            PipelineRegistry.cpp
        tests/
            CorePipelineTest.cpp
    batching/
        CMakeLists.txt
        DESIGN.md
        include/highresgen/pipeline/batching/
            BatchingTransformStage.h
        src/
            BatchingTransformStage.cpp
        tests/
            BatchingTransformStageTest.cpp
```

# Batching Adapter Design

## 1. Purpose

`BatchingTransformStage` groups `AssetPayload` inputs so that a pipeline stage can process several assets in one local or remote call.

The adapter is independent of the pipeline core. It implements the normal `Stage<AssetPayload, AssetPayload>` contract and does not add batching concepts to `PipelineRunner`.

This design supports the following requirement:

```text
Group 1 is full and executing
Group 2 continues collecting items
Group 2 becomes full and waits for a slot
Group 1 finishes
Group 2 starts immediately
```

## 2. Dependency Direction

```text
highres_pipeline_next_batching -> highres_pipeline_next
highres_pipeline_next          -> no batching dependency
```

The public header is:

```cpp
#include "highresgen/pipeline/batching/BatchingTransformStage.h"
```

The batching target has its own include directory, source directory, tests, CMake file, and design document.

## 3. Components

The adapter has three primary components:

1. `BatchOptions`: collection and concurrency policy.
2. `BatchProcessor`: caller-provided business operation.
3. `BatchingTransformStage`: group scheduling and future completion.

## 4. Batch Options

```cpp
struct BatchOptions
{
    size_t maxItems = 8;
    std::chrono::milliseconds maxWait = std::chrono::milliseconds(2000);
    size_t maxConcurrentGroups = 1;
    size_t maxPendingItems = 1024;
};
```

### 4.1 maxItems

`maxItems` is the maximum number of assets in one processor call.

Reaching the limit seals the current group.

### 4.2 maxWait

`maxWait` limits how long the first item in an open group waits for more items.

The deadline starts when the first item enters an empty group. Additional items do not extend the deadline.

A value of zero disables the time-based seal. A group then executes only when it becomes full or when input closes.

### 4.3 maxConcurrentGroups

`maxConcurrentGroups` limits how many sealed groups can execute simultaneously.

The value must be greater than zero.

### 4.4 maxPendingItems

`maxPendingItems` limits the combined number of items in open, sealed, and in-flight groups.

This provides backpressure when submission runs faster than the processor.

`maxPendingItems` must be at least `maxItems`. Otherwise, a group could not become full before the pending limit rejects another item.

## 5. Internal State

The stage maintains:

```text
openGroup        Accepting new items.
sealedGroups     Closed groups waiting for an execution slot.
inFlightGroups   The number of groups currently executing.
pendingItems     Total items in open, sealed, and in-flight groups.
```

The state is protected by a mutex. A condition variable wakes the coordinator when state changes or a timeout expires.

## 6. Group Lifecycle

1. `submit()` places an item in `openGroup`.
2. The group is sealed when `maxItems` is reached.
3. The coordinator seals the group when `maxWait` expires.
4. `closeInput()` seals the current partial group.
5. A sealed group is dispatched when an execution slot is available.
6. The processor receives the complete group as one vector.
7. The processor returns one result per item.
8. Each item's promise is completed.
9. The execution slot is released and the next sealed group is dispatched.

All of these events are coordinated through the same mutex and condition variable, so a producer can continue adding items to the next open group while an earlier group is executing.

## 7. Partial Group Flush

`closeInput()` guarantees that the final partial group is not lost.

Example:

```text
maxItems = 8
submitted items = 3
closeInput()
processor receives = 3 items
```

`PipelineRunner` calls `closeInput()` after submitting all assets for the current stage, so the last group is always flushed.

## 8. Processor Contract

The caller supplies:

```cpp
using BatchProcessor = std::function<
    Result<std::vector<Result<AssetPayload>>>(
        const std::vector<AssetPayload> &,
        StageContext &
    )
>;
```

The processor must return exactly one result per input, in the same order.

Failure behavior:

- A batch-level `StageError` is copied to every item in the group.
- A result-count mismatch produces a fatal error for every item.
- An exception is caught and converted into a fatal error for every item.

This keeps per-asset completion deterministic even when the whole batch fails.

## 9. Business Boundary

The batching adapter owns generic scheduling concerns:

- Group collection.
- Timeout handling.
- Execution slots.
- Backpressure.
- Promise completion.
- Partial-group flushing.
- Cancellation of queued work.

The business processor owns:

- Request payload construction.
- Endpoint and model selection.
- Authentication.
- Retry and rate-limit policy.
- The local or remote call itself.
- Response parsing and result mapping.
- Remote cancellation support.

This is why batching is a stage implementation rather than a pipeline mode.

## 10. Remote API Example

```cpp
auto reconstruct = std::make_shared<BatchingTransformStage>(
    "SEEDVR2",
    BatchOptions{
        .maxItems = 4,
        .maxWait = std::chrono::seconds(2),
        .maxConcurrentGroups = 2,
        .maxPendingItems = 32,
    },
    [&remote](const std::vector<AssetPayload> & inputs, StageContext & context)
    {
        return remote.reconstructBatch(inputs, context.cancellation);
    }
);

recipe.reconstruct = reconstruct;
```

The pipeline core only sees an `AssetPayload -> AssetPayload` stage.

For registry-based composition, place the same construction inside a transform factory:

```cpp
registry.registerTransform(
    PipelineSlot::Reconstruct,
    "reconstruct.seedvr2",
    [&remote, options]()
    {
        return std::make_shared<BatchingTransformStage>(
            "SEEDVR2",
            options,
            [&remote](const std::vector<AssetPayload> & inputs, StageContext & context)
            {
                return remote.reconstructBatch(inputs, context.cancellation);
            }
        );
    }
);
```

The registry creates a fresh batcher for each `PipelineRecipe`.

## 11. Cancellation

There are two cancellation paths.

### 11.1 Stage Cancellation

`cancel()` sets the stage to canceled, closes input, and completes open and sealed groups with a cancellation error.

### 11.2 Cooperative Cancellation

The cancellation token in `StageContext` is checked:

- Before accepting new input.
- Before starting a processor call.
- By the business processor during a blocking local or remote operation.

The batcher cannot forcibly interrupt a blocking processor call. The remote adapter must observe the token and terminate its request or wait.

If the processor ignores cancellation, stage destruction can wait until that call returns.

## 12. Context and Lifetime

A batcher uses the first `StageContext` passed to `submit()` for all groups.

All submissions to one batcher instance should use the same context.

The following objects must outlive all futures and in-flight groups:

- `StageContext`.
- `CancellationToken`.
- `ProgressSink`.

Concurrent groups may report progress at the same time, so the progress sink must be thread-safe.

A `BatchingTransformStage` is intended for one pipeline run. Create a fresh instance for each generation job.

## 13. Group Execution

Each dispatched group is processed by a worker thread. The coordinator limits the number of active group threads through `maxConcurrentGroups`.

When a group completes:

1. Item promises are completed.
2. The in-flight count is reduced.
3. Pending item accounting is updated.
4. Waiting coordinators and submitters are notified.
5. Another sealed group can be dispatched.

The processor may run local work or one remote API call. The adapter does not prescribe how the call is made.

## 14. Ordering

Items within a group preserve submission order.

Groups are dispatched in sealing order.

Group execution may be concurrent, but each item remains associated with its original submitted payload and promise.

## 15. Backpressure Example

With:

```text
maxItems = 4
maxPendingItems = 16
```

The batcher can hold at most sixteen items across open, sealed, and in-flight groups. Once the limit is reached, additional submissions receive a fatal error until pending work drains.

A future extension can add a byte-based limit to `BatchOptions` without changing the pipeline core.

## 16. Validation

The constructor rejects:

- `maxItems == 0`.
- `maxConcurrentGroups == 0`.
- `maxPendingItems < maxItems`.
- Negative `maxWait`.

This prevents deadlocks and configurations that cannot form or dispatch a full group.

## 17. Tests

The batching test suite covers:

- A full group executes without `closeInput()`.
- A partial group is flushed by `closeInput()`.
- Group 2 collects items while Group 1 is blocked.
- Group 2 starts after Group 1 releases the execution slot.
- `maxConcurrentGroups` limits active processors.
- Cancellation prevents the processor from being called.
- Invalid options are rejected.

The tests are in `batching/tests/BatchingTransformStageTest.cpp`.

## 18. File Map

```text
highresgen/pipeline_next/batching/
    CMakeLists.txt
    DESIGN.md
    include/highresgen/pipeline/batching/
        BatchingTransformStage.h
    src/
        BatchingTransformStage.cpp
    tests/
        BatchingTransformStageTest.cpp
```

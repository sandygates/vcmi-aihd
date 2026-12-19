# 高分辨率生成流水线（pipeline_next）

本目录是高分辨率生成器的独立流水线骨架。它不包含也不修改现有的生成器、GUI、worker、Qt 代码或任何图像处理库。

核心库仅依赖 C++20 与标准线程库。解码、本地推理、远程推理、图像缩放、编码和文件落盘均由调用方按需装配。

核心架构、接口契约、生命周期与权衡详见 `DESIGN.md`；批处理调度器与远程处理模型详见 `batching/DESIGN.md`。

工程拆分为两部分：

```text
core/       流水线数据模型、阶段契约与运行器
batching/   可选的分组批处理执行适配器
```

## 注册与装配

`PipelineRegistry` 负责为每个流水线槽位建立“实现名称 → 阶段工厂”的映射。`PipelinePlan` 为每个槽位选定具体实现，调用 `build()` 后按固定阶段顺序生成可运行的 `PipelineRecipe`。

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

注册仅在当前进程内有效，不涉及动态库加载。同一槽位内禁止重名注册；遇到未知实现时返回 `Result` 错误并指明缺失的槽位与实现名称。每次调用 `build()` 都会重新调用工厂函数，确保每次生成任务拿到全新的阶段实例。

## 阶段顺序

```text
Decode -> Prepare -> Upscale -> Reconstruct -> Postprocess -> Downscale -> Encode -> Commit
```

`PipelineRecipe` 在每个位置持有一个可替换的 `Stage`。

| 阶段 | 输入 -> 输出 | 预期职责 |
| --- | --- | --- |
| `Decode` | `AssetRequest` -> `AssetPayload` | 读取 PCX、DEF 帧、PNG 或其他源，设置 `sourceExtent`、`currentExtent` 与 `targetScale`。 |
| `Prepare` | `AssetPayload` -> `AssetPayload` | 调色板转换、alpha/遮罩准备、方向校正、分块或缓存查询。 |
| `Upscale` | `AssetPayload` -> `AssetPayload` | Real-ESRGAN x4、xSRZ 或其他本地超分实现。可使用 `IdentityTransformStage` 作为空操作跳过。 |
| `Reconstruct` | `AssetPayload` -> `AssetPayload` | 可选的扩散/模型重建（如 SEEDVR2）。此阶段允许修改 `currentExtent`。可用 `IdentityTransformStage` 跳过。 |
| `Postprocess` | `AssetPayload` -> `AssetPayload` | 人脸修复、遮罩、合成、降噪或细节修补。必须保持帧数、`sourceExtent` 与 `currentExtent` 不变（由运行器强制校验），且不执行最终输出倍率缩放。 |
| `Downscale` | `AssetPayload` -> `ScaledAsset` | 唯一的最终输出倍率缩放步骤。基于 `scaledExtent(frame.sourceExtent, targetScale)` 计算尺寸并设置 `ScaledFrame::scale`。 |
| `Encode` | `ScaledAsset` -> `EncodedAsset` | 编码为 PNG 或其他目标格式。 |
| `Commit` | `EncodedAsset` -> `CommittedAsset` | 原子落盘、更新 manifest 并返回已提交路径。 |

`AssetRequest::targetScale` 和 `AssetPayload::targetScale` 携带选定的 x2、x3 或 x4 输出倍率。中间阶段可在任意工作尺寸下处理，`Reconstruct` 可以返回更大或更小的工作图，最终尺寸统一由 `Downscale` 根据原始 `sourceExtent` 与目标倍率确定。

## 装配方式

特定方案可以省略 `Upscale` 或 `Reconstruct`：

```cpp
recipe.upscale = std::make_shared<HighResPipeline::IdentityTransformStage>("Upscale");
recipe.reconstruct = std::make_shared<HighResPipeline::IdentityTransformStage>("Reconstruct");
```

通过 `CallbackStage` 挂载具体实现：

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

回调负责持有具体库或进程的适配器。流水线核心不引入 Qt、VCMI、Real-ESRGAN、CUDA 或网络头文件。

`CallbackStage` 在消费其 `future` 时惰性求值。当某个步骤需要工作线程、并发本地任务或分组远程调用时，使用 `highresgen/pipeline/batching/BatchingTransformStage.h` 中的 `BatchingTransformStage` 或自定义 `Stage`。

## 批处理远程工作器

`BatchingTransformStage` 在不向 `PipelineRunner` 引入批处理策略的前提下实现了分组收集：

- 新任务进入开放分组（open group）。
- 达到 `maxItems`、`maxWait` 超时或调用 `closeInput()` 时封口当前分组。
- 最多同时运行 `maxConcurrentGroups` 个已封口分组。
- 第一个分组执行期间，后续任务仍继续进入下一个开放分组。
- 正在运行的分组完成后，下一个已封口分组立即启动。
- `closeInput()` 会刷新未满的尾组，避免末尾批次丢失。

`BatchProcessor` 是实际业务处理器，接收一个输入向量并可执行单次本地批调用或远程 API 请求：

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

处理器必须按输入顺序为每个输入返回恰好一个结果。因此批处理只是某个阶段的内部实现细节，而非流水线独立阶段或特殊模式。

`StageContext`、其引用的取消令牌和进度接收器必须存活至所有阶段 `future` 和在途分组排空为止。并发分组共享的进度接收器必须是线程安全的。阻塞式远程调用必须自行监听取消令牌：批处理器可以停止派发新分组，但无法强行打断已经阻塞在处理器内部的调用。

每个阶段对象仅面向单次流水线运行。`closeInput()` 属于其生命周期的一部分，每次新生成任务都应构造新的阶段实例。

## 运行器行为

`PipelineRunner` 会先排空当前阶段，再向下一阶段提交输入。这使核心逻辑保持简洁，并让批处理能看到该阶段的全部资产。批次组可以在 `BatchingTransformStage` 内部重叠并发，但不同流水线阶段之间不做跨阶段流式并发。

失败按资产记录在 `RunReport::failures` 中，成功的资产继续进入后续阶段。存在待处理输入但缺少对应阶段、处理器返回结果数量不匹配、以及 `Postprocess` 修改几何尺寸均会上报为阶段失败。

## 构建与测试

本目录为独立的 CMake 工程，不直接加入根 VCMI 构建：

```powershell
cmake -S highresgen/pipeline_next -B build-pipeline-next -G "Visual Studio 17 2022" -A x64
cmake --build build-pipeline-next --config Debug
ctest --test-dir build-pipeline-next -C Debug --output-on-failure
```

核心测试覆盖：阶段顺序、空操作阶段、`Reconstruct` 分辨率变化、`Postprocess` 几何不变式、x2/x3/x4 目标尺寸、失败隔离、取消、注册表装配、重复注册、未知实现以及每次构建创建新实例。批处理测试覆盖：满组执行、尾组刷新、跨组并发收集、并发组上限与取消。

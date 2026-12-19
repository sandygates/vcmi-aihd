# 高分辨率流水线设计文档

## 1. 设计目标

本文档描述位于 `highresgen/pipeline_next` 的独立高清生成流水线。

设计包含四个核心目标：

1. 让完整的生成流程显式且确定。
2. 保持流水线核心与 Qt、VCMI、图像库、推理运行时、远程服务及文件系统完全解耦。
3. 允许后续按需装配各个阶段的具体实现。
4. 支持阶段实现采用分组远程推理，而无需在流水线核心引入特殊的“批处理模式”。

现有的生成器、worker、GUI 与图像处理代码不属于本设计范围，也不受本设计修改。

## 2. 阶段流程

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

阶段顺序由 `PipelineRecipe` 固定，每个槽位持有一个可替换的 `Stage` 实例。

固定顺序为具体实现和测试提供稳定契约；可选步骤通过空操作（no-op）阶段表达，而不在运行器内部编写条件分支。

## 3. 架构划分

实现拆分为两个库：

```text
highres_pipeline_next
    流水线契约（Pipeline contract）
    流水线配方（Pipeline recipe）
    结果与错误类型（Result / StageError）
    资产数据模型（Asset data model）
    运行器（Runner）

highres_pipeline_next_batching
    通用异步分组收集
    批处理调度与背压控制
    调用调用方提供的 BatchProcessor
```

物理目录结构严格对应库边界：

```text
pipeline_next/
    core/
    batching/
    CMakeLists.txt
    README.md
    DESIGN.md
```

核心库不包含批处理适配器，也不依赖批处理实现、远程 API、Qt、VCMI、Real-ESRGAN、CUDA 或网络库。

这一分层是有意为之：

- 流水线核心负责数据流转与阶段顺序。
- 阶段实现负责自身执行策略。
- 批处理归属于阶段实现，因为只有具体阶段才知道单次调用能否处理多张图像。
- 远程 API 适配器负责请求构造、响应映射、重试及服务专属错误处理。

## 4. 数据模型

### 4.1 AssetRequest

`AssetRequest` 描述单个输入任务：

```cpp
struct AssetRequest
{
    AssetId id;
    AssetKind kind = AssetKind::IMAGE;
    int targetScale = 4;
};
```

`targetScale` 表示请求的最终输出倍率，例如 2、3 或 4。

### 4.2 AssetPayload

`AssetPayload` 是所有中间阶段共享的工作数据载体：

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

中间阶段统一使用同一种载荷类型可大幅简化装配：替换任意中间阶段都无需改动运行器或相邻阶段的接口签名。

### 4.3 帧几何信息（Frame Geometry）

每一帧独立记录两组尺寸：

- `sourceExtent`：原始源图尺寸。
- `currentExtent`：当前工作图尺寸。

当 `Upscale` 或 `Reconstruct` 改变分辨率时，`currentExtent` 会随之更新；而 `sourceExtent` 始终作为最终倍率计算的权威基准。

最终预期输出尺寸为：

```cpp
scaledExtent(frame.sourceExtent, payload.targetScale)
```

这意味着中间实现可以使用任意工作尺寸，最终由 `Downscale` 负责生成请求的目标尺寸。

`nominalScale` 记录当前工作图相对源图的名义倍率，仅用于统计与诊断，不决定最终输出尺寸。

### 4.4 图像所有权（Image Ownership）

`ImageBuffer` 包含：

- 像素尺寸（Pixel extent）。
- 行步长（Row stride）。
- 像素格式（Pixel format）。
- `shared_ptr<const void>` 像素所有权句柄。

共享所有权句柄保证图像内存在阶段传递期间保持有效，流水线核心自身从不检视像素内容。

### 4.5 输出类型

输出流清晰划分为三种类型：

- `ScaledAsset`：最终倍率的图像数据与遮罩。
- `EncodedAsset`：已编码产物及其相对路径。
- `CommittedAsset`：已成功提交落盘的最终路径。

`Downscale` 不做编码，`Encode` 不写持久化存储，`Commit` 专责原子落盘与 manifest 更新。

## 5. 阶段契约（Stage Contract）

所有阶段遵循统一接口：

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

`submit()` 接收单个输入并返回异步结果 `future`。

具体实现可以：

- 立即同步执行。
- 放入任务队列。
- 与其他任务合并成批。
- 调用本地进程。
- 调用远程推理服务。

### 5.2 closeInput

`closeInput()` 通知该阶段本次运行不会再有新的输入提交。

对于批处理阶段，该信号用于立即封口当前未满分组，确保尾组一定会被执行。

### 5.3 cancel

`cancel()` 阻止阶段继续接收或派发新任务。

`StageContext` 中的取消令牌是对已提交任务的协作式取消机制；阻塞式远程调用必须自行监听该令牌。

### 5.4 Result 与错误

`Result<T>` 要么持有成功值，要么持有 `StageError`。

`StageError` 记录：

- 错误类型（Error kind）。
- 阶段名称（Stage name）。
- 资产 ID（Asset ID）。
- 可读的诊断信息。

阶段抛出的异常会被运行器捕获并转换为失败记录，绝不静默吞掉。

### 5.5 CallbackStage

`CallbackStage` 提供低依赖的函数挂载方式：

```cpp
recipe.upscale = std::make_shared<CallbackStage<AssetPayload, AssetPayload>>(
    "Real-ESRGAN",
    [&realEsrgan](AssetPayload && input, StageContext & context)
    {
        return realEsrgan.upscale(std::move(input), context);
    }
);
```

`CallbackStage` 在消费其 `future` 时惰性求值，不会为每个资产单独创建线程。

若实现需要工作线程、并发本地任务或分组远程调用，应使用批处理阶段或自定义 `Stage`。

### 5.6 IdentityTransformStage

`IdentityTransformStage` 原样返回输入载荷，适用于：

- 跳过本地超分时的 `Upscale`。
- 跳过模型重建时的 `Reconstruct`。
- 无需处理时的 `Prepare` 或 `Postprocess`。

## 6. 注册表与装配（Registry and Composition）

`PipelineRegistry` 提供进程内的阶段实现注册机制，不加载共享库，也不依赖插件框架。

注册表维护强类型的工厂映射表：

- `Decode` 映射表。
- `Prepare`、`Upscale`、`Reconstruct` 与 `Postprocess` 各自的变换映射表。
- `Downscale` 映射表。
- `Encode` 映射表。
- `Commit` 映射表。

按字符串名称注册工厂：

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

`registerTransform()` 仅接受四个 `AssetPayload` 变换槽位；`Decode`、`Downscale`、`Encode` 和 `Commit` 各有独立注册方法，从类型层面防止把不兼容的阶段注册到错误槽位。

`PipelinePlan` 为每个槽位选定一个已注册实现：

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

`PipelineRegistry::build()` 按固定流水线顺序解析方案并返回 `Result<PipelineRecipe>`：

- 未知实现返回 `ErrorKind::INVALID_INPUT`。
- 工厂抛出异常返回 `ErrorKind::FATAL`。
- 工厂返回空指针返回 `ErrorKind::FATAL`。
- 重复注册抛出 `std::invalid_argument`。
- 空实现名或空工厂抛出 `std::invalid_argument`。

每次调用 `build()` 都会重新调用工厂函数。这是必要的，因为阶段对象仅面向单次运行生命周期，从而同一份方案可为不同生成任务构建相互独立的配方实例。

工厂捕获的对象必须长于所创建阶段及流水线运行的生命周期。注册应在并发使用前完成；注册表不再修改后，并发调用 `build()` 是线程安全的。

## 7. 流水线运行器（Pipeline Runner）

`PipelineRunner` 在进入下一阶段前会先排空当前阶段：

```text
提交当前阶段的全部输入
closeInput()
等待当前阶段的所有 future 完成
收集成功输出
将成功输出提交至下一阶段
```

这是一种屏障式（barrier-style）运行器。

优点：

- 阶段顺序完全确定。
- 失败隔离逻辑清晰简单。
- 批处理能够看到同一阶段的全部资产。
- 避免所有阶段同时在内存中驻留大量图像。

权衡：

- 不同阶段之间不并发流式执行。
- 当部分资产处于 `Reconstruct` 时，不会有剩余资产仍在 `Upscale`。

批处理阶段内部允许多个批次组并发执行；若未来需要跨阶段流式执行，可另行实现任务驱动型运行器。

### 7.1 顺序保证

运行器按提交顺序存储并消费 `future`。即便各任务乱序完成，成功输出仍保持确定性的资产顺序。

### 7.2 失败隔离

失败记录在 `RunReport::failures` 中。

成功的资产继续进入后续阶段，在某一阶段失败的资产不会被提交到下一阶段。

### 7.3 缺失阶段处理

若某阶段有待处理输入但未配置实例，运行器会为该阶段记录一条配置错误。

### 7.4 Postprocess 几何不变式

`Reconstruct` 允许改变 `currentExtent`。

`Postprocess` 严禁改变以下属性：

- 帧数（Frame count）。
- `sourceExtent`。
- `currentExtent`。

运行器在 `Postprocess` 执行前后分别捕获并比对帧几何信息；若发现改动，会在进入 `Downscale` 前拒绝该资产。

该约束将图像修补/合成与最终倍率缩放彻底解耦。

## 8. 各阶段职责一览

| 阶段 | 输入与输出 | 职责说明 |
| --- | --- | --- |
| `Decode` | `AssetRequest` → `AssetPayload` | 解码 PCX、DEF 帧、PNG 或其他输入并初始化帧几何信息。 |
| `Prepare` | `AssetPayload` → `AssetPayload` | 调色板转换、alpha 与遮罩准备、方向校正、分块或缓存查询。 |
| `Upscale` | `AssetPayload` → `AssetPayload` | Real-ESRGAN、xSRZ 或其他本地超分实现，可为空操作。 |
| `Reconstruct` | `AssetPayload` → `AssetPayload` | SEEDVR2 或其他重建模型，允许改变分辨率，可为空操作。 |
| `Postprocess` | `AssetPayload` → `AssetPayload` | 人脸修复、遮罩、合成、降噪与细节修补，不得改变几何尺寸。 |
| `Downscale` | `AssetPayload` → `ScaledAsset` | 基于 `sourceExtent` 与 `targetScale` 生成请求的最终输出倍率。 |
| `Encode` | `ScaledAsset` → `EncodedAsset` | 编码为 PNG 或其他游戏可用格式。 |
| `Commit` | `EncodedAsset` → `CommittedAsset` | 原子写入产物并更新输出元数据。 |

## 9. 批处理扩展

批处理有意放在核心库之外。

核心库仅在 `Stage` 契约中提供 `closeInput()` 作为“无更多输入”的信号。批处理阶段可借此刷新未满尾组，而 `PipelineRunner` 本身不感知任何批处理状态或配置。

关于分组调度、并发、背压、处理器契约、取消与远程服务集成，详见 [`batching/DESIGN.md`](batching/DESIGN.md)。

## 10. 运行时生命周期

阶段对象仅用于单次流水线运行。

每次生成任务的完整生命周期：

1. 创建全新的阶段实例。
2. 装配 `PipelineRecipe`。
3. 创建 `CancellationToken`、`ProgressSink` 与 `StageContext`。
4. 执行流水线。
5. 排空所有返回的 `future`。
6. 待所有在途工作结束后销毁阶段实例。

`closeInput()` 属于阶段生命周期的一部分，不支持复用已关闭的阶段执行第二次运行。

## 11. 装配示例

### 11.1 当前 Real-ESRGAN 流水线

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

装配代码：

```cpp
recipe.upscale = realEsrganStage;
recipe.reconstruct = std::make_shared<IdentityTransformStage>("Reconstruct");
```

### 11.2 可选重建模型流水线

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

装配代码：

```cpp
recipe.upscale = std::make_shared<IdentityTransformStage>("Upscale");
recipe.reconstruct = seedVr2Stage;
```

### 11.3 批处理远程重建

使用 [`batching/DESIGN.md`](batching/DESIGN.md) 中的可选适配器。装配出的对象依然实现 `Stage<AssetPayload, AssetPayload>`，核心配方无需任何改动。

## 12. 扩展点

以下实现均可在不修改运行器的情况下直接接入：

- 源解码器（Source decoders）。
- 调色板与 alpha 预处理。
- Real-ESRGAN 进程或库适配器。
- xSRZ 适配器。
- SEEDVR2 本地或远程适配器。
- 遮罩与合成操作。
- 高质量图像缩放器。
- PNG 编码器。
- 原子落盘与 manifest 写入器。

远程分批、字节数上限、鉴权、重试和限流均应归属阶段适配器，而非核心流水线。

## 13. 设计权衡

- 固定阶段顺序明确清晰，虽然不如通用 DAG 灵活，但高度契合当前生成工作流的线性模型。
- 屏障式运行器简单且对批处理友好，代价是不同阶段无法重叠并发。
- 内存 `ImageBuffer` 共享所有权避免了数据拷贝，但大规模任务仍需阶段实现具备内存感知能力。
- 取消机制为协作式，阻塞式阶段实现必须自行检查取消令牌。

## 14. 测试

核心测试套件覆盖：

- X2、X3 与 X4 目标尺寸计算。
- 完整阶段执行顺序。
- 空操作超分与重建。
- `Reconstruct` 阶段分辨率变更。
- `Postprocess` 几何不变式强制校验。
- 阶段失败与取消。
- 注册表装配、重复注册、未知实现以及每次构建创建新工厂实例。

批处理测试套件覆盖：

- 满批执行。
- 通过 `closeInput()` 刷新尾组。
- 首组阻塞时继续收集第二组。
- `maxConcurrentGroups = 1` 时的顺序执行。
- 批处理取消。
- 非法批处理选项校验。

构建与测试命令：

```powershell
cmake -S highresgen/pipeline_next -B build-pipeline-next -G "Visual Studio 17 2022" -A x64
cmake --build build-pipeline-next --config Debug
ctest --test-dir build-pipeline-next -C Debug --output-on-failure
```

## 15. 文件地图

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

# 生成器 API

## 分层设计

生成器划分为三个独立层次（以及跨进程适配层）：

```text
GenerationJob
  -> GenerationService
  -> ManifestCodec
  -> core process protocol
```

- `GenerationJob`：强类型的进程内任务数据模型。
- `GenerationService`：执行任务并发送强类型事件的服务接口。
- `ManifestCodec`：负责 `GenerationJob` 与 manifest JSON 之间的双向编解码。
- 进程协议（core process protocol）只是对同一套服务的适配器封装，而非第二套实现。

## 进程内 API

当调用方可以在工作线程中直接运行生成器时，使用 `LocalGenerationService`：

```cpp
#include "ManifestRunner.h"

HighResMvp::GenerationJob job;
job.baseDirectory = installDirectory;
job.output.directory = "generated-mod";
job.generation.scales = {2, 3, 4};

class Events final : public HighResMvp::GenerationEventSink
{
public:
    void report(const HighResMvp::GenerationEvent & event) override
    {
        // Forward progress, warnings, errors, and resource events to the UI.
    }
};

HighResPipeline::CancellationToken cancellation;
Events events;
HighResMvp::LocalGenerationService service;
const HighResMvp::GenerationRunSummary result =
    service.run(job, {}, events, cancellation);
```

调用方拥有 `GenerationJob`、取消令牌（cancellation token）和事件接收器（event sink）的生命周期。该服务不会安装控制台信号处理器，也不会向 stdout 打印进度。

按如下方式链接可复用目标：

```cmake
set(HIGHRES_REALESRGAN_BUILD_EXECUTABLES OFF)
set(HIGHRES_REALESRGAN_BUILD_TESTS OFF)
add_subdirectory(highresgen/realesrgan_mvp)
target_link_libraries(vcmihighresgen_gui PRIVATE highres_realesrgan_api)
```

`GenerationEvent` 包含以下字段：

- 事件类型（event kind）
- 流水线阶段（pipeline stage）
- 资产标识符（asset identifier）
- 已完成工作量与总工作量（completed / total）
- 输出倍率（output scale）
- 文本消息（text message）
- 可选的预计剩余时间（毫秒）

阶段进度事件上报单个阶段的工作进展。整体运行进度使用 `stage: "Run"` 或 `stage: "Pack"`，上报整个任务的已完成/总单元数，并在可估算时附带 `remainingMs`。GUI 直接通过 `completed / total` 计算百分比；加速比与加速系数不属于协议内容。日志消息复用已有的 `log` 事件。

```json
{"type":"progress","stage":"Run","completed":3,"total":10,"remainingMs":24000}
```

## Manifest 编解码器

`ManifestCodec` 是唯一的 JSON 边界：

```cpp
HighResMvp::GenerationJob job =
    HighResMvp::loadGenerationJob("job.json");

const std::string json =
    HighResMvp::encodeGenerationJob(job);
```

GUI 代码应直接构造并传递 `GenerationJob`，而不应自行拼接或写入 JSON。跨进程适配器仅在跨越进程边界时在内部对其进行序列化。

## 进程适配器

当需要进程隔离时，使用 `GenerationWorkerClient`：

```cpp
HighResMvp::GenerationWorkerClient client(workerExecutable);
const HighResMvp::GenerationRunSummary result =
    client.run(job, {}, events, cancellation);
```

客户端负责启动 worker 进程、通过全双工命名管道发送任务，并将收到的事件还原为强类型对象回调给 `GenerationEventSink`。调用方无需解析协议消息。

`GenerationWorkerClient` 的启动命令格式为：

```text
highres_realesrgan_core.exe --control-pipe \\.\pipe\vcmi-highres-...
```

Worker 创建单条全双工命名管道，当前协议版本为 `1`。连接建立后的握手与提交流程如下：

```text
worker -> GUI: hello
GUI -> worker: helloAck
GUI -> worker: submit
```

`hello` 消息示例：

```json
{
  "type": "hello",
  "protocolVersion": 1,
  "capabilities": [
    "controlPipe",
    "manifest",
    "realesrgan",
    "pcx",
    "def",
    "alphaMask",
    "quantization",
    "png",
    "zip",
    "lod",
    "mapping",
    "specializedMapping",
    "progressEta",
    "resourceOutput",
    "skippedEvents"
  ]
}
```

`helloAck` 携带相同的 `protocolVersion`；若版本不匹配，则在提交任何任务前即失败中止。客户端还会在发送 `submit` 前对照声明的能力列表校验 `GenerationJob.requiredCapabilities`。
其中 `mapping` 能力涵盖通用资源、帧、合成、抠图、遮罩与元数据映射；`specializedMapping` 仅由启用 Qt 的运行时声明，涵盖 `manifest/MANIFEST.md` 中列出的资源专用特化映射。

消息帧格式为：

```text
4-byte little-endian payload length
UTF-8 JSON payload
```

Worker 充当命名管道服务端，`GenerationWorkerClient` 充当管道客户端。默认最大单帧长度为 64 MiB。

同一条管道承载以下全部消息：

- `hello`
- `helloAck`
- `submit`
- `cancel`
- `progress`
- `resource`
- `skipped`
- `log`
- `warning`
- `error`
- `finished`
- `failed`
- `canceled`

事件类型：

```text
progress
resource
skipped
log
warning
error
finished
failed
canceled
```

`resource` 事件在 `output` 字段中包含最终输出路径；`skipped` 事件包含 `asset`、`output` 以及简短原因 `message`（例如 `outputComplete`）。

取消操作通过同一条全双工管道发送控制消息。若 worker 在 5 秒内未停止，客户端将强制终止该进程。

进程适配器不使用 manifest 文件、取消标记文件、stdout 或 stderr 进行通信，不再生成临时 manifest 文件。

独立的 `--manifest <path> --progress-json` 模式仍保留给命令行工具和临时 JSON 任务文件使用，`GenerationWorkerClient` 不会使用该模式。

如果调用方位于同一进程内，优先直接使用 `LocalGenerationService`；若需要避免 GPU 或 Vulkan 异常崩溃拖垮 GUI，则使用进程适配器。

## 大数据传输

切勿在 JSON 中序列化图像像素或动画帧数据。任务对象仅引用文件、目录和 LOD 归档条目，由生成器自行读取输入并以原子方式提交输出文件。

## 兼容性

进程适配器负责将旧 GUI 的 `GenerationJob` 资源选择转换为 `ManifestInput` 条目。将 VCMI 逻辑 `ResourcePath` 解析为带路径和可选条目的 `GenerationSource` 的解析器属于适配层职责，而非流水线内部组件。

这样可以确保流水线完全独立于 Qt、VCMI 资源 ID 以及 GUI 对象生命周期规则。

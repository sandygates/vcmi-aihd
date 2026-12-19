# 批处理适配器设计文档（Batching Adapter Design）

## 1. 目的

`BatchingTransformStage` 将多个 `AssetPayload` 输入聚合成组，使流水线阶段能够在单次本地或远程调用中批量处理多个资产。

该适配器独立于流水线核心：它直接实现标准的 `Stage<AssetPayload, AssetPayload>` 契约，不向 `PipelineRunner` 引入任何批处理概念。

本设计满足如下时序需求：

```text
第 1 组集满并开始执行
第 2 组继续收集新任务
第 2 组集满并等待执行槽位
第 1 组执行完成
第 2 组立即启动执行
```

## 2. 依赖方向

```text
highres_pipeline_next_batching -> highres_pipeline_next
highres_pipeline_next          -> 无批处理依赖
```

公共头文件：

```cpp
#include "highresgen/pipeline/batching/BatchingTransformStage.h"
```

批处理目标拥有独立的头文件目录、源码目录、测试、CMake 文件及设计文档。

## 3. 核心组件

适配器由三个核心部分组成：

1. `BatchOptions`：分组收集与并发策略配置。
2. `BatchProcessor`：调用方提供的业务处理回调。
3. `BatchingTransformStage`：分组调度器与 `future` 完成驱动器。

## 4. 批处理选项（BatchOptions）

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

单次处理器调用允许包含的最大资产数。达到该上限时立即封口当前分组。

### 4.2 maxWait

开放分组内首个元素等待后续元素的最长时间。

截止时间在首个元素进入空分组时开始计时，后续元素的加入不会顺延该截止时间。

设为 `0` 表示关闭超时封口，此时仅在分组集满或输入关闭时才触发执行。

### 4.3 maxConcurrentGroups

允许同时执行的已封口分组数量上限，必须大于 `0`。

### 4.4 maxPendingItems

开放分组、已封口分组与在途分组中的元素总数上限。

当上游提交速度高于处理器消费速度时提供背压保护。

`maxPendingItems` 必须大于等于 `maxItems`，否则分组尚未凑满就会触发上限而拒绝新元素。

## 5. 内部状态

该阶段维护以下核心状态：

```text
openGroup        当前接收新元素的开放分组。
sealedGroups     已封口、等待执行槽位的分组队列。
inFlightGroups   当前正在执行的分组数量。
pendingItems     开放、已封口与在途分组中的元素总数。
```

所有状态由互斥锁保护；状态变化或超时到达时通过条件变量唤醒协调线程。

## 6. 分组生命周期

1. `submit()` 将元素放入 `openGroup`。
2. 达到 `maxItems` 时封口该分组。
3. `maxWait` 到期时由协调器封口该分组。
4. `closeInput()` 封口当前未满分组。
5. 存在空闲执行槽位时派发下一个已封口分组。
6. 处理器以单个向量的形式接收整组输入。
7. 处理器为每个元素返回对应结果。
8. 逐个完成每个元素的 `promise`。
9. 释放执行槽位并派发下一个已封口分组。

上述全部事件通过同一把互斥锁与条件变量协同，因此在前序分组执行期间，生产者可以无缝向下一个开放分组持续投递任务。

## 7. 未满尾组刷新（Partial Group Flush）

`closeInput()` 保证最后的未满分组不会丢失。

示例：

```text
maxItems = 8
已提交元素数 = 3
closeInput()
处理器收到 = 3 个元素
```

`PipelineRunner` 在提交完当前阶段的全部资产后会调用 `closeInput()`，因此尾组总能被刷新执行。

## 8. 处理器契约（Processor Contract）

调用方提供如下回调：

```cpp
using BatchProcessor = std::function<
    Result<std::vector<Result<AssetPayload>>>(
        const std::vector<AssetPayload> &,
        StageContext &
    )
>;
```

处理器必须按输入顺序为每个输入返回恰好一个结果。

失败处理规则：

- 批次级 `StageError` 会复制到该组的每个元素。
- 返回结果数量与输入数量不匹配时，该组每个元素都收到致命错误（fatal error）。
- 处理器抛出的异常会被捕获并转换为该组每个元素的致命错误。

即使整批失败，每个资产的完成状态也完全确定。

## 9. 业务边界

批处理适配器负责通用调度职责：

- 分组收集。
- 超时管理。
- 执行槽位控制。
- 背压限制。
- `promise` 完成回调。
- 尾组刷新。
- 排队任务的取消。

业务处理器负责具体领域逻辑：

- 请求载荷构造。
- 接口地址与模型选择。
- 鉴权认证。
- 重试与限流策略。
- 本地或远程调用本身。
- 响应解析与结果映射。
- 远程请求取消支持。

这也是批处理被设计为阶段实现而非流水线模式的原因。

## 10. 远程 API 接入示例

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

对流水线核心而言，它只是一个普通的 `AssetPayload -> AssetPayload` 阶段。

若采用注册表装配，可将相同构造逻辑放入变换工厂中：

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

注册表会在每次构建 `PipelineRecipe` 时创建全新的批处理器实例。

## 11. 取消机制

取消包含两条路径：

### 11.1 阶段取消

`cancel()` 将阶段标记为已取消、关闭输入，并以取消错误结束所有开放分组和已封口分组。

### 11.2 协作式取消

`StageContext` 中的取消令牌会在以下时机检查：

- 接收新输入之前。
- 启动处理器调用之前。
- 业务处理器执行阻塞式本地或远程操作期间。

批处理器无法强行中止阻塞中的处理器调用，远程适配器必须监听该令牌并主动终止请求或等待。

若处理器忽略取消信号，阶段析构将等待该调用返回。

## 12. 上下文与生命周期

批处理器对所有分组统一使用首次传入 `submit()` 的 `StageContext`。

提交到同一个批处理器实例的所有调用应使用同一个上下文。

以下对象必须长于所有 `future` 及在途分组的生命周期：

- `StageContext`
- `CancellationToken`
- `ProgressSink`

由于并发分组可能同时上报进度，`ProgressSink` 必须保证线程安全。

`BatchingTransformStage` 仅面向单次流水线运行，每次生成任务应创建新的实例。

## 13. 分组执行

每个已派发分组由独立工作线程执行，协调器通过 `maxConcurrentGroups` 限制活跃分组线程数量。

分组完成后的处理顺序：

1. 完成组内各元素的 `promise`。
2. 递减在途分组计数。
3. 更新待处理元素计数。
4. 唤醒等待中的协调器与提交者。
5. 派发下一个已封口分组。

处理器既可执行本地计算，也可发起单次远程 API 调用，适配器不对调用方式做任何假设。

## 14. 顺序保证

- 分组内部元素保持提交顺序。
- 分组按封口顺序派发。
- 不同分组可以并发执行，但每个元素始终绑定其原始提交载荷与 `promise`。

## 15. 背压示例

假设配置为：

```text
maxItems = 4
maxPendingItems = 16
```

批处理器在开放、已封口和在途分组中最多同时持有 16 个元素。达到上限后，后续提交会直接返回致命错误，直至待处理任务排空。

未来可以在 `BatchOptions` 中扩展基于字节数的上限，而无需改动流水线核心。

## 16. 参数校验

构造函数会拒绝以下非法配置：

- `maxItems == 0`
- `maxConcurrentGroups == 0`
- `maxPendingItems < maxItems`
- 负的 `maxWait`

以此避免死锁或无法凑满/派发分组的无效配置。

## 17. 测试

批处理测试套件覆盖：

- 满组无需 `closeInput()` 即可触发执行。
- `closeInput()` 正确刷新未满尾组。
- 第 1 组阻塞期间，第 2 组正常收集元素。
- 第 1 组释放执行槽位后，第 2 组立即启动。
- `maxConcurrentGroups` 有效限制并发处理器数量。
- 取消后不再调用处理器。
- 拒绝非法参数配置。

测试代码位于 `batching/tests/BatchingTransformStageTest.cpp`。

## 18. 文件地图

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

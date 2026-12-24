# 独立高分辨率资源生成器

本目录负责独立的高分辨率图形生成应用程序。

构建目标（Targets）：

- `vcmihighresgen_gui`：Qt Widgets 前端界面。
- `highres_realesrgan_core`：在独立进程中执行生成的核心程序。
- `vcmihighresgen_worker`：为保持兼容性而保留的旧版 worker 进程。
- `vcmiHighResImageCore`：图像处理、合成与分割模块。
- `vcmiHighResGeneration`：生成编排与模型推理模块。
- `vcmiHighResEditors`：浏览器编辑器后端模块。
- `vcmiHighResGeneratorCore`：供上述可执行文件共同链接的聚合目标。

目录结构：

- `core/generation/`：公共生成器 API 及其内部共享依赖。
- `core/generation/animation/`：动画目录与映射审核数据。
- `core/generation/backend/`：外部推理后端进程编排。
- `core/generation/catalog/`：资源发现与分类归属。
- `core/generation/estimation/`：资源工作量与输出体积估算。
- `core/generation/inference/`：Real-ESRGAN 与 GFPGAN 推理后端。
- `core/generation/internal/`：各生成流水线共享的内部辅助工具。
- `core/generation/legacy/`：原生 DEF 解码器。
- `core/generation/lifecycle/`：生成器启动、取消、完成与清理流程。
- `core/generation/output/`：输出路径、Mod 状态、收尾处理与 manifest 写入。
- `core/generation/pipeline/`：直连流水线的运行时队列、执行器、动画源准备、图像阶段与后端基准测试。
- `core/generation/preparation/`：源图解码与推理前准备。
- `core/generation/reporting/`：进度、预计剩余时间（ETA）、耗时统计、日志与运行摘要。
- `core/composition/`：特定资源类型的合成与调色板逻辑。
- `core/imaging/`：共享图像处理辅助模块。
- `core/segmentation/`：遮罩细化与抠图算法。
- `core/resources/`：资源元数据与帧映射表。
- `core/editors/animation-mapping/`：动画映射编辑器。
- `core/editors/cutout-boundary/`：抠图边界编辑器。
- `core/tools/`：离线分析脚本。
- `tools/quality_eval/`：通用高清质量评判标准（`STANDARDS.md` / `standards.json`）、分层算法引擎（`algo/`）与多候选交互对比 UI（`ui/`），为本项目所有图片对比与选型评比的默认工具。
- `core/ncnn/`、`core/facedetection/` 与 `core/gfpgan/`：第三方依赖源码。
- `dependencies/`：ncnn 与 ONNX Runtime 的依赖查找配置。

公共生成选项与结果类型定义在 `core/generation/HighResGenerationTypes.h`；生成器类 API 定义在 `HighResModGenerator.h`。其实现按职责拆分为多个模块，而非堆叠在单个编译单元中。内部共享私有依赖位于 `internal/HighResGenerationCommon.h`。

- `gui/dialog/`：主窗口及其生命周期管理。
- `gui/generation/`：生成状态管理与 worker 进程控制。
- `gui/resources/`：资源发现、资源树持久化、树交互与列表展示。
- `gui/preview/`：预览状态与渲染。
- `gui/widgets/`：可复用的 Qt 控件。
- `gui/common/`：通用格式化、资源键与应用程序辅助工具。
- `gui/mappings/`：旧版映射 JSON 转换与映射选择器。
- `realesrgan_mvp/`：当前的低依赖生成核心。
- `worker/`：旧版命令行生成进程。
- `runtime/`：Real-ESRGAN 与 GFPGAN 运行时打包配置。

各应用与库目录均包含独立的 `CMakeLists.txt`，内部源码分组由对应的目标自行维护。

ncnn 子模块固定在 `20261020` 版本（`7e36d25cb153092ba87a60530455c7376fedf452`），嵌套的 `glslang` 子模块跟随该 ncnn 版本所记录的提交。

GUI 默认会在自身同级目录下查找 `highres_realesrgan_core.exe`，也可通过环境变量 `VCMI_HIGH_RES_REALESRGAN_CORE` 或配置项 `VCMI/HighResGenerator/coreExecutable` 覆盖该路径。启动器（launcher）会在自身同级目录下查找 `vcmihighresgen_gui.exe`，并支持通过 `VCMI_HIGH_RES_GENERATOR_GUI` 覆盖。

GUI 通过 `GenerationWorkerClient` 发送强类型的 `GenerationJob`。客户端会以 `--control-pipe` 参数启动 `highres_realesrgan_core.exe`，并在单条全双工命名管道上交换带帧边界的 JSON 消息。通信协议涵盖带版本号的能力握手、任务提交、含剩余时间的进度上报、资源级事件、任务取消与终止事件。

默认启动的 GUI 是完整的资源选择窗口；运行 `vcmihighresgen_gui.exe --simple` 可打开精简版生成窗口。两个窗口均通过同一套新核心适配器来启动和取消生成任务。

每个选中的配置目录均可通过 `processing.json` 定义输出后处理参数。`config/aihd/data/Real-ESRGAN/processing.json` 包含默认的源色深量化与双边降噪设置。SeedVR2 配置刻意不提供处理配置文件，从而跳过量化和降噪，直接输出完整的 8 位色彩。

核心进程仍然支持通过 `--manifest` 接收外部 JSON 输入。生成产物由核心进程直接写出，GUI 负责消费状态事件并记录会话日志。归档内的输入资源以“归档路径 + 条目名”的形式传递，核心进程直接读取而无需在 GUI 侧建立临时输入暂存目录。已生成的图像缓存仅保存在当前任务的内存中。

高级 GUI 会列出已配置的映射（包括 `Adventure Frame Mappings`），并按分组提供复选框。勾选的分组会被转换为通用 manifest 映射，其源动画则作为 `skip` 分类输入传入。配置中的 `process` 条目支持 `fit`、`cutout`、`flipX`、`trim` 与 `crop`，无需单独的动画映射格式。抠图多边形会被列为前景抠图映射：每个配置的前景源会展开到具体目标，审核后的轮廓会被转换为通用遮罩操作。映射窗口可同时预览目标原图与通用映射后的结果。

构建命令：

```powershell
cmake --build build --config Debug --target vcmihighresgen_gui
```

GUI 目标依赖于 `highres_realesrgan_core`。当 Qt 依赖包仅提供 Debug 产物时，请使用 Debug 配置构建独立 GUI。

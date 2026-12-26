# AI 高清 Mod 生成工具（highresgen）系统架构设计

## 1. 背景与定位

`highresgen` 是面向 VCMI（《英雄无敌 3》开源引擎）的独立 AI 高清资源与 Mod 生成子系统（当前支持 Windows 平台）。它负责从原版游戏数据（`DATA/*.LOD`、`*.PAC`、`PCX`、`DEF` 等）或第三方 Mod 中发现图形资产，结合资源树、帧映射、抠图轮廓与特化合成规则，调用本地 AI 推理模型生成 x2 / x3 / x4 高清资源，最终打包为可直接被 VCMI 加载的标准 Mod（`mod.json` + 嵌套子 Mod `content.zip` 或散文件目录）。

### 核心设计原则

1. **进程隔离**：重推理与批量文件生成运行在独立核心进程 `highres_realesrgan_core.exe` 中，避免 Vulkan / GPU 驱动或 Python 推理环境异常崩溃拖垮 Qt 前端界面。
2. **数据与执行解耦**：流水线骨架（`pipeline_next`）保持零外部依赖（仅 C++20 与标准线程库）；具体编解码、AI 模型、特化合成和进程通信通过适配层装配。
3. **单一业务协议边界**：GUI 通过强类型 `GenerationJob` 和全双工命名管道驱动核心进程，不落盘生成临时 manifest；同一套 `ManifestCodec` 与 `GenerationService` 同时服务于 CLI `--manifest` 自动化模式。
4. **配置驱动与可追溯**：资源分类树（`category.json`）、映射配置（`MAPPING.JSON`）、人工轮廓遮罩（`mask/*.PNG` + `.SVG` 边车）和后处理参数（`processing.json`）统一收拢于 `config/aihd/<mod-id>/<config-name>/`，与代码解耦。

---

## 2. 系统总体架构

### 2.1 进程拓扑与职责边界

系统在运行时按职责划分为 4 类进程，边界清晰：

```mermaid
flowchart TB
    Launcher["VCMI Launcher (可选入口) - launcher/startGame/StartGameTab"]
    Browser["外部浏览器工作区 - /main/source-id/, /mapping/*, /cutout/*"]

    subgraph GuiProc["前端控制进程: vcmihighresgen_gui.exe"]
        direction TB
        QtUI["Qt Widgets UI (完整模式 HighResModDialog / 精简模式 --simple)"]
        WebSrv["内置 HTTP 服务 HighResWebServer (127.0.0.1:8777, cpp-httplib)"]
        GenCtrl["生成控制与监控 (HighResGenerationController / HighResPerformanceSampler)"]
        PipeClient["跨进程客户端 (WorkerProcessController + GenerationWorkerClient)"]
        QtUI --> GenCtrl
        QtUI <--> WebSrv
        GenCtrl --> PipeClient
    end

    subgraph CoreProc["核心生成进程: highres_realesrgan_core.exe"]
        direction TB
        PipeSrv["通信与入口 (ControlPipeWorker --control-pipe / CLI --manifest)"]
        Service["任务调度与编排 (LocalGenerationService / ManifestRunner)"]
        Pipeline["流水线引擎 (pipeline_next 8 阶段 + ImageMemoryCache)"]
        Codec["资产编解码与打包 (LodArchive / DefCodec / ImageCodec / ZipWriter)"]
        SpecMap["映射与特化合成 (MappingProcessor / SpecializedMapping / TerrainTileUpscaler)"]
        InProcAI["进程内推理后端 (Real-ESRGAN ncnn/Vulkan + GFPGAN DirectML + xBRZ)"]
        SeedAdapter["SeedVR2 进程适配器 (SeedVr2Backend)"]

        PipeSrv --> Service
        Service --> Pipeline
        Pipeline --> Codec
        Pipeline --> SpecMap
        Pipeline --> InProcAI
        Pipeline --> SeedAdapter
    end

    subgraph PyProc["可选 Python 推理子进程 (SeedVR2 模式)"]
        SeedWorker["vcmi_seedvr2_worker.py (常驻 DiT + VAE 推理, CUDA/Triton)"]
    end

    VCMIData[("输入源: 原版 LOD/PAC 与 VCMI Mods")]
    AihdCfg[("配置目录: config/aihd/mod-id/config/")]
    ModOut[("输出 Mod: Mods/AIHD-config/ (mod.json + content.zip)")]

    Launcher -. "启动 (VCMI_HIGH_RES_GENERATOR_GUI)" .-> QtUI
    Browser <-->|"HTTP / REST API"| WebSrv
    PipeClient <-->|"全双工命名管道 (长度前缀 JSON 帧)"| PipeSrv
    SeedAdapter <-->|"stdin JSON 行 + 临时原始像素/响应文件"| SeedWorker

    QtUI --> VCMIData
    QtUI <--> AihdCfg
    Codec --> VCMIData
    Codec --> ModOut
```

### 2.2 可执行目标清单

| 可执行文件 / 目标 | 目录 | 定位与职责 | 当前状态 |
| --- | --- | --- | --- |
| `vcmihighresgen_gui.exe` | `highresgen/gui/` | Qt Widgets 桌面前端：完整窗口（资源树、预览、日志、任务控制、内嵌 Web 服务）与 `--simple` 精简窗口。 | 主力前端 |
| `highres_realesrgan_core.exe` | `highresgen/realesrgan_mvp/` | 独立生成核心进程：支持 `--control-pipe`（GUI 调用）、`--manifest`（批量/自动化）和直接目录输入。 | 主力后端 |
| `vcmi_seedvr2_worker.py` | `highresgen/realesrgan_mvp/src/seedvr2/` | 由 `SeedVr2Backend` 拉起的常驻 Python 推理子进程，提供 SeedVR2 单图与动画推理能力。 | 活跃（SeedVR2） |
| `highres_realesrgan_mvp.exe` | `highresgen/realesrgan_mvp/` | 单图命令行超分验证工具。 | 辅助/测试 |
| `highres_def_classifier.exe` | `highresgen/realesrgan_mvp/` | DEF 动画类型离线分类与自测工具。 | 辅助/测试 |
| `vcmihighresgen_worker.exe` | `highresgen/worker/` | 基于旧版 `HighResModGenerator` 的命令行 worker。 | 遗留兼容 |

---

## 3. 代码分层与 CMake 依赖架构

### 3.1 逻辑分层

系统内部按依赖方向严格分为五层（上层依赖下层，禁止反向依赖）：

1. **纯净流水线内核层（`pipeline_next`）**
   - `highres_pipeline_next`：定义 8 阶段线性契约（`Decode → Prepare → Upscale → Reconstruct → Postprocess → Downscale → Encode → Commit`）、数据模型（`AssetRequest` / `AssetPayload` / `ImageBuffer`）、注册表（`PipelineRegistry`）与屏障式运行器（`PipelineRunner`）。
   - `highres_pipeline_next_batching`：可选批处理阶段适配器（`BatchingTransformStage`），不侵入核心库。
2. **图像与推理基础库层（`core` 基础静态库 + `highres_xbrz`）**
   - `highres_xbrz`：复用 `client/filters/xBRZ/xbrz.cpp`，提供像素风抗锯齿缩放与遮罩重采样。
   - `vcmiHighResImageCore`：特定资源合成器（FlagPort、SpellInt、Foreground、HeroInfoSkillIcons、InterfaceKeying、UnSpecialty）、双边降噪（`ImageDenoiser`）、遮罩（`HighResMask`）及抠图分割（`GrabCutRefiner`、`ProjectionCutout`）。
   - `vcmiHighResRealEsrganInference`：封装 `RealESRGANUpscaler`，静态链接 `ncnn`（Vulkan 启用，固定 `20261020` 版本）。
   - `vcmiHighResFaceRestoration`：封装 `GFPGANFaceRestorer`，整合 `libfacedetection` 与 ONNX Runtime（优先 DirectML 1.18.1，回退 CPU）。
3. **核心生成运行时层（`realesrgan_mvp`）**
   - `highres_realesrgan_runtime`（别名 `highres_realesrgan_api`）：基于 `pipeline_next` 组装完整的生成服务。包含 `LodArchive`、`DefCodec`、`ImageCodec`、`ImageMemoryCache`、`ZipWriter`、`MappingProcessor`、`SpecializedMapping`（启用 Qt 时接入 `core/composition` 等）、`TerrainTileUpscaler`、`ManifestCodec`、`ManifestRunner`、`ControlPipeWorker` 和 `GenerationWorkerClient`。
   - `highres_realesrgan_core` 仅链接 `highres_realesrgan_runtime`；`vcmihighresgen_gui` 也直接链接 `highres_realesrgan_api` 以复用 `GenerationJob` 与 `GenerationWorkerClient`。
4. **VCMI 集成与编辑后端层（`vcmiHighResGeneration` + `vcmiHighResEditors`）**
   - `vcmiHighResGeneration`：链接 `vcmi` 引擎库，提供基于 VCMI 虚拟文件系统的资源发现、分类规则、估算模型、共享预览超分缓存（`HighResUpscaleCache`）以及遗留直连流水线。
   - `vcmiHighResEditors`：基于 `cpp-httplib` 提供 `HighResWebServer` 与各编辑器后端模块（HTML 主页面 API、DEF 配对、动画映射、抠图边界、轮廓编辑）。
   - `vcmiHighResGeneratorCore`：聚合上述两个目标的 `INTERFACE` 库。
5. **表现层（`gui` + Vue 前端资源）**
   - `vcmihighresgen_gui`：Qt Widgets 主界面、性能采样器、日志视图、方案/映射对话框，并将构建好的 Vue 前端静态产物通过 `.qrc` 嵌入可执行文件实现离线运行。

### 3.2 CMake 目标依赖图

```mermaid
flowchart LR
    subgraph PipelineNext["pipeline_next/"]
        PNCore["highres_pipeline_next"]
        PNBatch["highres_pipeline_next_batching"]
        PNBatch --> PNCore
    end

    subgraph ThirdParty["底层依赖与算法"]
        XBRZ["highres_xbrz"]
        NCNN["ncnn (Vulkan)"]
        ORT["ONNX Runtime (DirectML/CPU)"]
        VCMILib["vcmi / vcmiqt"]
        Qt5["Qt5 Core/Gui/Widgets/Network"]
    end

    subgraph CoreLibs["highresgen/core/"]
        ImgCore["vcmiHighResImageCore"]
        EsrInf["vcmiHighResRealEsrganInference"]
        FaceInf["vcmiHighResFaceRestoration"]
        GenLib["vcmiHighResGeneration"]
        EdLib["vcmiHighResEditors"]
        Agg["vcmiHighResGeneratorCore (INTERFACE)"]

        ImgCore --> Qt5
        EsrInf --> NCNN
        EsrInf --> Qt5
        FaceInf --> ORT
        FaceInf --> Qt5
        GenLib --> ImgCore
        GenLib --> EsrInf
        GenLib --> FaceInf
        GenLib --> XBRZ
        GenLib --> VCMILib
        EdLib --> GenLib
        Agg --> GenLib
        Agg --> EdLib
    end

    subgraph MvpRuntime["highresgen/realesrgan_mvp/"]
        Runtime["highres_realesrgan_runtime (ALIAS: highres_realesrgan_api)"]
        CoreExe["highres_realesrgan_core.exe"]
        MvpExe["highres_realesrgan_mvp.exe"]

        Runtime --> PNCore
        Runtime --> XBRZ
        Runtime --> EsrInf
        Runtime --> FaceInf
        Runtime -. "启用 Qt 时编译特化合成" .-> Qt5
        CoreExe --> Runtime
        MvpExe --> Runtime
    end

    subgraph Apps["GUI 与遗留 Worker"]
        GuiExe["vcmihighresgen_gui.exe"]
        OldWorker["vcmihighresgen_worker.exe"]

        GuiExe --> Runtime
        GuiExe --> Agg
        GuiExe --> Qt5
        GuiExe -. "构建依赖" .-> CoreExe
        OldWorker --> Agg
    end
```

---

## 4. 核心子系统详解

### 4.1 Qt GUI 与双模式入口

`vcmihighresgen_gui.exe` 在启动时（`highresgen/gui/main.cpp`）根据命令行参数进入两种模式：

- **完整模式（默认，`HighResModDialog`）**：窗口先展示，50 ms 后异步初始化 VCMI 虚拟文件系统；支持多数据源（原版 `data` 及各 Mod）、多配置方案（如 `Real-ESRGAN`、`SeedVR2`）、资源树编辑、映射管理、预览、启动内嵌 `HighResWebServer`、实时监控与诊断日志。
- **精简模式（`--simple`，`SimpleHighResDialog`）**：先初始化 VCMI 基础文件系统，提供面向普通玩家的一键式精简生成界面。

两种模式共享同一套核心控制路径：`WorkerProcessController` 将界面选择转换为强类型的 `HighResMvp::GenerationJob`，再交由 `GenerationWorkerClient` 驱动 `highres_realesrgan_core.exe`。

### 4.2 内嵌 Web 工作区与编辑器服务

`HighResWebServer` 运行在 GUI 进程内的独立 HTTP 监听线程上（`127.0.0.1:8777`，基于 `cpp-httplib`），负责承载全部浏览器交互工具：

- **线程模型**：按最长挂载前缀匹配目标 `HighResWebModule`；需要访问 Qt / GUI 状态的业务请求会被编组（marshal）到 Qt 主线程执行，静态资源可直接响应。
- **挂载模块**：
  - `/main/`：HTML 主工作区（`/main/<source-id>/` 及 `/main/api/<source-id>/...`），提供宽屏资源浏览、预览与映射管理；生成启停、进度与日志仍保留在 Qt 窗口。
  - `/mapping/def-pairing/`：DEF 帧配对编辑器（Vue 3 前端内嵌于 `.qrc`）及 `/api/images/{mod-id}/{resource}` 图像服务。
  - `/mapping/animation/`：动画帧映射编辑器。
  - `/cutout/boundary/`：抠图边界编辑器。
  - `/cutout/contour/`：轮廓精修编辑器（Vue 3 + 分层 Canvas + SVG 覆盖层，读写 PNG 遮罩与 SVG 轮廓边车，复现与共享 `HighResUpscaleCache`）。

### 4.3 跨进程控制协议（GUI ↔ 核心进程）

GUI 与 `highres_realesrgan_core.exe` 之间不通过临时文件、stdout 或 stderr 传递业务状态，而是使用单条全双工 Windows 命名管道（`--control-pipe \\.\pipe\vcmi-highres-...`）：

- **帧格式**：`4 字节小端载荷长度 + UTF-8 JSON 载荷`（默认最大单帧 64 MiB）。
- **无像素传输**：消息仅携带文件路径、归档条目引用、映射参数与控制事件，绝不在 JSON 中传输图像像素。
- **通信时序**：

```mermaid
sequenceDiagram
    participant GUI as Qt GUI (WorkerProcessController)
    participant Client as GenerationWorkerClient
    participant Core as highres_realesrgan_core (--control-pipe)

    GUI->>Client: run(GenerationJob, EventSink, CancellationToken)
    Client->>Core: 启动进程并连接命名管道
    Core-->>Client: hello (protocolVersion=1, capabilities=[...])
    Client->>Client: 校验协议版本与 requiredCapabilities
    Client->>Core: helloAck (protocolVersion=1)
    Client->>Core: submit (编码后的 GenerationJob)

    loop 执行阶段与打包
        Core-->>Client: progress (stage, completed, total, remainingMs)
        Core-->>Client: resource / skipped / log / warning / error
        Client->>GUI: 回调 EventSink -> 发出 Qt 信号更新 UI
    end

    alt 用户取消
        GUI->>Client: cancellation.cancel()
        Client->>Core: cancel
        Core-->>Client: canceled (5 秒未停则强制终止)
    else 正常结束或失败
        Core-->>Client: finished / failed
    end
```

### 4.4 核心生成流水线与推理后端

核心进程基于 `pipeline_next` 的 8 阶段模型运行，并针对不同资产与模型组合提供多套后端能力：

```text
Decode -> Prepare -> Upscale -> Reconstruct -> Postprocess -> Downscale -> Encode -> Commit
```

| 能力维度 | 实现组件 | 关键机制 |
| --- | --- | --- |
| **输入读取** | `LodArchive`、`DefCodec`、`ImageCodec` | 直接在内存中读取文件系统图片与 H3 LOD/PAC（含 zlib 压缩条目），不落地解压暂存目录；解析 PCX 与多格式 DEF 帧并转换 H3 前 8 号特殊调色板索引。 |
| **内容去重与缓存** | `ImageMemoryCache` | 基于 SHA-256 内容哈希复用当次任务的 X4 推理结果；单次 X4 推理统一派生 x2 / x3 / x4 输出。 |
| **Real-ESRGAN 后端** | `InProcessRealEsrganBackend` + `RealESRGANUpscaler` | 进程内常驻 `ncnn` + Vulkan（默认 `realesrgan-x4plus`），无外部超分进程启动开销；Vulkan 不可用时回退 ncnn CPU。 |
| **SeedVR2 后端** | `SeedVr2Backend` + `vcmi_seedvr2_worker.py` | 拉起常驻 Python 推理子进程（支持单图与多帧动画联合超分），通过 stdin JSON 行与临时原始像素/响应文件通信。 |
| **地形无缝超分** | `TerrainTileUpscaler` | 针对 H3 地形/河流/道路图块提供专用路径：支持 xBRZ 细粒度纹理合成或 Real-ESRGAN 镜像填充 + 低频色彩锚定，避免接缝与帧间色偏。 |
| **人脸修复（可选）** | `GFPGANFaceRestorer` + `libfacedetection` | 仅对英雄大头像等选定分类生效，检测人脸后通过 ONNX Runtime（优先 DirectML，回退 CPU）执行 GFPGANv1.4 并羽化融合。 |
| **通用与特化映射** | `MappingProcessor`、`SpecializedMapping` | 通用映射支持 `crop` / `resize` / `fit` / `trim` / `flip` / `cutout` / `contour` / `mask` / `composite` / `canvas`；特化映射覆盖技能图集、法术插画、生物小头像（含 BiRefNet 轮廓图集）、FlagPort 巢穴、幸运/士气图标、英雄属性面板与主菜单抠像。 |
| **后处理与输出** | `ImageDenoiser`、量化器、`ZipWriter` | 按所选配置目录的 `Processing/<配置名>.json`（每个独立 JSON 文件即一个命名后处理配置，支持设为方案默认或绑定目录/素材）控制源色深量化与双边降噪；支持断点续传（`resume`）、原子落盘与确定性 DEFLATE ZIP 子 Mod 打包。 |

---

## 5. 数据流、配置体系与产物布局

### 5.1 配置目录结构（`config/aihd/`）

```text
config/aihd/
└── <mod-id>/                          # 内置原版资源固定为 data；第三方 Mod 使用其目录/标识
    └── <config-name>/                 # 例如 Optimal、Real-ESRGAN、SeedVR2、ImageSR-2-Flash
        ├── plan.json                  # 方案摘要元数据
        ├── category.json              # 无限深度递归资源树 (name / dirs / files / marked / reference)
        ├── Processing/                # 后处理配置专用目录（每个 .json 文件即一个命名配置，文件名即配置名）
        │   ├── processing.json        # 示例：默认后处理配置（default: true + quantization / denoise）
        │   └── <profile-name>.json    # 示例：其它命名后处理配置（可绑定 folders / resources）
        └── Mapping/                   # 所有素材映射配置专用目录
            ├── legacy-def-pairings.json
            └── <mapping-name>/
                ├── MAPPING.JSON       # 物理引用映射表与 process 规则
                └── mask/              # 手工/审核遮罩 (PNG 实际输入 + SVG 闭合轮廓边车)
```

- **物理资源引用约定**：配置文件中使用大写斜杠与 `|` / `:` 格式（如 `DATA/H3SPRITE.LOD|TWCRPORT.DEF:0:2`）；在 Web URL 路径段中转义为 `*` 分隔（`DATA*H3SPRITE.LOD*TWCRPORT.DEF*0_2`）。
- **旧版兼容**：`config/mappings` 与 `config/highres-resource-tree.json` 仅作为 `data/Real-ESRGAN` 的只读回退保留。

### 5.2 生成产物与子 Mod 结构

- **输出根目录**：原版数据输出至 `Mods/AIHD-<config-name>/`；Mod 来源输出至 `Mods/<source-directory>-AIHD-<config-name>/`。
- **子 Mod 嵌套映射**：资源树根目录文件写入顶层 `content.zip`；资源树中每个包含文件的目录按完整路径映射为 VCMI 嵌套子 Mod，例如 `本体 / 城镇 / 生物背景` 产出 `mods/本体/mods/城镇/mods/生物背景/content.zip`，每层自动生成 `mod.json`（小写文件名以满足 VCMI 规范，生成的图像与动画布局统一使用大写 `.PNG` / `.JSON` 位于 `DATA{scale}X` 与 `SPRITES{scale}X` 下）。
- **增量续传安全**：打包分类在 `resume` 模式下将已有 `content.zip` 作为只读底库，仅重新生成缺失或尺寸不符的条目后原子替换；若分类中存在失败项，则保留旧归档不被破坏。

### 5.3 运行时文件、缓存与日志

| 类别 | 路径位置 | 写入方与用途 |
| --- | --- | --- |
| **GUI 主日志** | `<user-logs>/AIHD_HighResGenerator.log` | Qt GUI 生命周期、Web 服务异常及 5xx 错误。 |
| **核心运行日志** | `<user-logs>/AIHD_HighResGenerator_Core.log` | 核心进程输出、流水线利用率（`PIPELINE utilization`）与 `PERF` 摘要。 |
| **HTTP 访问日志** | `<user-logs>/AIHD_HttpAccess.csv` | `HighResWebServer` 的全部 HTTP 请求明细，供 Qt 诊断区 `HTTP Access` 展示。 |
| **会话统计 CSV** | `<user-logs>/highres-generation/generation-<timestamp>.csv` | 静态图、动画解码、动画帧、布局与打包的微秒级分阶段耗时与输出体积。 |
| **实时性能采样** | 内存中采样并推送至 Qt UI | `HighResPerformanceSampler` 在 GUI 侧独立采样 CPU / 内存 / GPU / 显存带宽占用。 |
| **预览共享超分缓存** | `build/bin/<config>/out/highres-upscale-cache/<cache-key>/` | `HighResUpscaleCache` 供编辑器与预览复用 Real-ESRGAN 结果，避免重复推理。 |
| **运行时模型与静态数据** | `<bin>/realesrgan/models/`、`<bin>/highres/gfpgan/models/`、`<bin>/special-data/cprsmall-mask-atlas.png`、`<bin>/seedvr2/vcmi_seedvr2_worker.py` | 由 CMake 构建后步骤与安装规则自动校验哈希并部署到可执行文件旁。 |

---

## 6. 架构演进状态与边界说明

当前代码库正处于从**旧版直连生成器**向**独立核心 + `pipeline_next` 架构**收敛的过渡完成期，理解新旧边界有助于避免误改或重复造轮子：

| 维度 | 当前主力架构（推荐扩展） | 遗留/过渡组件（仅维稳或逐步剥离） |
| --- | --- | --- |
| **核心执行引擎** | `highres_realesrgan_core` + `pipeline_next` + `LocalGenerationService` | `core/generation/pipeline/HighResDirect*` 与 `vcmihighresgen_worker` |
| **GUI ↔ 后端通信** | `WorkerProcessController` + `GenerationWorkerClient`（命名管道 `GenerationJob`） | 旧版临时文件/命令行参数驱动 `vcmihighresgen_worker` |
| **配置与映射体系** | `config/aihd/<mod-id>/<config-name>/`（`category.json` + `Mapping/<name>/MAPPING.JSON` + `Processing/`） | `config/highres-resource-tree.json`、`config/mappings/`、`config/highres-adventure-frame-mappings.json` |
| **前端交互趋势** | 浏览器工作区 `/main/<source-id>/` 承载资源选择、预览与映射编辑；Qt 窗口聚焦任务控制、进度与诊断 | Qt 传统资源树/映射对话框（正逐步由 HTML 主页面替代） |

### 关键架构约束（新增功能时应遵守）

1. **禁止将 Qt / VCMI 依赖引入 `pipeline_next`**：新增算法阶段、批处理策略或远程推理服务应通过 `Stage` / `BatchingTransformStage` 适配，而非污染流水线核心。
2. **禁止绕过 `GenerationJob` / `ManifestCodec` 拼接自定义 JSON**：GUI 与核心之间的新能力必须同步更新协议能力声明（`capabilities`）与 `ManifestCodec`，并在非 Qt 构建下对依赖 Qt 合成的能力显式报错而非静默降级。
3. **重计算与不稳定的推理运行时保持进程外隔离**：类似 SeedVR2 的 Python / PyTorch / CUDA 模型必须通过独立常驻子进程适配器接入，确保取消、超时与崩溃恢复可控。
4. **共享图像算法下沉到 `core/composition` / `core/imaging` / `core/segmentation`**：保证 `vcmihighresgen_gui`（预览/编辑器）、`highres_realesrgan_core`（实际生成）和单元测试复用同一份实现，避免“预览与生成不一致”。

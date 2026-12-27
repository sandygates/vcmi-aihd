# 高分辨率生成器 Manifest 规范

## 状态

本文档定义 Manifest 格式版本 1，配套的 JSON Schema 与示例文件具有权威约束力。`highres_realesrgan_core.exe` 会在创建任何输出目录或启动生成之前先解析并校验 manifest。

Manifest JSON 属于外部适配器格式。进程内调用方应使用 `../API.md` 中描述的强类型 `GenerationJob` API 和 `LocalGenerationService`。

GUI 进程客户端通过全双工命名管道直接发送 `GenerationJob`，不会落盘生成 manifest 文件。Manifest 路径模式继续作为命令行（CLI）与自动化接口保留。

调用命令：

```powershell
highres_realesrgan_core.exe --manifest path/to/job.json
```

## 编码与路径约定

- 文件编码：UTF-8 JSON。
- 路径格式：JSON 中统一使用 `/` 分隔符；若使用反斜杠必须转义。
- 相对路径相对于 manifest 文件所在目录解析。
- Manifest 解析不依赖可执行文件的当前工作目录。

## 顶层结构

```json
{
  "$schema": "./manifest.schema.json",
  "manifestVersion": 1,
  "job": {},
  "requiredCapabilities": [],
  "categories": [],
  "mappings": [],
  "selection": {},
  "output": {},
  "generation": {},
  "execution": {}
}
```

必填字段：

- `manifestVersion`
- `categories`
- `output`
- `generation`

## 分类与文件（Categories and Files）

`categories` 是一个有序数组。每个分类持有一组输入文件，为整个分类选择单一算法，并可选择打包为单个输出归档。

```json
{
  "id": "castle-creature",
  "algorithm": "realesrgan",
  "pack": {
    "path": "mods/castle-creature/content.zip",
    "format": "zip",
    "deterministic": true
  },
  "outputDirectory": "town/creature",
  "files": []
}
```

分类字段说明：

- `id`：必填，稳定的分类标识符。
- `algorithm`：可选，应用于分类内所有文件的算法。省略时继承全局生成流水线。当前 MVP 已实现 `realesrgan` 和 `skip`；其他已识别值需等待后续适配器实现。
- `pack`：可选，输出归档配置。
- `outputDirectory`：可选，相对于全局输出目录的散文件输出目录。
- `files`：必填，文件条目数组。

未配置 `pack` 时，每个文件独立写入 `outputDirectory` 下。

配置了 `pack` 时，生成条目会先暂存再整体提交为一个归档文件。`pack.path` 相对于全局输出目录。ZIP 写入器自行决定逐条目的压缩策略；`deterministic` 控制写入固定时间戳与稳定条目顺序，默认为 `true`。

当 `pack.path` 符合 `mods/<category>/content.zip` 形式时，该归档会作为 VCMI 子 Mod 写出，核心进程同时在同级目录生成 `mod.json`。父级 `mod.json` 省略 `filesystem` 字段，由 VCMI 通过默认的 `Content.zip` 规则自动发现并加载子 Mod。生成文件先暂存在同级 `content` 目录，归档写入完成后随即清理。其他形式的归档路径作为显式资源包，需由父 Mod 在 `filesystem` 中显式挂载。

当前 ZIP 写入器使用算法 8（DEFLATE）、固定时间戳和稳定条目顺序。Manifest 有意不包含 `pack.compression` 字段。

带有 `target.category` 的映射目标会写入对应分类的暂存根目录。因此仅用于承接映射输出的分类可以配置空的 `files` 数组。

## 文件条目（File Entries）

```json
{
  "id": "archer-image",
  "source": {
    "path": "DATA/H3ab_1.lod",
    "entry": "DATA/CREATURES/ARCHER.PCX"
  },
  "type": "image",
  "output": "DATA{scale}X/CREATURES/ARCHER.PNG",
  "scales": [2, 3, 4],
  "skip": false
}
```

每个文件条目都包含一个 `source` 对象：

- `path`：文件、目录、LOD 或 PAC 路径。支持绝对路径；相对路径基于 manifest 基准目录解析。
- `entry`：可选，源目录或归档内部的条目路径。
- `originPath` 与 `originEntry`：可选，用于日志与统计上报的原始归档与条目名。

当省略 `entry` 时，`path` 即为待扫描或处理的图像、动画或目录。当提供 `entry` 时，`path` 必须是目录或 H3 LOD/PAC 归档，由 `entry` 定位单个文件。H3 归档内查找条目不区分大小写，在无歧义时同时接受 `ARCHER.PCX` 或 `DATA/CREATURES/ARCHER.PCX`。压缩的 LOD 条目会在内存中解压，归档条目直接读入内存，核心进程不会将其解压到临时暂存目录。

旧版 `path` 字段以及 `archive` + `entry` 字段仍予以兼容接受；新生成的 manifest 与 `ManifestCodec` 仅使用 `source`。

文件条目字段说明：

- `id`：供映射引用的稳定文件标识符。
- `source`：`path` 及可选的 `entry`。
- `mode`：`auto`、`file` 或 `directory`。`auto` 根据文件系统类型自动判断。
- `type`：`auto`、`image` 或 `animation`。
- `recursive`：仅对目录输入生效，默认 `false`。
- `include`：目录输入内匹配的 glob 模式列表。
- `exclude`：在 `include` 之后执行的排除 glob 模式列表。
- `output`：可选，输出文件路径或输出前缀。
- `scales`：可选，单条目的倍率覆盖列表。
- `skip`：在 manifest 中保留条目但不实际生成。

若出现重复源路径，仅处理首次匹配的条目，后续重复源路径将被忽略。

用于多倍率的显式 `output` 必须包含 `{scale}` 占位符。对于静态图，它表示相对于分类根目录的输出路径；对于动画，它表示类资源基准路径（例如 `SPRITES/HERO.DEF`），生成器据此写出 `SPRITES{scale}X/HERO.JSON` 及帧文件。

## 映射（Mappings）

通用映射引用全局唯一的分类 ID 与文件 ID：

```json
{
  "id": "hero-compose",
  "enabled": true,
  "mode": "compose",
  "scope": "frame",
  "sources": [
    {
      "role": "background",
      "category": "heroes",
      "file": "background"
    },
    {
      "role": "foreground",
      "category": "heroes",
      "file": "foreground",
      "groupIndex": 0,
      "frameIndex": 5
    }
  ],
  "target": {
    "resourceId": "SPRITES/HERO.DEF",
    "kind": "animation",
    "groupIndex": 1,
    "frameIndex": 0,
    "canvas": {
      "width": 128,
      "height": 128,
      "left": 4,
      "top": 8
    }
  },
  "scales": [2, 3, 4],
  "operations": [
    {
      "type": "cutout",
      "input": "foreground",
      "threshold": 20,
      "tolerance": 12
    },
    {
      "type": "composite",
      "input": "foreground",
      "guide": "background"
    }
  ],
  "metadata": {
    "purpose": "hero composition"
  }
}
```

`mode`：

- `replace`：使用选定的源内容替换目标。
- `create`：创建新的目标帧。
- `compose`：合成多个源图层。

`scope`：

- `resource`：处理整张图像或整套动画。
- `frame`：处理单个目标 DEF 的 `(groupIndex, frameIndex)` 帧。

源条目可使用可选角色（`role`）：`base`、`background`、`foreground`、`mask` 或 `guide`，同一映射内角色必须唯一。动画场景下未显式指定组号/帧号的源默认对应目标帧。

`target.category` 同时指定映射的算法分类和输出暂存分类。当该分类配置了 `pack` 时，映射生成的帧和动画布局也会一并打入该分类归档。

支持的操作（`operations`）：

- `crop`
- `resize`
- `fit`（支持 `contain`、`cover`、`stretch`）
- `trim`
- `flip`
- `key` 或 `cutout`
- `contour`
- `mask`
- `composite`
- `canvas`

上述操作在 Real-ESRGAN 或 DiffBIR 之前于源分辨率下执行，目标 `canvas` 最后应用。`composite` 支持的 `anchor` 值包括 `center`、`bottom-center`、`top-center`、`center-left` 和 `center-right`；指定了 `anchor` 时会忽略显式的 `left` 与 `top` 偏移。`metadata` 会原样保存在 `generation-mappings.json` 中，不影响实际生成。

`contour` 用于应用人工审核的多边形遮罩。它以 `sourceWidth` 和 `sourceHeight` 作为坐标系，并将轮廓缩放到当前源图尺寸；先填充 `include` 轮廓，再用 `exclude` 轮廓挖去孔洞，典型边缘遮罩示例如下：

```json
{
  "type": "contour",
  "input": "foreground",
  "sourceWidth": 328,
  "sourceHeight": 372,
  "contours": [
    {
      "include": true,
      "points": [[70.6, 55.5], [260.9, 61.1], [220.0, 311.9]]
    },
    {
      "include": false,
      "points": [[162.4, 79.0], [200.9, 87.7], [175.1, 118.3]]
    }
  ]
}
```

`algorithm: "skip"` 的分类不会被直接生成输出，但其包含的文件仍可作为映射的源输入引用，从而避免把纯合成素材暴露到最终产物中。

兼容保留的旧版动作（action）：

- `replaceResource`
- `replaceFrame`

旧版 `createFrame`、`composeFrame` 和 `processing.operations` 不受支持，请统一使用上述通用格式。

## 筛选（Selection）

筛选过滤器在输入发现之后生效：

```json
{
  "categories": ["CREATURES", "BUILDINGS", "INTERFACE"],
  "includeResources": ["DATA/**", "SPRITES/HEROES/**"],
  "excludeResources": ["DATA/**/PREVIEW*"]
}
```

`categories` 匹配分类 ID；为空列表时表示选中全部分类。资源匹配模式使用不区分大小写的 glob 匹配。

## 输出配置（Output）

```json
{
  "directory": "generated-mod",
  "contentDirectory": "content",
  "format": "png",
  "resume": true,
  "overwrite": false,
  "workDirectory": "generated-mod/.work",
  "mod": {
    "id": "ai-hd",
    "name": "ai-hd",
    "description": "Generated high-resolution graphics.",
    "author": "VCMI",
    "version": "1.0",
    "contact": "https://vcmi.eu"
  }
}
```

`resume`：跳过已存在且尺寸符合预期的完整输出。

`overwrite`：即使输出已完整存在，也强制重新生成。

对于打包（packed）分类，`resume` 会将已有归档作为只读后备存储直接校验已完成条目。新产物写入该分类内容目录，并在提交打包时与未变动的归档条目合并；完全未变动的分类直接保留原归档。若分类中任意资源生成失败，则不替换原归档，确保先前已生成的内容仍然可用。

`workDirectory` 仅用于非 HotA 归档打包暂存。归档输入直接在内存中读取，生成图像缓存在当前任务内存中，中间图像不会落盘。

单条目的显式 `output` 优先级高于自动路径映射。当前 MVP 仅实现 PNG 输出格式。

## 生成配置（Generation）

```json
{
  "scales": [2, 3, 4],
  "pipeline": {
    "upscale": "realesrgan",
    "reconstruct": "none",
    "downscale": "area"
  },
  "realesrgan": {
    "modelDirectory": "",
    "model": "realesrgan-x4plus",
    "gpuDevice": 0
  },
  "quantization": {
    "mode": "source",
    "bits": 8
  },
  "denoise": {
    "enabled": true,
    "radius": 2,
    "spatialSigma": 1.8,
    "colorSigma": 18.0
  },
  "animations": {
    "enabled": true,
    "writeLayouts": true
  },
  "unsupportedPolicy": "reject"
}
```

算法说明：

- `pipeline.upscale` 已实现 `realesrgan`。
- `none` 跳过推理，仅执行已配置的后处理与输出缩放。
- 分类级 `algorithm` 接受 `realesrgan` 和 `skip`，分类内所有文件共用同一算法。
- xBRZ 不作为 manifest 算法，因为 VCMI 已将其作为引擎内置回退。

特化映射算法：

- `special.upscale-crop-fit`：先对源图执行 X4 超分，再裁剪/适配到原生目标画布。用于 `SECSK82 -> SECSK32/SECSKILL/SSKILBON` 与 `PSKILL -> PSKIL32/PSKIL42/PSKILBON`。
- `special.foreground`：结合已有引导轮廓合成 X4 源图。用于 `ILCK82 -> ILCK*` 与 `IMRL82 -> IMRL*`。
- `special.creature-small`：应用预计算的 BiRefNet 轮廓图集执行 `TWCRPORT -> CPRSMALL`；不含该图集的构建回退至旧版引导抠图/拒绝路径。
- `special.spellint`：为 `SPELLINT` 执行 `SPELLSCR` 帧偏移、背景提取、X4 推理、确定性目标缩放与合成。
- `special.flagport`：移除源图旗帜/旗杆与半透明阴影、按引导图回填空洞并执行 IoU 轮廓对齐合成，随后执行 X4 推理并按 xBRZ 恢复引导 alpha 遮罩；支持 `process.flagport` 可选配置对象（`removeFlag`、`removeShadow`、`fillHoles`、`colorCorrectFill`、`placementMode`: `'auto'|'iou'|'bounds'`、`shrinkThreshold`、`offsetX`、`offsetY`、`restoreAlpha`），亦可用于任意映射的 DEF 或静态源图。
- `special.hero-info-icons`：使用 6 个高分辨率 `PSKILL` 帧重新合成 `ADSTATHR` 中的 5 个主属性图标区域。
- `special.menu-keying`：在 X4 推理前按配置菜单背景对 `config/mainmenu.json` 布局项执行抠像。
- `special.crop-upscaled`：对共享源图执行 X4 超分并裁剪目标矩形，用于共享背景 `GAMSELBK -> MAINMENU`。
- `special.un-specialty`：将生物战斗动画帧居中裁切后合成在 `TWCRPORT` 背景方框上，执行 X4 超分并按目标画布缩放到所选倍率，用于 `UN32` 与 `UN44` 生物特长图标。

通用 H3 阴影操作（`process.shadowMode`：`auto` / `guide` / `source` / `none` / `off`）：

- `strip-h3-shadow`：在超分前剥离源图中的 H3 半透明纯黑阴影像素（`R=G=B=0 && 0 < A < 255`），避免战斗斜向阴影污染超分结果。
- `composite-h3-shadow`：以目标引导帧（`guide`）拟合 H3 地面平面投影方向（`mode: "auto"`），将高清主体轮廓投影补全为完整柔和阴影合成在主体下方（拟合 IoU < 0.55 时回退至 xBRZ 缩放的原引导阴影；`mode: "guide"` 直接贴回原引导阴影）。`Adventure Frame Mappings` 已迁移为通用 `fit: "ASPECT_FIT"` + 手动 `crop` + `flipX` + `shadowMode: "auto"` 管线。

特化映射依赖启用 Qt 的运行时。独立的非 Qt 构建会明确报错，而不是静默回退到通用处理。

Real-ESRGAN 生成始终以 X4 运行，较小倍率由下采样阶段复用 X4 缓存生成。
降噪阶段由 `generation.denoise` 控制：省略该字段时，已有 manifest 维持旧行为（非超分路径执行降噪，Real-ESRGAN 路径跳过降噪）。GUI 会从所选配置目录读取 `processing.json`：`Real-ESRGAN` 启用源色深量化与双边降噪；SeedVR2 配置不提供此文件，始终输出无降噪的完整 8 位色彩。
已知的 H3 地形图块 DEF 走地形专用 Real-ESRGAN 路径：推理前对每帧做镜像填充（mirror-padding），X4 后裁回原区域，并锚定源图低频色彩以消除接缝和帧间色偏；河流、道路与河口三角洲保留源 alpha 通道。

量化模式（`quantization.mode`）：

- `source`：根据源图推导位深（H3 PCX 为 5、6 或 7；DEF 为 5；普通图像为 8）。
- `fixed`：所有图像统一使用 `bits` 指定的位深。
- `none`：不进行通道量化。

不支持配置的处理策略（`unsupportedPolicy`）：

- `reject`：若所选实现无法满足某项配置，校验阶段直接失败（默认）。
- `warn`：打印警告后忽略不支持的配置并继续按 MVP 行为执行。
- `ignore`：静默忽略不支持的配置并继续执行。

## 执行配置（Execution）

```json
{
  "cacheMode": "reuse",
  "continueOnError": true,
  "cancelFile": "generated-mod/.cancel"
}
```

当前 MVP 串行执行 manifest 任务。

`cacheMode`：

- `reuse`：在当前任务的内存缓存中保留生成图像。
- `refresh`：以空内存缓存启动。
- `disabled`：不缓存生成图像。

命名管道 worker 以 `log` 事件发送文本日志；独立 `--progress-json` 模式以 JSON Lines 格式输出进度事件。
`PIPELINE utilization` 日志分阶段独立统计利用率：对每个阶段，`span` 为首个观测任务开始至最后一个观测任务完成的跨度，百分比为 `busy time / span`；低于 100% 表示存在等待输入、下游反压或调度空闲。`PERF` 摘要中的 GPU 挂钟耗时字段由各流水线阶段耗时推导得出；实时 CPU、内存与 GPU 利用率由 Qt GUI 采样。

## 必需能力（Required Capabilities）

能力声明允许运行器在开始处理前快速拒绝不兼容的 manifest：

```json
[
  "realesrgan",
  "pcx",
  "def",
  "alphaMask",
  "quantization",
  "png",
  "zip",
  "lod"
]
```

能力名称为可扩展字符串，出现未知必需能力时校验直接失败。

当前运行器已识别的能力包括：`realesrgan`、`pcx`、`def`、`alphaMask`、`quantization`、`png`、`zip` 和 `lod`。

## 校验规则（Validation Rules）

1. `manifestVersion` 必须为 `1`。
2. 至少包含一个分类和一个文件条目。
3. 至少指定一个输出倍率。
4. 输出倍率仅限 `2`、`3`、`4` 且不可重复。
5. 所有路径必须能够从 manifest 目录无歧义解析。
6. 目录的 `include` 和 `exclude` 必须是合法的 glob 模式。
7. 显式输出路径必须位于输出 Mod 目录之内。
8. 除非指向完全相同的源与算法配置，否则重复输出路径视为错误。
9. 分类 ID 与文件 ID 必须在整个 manifest 范围内唯一。
10. 每条映射都必须引用已存在的分类与文件。
11. 归档打包路径（`pack.path`）必须位于全局输出目录之内。
12. 拒绝 Schema 未支持的字段。
13. 拒绝未知算法、设备、策略与能力名称。
14. 输入必须包含 `source.path`，可选附带 `source.entry`。
15. 当前读取器支持自动解压压缩的 LOD 条目。

## 相关文件

- `manifest.schema.json`：机器可读的 JSON Schema。
- `realesrgan-full.example.json`：完整的 Real-ESRGAN 示例。

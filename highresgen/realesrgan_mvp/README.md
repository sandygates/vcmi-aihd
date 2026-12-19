# Real-ESRGAN 生成器

本目录包含两个基于 `highresgen/pipeline_next` 构建的程序：

- `highres_realesrgan_mvp`：单图命令行处理流水线。
- `highres_realesrgan_core`：支持内存缓存与 Mod 输出的批量图像及 DEF 动画生成器。

两者均在进程内通过已注册的流水线运行内置 Real-ESRGAN ncnn Vulkan 模型。

带版本号的 JSON manifest 契约定义在 `manifest/MANIFEST.md`，同目录下附带 JSON Schema 与完整示例。
强类型进程内 API 与进程适配器契约详见 `API.md`。

```text
Decode -> Prepare -> Real-ESRGAN -> Reconstruct(no-op)
       -> Postprocess(no-op) -> Downscale -> Encode(PNG) -> Commit
```

Real-ESRGAN 仅在 X4 倍率下执行一次推理；X2 和 X3 输出由流水线的区域下采样器生成，并复用内存中的 X4 缓存。

## 环境要求

- Windows 系统。
- 支持 Real-ESRGAN ncnn 的 Vulkan 兼容 GPU。
- CMake 3.20 或更高版本。
- 支持 C++20 的编译器。

构建过程会从以下压缩包提取所需模型文件：

```text
highresgen/core/realesrgan-ncnn-vulkan-20220424-windows.zip
```

模型文件会被复制到可执行文件同级的 `realesrgan/models/` 目录下。

## 构建

```powershell
cmake -S highresgen/realesrgan_mvp -B build-realesrgan-mvp -G "Visual Studio 17 2022" -A x64
cmake --build build-realesrgan-mvp --config Release
```

## 运行

### 单图处理

```powershell
build-realesrgan-mvp/Release/highres_realesrgan_mvp.exe `
  --input input.png `
  --output output.png `
  --scale 4
```

### 核心批量生成

```powershell
build-realesrgan-mvp/Release/highres_realesrgan_core.exe `
  --input content/Data `
  --input content/Sprites `
  --output-mod generated-mod `
  --scales 2,3,4
```

`--input` 可重复指定多次。传入文件路径时仅处理该文件；传入目录路径时处理该目录下受支持的文件，且仅目录输入支持递归展开。

### 基于 Manifest 生成

```powershell
build-realesrgan-mvp/Release/highres_realesrgan_core.exe `
  --manifest path/to/job.json
```

Manifest 支持有序分类、按分类指定单一算法、可选的确定性 ZIP 打包、文件系统与 `.lod` 归档输入、目录递归展开、含 `{scale}` 占位符的输出路径模板、单文件倍率覆盖、映射规则、任务取消，以及命令行层面的 Real-ESRGAN/模型/GPU 覆盖参数。相对路径基于 manifest 文件所在目录解析。

详见 `manifest/MANIFEST.md`、`manifest/manifest.schema.json` 和 `manifest/realesrgan-full.example.json`。

进程适配器使用单条全双工命名管道。GUI 使用 `--control-pipe` 启动 worker，任务提交、取消、进度上报和终止结果全部通过该管道传输。在发送 `submit` 之前，worker 与 GUI 会先完成协议版本与能力集合握手。在可用时，整体运行进度会附带预计剩余时间。详见 `API.md`。

会话 CSV 统一使用相对路径：`path` 相对于 manifest 基准目录（ZIP 打包行除外，其记录相对于输出目录的暂存内容目录）；`output` 相对于输出目录；`resource` 保持逻辑输出资源名。由于 `path` 与 `entry` 已经唯一标识源资源，不再单独记录 `source_path`。对于 ZIP 行，`source_bytes` 为打包条目的未压缩总大小，`commit_us` 为完整打包耗时。

面向独立脚本或自动化工具，仍保留配合 `--manifest` 使用的 `--progress-json` 模式：

```powershell
highres_realesrgan_core.exe --manifest job.json --progress-json
```

批量生成器支持以下能力：

- 递归发现 PNG、JPEG、BMP、TGA 与 H3 PCX 文件。
- H3 DEF 帧解码，支持原始帧、行 RLE、标准 RLE 与格式 3 图集帧。
- 透明静态图与 DEF 帧的 alpha 遮罩保留。
- 透明图像与 DEF 帧的源 alpha 遮罩采用 xBRZ 4x 超采样并按目标倍率区域降采（连续渐变 alpha 自动回退双三次插值）。
- SHA-256 内容哈希与内存级 X4 推理缓存复用。
- 单次 X4 推理产出 X2、X3 和 X4 输出。
- 已有输出检测与断点续传（resume）。
- 基于源 PCX 精度的 H3 风格分通道位深量化。
- `DATA{scale}X` 与 `SPRITES{scale}X` Mod 输出路径。
- DEF 帧 PNG 与动画 JSON 布局文件输出。
- `content/` 目录与 `mod.json` 生成。
- 原子输出提交与 Ctrl+C 取消支持。
- Manifest 驱动的分类组织与 ZIP 打包输出。
- 通用资源、帧、合成、抠图、遮罩与元数据映射。
- 启用 Qt 时的特化映射：技能图集、英雄属性图标、法术插画、生物肖像、FlagPort 巢穴、幸运/士气前景、主菜单抠像以及共享主菜单背景裁剪。
- H3 LOD 归档条目提取（支持未压缩与 zlib 压缩条目）。
- 确定性 zlib DEFLATE ZIP 输出（当压缩反而增大体积时自动改用存储模式）。
- 进程内常驻 Real-ESRGAN 推理实例。
- 针对选定分类在 Real-ESRGAN 之后可选执行 GFPGAN 人脸修复。
- 可配置的 alpha 感知双边降噪。

批量命令支持 `--force` 强制重新生成已完成输出，并接受与单图命令一致的 `--model`、`--model-dir` 和 `--gpu` 覆盖选项。

当前核心范围支持 Real-ESRGAN 超分、可选 GFPGAN 人脸修复、降噪以及地形图块生成。地形图块使用 xBRZ 超分：纯草地、泥地和沼泽帧会添加确定性的目标分辨率细粒度纹理，而装饰帧和透明帧保留纯 xBRZ 输出；纯地形帧还会将其最外圈源像素向帧均值过渡混合，以减轻相邻地形变体之间的接缝。GFPGAN 在 Real-ESRGAN 之后对检测到的人脸执行修复，无人脸的图像原样透传。
分类（Category）负责筛选文件并为该组配置单一算法；特化资源处理通过映射算法显式指定，而非隐藏在分类中。

命令行选项：

```text
--input <path>               单图输入路径。
--manifest <path>            运行带版本号的 JSON 生成 manifest。
--control-pipe <name>        通过全双工命名管道运行提交的任务。
--output <path>              单图输出 PNG 路径。
--scale <2|3|4>              单图输出倍率。默认：4。
--model <name>               Real-ESRGAN 模型名称。
--model-dir <path>           包含 Real-ESRGAN 模型文件的目录。
--gpu <index>                可选 Vulkan GPU 索引。
--help                       显示命令行帮助。
```

默认模型为 `realesrgan-x4plus`。Real-ESRGAN 仅在 X4 执行一次，随后由 `Downscale` 流水线阶段将内存缓存的 X4 图像缩放至 X2、X3 或 X4。
进程内后端会在多张图像间保持模型与 GPU 实例常驻。
除非 manifest 或所选 GUI 配置覆盖，降噪阶段默认参数为：半径 `2`、空间 sigma `1.8`、色彩 sigma `18`。`Real-ESRGAN` 配置启用该降噪流程并保留源色深量化；SeedVR2 配置省略这两个处理步骤，直接输出完整 8 位色彩。
矿石矿场资源（`SPRITES/AVMOR*`）在其不透明轮廓外侧使用宽 `5 * N` 输出像素的过渡带：仅将缩放后的 Terrain Seam 颗粒增量叠加到 Real-ESRGAN X4 输出上，向内平滑衰减至纯 Real-ESRGAN 结果而不替换其颜色或轮廓；该过渡带使用 xBRZ alpha 重采样。
透明资源会保留受源图引导的边缘色彩：当 xBRZ 源引导像素本身并不暗、邻近更亮的源区域、且 Real-ESRGAN 将其压暗超过 10 个亮度级时，将该像素亮度抬升回接近源图水平。原有的深色描边保持深色，而原本明亮边缘上新产生的黑边得以抑制，同时 alpha 轮廓保持不变。
GUI 生成路径会保留源图像的 RGB 量化位深。

流水线利用率日志按阶段独立报告。利用率百分比为“阶段累计繁忙时间 /（该阶段首个任务开始到最后一个任务完成的跨度）”，低于 100% 表示存在等待输入、下游反压或调度空闲。实时 CPU、内存、GPU 利用率与显存占用由 Qt GUI 采样，核心进程仅上报各流水线阶段计时。最终 `PERF` 日志中的 `gpu_upscale_wall` 和 `gpu_non_upscale_wall` 均由流水线阶段计时推导得出。

合成与抠图映射示例可参见 `manifest/generic-mapping.example.json`。

支持 RGBA 解码与 alpha 感知的区域缩放；Real-ESRGAN 模型本身仍在 RGB 图像内容上运行。

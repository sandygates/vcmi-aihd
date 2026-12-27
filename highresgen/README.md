# 独立高分辨率资源生成器（VCMI High Resolution Generator）

本仓库负责面向 VCMI / 《英雄无敌 3》的高分辨率图形与 AI 高清 Mod 生成工具，支持**两种构建与发布模式**：

1. **与 VCMI 联合构建与发布**：作为 VCMI fork 仓库下的 `highresgen/` Git Submodule，复用 VCMI 主工程的 `vcmi` / `vcmiqt` 目标与安装流程，随 VCMI 一同发布。
2. **独立构建与独立发布**：单独检出本仓库作为顶层 CMake 工程，通过 `VCMI_SOURCE_DIR`（默认探测同级 `../vcmi`，或通过 `VCMI_GIT_REPOSITORY` + `VCMI_GIT_TAG` 拉取）以 **`ENABLE_MINIMAL_LIB=ON`** 仅编译 VCMI 最小基础库（VFS/LOD/ZIP、JSON、日志、目录与 `vcmiqt`，完全跳过游戏引擎、战斗、AI、Lua、SDL、FFmpeg、TBB），产出可独立运行的绿色包 / ZIP 发布包。

## 构建目标（Targets）

- `vcmihighresgen_gui`：Qt Widgets 前端界面与内嵌 Web 工作区服务。
- `highres_realesrgan_core`：在独立进程中执行生成的核心程序。
- `vcmiHighResImageCore`：图像处理、合成与分割模块。
- `vcmiHighResGeneration`：资产发现、分类、仓库状态、估算与基准测试模块。
- `vcmiHighResEditors`：浏览器编辑器后端模块（`cpp-httplib`）。
- `vcmiHighResGeneratorCore`：供 GUI 链接的聚合目标。
- `vcmihighrestest` / `highres_realesrgan_core_tests`：单元测试（开启 `HIGHRES_BUILD_TESTS=ON` 时构建）。

## 目录结构

- `cmake/`：独立打包（`HighResPackaging.cmake`）、Windows 目录链接脚本（`CreateLink.cmake`）与 EXE 版本信息模板（`WindowsFileInfo.rc.in`）。
- `config/`：`aihd/` 下的 4 套高清方案配置（`Real-ESRGAN`、`ImageSR-2-Flash`、`Optimal`、`SeedVR2`）与兼容映射配置。
- `core/`：图像处理、合成、分割、推理后端（Real-ESRGAN / GFPGAN / BiRefNet）、资产目录、仓库管理、浏览器编辑器后端以及 `ncnn` 子模块（固定 `20261020` 版本 `7e36d25cb153092ba87a60530455c7376fedf452`）。
- `gui/`：Qt Widgets 主界面、生成控制器、映射预览、方案管理与多语言翻译。
- `pipeline_next/`：零外部依赖的 8 阶段线性生成流水线内核。
- `realesrgan_mvp/`：独立生成核心进程 `highres_realesrgan_core` 与 Python 推理 worker（SeedVR2 / Kandinsky ImageSR / FLUX.2-Klein）。
- `runtime/`：Real-ESRGAN、ONNX Runtime DirectML、可选 GFPGAN 与 Web 静态资产的构建后复制及安装规则。
- `dependencies/`：ncnn 与 ONNX Runtime DirectML 依赖查找配置。
- `third-party/`：自包含的 `xBRZ`（GPL-3.0）与 `nlohmann/json.hpp`。
- `tools/`：`quality_eval/` 质量评测框架与 `auto_cutout/` 抠图工具。
- `tests/`：单元测试与测试夹具（`testdata/`）。
- `conanfile.py`：独立模式最小 Conan 依赖清单（仅 Boost、ZLIB、minizip、libiconv、Qt5、GTest）。

## 运行机制

- GUI 默认在自身同级目录查找 `highres_realesrgan_core.exe`（支持 `VCMI_HIGH_RES_REALESRGAN_CORE` 覆盖），通过 `--control-pipe` 全双工命名管道发送强类型 `GenerationJob` 并消费进度/事件。
- VCMI Launcher 在同级目录或 `highresgen/` 查找 `vcmihighresgen_gui.exe`（支持 `VCMI_HIGH_RES_GENERATOR_GUI` 覆盖）。
- 配置目录按以下顺序解析：`VCMI_HIGHRES_CONFIG_DIR` → `<exeDir>/config`（独立发布 / VCMI 安装包）→ `<exeDir>/highres/config`（联合开发期目录链接）。
- 默认启动精简模式；传入 `--advanced` 进入完整工作台模式，`--simple` 进入精简模式。

## 构建与发布

### 1. 在 VCMI 联合工程中构建（Windows）

```powershell
cmake --build build --config Debug --target vcmihighresgen_gui -- /m
```

### 2. 独立构建与独立发布（Windows）

```powershell
# 1) 如尚未准备依赖，可用精简版 conanfile.py 安装最小依赖
conan install . --output-folder=conan-msvc --build=missing

# 2) 配置独立工程（默认自动探测同级 ../vcmi，也可显式指定 -DVCMI_SOURCE_DIR 或 -DVCMI_GIT_REPOSITORY）
cmake -S . -B build `
  -DCMAKE_TOOLCHAIN_FILE=conan-msvc/conan_toolchain.cmake `
  -DVCMI_SOURCE_DIR=D:/DEV/src/vcmi `
  -DHIGHRES_BUILD_TESTS=ON

# 3) 编译并运行单元测试
cmake --build build --config Debug --target vcmihighresgen_gui vcmihighrestest -- /m
ctest --test-dir build -C Debug --output-on-failure

# 4) 生成独立发布目录或 ZIP 安装包
cmake --install build --config Release --prefix dist/vcmi-highresgen
cpack --config build/CPackConfig.cmake -C Release
```

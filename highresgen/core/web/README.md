# 高分辨率 Web 工具

`HighResWebServer` 在单一进程中通过 `127.0.0.1:8777` 为所有浏览器编辑器提供服务。它按最长挂载点（longest mount point）分发请求，并将 HTTP 工作线程的调用编组（marshal）到 Qt 主线程执行。

当前挂载点：

- `/mapping/def-pairing/`
- `/mapping/animation/`
- `/cutout/boundary/`
- `/cutout/contour/`
- `/main/`

主工作区挂载在 `/main/<source-id>/`（例如 `/main/data/`）。主页面的静态资源使用绝对路径 `/main/...`，业务接口则使用位于 `/main/api/<source-id>/...` 下的显式 HTTP 方法与路径路由。

主工作区与全部 5 个 Vue 3.5 Web 编辑器的完整架构、UI 面板规范、多语言联动、构建产物映射与扩展指南，请统一查阅 [`../../docs/web-workspace.md`](../../docs/web-workspace.md)。

`/api/system/status` 用于返回当前运行的服务状态与已挂载模块。各模块的业务逻辑仍保留在对应的编辑器或 Web 模块内部；服务器本身只负责传输层、路由分发、静态资源服务以及通用响应类型。

## 静态前端资源目录

Web 前端的 HTML、CSS、JS 文件不再通过 Qt `.qrc` 打包进可执行文件，而是作为外部文件由 `HighResWebAssets` 实时从磁盘读取（HTTP 默认响应 `Cache-Control: no-store`，修改后刷新页面即可生效）：

1. 环境变量 `VCMI_HIGHRES_WEB_DIR`（若已设置，则仅从该目录读取）；
2. 本地开发源码目录（当编译期 `highresgen/core/` 目录存在时，直接读取仓库内源文件）；
3. 部署目录 `<exe目录>/highres/web/`（由 CMake `POST_BUILD` 与 `install()` 自动同步）。

## HTTP 日志

服务器启动、关闭、监听失败、请求异常以及 HTTP 5xx 响应都会通过 `logGlobal` 记录，因此会显示在 Qt GUI 的日志面板并写入 GUI 日志文件。

成功响应与客户端错误（4xx）HTTP 请求不会写入 GUI 日志，而是追加写入专用的 CSV 访问日志文件：

```text
<user-logs>/AIHD_HttpAccess.csv
```

该 CSV 文件具有固定表头，每行对应一次请求：

```csv
timestamp,client,protocol,method,target,status,bytes,duration_ms
```

其中 `timestamp` 为精确到毫秒的 ISO 8601 时间戳，`bytes` 为序列化后的响应体字节数，`duration_ms` 为服务端处理耗时。Qt 诊断区域的 `HTTP Access` 标签页会展示该文件内容；日志与表格视图在刷新时会保持当前滚动位置。

高分辨率编辑器的配置存放在 `config/aihd/<mod-id>/<config-name>/` 下。直接子目录名即为配置名称；`data` 自带 `Real-ESRGAN` 与 `SeedVR2` 两套配置。每套配置包含一个 `category.json`，其下每个映射目录包含 `MAPPING.JSON` 以及可选的小写 `mask/` 目录。游戏内置资源使用 `data` 作为 mod ID，输出到 `Mods/AIHD-<config-name>`；Mod 来源资源则输出到 `Mods/<source-directory>-AIHD-<config-name>`。旧版 `config/mappings` 与 `config/highres-resource-tree.json` 仅作为兼容回退保留。`category.json` 使用递归的 `name / dirs / files` 根结构，不限制目录嵌套深度。

映射条目使用物理引用格式，例如 `DATA/H3SPRITE.LOD|TWCRPORT.DEF:0:2`。在 URL 路径段中，同一资源描述符会将 `/`、`|` 与 `:` 替换为 `*`，例如 `DATA*H3SPRITE.LOD*TWCRPORT.DEF*0_2` 或 `DATA*H3SPRITE.LOD*TWCRPORT.DEF*T8`。

每个映射条目均可覆盖继承自上层的 `process` 对象。除已有的 `operations` 外，配置映射加载器还支持 `trim`（整数 alpha 阈值）、`crop`（源像素坐标系下的 `x`、`y`、`width`、`height`）、`fit`（`ASPECT_FIT`、`STRETCH`、`COVER`）以及 `flipX`。显式声明的 `crop` 会覆盖继承的 `trim`。HTML 映射预览在显示映射源帧前也会应用完全相同的变换。

轮廓编辑器会读取生成的 `build/cprsmall-contour-snap-editor.html` 文件，并将其原有的 `8775` API URL 改写为同源路径。其轮廓、遮罩与选择相关 API 均由 `HighResContourEditorModule` 处理，编辑器不再启动 Python 进程。原先内嵌的混合源图集已替换为 `api/source-atlas`。带有物理归档路径的映射会通过核心资源读取器直接读取对应的 LOD、PAC 或 ZIP 条目；其他映射则通过核心资源加载器解析源资源与帧，不会使用已挂载的 Mod 覆盖或预先准备的 HD Edition 资源树。因此，轮廓编辑绝不会将 Real-ESRGAN 的输出结果当作输入图像。

## 共享 Real-ESRGAN 缓存

`HighResUpscaleCache` 负责管理供编辑器预览与生成流水线共享的持久化超分结果。缓存条目按源图像素、模型文件、缩放倍率与缓存格式版本作为键值，存放在：

```text
build/bin/<config>/out/highres-upscale-cache/<cache-key>/
```

每个条目包含 `source.png`、`native.png`、经过坐标对齐的 `aligned.png` 以及 `manifest.json`。轮廓 API 会在状态/任务响应中暴露这些路径，并通过 `api/highres-image` 提供原始 Real-ESRGAN 输出图像。
抠图服务与直连生成流水线在调用 Real-ESRGAN 之前都会查询同一份缓存，从而直接复用已生成的帧，避免重复推理。

## 轮廓渲染

轮廓编辑器采用分层 Canvas 显示位图预览与瞬态指针反馈，并叠加一层 SVG 覆盖层用于渲染稳定的轮廓路径与节点手柄。每条闭合轮廓对应一个 SVG `path`，使用与边车文件（sidecar）相同的紧凑相对路径命令；对比度光晕由 SVG 阴影滤镜提供。SVG 覆盖层设置了 `pointer-events: none`，交互 Canvas 仍是唯一的输入平面。辅助引导预览、当前绘制笔迹和橡皮擦光标保留在 Canvas 上，因为它们会在每次指针事件时更新。SVG 显示坐标四舍五入保留两位小数，而保存轮廓边车文件时仍会量化为整数坐标。

## 映射轮廓边车文件（Sidecars）

手工绘制的映射轮廓会在 PNG 遮罩同级目录下保存一份 SVG 文件。每条完整的闭合轮廓以整数坐标存储为单个 `path`：

```svg
<svg xmlns="http://www.w3.org/2000/svg" viewBox="-1 -1 234 258">
  <path d="M10 10h90v90h-90z"/>
</svg>
```

生成器仍以 PNG 作为实际输入。如果绘制的任意轮廓未闭合，编辑器只会保存栅格化后的 PNG，并移除过期的 SVG 或旧版 JSON 边车文件。加载时仍兼容已有的 JSON 边车文件。编辑器支持读取紧凑的 `M`、`l`、`h`、`v` 与 `z` 路径命令。

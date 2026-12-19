# DEF 配对编辑器（DEF pairing editor）

该编辑器是一个由 `DefPairingEditorServer` 提供服务的 Vue 3 应用。

构建生成的浏览器静态资源位于 `web/` 目录，已提交到代码库并嵌入 Qt 资源文件中。正常的 C++ 构建与运行时执行均不依赖 Node.js。

仅在修改 Vue 源码时才需要 Node.js 和 npm。在重新构建 Qt 目标之前，请先重新生成 `web/` 下的资源：

```powershell
npm install
npm run build
```

Qt 资源文件内嵌了 `web/` 中生成的全部文件，因此编辑器支持离线运行，运行时无需启动 Node.js 进程。

该编辑器由共享的 `HighResWebServer` 挂载在 `/mapping/def-pairing/`。HTTP 请求在到达本模块前会先编组到 Qt 主线程，并由 `QMutex` 串行化对编辑器状态的访问。页面及所有 API 请求都会携带 `mod=<mod-id>` 参数，确保映射数据限定在当前选中的 Mod 范围内。

图像接口使用独立的 `/api/images/` 挂载点：

```text
/api/images/{mod-id}/{resource}?variant=original
```

其中的 `resource` 是经过 URL 编码的单个路径段，具有可读的资源标识：

```text
DATA*H3SPRITE.LOD*TWCRPORT.DEF*0_1
```

对于独立图像（非动画帧），会省略末尾的 `group_frame` 部分。图像 URL 中不包含映射名称或数字配对 ID。支持的 `variant` 变体包括 `original`、`preview`、`thumbnail`、`atlas`、`cutout`、`edge` 和 `mask`。`atlas` 额外接受 `tile` 和 `columns` 参数；基于遮罩的变体会按资源标识在当前选中的 Mod 下定位对应的 PNG 遮罩。

## 配置目录结构

配置根目录为 `config/aihd`。游戏内置资源使用 `data` 作为 Mod 目录名。Mod 目录下的每个直接子目录代表一套命名配置：

```text
config/
└── aihd/
    └── <mod-id>/
        ├── Real-ESRGAN/
        │   ├── category.json
        │   ├── legacy-def-pairings.json
        │   └── <mapping-name>/
        │       ├── MAPPING.JSON
        │       └── mask/
        │           └── <physical path>/
        │               └── <DEF file>/
        │                   └── <group>_<frame>.PNG
        └── SeedVR2/
            └── ...
```

`category.json` 保存对应 Mod 与配置下的资源树。根节点包含 `name`、递归的 `dirs` 和 `files`；每个目录都可以同时包含子目录和文件。每个映射目录包含一个 `MAPPING.JSON`，以及可选的位于 `mask` 下的 PNG 遮罩与 SVG 轮廓边车文件。`config/mappings` 与 `config/highres-resource-tree.json` 仅作为 `data/Real-ESRGAN` 的旧版兼容回退读取。API 请求需同时携带 `mod` 和 `config` 查询参数。

## 映射格式

- 物理路径与容器内条目名统一使用大写、斜杠分隔的格式。
- 使用 `|` 分隔物理文件路径与容器内条目名。
- 末尾由冒号分隔的两个值分别表示 DEF 的组号（group）与帧号（frame）。
- 文档顶层的 `process` 作为默认处理配置；单个映射条目可以覆盖完整的 `process` 对象。
- DEF 遮罩存放于 `mask/<physical path>/<DEF file>/<group>_<frame>.PNG`。已有的大写 `MASK/` 路径仍可正常读取，并在保存时规范化为小写的 `mask/`。

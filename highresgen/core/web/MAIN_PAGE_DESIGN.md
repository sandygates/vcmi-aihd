# HTML 主页面设计

## 目的

HTML 主页面是高分辨率生成方案的浏览器配置工作区，用于选择资源、查看预览和管理映射。
它替代 Qt 对话框中的资源选择和映射部分，但生成按钮、日志、进度和任务状态仍保留在 Qt 窗口。

页面地址：

```text
/main/<source-id>/
```

页面由 `HighResGuiEditorServer` 提供。静态资源位于 `web/gui/`，浏览器业务请求由
`HighResGenerationWebApi.cpp` 处理。

页面静态资源使用绝对路径 `/main/styles.css`、`/main/app.js`、
`/main/dialogs.js` 和 `/main/vue.global.prod.js`，因此页面内子路径变化不会影响
资源加载。`<source-id>` 是 `data` 或某个 mod 标识，不需要通过查询参数传递。

## 设计目标

- 在同一个页面中完成资源选择和映射查看。
- 顶部左侧始终能明确看到当前页面 Tab。
- 充分利用宽屏空间，适合反复检查和比较资源。
- Mapping 页面同时展示映射配置、帧配对和预览。
- 不再依赖 Qt 当前选中的 target/source 资源。
- 切换 Tab 或刷新局部数据时，不丢失其他页面的状态。

## 非目标

- 不负责启动生成。
- 不负责修改生成倍率。
- 不负责显示 Worker 日志和进度。
- 不替代完整的 DEF Pairing 编辑器。

这些功能仍由 Qt 窗口或独立的 DEF Pairing 页面负责。

## 页面结构

```text
body
├── header.app-header
│   ├── nav.main-tabs (固定页签，不可关闭)
│   │   ├── Resources (Alt+1)
│   │   └── Mapping   (Alt+2)
│   ├── #shell-tab-divider
│   ├── #dynamic-tab-strip (动态参数页签，按需启动，可切换/关闭)
│   ├── #dynamic-tab-controls (溢出列表 & 批量关闭)
│   └── .brand (紧凑数据源标识)
├── #resources-tab        (固定保活)
├── #mapping-tab          (固定保活)
├── #dynamic-views-host   (原生 Shadow DOM 动态视图宿主，无 iframe)
├── #notice
├── #tab-context-menu / #dirty-close-modal
├── 右键菜单
└── 新建映射对话框
```

同一时间只显示一个 Tab 页面。`Resources` 和 `Mapping` 为固定同级页面视图；`DEF Pairing`、`Contour`、`Animation Mapping` 与 `Cutout Boundary` 为按需启动的动态参数视图，使用原生 Shadow DOM 挂载在 `#dynamic-views-host` 内（不使用 `iframe`），关闭时立即卸载释放画布与定时器资源。

## 顶部导航

`Resources` 和 `Mapping` 固定在页面顶部左侧，不可关闭；右侧紧邻动态标签栏与紧凑数据源标识。

固定 Tab 行为：

- 默认打开 `Resources`。
- `Mapping` 使用 URL Hash `#mapping` 表示。
- 切换 Tab 不刷新整个页面，不重新加载已获取的数据。
- 刷新页面后，根据 URL Hash 恢复固定 Tab，并从 `sessionStorage` 懒恢复动态标签列表（点击时才真正挂载）。

动态参数 Tab 行为：

- 仅在点击具体入口（如 Mapping 的 `Edit` / `Contour`、DEF Pairing 的 `手动抠图` / `动画映射`、Resources 右键 `Manual cutout`）并携带参数时按需启动。
- 按语义键去重复用：同映射或同资源再次触发时直接激活已有标签并就地切帧，不重复创建。
- 支持多种关闭方式：标签 `×`、鼠标中键点击标签、`Alt+W`、标签右键菜单（关闭当前/其他/右侧/全部、重载）、溢出下拉一键清理；有未保存修改时弹出确认框（保存并关闭 / 放弃并关闭 / 取消）。
- 关闭当前动态页后优先回到来源父页或最近访问页（MRU 栈）。
- 支持全局快捷键：`Alt+1` / `Alt+2` 切换固定页，`Alt+3`~`Alt+9` 切换动态页，`Alt+[` / `Alt+]` 相邻切换，`Alt+W` 关闭当前动态页。

## Resources 页面

`Resources` 使用三栏布局：

| 区域 | 职责 |
| --- | --- |
| Categories | 显示资源树、分类操作和保存树结构 |
| Resources | 显示当前分类直接包含的资源、搜索和勾选状态 |
| Preview | 显示原图、缩放图、AI 图、Split 和并排对比 |

资源列表只显示当前分类直接包含的文件，不自动包含全部子分类。

Categories 使用树形表格。表头固定为 `目录`、`高清方案`、`总文件数`：

- `高清方案`：目录文件使用 `不处理` 或 `RealESRGAN`；子目录方案不一致时显示 `混合`。
- `总文件数`：以 `已完成数/总数` 显示当前目录及其全部子目录的资源数量。

目录的全部文件均已完成时，目录复选框显示为不可操作的灰色选中状态。
右侧资源列表中，已生成的资源同样显示为灰色选中，并在 `Updated` 列与预览元信息中显示已生成资源的更新时间。

标题栏提供 `全展` 和 `全缩` 按钮，用于一次展开或收起全部目录节点。
Categories 内的搜索框只过滤目录名称，不影响右侧资源文件搜索。匹配目录会保留
父级路径并自动展开；搜索期间暂时禁用全展和全缩按钮。

资源树使用递归结构，不限制目录深度。JSON 根节点和每个目录都包含
`name`、`dirs`、`files`；任意目录均可同时拥有子目录和文件：

```json
{
  "name": "根目录",
  "dirs": [
    {
      "name": "一级目录",
      "dirs": [],
      "files": []
    }
  ],
  "files": []
}
```

旧版 `groups / folders / children` 格式仍可读取，并在下一次保存时转换为
`dirs / files`。

目录右键菜单统一为：

- `Add dir`
- `Rename`
- `Delete`
- 高清方案：`不处理` 或 `RealESRGAN`

根目录只允许新增和改名，不允许删除或设置高清方案。

资源行交互：

- 单击：单选当前行并加载预览。
- `Ctrl/Cmd` 单击：切换单行，保留其他已选行。
- `Shift` 单击：从锚点行选择连续范围。
- 方向键、`Home`、`End`、`PageUp/PageDown`：移动当前行；按住 `Shift` 扩展范围，`Ctrl/Cmd+A` 全选当前可见资源。
- 行选择与复选框相互独立。行选择控制高亮、预览和批量操作；复选框控制参与生成的资源集合。
- 选择多行时，预览区域显示所选资源的缩略图列表，并禁用单图模式、缩放和播放控件；双击缩略图返回该资源的单图预览。
- 右键：映射生成、人工抠图、设置资源类型（动画或静态图片）、打开输出目录、复制路径；右键未选中行时折叠为单选，右键已选中行时保留多选。
- 资源类型默认由资源本身决定，手动设置的覆盖值保存在 `category.json` 的 `animation` 字段中。SeedVR2 处理动画资源时，同一个动画分组的帧作为序列一起输入；设置为静态图片时仍按帧单独处理。
- 拖放：把当前选中的多行资源拖到其他分类。
- 删除生成的 HD 文件：对全部已选行执行一次批量删除。

预览区域负责：

- 动画帧播放。
- 动画段按资源与预览模式整段获取一次；切换帧和循环播放只绘制浏览器本地缓存的帧，不再请求后端。
- 帧号和播放间隔设置。
- 预览缩放。
- Original、Scaled、AI、Split 和 Side by side 模式。
- 双击图片打开独立预览窗口。

## Mapping 页面

`Mapping` 同样使用三栏布局：

| 区域 | 职责 |
| --- | --- |
| Mappings | 映射配置列表和配置管理操作 |
| Frame pairs | Target/Source 帧配对、缩略图、搜索和抠图方式 |
| Preview | Target、Source、Cutout、Edges 和并排对比 |

映射配置操作：

- `Add`：创建新的映射配置。
- `Load`：重新载入当前映射。
- `Edit`：打开对应的 DEF Pairing 页面。
- `Delete`：确认后删除当前映射。

点击 `Edit` 时，URL 同时携带映射名、配置名和当前帧：

```text
/mapping/def-pairing/?mapping=<name>&mod=<mod-id>&config=<config-name>#pair=<left-id>:<left-frame>
```

映射名称只表示当前 `config/aihd/<mod-id>/<config-name>` 下的目录名。页面重新加载后，
`mod`、`config` 和 `mapping` 都必须保留，避免切换数据源或配置后读错配置。

帧配对列表按 Target 帧索引排序，每行包含：

- Target 缩略图、资源名和 group:frame。
- Source 缩略图、资源名和 group:frame。
- 当前处理模式，例如 Manual mask、Auto cutout 或 Aspect Fit。

预览模式：

- Side by side：同时比较 Target 和 Source。
- Target：单独查看 Target。
- Source：单独查看 Source。
- Cutout：查看抠图结果。
- Edges：查看抠图边缘。

没有人工 mask 时，Cutout 和 Edges 按钮禁用。

## 数据流

### 资源数据

```text
GET    /main/api/<mod>/bootstrap
GET    /main/api/<mod>/generation/status
POST   /main/api/<mod>/generation/jobs
PUT    /main/api/<mod>/generation/selections
PUT    /main/api/<mod>/generation/scales

GET    /main/api/<mod>/resources/<id>
GET    /main/api/<mod>/resource-previews/<mode>/<frame>/<id>
GET    /main/api/<mod>/animation-previews/<mode>/<id>

PUT    /main/api/<mod>/resource-tree
POST   /main/api/<mod>/resource-tree/groups
POST   /main/api/<mod>/resource-tree/folders
PUT    /main/api/<mod>/resource-tree/root
PUT    /main/api/<mod>/resource-tree/folders/name
DELETE /main/api/<mod>/resource-tree/nodes
PUT    /main/api/<mod>/resource-tree/algorithms
PUT    /main/api/<mod>/resource-tree/marks
PUT    /main/api/<mod>/resource-tree/animations
POST   /main/api/<mod>/resource-tree/node-moves
POST   /main/api/<mod>/resource-tree/resource-moves

POST   /main/api/<mod>/generated-file-deletions
GET    /main/api/<mod>/generated-file-deletions/status
POST   /main/api/<mod>/generated-directory-opens
POST   /main/api/<mod>/mapping-editor-opens
POST   /main/api/<mod>/cutout-editor-opens
```

每个操作使用明确的 HTTP 方法和路径，不再通过 `/main/api/request` 加
`action` 字段路由。请求路径中的资源 `<id>` 使用可读形式，例如
`DATA*ADOPBPNL*T8`；浏览器会按 URL 规则转义，C++ 后端再解码。

浏览器只保存资源元数据、选择状态、树展开状态和预览状态。资源文件由 C++ 后端读取，
前端不直接访问游戏文件。

### 映射数据

```text
GET  /mapping/def-pairing/api/mappings?mod=<mod-id>
POST /mapping/def-pairing/api/select-mapping?mod=<mod-id>
POST /mapping/def-pairing/api/create-mapping?mod=<mod-id>
POST /mapping/def-pairing/api/delete-mapping?mod=<mod-id>
GET  /mapping/def-pairing/api/frame/{side}/{item}/{frame}?mod=<mod-id>
GET  /mapping/def-pairing/api/cutout/{side}/{item}/{frame}?mod=<mod-id>
GET  /mapping/def-pairing/api/cutout-edge/{side}/{item}/{frame}?mod=<mod-id>
```

HTML 主页面只消费 DEF Pairing API，不直接生成或写入映射 JSON。

映射相关的 DEF Pairing、Contour 和战斗动画转地图动画接口不在本轮路由调整范围内，
继续沿用各自现有接口。

配置按 mod 与配置名隔离，`config/aihd/<mod-id>/` 的直接子目录名就是配置名：

```text
config/aihd/<mod-id>/
├── Real-ESRGAN/
│   ├── category.json
│   ├── legacy-def-pairings.json
│   └── <mapping-name>/
│       ├── MAPPING.JSON
│       └── mask/
└── SeedVR2/
    └── ...
```

`data` 是内置游戏资源对应的 mod 目录名，内置 `Real-ESRGAN` 与 `SeedVR2`
两个配置。MAPPING.JSON 中的 mask 路径使用小写 `mask/`；旧版 `MASK/`
路径只用于兼容读取。主页面和 DEF Pairing API 使用 `config=<config-name>`
选择当前配置。不同配置生成到独立的 mod 目录：内置资源使用
`Mods/AIHD-<配置名>`，Mod 源使用 `Mods/<源目录>-AIHD-<配置名>`。

### 缩略图图集

帧配对列表使用：

```text
/mapping/def-pairing/api/thumbnail-atlas/{side}/{item}
```

同一个映射、同一侧资源、同一内容版本只获取一次图集。获取后创建 Blob URL，
所有帧行复用该图集，不能退化为每帧请求一次图片。

## 浏览器状态

状态分为三组：

| 状态组 | 示例 |
| --- | --- |
| 资源状态 | source、资源树、资源列表、勾选、资源预览 |
| 映射状态 | 映射列表、当前映射、帧配对、当前配对 |
| 界面状态 | 当前 Tab、搜索条件、面板宽度、通知消息 |

当前映射和当前帧配对从后端数据派生，不在前端维护第二份可编辑映射模型。

缓存刷新依据：

- `dataRevision`：资源数据版本。
- `maskRevision`：mask 和抠图结果版本。
- `mappingLoadRevision`：当前映射的加载轮次。
- 当前配对 Key：区分不同帧的预览请求。

这些版本信息用于避免浏览器继续显示旧的帧图片或旧 mask。

## 视觉规则

- 页面定位为工作工具，不采用展示型或营销型布局。
- 信息密度较高，但不使用嵌套卡片。
- 面板标题和列表表头固定，内容区域独立滚动。
- 主操作使用主色，次操作使用弱化样式，删除操作使用危险色。
- 长路径和长资源名使用省略号，并通过标题提示完整内容。
- 空状态要说明下一步操作，而不是只显示空白区域。
- 页面主体不使用横向滚动条。

## 响应式规则

桌面宽度：

- Resources 和 Mapping 都使用三栏布局。

中等宽度：

- 配置列和列表列保持并排。
- 预览区域移动到第二行并横跨全部列。

窄屏：

- 三栏改为纵向排列。
- Mapping 操作按钮单独占一行。
- 搜索框和刷新按钮共用一行。
- 帧列表列宽可以收缩。
- 模式标签使用省略号，不撑开表格。

## 可访问性

- Tab 使用 `role="tab"`、`aria-selected` 和对应的 tabpanel。
- 表单控件必须有可读标签。
- 图标按钮必须提供 `aria-label` 或 `title`。
- 键盘焦点必须清晰可见。
- 右键菜单中的项目仍使用普通按钮。
- 加载和错误信息通过共享通知区域显示。

## 性能约束

- 动画整段预览缓存在浏览器内，使用 canvas 绘制当前帧；播放时不重新设置图片 URL。
- `generation-status` 只在生成任务运行时轮询，空闲时不发送后台请求。
- 不再调用 `/api/gui-selection`，该接口已经移除。
- Mapping Tab 不在后台时，不轮询映射数据。
- 缩略图图集按内容版本缓存。
- 资源选择保存需要防抖。
- 预览缓存必须有大小上限。
- 不允许为帧列表中的每一行加载完整帧图片。
- 切换或播放动画帧时只使用整段预览缓存，不再次加载帧图片。

## HTTP 日志与诊断

- 服务器启动、停止、监听线程异常、请求执行异常和 HTTP 5xx 通过 `logGlobal`
  记录，进入 Qt 的 `GUI Log` 和 `AIHD_HighResGenerator.log`。
- 普通访问请求不写入 GUI 日志，统一写入 `<user-logs>/AIHD_HttpAccess.csv`。
- CSV 使用固定列：
  `timestamp,client,protocol,method,target,status,bytes,duration_ms`。
- `bytes` 记录响应体字节数，`duration_ms` 记录服务端处理耗时。
- Qt 诊断区的 `HTTP Access` Tab 读取并展示该 CSV。
- `GUI Log`、`Core Log`、`CSV` 和 `HTTP Access` 刷新时保持原滚动位置，不自动跳到末尾。

## 扩展规则

新增页面时，应作为新的 Tab 放在现有页面容器内，不要再创建一个顶层 `main`。

各层职责：

- `HighResGuiEditorServer`：静态资源和 GUI HTTP 传输。
- `HighResGenerationWebApi.cpp`：Qt 侧资源选择和生成会话操作。
- `DefPairingEditorServer`：映射配置和帧数据。
- `web/gui/app.js`：浏览器状态、DOM 渲染和事件绑定。

如果 `app.js` 继续变大，应按职责拆分，但保持现有 API 和 URL 行为不变：

```text
app.js
api.js
resources.js
mapping.js
preview.js
```

建议职责：

- `api.js`：请求封装和错误转换。
- `resources.js`：资源树、资源列表和选择状态。
- `mapping.js`：映射列表、帧列表、图集缓存和 DEF Pairing 跳转。
- `preview.js`：资源预览和映射预览。
- `app.js`：页面外壳、Tab 生命周期、通知和初始化。

## 源文件

- `web/gui/index.html`：页面结构、顶栏固定/动态标签栏、右键菜单和对话框节点。
- `web/gui/styles.css`：页面外壳、动态标签栏、Resources 和 Mapping 样式。
- `web/gui/shell-tabs.js`：原生单体壳层动态标签状态机、MRU 切换、关闭保护与快捷键。
- `web/gui/native-editors.js`：零 `iframe` 的原生 Shadow DOM 挂载适配层（DEF Pairing / Contour / Animation Mapping / Cutout Boundary）。
- `web/gui/app.js`：固定页（Resources / Mapping）状态与交互逻辑。
- `HighResGuiEditorServer.cpp`：页面资源和 GUI API 传输。
- `../../gui/generation/HighResGenerationWebApi.cpp`：Qt 侧业务接口。

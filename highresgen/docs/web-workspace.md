# AI 高清化工具 Web 工作区与页面设计

本文档是 `highresgen` 所有 Web 页面与内嵌编辑器的统一设计文档，覆盖整体架构、前端技术栈、面板交互规范、多语言机制、主工作区、4 个原生子编辑器以及后端 HTTP / 静态资源协议。

---

## 1. 系统定位与边界

### 1.1 职责划分

Web 页面定位为 **“AI高清化工具-配置编辑器”**（本地浏览器的高密度配置工作区），与 Qt 主窗口分工如下：

| 运行层 | 核心职责 | 不负责的内容 |
| --- | --- | --- |
| **Qt GUI 窗口** | 工程/配置切换、全局语言设置、生成倍率、启动/取消生成任务、实时进度条、Worker 日志与诊断面板（`GUI Log` / `Core Log` / `CSV` / `HTTP Access`） | 复杂树形分类编辑、大图多模式对比预览、帧级配图与手工描边 |
| **Web 工作区 (`/main/`)** | 游戏素材浏览与分类管理、素材勾选、AI 参数查看与配置、多模式预览、配图替换方案浏览，以及通过动态页签宿主按需挂载 4 个专业子编辑器 | 独立启动外部进程、管理模型下载、承载底层 Worker 日志流 |
| **本地 HTTP 服务 (`HighResWebServer`)** | 单进程监听 `127.0.0.1:8777`，按最长挂载点路由，将 HTTP 工作线程调用编组（marshal）到 Qt 主线程执行，并提供磁盘静态资源 | 无前端业务状态存储 |

### 1.2 URL 挂载点总览

| 挂载路径 | 页面 / 编辑器 | 技术栈 | 打开方式 |
| --- | --- | --- | --- |
| `/main/<source-id>/` | 主工作区（`游戏素材` + `配图替换` + 动态页签壳层） | Vite 8 + Vue 3.5 SFC + `@lucide/vue` | Qt 窗口打开（默认带 `?config=<配置名>&lang=<语言>`） |
| `/mapping/def-pairing/` | DEF 配图/资源配对编辑器 | Vite 8 + Vue 3.5 SFC + `@lucide/vue` | 主页动态页签原生挂载，或独立访问 |
| `/mapping/animation/` | 动画帧映射编辑器 | Vite 8 + Vue 3.5 SFC + `@lucide/vue` | 主页动态页签原生挂载，或独立访问 |
| `/cutout/boundary/` | 抠图边界编辑器 | Vite 8 + Vue 3.5 SFC + `@lucide/vue` | 主页动态页签原生挂载，或独立访问 |
| `/cutout/contour/` | 手工轮廓编辑器 | Vite 8 + Vue 3.5 SFC + 原生 Canvas/SVG 引擎 | 主页动态页签原生挂载，或独立访问 |
| `/` | 本地工具入口导航页（[core/web/index.html](../core/web/index.html)） | 纯静态 HTML（33 行） | 浏览器直接访问根地址 |
| `/api/system/status` | 服务健康与已挂载模块状态 JSON | C++ HTTP API | 诊断/探活 |

> `<source-id>` 为 `data`（游戏内置资源）或某个 Mod 目录标识，使用路径段传递而非查询参数。

---

## 2. 统一前端技术栈与构建规范

### 2.1 技术选型与红线

- **框架**：Vue 3.5（`<script setup>` Composition API + SFC 单文件组件）
- **构建器**：Vite 8（基于 Rust Rolldown 引擎，单项目构建耗时 ~150–500 ms）
- **图标库**：`@lucide/vue`（按需编译进本地 bundle）
- **完全离线、零 CDN**：所有 JS、CSS、图标、语言包均在编译期打包或存放在本地静态目录，禁止引用 `unpkg`、`jsdelivr`、`cdnjs`、Google Fonts 等任何外链资源。
- **高内聚、低耦合**：每个业务区域（树形面板、列表面板、预览面板、属性面板、弹窗）拆分为独立 `.vue` 组件；共享状态与网络请求沉淀在 `src/stores/` 与 `src/lib/`。

### 2.2 前端工程与产物映射

5 个在线页面各自为独立的 Vite 8 工程，统一输出纯静态 `index.html`、`app.js`、`styles.css`：

| 页面 | Vite 源码目录 | 构建输出目录（入库） | 运行部署目录 | 构建命令 |
| --- | --- | --- | --- | --- |
| 主工作区 (`/main/`) | `highresgen/core/web/gui-app/` | `highresgen/core/web/gui/` | `<exe>/highres/web/main/` | `npm run build` |
| DEF 配对 (`def-pairing`) | `highresgen/core/editors/def-pairing/` | `highresgen/core/editors/def-pairing/web/` | `<exe>/highres/web/def-pairing/` | `npm run build` |
| 动画映射 (`animation-mapping`) | `highresgen/core/editors/animation-mapping/` | `highresgen/core/editors/animation-mapping/web/` | `<exe>/highres/web/animation-mapping/` | `npm run build` |
| 抠图边界 (`cutout-boundary`) | `highresgen/core/editors/cutout-boundary/` | `highresgen/core/editors/cutout-boundary/web/` | `<exe>/highres/web/cutout-boundary/` | `npm run build` |
| 手工轮廓 (`contour`) | `highresgen/core/editors/contour/` | `highresgen/core/editors/contour/web/` | `<exe>/highres/web/contour/` | `npm run build` |

### 2.3 静态资源磁盘解析策略（`HighResWebAssets`）

Web 静态资源不打入 Qt `.qrc`，而是由 [HighResWebAssets.cpp](../core/web/HighResWebAssets.cpp) 实时从磁盘读取（响应头 `Cache-Control: no-store`，便于开发热刷新），按以下优先级解析：

1. 环境变量 `VCMI_HIGHRES_WEB_DIR`（若设置，则仅从该目录读取）；
2. 本地开发源码目录（编译期宏 `VCMI_HIGHRES_CORE_SOURCE_DIR` 存在时，直接读取仓库内 `web/gui` 与 `editors/*/web`）；
3. 部署目录 `<exe目录>/highres/web/`（由 [highresgen/runtime/CMakeLists.txt](../runtime/CMakeLists.txt) 的 `POST_BUILD` 与 `install()` 自动同步）。

---

## 3. 国际化（i18n）与术语规范

### 3.1 语言来源与实时同步

- **单一配置源**：中英文严格跟随 Qt GUI 的语言配置，通过 URL 参数 `?lang=chinese` / `?lang=english`（兼容 `zh-CN`、`zh`、`en`）传入。**Web 页面内不显示独立的语言切换按钮**，避免与 Qt 设置割裂。
- **主壳层词典**：位于 `highresgen/core/web/gui/locales/zh-CN.json` 与 `en.json`，由 [gui-app/src/lib/i18n.js](../core/web/gui-app/src/lib/i18n.js) 加载，并在 `window.VcmiHighresI18n` 上暴露全局桥接接口（`getLang()`、`setLang()`、`onChange()`、`t()`）。
- **子编辑器联动**：4 个子编辑器各自的 `src/lib/i18n.js`、[MappingPanel.js](../core/editors/def-pairing/src/shared/MappingPanel.js) 与 [contour-workbench.js](../core/web/contour-workbench.js) 在挂载时优先订阅 `window.VcmiHighresI18n`；独立打开时按 `?lang=` → `localStorage` → `navigator.language` 回退。

### 3.2 面向非计算机人员的中文术语规范

为降低美术/玩家等非计算机背景用户的理解成本，界面文案统一使用直观中文术语（避免直接暴露 `Resources`、`Mapping`、`物理目录结构` 等偏工程词汇）：

| 英文 / 代码概念 | 中文界面文案 | 说明 |
| --- | --- | --- |
| 页面标题 | `AI高清化工具-配置编辑器` | 浏览器标签页与窗口标题 |
| Resources Tab | `游戏素材` | 固定页签 1 |
| Mapping Tab | `配图替换` | 固定页签 2 |
| DEF Pairing Tab | `替换配对` | 动态页签（`def-pairing`） |
| Animation Mapping Tab | `动画对帧` | 动态页签（`animation-mapping`） |
| Category Tree | `分类目录` | 逻辑分类树视图 |
| Physical Tree | `文件结构` | 按归档/文件目录展示的物理结构视图 |
| Properties Panel | `属性` | 位于预览区下方，承载当前资源属性与 AI 配置 |

---

## 4. 主工作区（`/main/<source-id>/`）架构设计

### 4.1 整体架构图

```mermaid
flowchart TD
    Shell["App.vue (主壳层)"]
    Shell --> Header["AppHeader.vue (顶栏固定页签 + 动态页签 + 溢出菜单)"]
    Shell --> ArtWS["ArtworkWorkspace.vue (游戏素材 · 固定保活)"]
    Shell --> RepWS["ArtReplaceWorkspace.vue (配图替换 · 固定保活)"]
    Shell --> DynHost["DynamicEditorHost.vue (原生 Shadow DOM 宿主)"]
    Shell --> Common["NoticeBar / DialogHost / DirtyCloseModal / AnimationChangesModal"]

    ArtWS --> CatTree["CategoryTreePanel.vue (分类目录 / 文件结构)"]
    ArtWS --> ArtList["ArtworkListPanel.vue (素材列表)"]
    ArtWS --> RightCol["右侧预览与属性列"]
    RightCol --> ArtPrev["ArtworkPreviewPanel.vue (多模式预览 + 动画播放)"]
    RightCol --> PropPanel["PropertiesPanel.vue (属性面板 + AiConfigSection.vue)"]

    RepWS --> Schemes["ReplacementSchemesPanel.vue (替换方案 + 搜索)"]
    RepWS --> Frames["ReplacementFramesPanel.vue (配对列表 + 图集)"]
    RepWS --> RepPrev["ReplacementPreviewPanel.vue (对比/抠图/边缘预览)"]

    DynHost --> E1["DEF Pairing (ESM mount)"]
    DynHost --> E2["Animation Mapping (ESM mount)"]
    DynHost --> E3["Cutout Boundary (ESM mount)"]
    DynHost --> E4["Contour (IIFE + Canvas/SVG)"]
```

### 4.2 统一面板布局与交互规范

主工作区的两大视图（`游戏素材` 与 `配图替换`）共享 [StudioPanel.vue](../core/web/gui-app/src/components/common/StudioPanel.vue)、[SearchBox.vue](../core/web/gui-app/src/components/common/SearchBox.vue)、[PanelResizer.vue](../core/web/gui-app/src/components/common/PanelResizer.vue) 与 [ContextMenu.vue](../core/web/gui-app/src/components/common/ContextMenu.vue)，严格遵守以下 UI 规范：

1. **标题行纯净原则**：面板标题行（`.panel-header`）只放标题、视角切换或状态计数，**不堆放操作按钮**。
2. **搜索框 + 图标工具栏响应式排布**：
   - 操作按钮放在搜索区附近，所有按钮必须带 `@lucide/vue` 图标；
   - `分类目录`、`素材列表`、`替换方案` 的搜索框均设置了合理最小宽度（`min-width`）；
   - 当面板足够宽时，搜索框与按钮工具栏自然排在同一行；当面板拖拽变窄显示不下时，工具栏自动折行到搜索框下方，避免按钮挤压变形或出现横向滚动条。
3. **三栏可拖拽持久化**：三栏之间使用 `PanelResizer` 支持鼠标拖拽与键盘步进调整，列宽、排序/列权重、预览模式与帧间隔防抖持久化到 `localStorage`。
4. **高密度工具美学**：无嵌套卡片装饰；表头与标题吸顶，内容区独立滚动；主操作用主色、次操作弱化、删除用危险色；长路径统一省略号 + `title` 悬浮提示；无横向滚动条。

### 4.3 顶部导航与页签生命周期

- **固定页签**（位于左上角，不可关闭，切换时保活不重拉数据）：
  - `游戏素材`（`Alt+1`，默认页）
  - `配图替换`（`Alt+2`，对应 URL Hash `#mapping`）
- **动态参数页签**（位于分隔线右侧，按需启动）：
  - 按语义键去重复用：同一映射或同一资源再次触发入口时，直接激活已有标签并就地切帧（`navigate()`），不重复开启实例。
  - 关闭保护：存在未保存改动时弹出 [DirtyCloseModal.vue](../core/web/gui-app/src/components/shell/DirtyCloseModal.vue)（保存并关闭 / 放弃并关闭 / 取消）。
  - 关闭后优先回到来源父页或 MRU（最近访问）栈顶页；支持 `×`、中键关闭、`Alt+W`、右键菜单（关闭当前/其他/右侧/全部、重载）、溢出下拉列表及 `Alt+3`~`Alt+9`、`Alt+[` / `Alt+]` 快捷键。
  - 刷新页面（F5）后保持当前所在页面：固定页（`游戏素材` / `素材替换` / `后处理`）与动态标签页（URL Hash `#tab=<key>` + `sessionStorage` 会话标签状态）均自动恢复并保留当前编辑/浏览位置；其余未激活的动态标签仍保持懒挂载（点击时再挂载）。
  - 浏览器历史与回退导航：固定页与动态页签之间的切换均写入浏览器会话历史（`history.pushState`），支持浏览器后退/前进按钮、鼠标侧键（后退/前进）、`Alt+Left` / `Alt+Right` 及非输入/非弹窗场景下的 `Backspace` 键回到上一页；已关闭的动态页签与因关闭回退产生的重复记录会在历史回退/前进时自动跳过。

### 4.4 `游戏素材` 工作区（`ArtworkWorkspace`）

| 区域 | 组件 | 核心功能 |
| --- | --- | --- |
| 左栏 | [CategoryTreePanel.vue](../core/web/gui-app/src/components/artwork/CategoryTreePanel.vue) | 在`分类目录`（可编辑逻辑树，支持无限级 `name / dirs / files`）与`文件结构`（只读物理路径树）间切换；固定列`目录 / 高清方案 / 总文件数(已完成/总数)`；支持目录名搜索、全展/全缩、拖拽归类、目录级勾选与右键菜单（新建/重命名/删除/设置高清方案） |
| 中栏 | [ArtworkListPanel.vue](../core/web/gui-app/src/components/artwork/ArtworkListPanel.vue) | 仅展示当前选中目录直接包含的素材；支持关键字搜索与状态筛选；行选择（单击 / `Ctrl` / `Shift` / 方向键 / `Ctrl+A`）与生成复选框解耦；支持批量拖拽移动、批量删除已生成 HD 文件（删除后正确重置选中/生成可用状态）、右键菜单（配图生成、手工抠图、设置动画/静态类型、打开输出目录、复制路径） |
| 右上 | [ArtworkPreviewPanel.vue](../core/web/gui-app/src/components/artwork/ArtworkPreviewPanel.vue) | 单选时支持 `Original / Scaled / AI / Split / Side by side` 五种对比模式、缩放、双击独立放大、动画整段缓存本地 Canvas 播放/暂停与帧间隔调节；多选时自动切换为多图缩略图网格，双击任一缩略图切回单图预览 |
| 右下 | [PropertiesPanel.vue](../core/web/gui-app/src/components/artwork/PropertiesPanel.vue) + [AiConfigSection.vue](../core/web/gui-app/src/components/artwork/AiConfigSection.vue) | 展示当前素材的元数据、更新时间、资源类型与 AI 生成参数配置（与预览面板解耦为独立面板，避免遮挡图像区） |

### 4.5 `配图替换` 工作区（`ArtReplaceWorkspace`）

与 `游戏素材` 保持完全一致的三栏视觉语言与工具栏规范：

| 区域 | 组件 | 核心功能 |
| --- | --- | --- |
| 左栏 | [ReplacementSchemesPanel.vue](../core/web/gui-app/src/components/art-replace/ReplacementSchemesPanel.vue) | 展示当前 `<mod-id>/<config-name>` 下的替换方案列表；支持方案搜索框与图标工具栏（新增、重新载入、编辑进入 `DEF Pairing`、删除） |
| 中栏 | [ReplacementFramesPanel.vue](../core/web/gui-app/src/components/art-replace/ReplacementFramesPanel.vue) | 按 Target 帧序展示 Target / Source 配对缩略图、资源名、`group:frame` 与处理模式（Manual mask / Auto cutout / Aspect Fit）；复用整张缩略图图集（Blob URL 缓存）避免逐帧请求 |
| 右栏 | [ReplacementPreviewPanel.vue](../core/web/gui-app/src/components/art-replace/ReplacementPreviewPanel.vue) | 支持 `Side by side / Target / Source / Cutout / Edges` 模式及 HD 分屏对比；无人工 mask 时自动禁用 Cutout / Edges |

### 4.6 状态管理（Stores）分层

主工作区状态按领域拆分为 6 个响应式 Store（`gui-app/src/stores/`）：

- `studioStore.js`：数据源/配置元数据、生成任务状态与智能轮询、通知条消息；
- `shellTabsStore.js`：固定页与动态页签状态机、MRU 栈、快捷键、脏状态关闭确认；
- `artworkStore.js`：分类树、素材列表、多选/勾选、预览缓存与动画播放状态；
- `artReplaceStore.js`：替换方案、当前方案帧对、缩略图图集缓存、映射预览状态；
- `animationChangesStore.js`：动画类型批量修改审查弹窗状态；
- `dialogsStore.js`：通用输入/确认/新建映射弹窗队列。

---

## 5. 原生动态子编辑器架构（零 `iframe`）

4 个子编辑器既可独立通过 URL 访问，又可在 `/main/` 内由 [nativeEditors.js](../core/web/gui-app/src/lib/nativeEditors.js) 原生挂载到 `#dynamic-views-host` 下的 **Shadow DOM** 中（零 `iframe` 开销、样式严格隔离、关闭即卸载并释放 Canvas 与定时器）。

### 5.1 统一挂载契约

除 `contour` 外，`def-pairing`、`animation-mapping`、`cutout-boundary` 均采用统一的 ESM `mount(...)` 协议：

```js
// 动态导入 /<editor-route>/app.js 后调用
const handle = await editorModule.mount(shadowMountRoot, shellContext);
// handle 接口：
//   unmount(): void                       // 卸载 Vue 实例、清理监听与定时器
//   navigate(params): Promise<void>       // 复用已打开页签时就地切换映射/资源/帧
//   hasUnsavedChanges(): boolean          // 关闭保护检查
//   saveChanges(): Promise<boolean>       // 点击“保存并关闭”时执行保存
```

### 5.2 各子编辑器组件与职责

1. **DEF 配图/资源配对编辑器 (`def-pairing`)**
   - 入口：[editors/def-pairing/src/main.js](../core/editors/def-pairing/src/main.js)（`window.VcmiDefPairing`）
   - 组件树：`App.vue` → `PairingTable.vue`、`CandidatePanel.vue`、`ComparisonPreview.vue`、`ResourcePickerDialog.vue`、`ConfigJsonModal.vue`
   - 复用左侧列表组件 [MappingPanel.js](../core/editors/def-pairing/src/shared/MappingPanel.js)（同时服务 `contour`）
   - 支持直接从工具栏以动态页签联动打开 `contour`（手工抠图）与 `animation-mapping`（动画映射）。

2. **动画帧映射编辑器 (`animation-mapping`)**
   - 入口：[editors/animation-mapping/src/main.js](../core/editors/animation-mapping/src/main.js)（`window.VcmiAnimationMapping`）
   - 组件树：`App.vue` → `ReviewHeader.vue`、`CreatureSummaryBar.vue`、`MappingStripPanel.vue`、`CandidateGroupsPanel.vue`
   - 逻辑抽离：`lib/spriteCrop.js`（精灵裁剪/缩放计算）、`lib/genericPairing.js`（通用配对读写）、`lib/i18n.js`
   - 拖拽命中采用 `getRootNode().elementFromPoint(...)`，确保在 Shadow DOM 与独立页面下行为完全一致。

3. **抠图边界编辑器 (`cutout-boundary`)**
   - 入口：[editors/cutout-boundary/src/main.js](../core/editors/cutout-boundary/src/main.js)（`window.VcmiCutoutBoundary`）
   - 组件树：`App.vue` → `BoundaryToolPanel.vue`、`BoundaryCanvasPanel.vue`
   - 逻辑抽离：`lib/geometry.js`（多边形/框选几何运算）、`lib/i18n.js`。

4. **手工轮廓编辑器 (`contour`)**
   - 入口：[editors/contour/src/main.js](../core/editors/contour/src/main.js)（IIFE 导出 `window.VcmiContourEditor`）
   - 组件树：`App.vue` → `ContourEditPanel.vue`、`ContourDisplayPanel.vue`、`ContourAdjustmentPanel.vue`、`ContourCanvasWorkspace.vue`
   - 混合渲染架构：Vue 3.5 负责面板布局、图标与多语言，保留全部稳定 DOM ID 供底层 [contour-workbench.js](../core/web/contour-workbench.js) 驱动分层 Canvas（位图预览与实时笔迹）+ SVG 覆盖层（闭合轮廓路径与节点手柄，`pointer-events: none`）。
   - 边车文件规范：闭合轮廓在 PNG 遮罩同级保存紧凑整数坐标 SVG 边车文件（`M/l/h/v/z`），生成器以 PNG 为实际输入，加载时兼容旧版 JSON 边车。

---

## 6. 其他 Web 页面清单

| 页面 | 路径 | 当前形态 | 说明 |
| --- | --- | --- | --- |
| AI 画质评测对比工作台 | [highresgen/tools/quality_eval/ui/index.html](../tools/quality_eval/ui/index.html) | 原生 JS/CSS（无构建依赖） | 由 Python 评测框架直接拷贝进每份离线报告目录，支持双击打开或 `ui.server` 持久化人工审阅结果 |
| 本地工具导航页 | [highresgen/core/web/index.html](../core/web/index.html) | 纯静态 HTML | 根路径 `/` 的 5 入口卡片页 |
| 历史占位页 | [highresgen/core/web/gui-placeholder.html](../core/web/gui-placeholder.html) | 纯静态 HTML | 早期 `/main/` 迁移时的兜底占位页 |

---

## 7. 后端 API、配置布局与性能约束

### 7.1 核心 HTTP API 路由

**主工作区资源 API（`HighResGenerationWebApi.cpp`）**：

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

**配图替换 API（`DefPairingEditorServer`）**：

```text
GET  /mapping/def-pairing/api/mappings?mod=<mod-id>&config=<config-name>
POST /mapping/def-pairing/api/select-mapping?mod=<mod-id>&config=<config-name>
POST /mapping/def-pairing/api/create-mapping?mod=<mod-id>&config=<config-name>
POST /mapping/def-pairing/api/delete-mapping?mod=<mod-id>&config=<config-name>
GET  /mapping/def-pairing/api/thumbnail-atlas/{side}/{item}
GET  /mapping/def-pairing/api/frame/{side}/{item}/{frame}
GET  /mapping/def-pairing/api/cutout/{side}/{item}/{frame}
GET  /mapping/def-pairing/api/cutout-edge/{side}/{item}/{frame}
```

- **物理引用转义**：如 `DATA/H3SPRITE.LOD|TWCRPORT.DEF:0:2` 在 URL 路径段中将 `/`、`|`、`:` 替换为 `*`（如 `DATA*H3SPRITE.LOD*TWCRPORT.DEF*0_2`），后端统一解码。
- **版本修订号防脏缓存**：使用 `dataRevision`、`maskRevision`、`mappingLoadRevision` 与配对 Key 控制前端缓存失效。

### 7.2 配置目录与共享缓存

```text
config/aihd/<mod-id>/<config-name>/
├── category.json                  # 递归树结构 { name, dirs, files }（支持 animation 覆盖字段）
├── legacy-def-pairings.json
└── <mapping-name>/
    ├── MAPPING.JSON               # 支持 operations / trim / crop / fit / flipX
    └── mask/                      # 小写目录，存放 PNG 遮罩与 SVG 轮廓边车（兼容读取旧版 MASK/）
```

- **输出目录隔离**：内置资源输出至 `Mods/AIHD-<config-name>`；Mod 源输出至 `Mods/<源目录>-AIHD-<config-name>`。
- **共享超分缓存（`HighResUpscaleCache`）**：位于 `build/bin/<config>/out/highres-upscale-cache/<cache-key>/`（含 `source.png`、`native.png`、`aligned.png`、`manifest.json`），供预览、抠图服务与生成流水线共享复用。

### 7.3 性能约束与日志诊断

- **零冗余轮询**：`generation/status` 仅在任务运行期间轮询；`配图替换` 页签处于后台时不轮询数据。
- **动画与图集缓存**：动画整段预览一次拉取后在本地 Canvas 播放，切帧不重发请求；帧配对列表按内容版本复用整张缩略图图集 Blob URL，禁止每行单帧发图；前端缓存均设容量上限，选择保存做防抖。
- **HTTP 日志分离**：服务启动/停止、线程异常与 HTTP 5xx 进入 `logGlobal`（显示在 Qt `GUI Log`）；常规请求与 4xx 写入 `<user-logs>/AIHD_HttpAccess.csv`（固定列 `timestamp,client,protocol,method,target,status,bytes,duration_ms`），由 Qt 诊断区 `HTTP Access` 展示且刷新保持滚动位置。

---

## 8. 扩展与维护规范

1. **新增主工作区面板**：复用 `StudioPanel`、`SearchBox`、`PanelResizer`，标题行不放操作按钮，操作按钮统一配 `@lucide/vue` 图标并置于搜索栏同排/折行工具栏内。
2. **新增动态子编辑器**：
   - 建立独立 Vite 8 + Vue 3.5 工程，输出到 `editors/<name>/web/`；
   - 导出统一 `mount(mountTarget, shellContext)` 接口并支持 `unmount / navigate / hasUnsavedChanges / saveChanges`；
   - 在 `src/lib/i18n.js` 接入 `window.VcmiHighresI18n`，禁止硬编码中文文案；
   - 在 [HighResWebAssets.cpp](../core/web/HighResWebAssets.cpp)、[highresgen/runtime/CMakeLists.txt](../runtime/CMakeLists.txt) 与 [nativeEditors.js](../core/web/gui-app/src/lib/nativeEditors.js) 注册对应资源组与挂载适配器。
3. **验证清单**：
   - 修改前端后执行对应工程 `npm run build`，确保输出产物同步提交；
   - 检查无新增外部 CDN URL、无遗漏硬编码中文；
   - 修改 C++ 资产路由或 CMake 打包规则后，在 `D:\DEV\src\vcmi\build` 编译 `--target vcmihighresgen_gui` 验证 `build/bin/Debug/highres/web/` 同步正常。

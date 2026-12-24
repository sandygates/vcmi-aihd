# HTML 主页面与 Web 工作区设计

> 本文档已整合升级为统一设计文档，请阅读：
> **[`highresgen/docs/web-workspace.md`](../../docs/web-workspace.md)**

该文档完整记录了当前的最新架构与规范：
- 统一前端技术栈（Vite 8 + Vue 3.5 SFC + `@lucide/vue`、全离线零 CDN）；
- Qt 驱动的中英文国际化（`?lang=` + `window.VcmiHighresI18n`）与面向非计算机人员的中文术语规范；
- 主工作区（`AI高清化工具-配置编辑器`：`游戏素材`、`配图替换`、属性面板与统一工具栏布局规范）；
- 4 个原生 Shadow DOM 动态子编辑器（`def-pairing`、`animation-mapping`、`cutout-boundary`、`contour`）的统一 ESM 挂载契约；
- 后端 HTTP API、磁盘静态资源解析、共享超分缓存与访问日志规范。

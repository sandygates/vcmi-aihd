# 轮廓编辑器（Contour editor）

轮廓编辑器前端是一个 Vue 3 应用。原有的 Canvas 与轮廓引擎会在 Vue 应用挂载（mount）后运行，并使用 `App.vue` 提供的稳定元素 ID。

在构建 Qt 目标之前，请先将浏览器前端资源构建到 `web/` 目录：

```powershell
npm install
npm run build
```

生成的 `web/app.js` 会在构建与安装时复制到 `highres/web/contour/app.js`（本地开发时优先直接从源码目录 `editors/contour/web/app.js` 读取），并由 `/cutout/contour/app.js` 路径提供服务。

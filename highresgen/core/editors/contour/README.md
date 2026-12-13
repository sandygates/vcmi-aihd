# Contour editor

The contour editor UI is a Vue 3 application. Its existing canvas and contour
engine runs after the Vue app has mounted and uses the stable element IDs
provided by `App.vue`.

Build the browser asset into `web/` before building the Qt target:

```powershell
npm install
npm run build
```

The generated `web/app.js` is embedded in Qt resources by
`highresgen-resources.qrc` and served under `/cutout/contour/app.js`.

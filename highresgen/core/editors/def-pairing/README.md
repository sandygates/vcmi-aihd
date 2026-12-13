# DEF pairing editor

The editor is a Vue 3 application served by `DefPairingEditorServer`.

The generated browser assets in `web/` are committed and embedded into the Qt
resource file. Normal C++ builds and runtime execution do not use Node.js.

Node.js and npm are only needed when changing the Vue sources. Rebuild the
assets in `web/` before building the Qt target:

```powershell
npm install
npm run build
```

The Qt resource file embeds the generated files from `web/`, so the editor
runs offline and does not require a Node.js process at runtime.

The editor is mounted at `/mapping/def-pairing/` by the shared
`HighResWebServer`. Requests are marshalled to the Qt thread before they reach
this module; `QMutex` serializes access to its editor state.

## Mapping format

The editor stores each mapping set in
`config/mappings/<TARGET>_TO_<SOURCE>/MAPPING.JSON`.

- Physical paths and container entries use uppercase slash-separated names.
- `|` separates the physical file from the container entry.
- The last two colon-separated values are the DEF group and frame.
- `process` at the document level is the default. A mapping entry can override
  the complete process object.
- DEF masks live under
  `MASK/<physical path>/<DEF file>/<group>_<frame>.PNG`.

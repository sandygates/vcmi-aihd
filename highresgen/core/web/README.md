# High-resolution web tools

`HighResWebServer` serves every browser editor from one process on
`127.0.0.1:8777`. It dispatches requests by longest mount point and marshals
HTTP worker calls to the Qt main thread.

Current mount points:

- `/mapping/def-pairing/`
- `/mapping/animation/`
- `/cutout/boundary/`
- `/cutout/contour/`
- `/gui/`

`/api/system/status` reports the running server and mounted modules. Module
business code stays in its owning editor or web module; the server only handles
transport, routing, static assets, and common response types.

The contour editor reads the generated
`build/cprsmall-contour-snap-editor.html` file and rewrites its old `8775` API
URLs to same-origin paths. Its contour, mask, and selection APIs are handled by
`HighResContourEditorModule`; the editor no longer starts Python.

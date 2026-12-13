# High-resolution web tools

`HighResWebServer` serves every browser editor from one process on
`127.0.0.1:8777`. It dispatches requests by longest mount point and marshals
HTTP worker calls to the Qt main thread.

Current mount points:

- `/mapping/def-pairing/`
- `/mapping/animation/`
- `/cutout/boundary/`
- `/cutout/contour/`
- `/main/`

`/api/system/status` reports the running server and mounted modules. Module
business code stays in its owning editor or web module; the server only handles
transport, routing, static assets, and common response types.

The contour editor reads the generated
`build/cprsmall-contour-snap-editor.html` file and rewrites its old `8775` API
URLs to same-origin paths. Its contour, mask, and selection APIs are handled by
`HighResContourEditorModule`; the editor no longer starts Python.
The embedded hybrid source atlas is replaced with `api/source-atlas`. Mappings
with a physical archive path read that exact LOD, PAC, or ZIP entry through the
core resource reader. Other mappings resolve their source resource and frame
through the core resource loader. Mounted mod overrides and prepared HD Edition
source trees are not used. Contour editing therefore never uses Real-ESRGAN
output as its input image.

## Shared Real-ESRGAN cache

`HighResUpscaleCache` owns persistent upscale results for editor previews and
the generation pipeline. Entries are keyed by source pixels, model files,
scale, and cache format version, and are stored under:

```text
build/bin/<config>/out/highres-upscale-cache/<cache-key>/
```

Each entry contains `source.png`, `native.png`, the coordinate-aligned
`aligned.png`, and `manifest.json`. The contour API exposes paths through the
status/job responses and serves the native Real-ESRGAN output through
`api/highres-image`.
The cutout server and direct generation pipeline use the same cache before
invoking Real-ESRGAN, so previously generated frames are reused without a
second inference.

## Contour rendering

The contour editor uses a layered canvas for the bitmap previews and transient
pointer feedback, with an SVG overlay for stable contour paths and node handles.
Each closed contour is one SVG path using the same compact relative commands as
the sidecar; an SVG drop-shadow filter supplies the contrast halo. The SVG
overlay has `pointer-events: none`; the interaction canvas remains the single
input surface. Guide previews, the active stroke, and the eraser cursor stay on
the canvas because they change on every pointer event. SVG display coordinates
are rounded to two decimal places; contour sidecars are still quantized to
integer coordinates when saved.

## Mapping contour sidecars

Manual mapping contours use an SVG file next to the PNG mask. Each complete
closed contour is stored as one path with integer coordinates:

```svg
<svg xmlns="http://www.w3.org/2000/svg" viewBox="-1 -1 234 258">
  <path d="M10 10h90v90h-90z"/>
</svg>
```

The PNG remains the generator input. If any drawn contour is not closed, the
editor saves the rasterized PNG only and removes an obsolete SVG or legacy
JSON sidecar. Existing JSON sidecars are still accepted when loading. The
editor reads compact `M`, `l`, `h`, `v`, and `z` path commands.

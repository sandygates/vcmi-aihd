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

The main workspace is served at `/main/<source-id>/` (for example,
`/main/data/`). Main-page static assets use absolute `/main/...` paths, while
business endpoints use explicit method-and-path routes under
`/main/api/<source-id>/...`.

The main page information architecture, data flow, and extension boundaries
are documented in [`MAIN_PAGE_DESIGN.md`](MAIN_PAGE_DESIGN.md).

`/api/system/status` reports the running server and mounted modules. Module
business code stays in its owning editor or web module; the server only handles
transport, routing, static assets, and common response types.

## External static web assets

HTML, CSS, and JS files are served from disk through `HighResWebAssets` instead
of Qt `.qrc` resources (with `Cache-Control: no-store` by default so edits take
effect on page reload):

1. `VCMI_HIGHRES_WEB_DIR` environment variable override (strict when set);
2. Development source tree under `highresgen/core/` when present;
3. Deployed `<exe-dir>/highres/web/` populated by CMake build and install rules.

## HTTP logging

Server startup, shutdown, listener failures, request exceptions, and HTTP 5xx
responses are written through `logGlobal`, so they appear in the Qt GUI log
panel and the GUI log file.

Successful and client-error HTTP requests are not written to the GUI log. They
are appended to a dedicated CSV access log:

```text
<user-logs>/AIHD_HttpAccess.csv
```

The CSV has a fixed header and one row per request:

```csv
timestamp,client,protocol,method,target,status,bytes,duration_ms
```

`timestamp` is ISO 8601 with milliseconds, `bytes` is the serialized response
body size, and `duration_ms` is the server-side request duration. The Qt
diagnostic area exposes this file in the `HTTP Access` tab. Log and table views
preserve their current scroll position when refreshed.

High-resolution editor configuration is stored under
`config/aihd/<mod-id>/<config-name>/`. The direct subdirectory name is the
configuration name; `data` ships `Real-ESRGAN` and `SeedVR2`. Each
configuration owns a `category.json`, and each mapping below it contains
`MAPPING.JSON` and an optional lowercase `mask/` directory. Built-in resources
use `data` as the mod ID and generate into `Mods/AIHD-<config-name>`; mod
sources generate into `Mods/<source-directory>-AIHD-<config-name>`. Legacy
`config/mappings` and
`config/highres-resource-tree.json` files are compatibility fallbacks only.
`category.json` uses a recursive `name / dirs / files` root and does not impose
a directory depth limit.

Mapping entries use physical references such as
`DATA/H3SPRITE.LOD|TWCRPORT.DEF:0:2`. In URL path segments the same resource
descriptor replaces `/`, `|`, and `:` with `*`, for example
`DATA*H3SPRITE.LOD*TWCRPORT.DEF*0_2` or
`DATA*H3SPRITE.LOD*TWCRPORT.DEF*T8`.

Each mapping entry may override the inherited `process` object. Alongside
existing `operations`, the configured mapping loader supports `trim` (integer
alpha threshold), `crop` (`x`, `y`, `width`, `height` in source pixels), `fit`
(`ASPECT_FIT`, `STRETCH`, `COVER`), and `flipX`. Explicit `crop` overrides an
inherited `trim`. The HTML mapping preview applies the same transforms before
displaying the mapped source frame.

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

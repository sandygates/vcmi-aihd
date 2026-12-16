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
this module; `QMutex` serializes access to its editor state. The page and every
API request use `mod=<mod-id>` so mappings stay inside the selected mod.

Images use a separate `/api/images/` mount:

```text
/api/images/{mod-id}/{resource}?variant=original
```

The resource is a single URL-encoded path segment with a readable identity:

```text
DATA*H3SPRITE.LOD*TWCRPORT.DEF*0_1
```

The last `group_frame` component is omitted for standalone images. Mapping
names and numeric pairing IDs are not part of image URLs. Supported variants
are `original`, `preview`, `thumbnail`, `atlas`, `cutout`, `edge`, and `mask`.
`atlas` additionally accepts `tile` and `columns`; mask-based variants locate
the existing PNG mask by resource identity under the selected mod.

## Configuration layout

The configuration root is `config/aihd`. Built-in game resources use `data`
as the mod directory name. Each direct subdirectory under the mod directory is
one named configuration:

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

`category.json` stores the resource tree for that mod and configuration. Its root contains
`name`, recursive `dirs`, and `files`; every directory can contain both child
directories and files. Each mapping directory contains one `MAPPING.JSON` and
optional PNG masks and SVG contour sidecars under `mask`. `config/mappings` and
`config/highres-resource-tree.json` are read only as legacy fallbacks for
`data/Real-ESRGAN`. API requests carry both `mod` and `config` query parameters.

## Mapping format

- Physical paths and container entries use uppercase slash-separated names.
- `|` separates the physical file from the container entry.
- The last two colon-separated values are the DEF group and frame.
- `process` at the document level is the default. A mapping entry can override
  the complete process object.
- DEF masks live under
  `mask/<physical path>/<DEF file>/<group>_<frame>.PNG`. Existing `MASK/`
  values remain readable and are normalized to `mask/` when saved.

# High-Resolution Generator Manifest

## Status

This document defines manifest format version 1. The schema and example are
authoritative. `highres_realesrgan_core.exe` parses and validates the manifest
before creating output directories or starting generation.

Manifest JSON is an external adapter format. In-process callers should use the
typed `GenerationJob` API and `LocalGenerationService` described in
`../API.md`.

The GUI process client sends `GenerationJob` over a duplex named pipe and does
not write a manifest file. The manifest path remains the CLI and automation
interface.

The command is:

```powershell
highres_realesrgan_core.exe --manifest path/to/job.json
```

## Encoding

- File encoding: UTF-8 JSON.
- Paths: use `/` separators in JSON. Backslashes must be escaped when used.
- Relative paths are resolved from the directory containing the manifest file.
- The manifest does not depend on the executable working directory.

## Top-Level Structure

```json
{
  "$schema": "./manifest.schema.json",
  "manifestVersion": 1,
  "job": {},
  "requiredCapabilities": [],
  "categories": [],
  "mappings": [],
  "selection": {},
  "output": {},
  "generation": {},
  "execution": {}
}
```

Required:

- `manifestVersion`
- `categories`
- `output`
- `generation`

## Categories and Files

`categories` is an ordered array. Each category owns a set of input files,
selects one algorithm for the whole category, and may optionally be written as
one output archive.

```json
{
  "id": "castle-creature",
  "algorithm": "realesrgan",
  "pack": {
    "path": "mods/castle-creature/content.zip",
    "format": "zip",
    "deterministic": true
  },
  "outputDirectory": "town/creature",
  "files": []
}
```

Category fields:

- `id`: required stable category identifier.
- `algorithm`: optional algorithm for every file in the category. Omitted means
  the category inherits the generation pipeline. The current MVP implements
  `realesrgan` and `skip`; other recognized values require a later adapter.
- `pack`: optional output archive.
- `outputDirectory`: optional loose-output directory relative to the global output directory.
- `files`: required file entries.

When `pack` is absent, every file is written independently under `outputDirectory`.

When `pack` is present, generated entries are staged and committed as one archive. `pack.path` is relative to the global output directory. The ZIP writer owns per-entry compression policy. `deterministic` writes stable timestamps and entry ordering and defaults to `true`.

When `pack.path` has the form `mods/<category>/content.zip`, the archive is
written as a VCMI submod and the core also writes a sibling `mod.json`. The
parent `mod.json` omits `filesystem`; VCMI discovers and loads the submod
through its default `Content.zip` lookup. Generated files are staged under the
sibling `content` directory and removed after the archive is written. Other
archive paths remain explicit packs that the parent mod must mount through
`filesystem`.

The current ZIP writer uses method 8 (DEFLATE), a fixed timestamp, and stable
entry ordering. `pack.compression` is intentionally not part of the manifest.

Mapping targets with `target.category` write into that category's staging
root. A category that only receives mapping output may therefore use an empty
`files` array.

## File Entries

```json
{
  "id": "archer-image",
  "source": {
    "path": "DATA/H3ab_1.lod",
    "entry": "DATA/CREATURES/ARCHER.PCX"
  },
  "type": "image",
  "output": "DATA{scale}X/CREATURES/ARCHER.PNG",
  "scales": [2, 3, 4],
  "skip": false
}
```

Every file entry has a `source` object:

- `path`: a file, directory, LOD, or PAC path. Absolute paths are supported;
  relative paths are resolved against the manifest base directory.
- `entry`: optional path inside the source directory or archive.
- `originPath` and `originEntry`: optional source archive and entry names used
  for reporting.

When `entry` is absent, `path` is the image, animation, or directory to
scan. When `entry` is present, `path` is a directory or H3 LOD/PAC and
`entry` selects one file. Entry lookup in H3 archives ignores case and accepts
either `ARCHER.PCX` or `DATA/CREATURES/ARCHER.PCX` when unambiguous. Compressed
LOD entries are decompressed in memory. Archive entries are read directly into
memory; the core does not extract them to a staging directory.

The legacy `path` field and `archive` plus `entry` fields are accepted for
compatibility. New manifests and `ManifestCodec` use only `source`.

File fields:

- `id`: stable file identifier used by mappings.
- `source`: `path` plus optional `entry`.
- `mode`: `auto`, `file`, or `directory`. `auto` uses the filesystem type.
- `type`: `auto`, `image`, or `animation`.
- `recursive`: applies only to directory inputs. Default: `false`.
- `include`: glob patterns evaluated inside a directory input.
- `exclude`: glob patterns evaluated after includes.
- `output`: optional output file or output prefix.
- `scales`: optional per-entry scale override.
- `skip`: keep the file in the manifest but do not generate it.

The first matching duplicate source is processed. Later duplicate source paths are ignored.

An explicit `output` used for multiple scales must contain the `{scale}`
token. For images it is the output path relative to the category root. For
animations it is a resource-like base path such as `SPRITES/HERO.DEF`; the
generator writes `SPRITES{scale}X/HERO.JSON` and frame files.

## Mappings

Generic mappings reference globally unique category and file IDs:

```json
{
  "id": "hero-compose",
  "enabled": true,
  "mode": "compose",
  "scope": "frame",
  "sources": [
    {
      "role": "background",
      "category": "heroes",
      "file": "background"
    },
    {
      "role": "foreground",
      "category": "heroes",
      "file": "foreground",
      "groupIndex": 0,
      "frameIndex": 5
    }
  ],
  "target": {
    "resourceId": "SPRITES/HERO.DEF",
    "kind": "animation",
    "groupIndex": 1,
    "frameIndex": 0,
    "canvas": {
      "width": 128,
      "height": 128,
      "left": 4,
      "top": 8
    }
  },
  "scales": [2, 3, 4],
  "operations": [
    {
      "type": "cutout",
      "input": "foreground",
      "threshold": 20,
      "tolerance": 12
    },
    {
      "type": "composite",
      "input": "foreground",
      "guide": "background"
    }
  ],
  "metadata": {
    "purpose": "hero composition"
  }
}
```

`mode`:

- `replace`: use the selected source content for the target.
- `create`: create a new target frame.
- `compose`: combine multiple source layers.

`scope`:

- `resource`: process the complete image or animation.
- `frame`: process one target DEF `(groupIndex, frameIndex)`.

Sources use optional roles `base`, `background`, `foreground`, `mask`, or
`guide`. Roles must be unique. A source without an explicit group/frame uses
the corresponding target frame for animations.

`target.category` selects both the mapping algorithm category and the output
staging category. When that category has `pack`, mapped frames and animation
layouts are included in the category archive.

Supported operations:

- `crop`
- `resize`
- `fit` with `contain`, `cover`, or `stretch`
- `trim`
- `flip`
- `key` or `cutout`
- `contour`
- `mask`
- `composite`
- `canvas`

Operations run at source resolution before Real-ESRGAN or DiffBIR. The target
`canvas` is applied last. `composite` accepts `anchor` values `center`,
`bottom-center`, `top-center`, `center-left`, and `center-right`; explicit
`left` and `top` offsets are ignored when an anchor is set. `metadata` is preserved in
`generation-mappings.json` and does not affect generation.

`contour` applies manually reviewed polygon masks. It uses `sourceWidth` and
`sourceHeight` as the coordinate space, then scales the contours to the current
source image. Include contours are filled first and exclude contours clear
holes, so a typical edge mask is:

```json
{
  "type": "contour",
  "input": "foreground",
  "sourceWidth": 328,
  "sourceHeight": 372,
  "contours": [
    {
      "include": true,
      "points": [[70.6, 55.5], [260.9, 61.1], [220.0, 311.9]]
    },
    {
      "include": false,
      "points": [[162.4, 79.0], [200.9, 87.7], [175.1, 118.3]]
    }
  ]
}
```

A category with `algorithm: "skip"` is not generated directly, but its files
remain available as mapping sources. This keeps composition inputs out of the
output while still allowing mappings to reference them.

Legacy actions remain accepted:

- `replaceResource`
- `replaceFrame`

Legacy `createFrame`, `composeFrame`, and `processing.operations` remain
unsupported; use the generic format instead.

## Selection

Selection filters apply after input discovery:

```json
{
  "categories": ["CREATURES", "BUILDINGS", "INTERFACE"],
  "includeResources": ["DATA/**", "SPRITES/HEROES/**"],
  "excludeResources": ["DATA/**/PREVIEW*"]
}
```

Selection categories match category IDs. An empty category list means all
categories. Resource patterns use case-insensitive glob matching.

## Output

```json
{
  "directory": "generated-mod",
  "contentDirectory": "content",
  "format": "png",
  "resume": true,
  "overwrite": false,
  "workDirectory": "generated-mod/.work",
  "mod": {
    "id": "ai-hd",
    "name": "ai-hd",
    "description": "Generated high-resolution graphics.",
    "author": "VCMI",
    "version": "1.0",
    "contact": "https://vcmi.eu"
  }
}
```

`resume` skips complete outputs with the expected dimensions.

`overwrite` regenerates outputs even when complete.

For packed categories, `resume` reads the existing archive as a read-only
backing store and checks completed entries directly from it. New outputs are
written to the category content directory and merged with the unchanged archive
entries when the pack is committed. An unchanged category keeps its existing
archive. If any resource in a category fails, the archive is not replaced, so
previously generated content remains available.

`workDirectory` is only used for non-HotA pack staging. Archive inputs are read
directly in memory, and generated-image caches live in memory for the current
job. Intermediate images are not written to disk.

An explicit input `output` takes precedence over automatic path mapping.
Only PNG output is implemented in this MVP.

## Generation

```json
{
  "scales": [2, 3, 4],
  "pipeline": {
    "upscale": "realesrgan",
    "reconstruct": "none",
    "downscale": "area"
  },
  "realesrgan": {
    "modelDirectory": "",
    "model": "realesrgan-x4plus",
    "gpuDevice": 0
  },
  "quantization": {
    "mode": "source",
    "bits": 8
  },
  "denoise": {
    "enabled": true,
    "radius": 2,
    "spatialSigma": 1.8,
    "colorSigma": 18.0
  },
  "animations": {
    "enabled": true,
    "writeLayouts": true
  },
  "unsupportedPolicy": "reject"
}
```

Algorithms:

- `realesrgan` is implemented for `pipeline.upscale`.
- `none` skips inference and runs configured postprocessing and output scaling.
- Category `algorithm` accepts `realesrgan` and `skip`.
  Every file in the category uses the same algorithm.
- xBRZ is not a manifest algorithm because VCMI uses it as a built-in fallback.

Specialized mapping algorithms:

- `special.upscale-crop-fit`: upscale source artwork at X4, then crop/fit it to
  the native target canvas. Used by `SECSK82 -> SECSK32/SECSKILL` and
  `PSKILL -> PSKIL32/PSKIL42`.
- `special.foreground`: compose an X4 source through an existing guide
  silhouette. Used by `ILCK82 -> ILCK*` and `IMRL82 -> IMRL*`.
- `special.creature-small`: apply the precomputed BiRefNet silhouette atlas
  for `TWCRPORT -> CPRSMALL`. Builds without the atlas use the older guide
  cutout/rejection path.
- `special.spellint`: apply the `SPELLSCR` frame offset, background extraction,
  X4 inference, deterministic target scaling, and composition for `SPELLINT`.
- `special.flagport`: remove the source flag, compose the dwelling with the
  guide, run X4 inference, and restore the guide alpha mask.
- `special.hero-info-icons`: recompose the five primary-skill icon regions in
  `ADSTATHR` from six high-resolution `PSKILL` frames.
- `special.menu-keying`: key a `config/mainmenu.json` placement against the
  configured menu background before X4 inference.
- `special.crop-upscaled`: upscale a shared source at X4 and crop the target
  rectangle. Used for the shared `GAMSELBK -> MAINMENU` background.

Specialized mappings require the Qt-enabled runtime. The standalone non-Qt
build reports a clear error instead of silently falling back to generic
processing.

Real-ESRGAN generation always runs at X4. Smaller output scales are produced by the downscale stage and reuse the X4 cache.
The denoise stage is controlled by `generation.denoise`. When the field is
absent, existing manifests keep the legacy behavior: non-upscale paths run
denoise and Real-ESRGAN paths skip it. The GUI reads `processing.json` from the
selected configuration directory. `Real-ESRGAN` enables source-depth
quantization and bilateral denoise; SeedVR2 configurations leave this file
absent and always use full 8-bit output without denoising.
Known H3 terrain tile DEFs use a terrain-specific Real-ESRGAN path. Each frame
is mirror-padded before inference, cropped back at X4, and anchored to the
source low-frequency color to prevent seams and per-frame color drift. Source
alpha is preserved for rivers, roads, and deltas.

Quantization modes:

- `source`: derive bits from the source. H3 PCX uses 5, 6, or 7; DEF uses 5; ordinary images use 8.
- `fixed`: use `bits` for every image.
- `none`: no channel quantization.

Unsupported policies:

- `reject`: fail validation if the selected implementation cannot honor a setting.
- `warn`: ignore unsupported settings and continue.
- `ignore`: silently ignore unsupported settings.

`reject` is the default.

`warn` reports unsupported fields and continues with the MVP behavior. `ignore`
does the same without printing a warning.

## Execution

```json
{
  "cacheMode": "reuse",
  "continueOnError": true,
  "cancelFile": "generated-mod/.cancel"
}
```

The MVP executes manifest jobs serially.

`cacheMode`:

- `reuse`: keep generated images in the current job's memory cache
- `refresh`: start with an empty memory cache
- `disabled`: do not cache generated images

The named-pipe worker sends text logs as `log` events. The standalone
`--progress-json` mode writes progress events as JSON lines.
The `PIPELINE utilization` log reports each stage independently. For a stage,
`span` is the time from its first observed task start through its last observed
task completion, and the percentage is `busy time / span`. A value below 100%
means the stage was waiting on input, downstream work, or scheduling. The
`PERF` summary's GPU wall-time fields are derived from pipeline stage timings;
live CPU, RAM, and GPU utilization are sampled by the Qt GUI.

## Required Capabilities

Capabilities let a runner reject a manifest before doing work:

```json
[
  "realesrgan",
  "pcx",
  "def",
  "alphaMask",
  "quantization",
  "png",
  "zip",
  "lod"
]
```

Capability names are extensible strings. An unknown required capability causes validation failure.

The current runner recognizes `realesrgan`, `pcx`, `def`, `alphaMask`,
`quantization`, `png`, `zip`, and `lod`.

## Validation Rules

1. `manifestVersion` must be `1`.
2. At least one category and one file entry are required.
3. At least one output scale is required.
4. Scales are limited to 2, 3, 4 and must be unique.
5. Every path must resolve unambiguously from the manifest directory.
6. Directory `include` and `exclude` patterns must be valid globs.
7. Explicit output paths must remain inside the output mod directory.
8. Duplicate output paths are an error unless they resolve to identical source and algorithm selections.
9. Category IDs and file IDs must be unique across the entire manifest.
10. Every mapping must reference an existing category and file.
11. Pack paths must remain inside the global output directory.
12. Unsupported schema fields are rejected.
13. Unknown algorithms, devices, policies, and capabilities are rejected.
14. An input contains a `source.path`, optionally with `source.entry`.
15. Compressed LOD entries are decompressed by the current reader.

## Files

- `manifest.schema.json`: machine-readable JSON Schema.
- `realesrgan-full.example.json`: complete Real-ESRGAN example.

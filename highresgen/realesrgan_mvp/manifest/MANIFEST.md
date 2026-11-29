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
  "groups": [],
  "mappings": [],
  "selection": {},
  "output": {},
  "generation": {},
  "execution": {},
  "reporting": {}
}
```

Required:

- `manifestVersion`
- `groups`
- `output`
- `generation`

## Groups and Files

`groups` is an ordered array. Each group owns a set of input files and may optionally be written as one output archive.

```json
{
  "id": "castle-creature",
  "pack": {
    "path": "town/creature/content.zip",
    "format": "zip",
    "deterministic": true
  },
  "outputDirectory": "town/creature",
  "files": []
}
```

Group fields:

- `id`: required stable group identifier.
- `pack`: optional output archive.
- `outputDirectory`: optional loose-output directory relative to the global output directory.
- `files`: required file entries.

When `pack` is absent, every file is written independently under `outputDirectory`.

When `pack` is present, generated entries are staged and committed as one archive. `pack.path` is relative to the global output directory. The ZIP writer owns per-entry compression policy. `deterministic` writes stable timestamps and entry ordering and defaults to `true`.

The current ZIP writer uses method 8 (DEFLATE), a fixed timestamp, and stable
entry ordering. `pack.compression` is intentionally not part of the manifest.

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
  "category": "CREATURES",
  "algorithm": "realesrgan",
  "scales": [2, 3, 4],
  "skip": false
}
```

Every file entry has a `source` object:

- `path`: a file, directory, LOD, or PAC path.
- `entry`: optional path inside the source directory or archive.

When `entry` is absent, `path` is the image, animation, or directory to
scan. When `entry` is present, `path` is a directory or H3 LOD/PAC and
`entry` selects one file. Entry lookup in H3 archives ignores case and accepts
either `ARCHER.PCX` or `DATA/CREATURES/ARCHER.PCX` when unambiguous. Compressed
LOD entries are currently rejected.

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
- `category`: optional category identifier.
- `algorithm`: optional per-entry algorithm override.
- `scales`: optional per-entry scale override.
- `skip`: keep the file in the manifest but do not generate it.

The first matching duplicate source is processed. Later duplicate source paths are ignored.

An explicit `output` used for multiple scales must contain the `{scale}`
token. For images it is the output path relative to the group root. For
animations it is a resource-like base path such as `SPRITES/HERO.DEF`; the
generator writes `SPRITES{scale}X/HERO.JSON` and frame files.

## Mappings

Mappings reference globally unique group and file IDs.

```json
{
  "action": "replaceFrame",
  "source": {
    "group": "hero-source",
    "file": "hero-animation",
    "groupIndex": 0,
    "frameIndex": 5
  },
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
  "processing": {
    "algorithm": "realesrgan",
    "operations": [
      {
        "type": "crop",
        "x": 0,
        "y": 0,
        "width": 64,
        "height": 64
      }
    ],
    "metadata": {}
  }
}
```

Actions:

- `replaceResource`
- `replaceFrame`
- `createFrame`
- `composeFrame`
- `alias`

DEF frame coordinates use separate `groupIndex` and `frameIndex` fields. A single flattened integer is not sufficient for multi-group DEF atlases.

The MVP executes `replaceResource`, `replaceFrame`, and `alias`.
`replaceResource` derives the HD output resource path from `target.resourceId`.
`replaceFrame` writes the selected DEF frame to the resource path derived from
`target.resourceId` and records that path in the generated animation layout.
`alias` is preserved in `generation-mappings.json`. `createFrame`,
`composeFrame`, and non-empty `processing.operations` are rejected by default
and can be downgraded with `unsupportedPolicy`.

## Selection

Selection filters apply after input discovery:

```json
{
  "categories": ["CREATURES", "BUILDINGS", "INTERFACE"],
  "includeResources": ["DATA/**", "SPRITES/HEROES/**"],
  "excludeResources": ["DATA/**/PREVIEW*"]
}
```

An empty category list means all categories. Resource patterns use case-insensitive glob matching.

## Output

```json
{
  "directory": "generated-mod",
  "contentDirectory": "content",
  "format": "png",
  "resume": true,
  "overwrite": false,
  "cacheDirectory": "generated-mod/.cache",
  "workDirectory": "generated-mod/.work",
  "mod": {
    "id": "vcmi.hd.realesrgan",
    "name": "HD Graphics (Real-ESRGAN)",
    "description": "Generated high-resolution graphics.",
    "author": "VCMI",
    "version": "1.0",
    "contact": "https://vcmi.eu"
  }
}
```

`resume` skips complete outputs with the expected dimensions.

`overwrite` regenerates outputs even when complete.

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
    "executable": "",
    "modelDirectory": "",
    "model": "realesrgan-x4plus",
    "gpuDevice": 0,
    "tileSize": 0,
    "tta": false
  },
  "quantization": {
    "mode": "source",
    "bits": 8
  },
  "animations": {
    "enabled": true,
    "writeLayouts": true
  },
  "unsupportedPolicy": "reject"
}
```

Algorithms:

- `realesrgan` is the only implemented `pipeline.upscale`.
- `none` is accepted by the format for a future direct reconstruct pipeline.
- `reconstruct` is currently `none`. `diffbir` and `diffbir-stable` are
  recognized by the schema but rejected by default at runtime.
- Per-file `algorithm` accepts `realesrgan`, `skip`, or an omitted value in
  this MVP.

Real-ESRGAN generation always runs at X4. Smaller output scales are produced by the downscale stage and reuse the X4 cache.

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
  "multithreaded": false,
  "maxInferenceWorkers": 1,
  "maxCpuWorkers": 1,
  "batching": {
    "maxItems": 4,
    "maxWaitMs": 2000,
    "maxConcurrentGroups": 2,
    "maxPendingItems": 32
  },
  "cacheMode": "reuse",
  "continueOnError": true,
  "cancelFile": "generated-mod/.cancel"
}
```

The MVP executes manifest jobs serially. Batching and worker settings are
accepted for forward compatibility but do not create additional workers.

`cacheMode`:

- `reuse`
- `refresh`
- `disabled`

## Reporting

```json
{
  "textLog": "generated-mod/generation.log",
  "timingCsv": "generated-mod/timing.csv",
  "progress": "jsonl"
}
```

Progress modes:

- `text`
- `jsonl`
- `none`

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
2. At least one group and one file entry are required.
3. At least one output scale is required.
4. Scales are limited to 2, 3, 4 and must be unique.
5. Every path must resolve unambiguously from the manifest directory.
6. Directory `include` and `exclude` patterns must be valid globs.
7. Explicit output paths must remain inside the output mod directory.
8. Duplicate output paths are an error unless they resolve to identical source and algorithm selections.
9. Group IDs and file IDs must be unique across the entire manifest.
10. Every mapping must reference an existing group and file.
11. Pack paths must remain inside the global output directory.
12. Unsupported schema fields are rejected.
13. Unknown algorithms, devices, policies, and capabilities are rejected.
14. An input contains a `source.path`, optionally with `source.entry`.
15. Compressed LOD entries are rejected by the current reader.

## Files

- `manifest.schema.json`: machine-readable JSON Schema.
- `realesrgan-full.example.json`: complete Real-ESRGAN example.

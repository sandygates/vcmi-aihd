# Bundled Real-ESRGAN

The standalone Windows generator runs Real-ESRGAN directly through the bundled
ncnn/Vulkan runtime. Model files are loaded once per generation run; no external
upscaler process is started for normal generation.

- Upstream: https://github.com/xinntao/Real-ESRGAN
- Release: `v0.2.5.0`
- Archive: `realesrgan-ncnn-vulkan-20220424-windows.zip`
- SHA-256: `ABC02804E17982A3BE33675E4D471E91EA374E65B70167ABC09E31ACB412802D`

CMake verifies the archive checksum, extracts only the model files into the
build directory, and copies them to:

`<Generator directory>/highres/realesrgan/models`

The installed layout includes the models plus Real-ESRGAN, ncnn, and
realsr-ncnn-vulkan license files. No external Real-ESRGAN executable is used
or distributed.

The generator can produce x2, x3, and x4 assets, with x2 selected by default.
For each source resource it reads and decodes the source once, prepares the
alpha mask, runs `realesrgan-x4plus` once in memory, derives x3 and x2 from that
X4 image, encodes the selected outputs, and commits each file atomically. The
X4 image passes through an edge-aware bilateral denoise filter before x3 and x2
are derived. The filter reduces noise introduced by Real-ESRGAN while preserving
strong color and alpha boundaries; generated output therefore changes when the
generation format version changes.
The alpha mask is resampled with xBRZ so generated sprite silhouettes keep
sharp pixel-art edges with antialiased curves at every selected output scale.
Duplicate content within the current run can reuse the X4 image from a bounded
memory cache. Existing output files are reused after size validation. Missing
or incorrectly sized files are overwritten individually; the content directory
is not cleared wholesale.

The skill atlases `SECSK32` and `SECSKILL` are generated from `SECSK82`, and
the specialty atlas `UN32` is generated from `UN44`. The target atlas is read
only for frame layout and fallback; image content comes from the larger source.
Generated animation layouts retain the original DEF frame reference so an
available Heroes III HD Edition frame takes precedence; generated frames only
fill the frames without an HD Edition counterpart.
`SPELLINT` uses the central spell artwork from `SPELLSCR`. Target frame `n+1`
uses source frame `n`; the static scroll is excluded with a median background
  template and the artwork is blended into the target spell tile. Only
  `SPELLSCR` supplies spell artwork. Its scroll texture is replaced with a flat
  color and the result is upscaled with Real-ESRGAN. The artwork is cut out with
  its native-resolution foreground mask and placed over a deterministically
  scaled native `SPELLINT` background. `SPELLINT` itself is not sent through
  inference. Frames without a matching scroll image use a deterministic
  `SPELLINT` fallback.
A `SECSK82` frame is 82x93. It is upscaled first, then cropped to the target
aspect ratio and resized to 44x44 or 32x32. The vertical excess is removed
centered, so both targets preserve the source width. `SECSK82` is authoritative
for image content. Native 32px and 44px composition differences are ignored;
their atlases are read only for frame layout and decode fallback.

The primary skill atlases `PSKIL32` and `PSKIL42` use `PSKILL` for most image
content. `PSKIL32` keeps the native experience and spell-point frames because
their badge and value-area composition differs from `PSKILL`; the remaining
frames still derive from the larger atlas. `PSKIL42` uses frame 3 for spell
points and frame 5 for knowledge, opposite to `PSKILL`, so those source frames
are swapped during generation. `ADSTATHR` uses frames 0, 1, 2, 3, and 5 from
`PSKILL` for its primary-skill and spell-point icons. Frame 4 is the experience
banner and is not used. Each source-to-target transform is fitted from the
foreground masks, with independent width, height, and center checks against the
native icon bounds. The final icon silhouette comes from the PSKILL matte.
After Real-ESRGAN, the original icon pixels are replaced with locally sampled
background, then ADSTATHR is
recomposited from the generated `SPRITES{scale}X/PSKILL` frames when available,
falling back to `SPRITES2X`. This avoids downscaling the icons to native size
and then upscaling the whole panel again. The resource atlases
`RESOURCE` and `SMALRES` use the first seven frames of the opaque `RESOUR82`
atlas. The transparent
exterior of the corresponding small target frame is mapped onto the large
frame to estimate its background colors. Background removal then expands from
the large frame border until it reaches the icon edge. The foreground mask is
closed, expanded by one pixel and smoothed before the alpha edge is applied, so
the boundary stays outside the icon and avoids a jagged contour. Regions that
become enclosed while smoothing are restored to foreground, so only background
connected to the large frame border is removed. The cutout is upscaled, cropped
and resized to the target frame dimensions. The alpha mask is upscaled, cropped
and resized through the same transform as the image, so independent mask
stretching cannot shrink or shift the visible icon. The final cutout boundary is
compared with the small target's transparent boundary. Scale and translation
are fitted first so the two boundaries share the best overlap. Alignment ignores
foreground that touches the image border, so upscaler frame artifacts cannot
pull the fitted guide onto the border. Guide segments that remain too far from
the cutout are discarded before measuring the remaining boundary. The aligned
guide silhouette is smoothed, slightly expanded and used as an outer limit,
which removes frame-connected artifacts and unreasonable boundary spikes while
preserving enclosed foreground regions. Alignment scores below `0.65` are
rejected. Frames whose boundary deviation exceeds one quarter of the smaller
source dimension fall back to the small target. The eighth `RESOUR82` frame has
no base-game target and is ignored. The reusable foreground composer takes a
rule containing a source resource, target resources, keying parameters, and a
foreground margin. It keys the source border palette, reconstructs each
target's own background colors, and preserves the complete foreground within
the target using uniform contain scaling. The current in-code rule uses
`ILCK82` as the source for `ILCK22`, `ILCK30`, `ILCK42`, `ILCKB`, and `ILCKS`.
ILCK uses a dedicated projection cutout. A brightness pre-segmentation is
limited by the manually reviewed boundary, refined by GrabCut, and cleaned
before three normalized elliptical regions estimate the projected shadow. The
foreground and projected alpha are combined, and RGB values are cleared where
alpha is zero. The projected alpha follows the output scale and frame layout as
the source image.
Morale icons keep their native source because their larger and smaller images
use different compositions. Foreground source frames are upscaled before
composition. Their masks are estimated from a downscaled copy to keep keying
stable, while the composed foreground keeps the upscaled source detail. These
frames are emitted directly at X4 and bypass the normal second upscale and
denoise pass. Nearby mask components are closed into one object before the
mask is upscaled, and the upscaled mask is expanded before feathering so the
outer silhouette is not cut away. Small enclosed holes are filled to preserve
details such as eye sockets, while larger openings such as the horseshoe center
remain transparent. A foreground/background color model refines the
high-resolution boundary. It grows the coarse mask through connected
foreground-colored pixels within a limited radius, recovering thin rims that
the low-resolution mask cannot resolve without joining disconnected background.
Nearby pixels are also compared with the closest background color. Strongly
different or saturated connected regions are retained, which recovers dark
foreground details that a global border palette cannot distinguish from the
backdrop. Only solid mask pixels seed this recovery, so antialiased fringes
cannot pull neighboring background highlights into the foreground.
`IMRL30`, `IMRL42`, and `IMRLB` instead use transparent cutouts from `IMRL82`.
The source background is fitted from the image border, the largest closed outer
contour is retained, and enclosed holes are filled. Frames 1 and 2 also remove
the exterior-connected background above each wing. The cutout fills the target
width; its vertical scale is limited to the horizontal scale so it may be
squashed but is never stretched.

Creature icons in `CPRSMALL` can use `TWCRPORT` for image content, but not every
same-index pair shows the same artwork. The high-resolution frame is first
aligned to the small icon by translation using luminance and edge correlation.
Frames with insufficient correspondence fall back to `CPRSMALL`. For each
faction, known background pixels are reconstructed from the colors outside the
small-icon outlines across the `TWCRPORT` frames. Missing background colors are
filled from nearby known samples. The projected small-icon alpha is a soft prior:
background is removed from the image exterior by combining its RGB distance to
the completed background with high-resolution edge strength. The low-resolution
alpha protects ambiguous high-edge foreground without forcing the final
silhouette to its pixels. Flooding starts at the image border and stops at the
exterior foreground boundary. Transparent regions enclosed by that boundary are
restored as foreground, so the complete closed-contour interior and painted
border remain opaque. The final exterior contour is smoothed as a closed curve
and antialiased with supersampling.

Creature specialty icons in `UN32` and `UN44` use explicit per-frame mappings
from `config/highres-un-specialty-frame-mappings.json`. Each mapped frame
replaces the original icon with a battle animation frame composed over
`TWCRPORT` frame `0`; battle group `2`, source frame `0` is currently used for
all 45 mapped icons. The composed source fills the icon square before
Real-ESRGAN processing. Unmapped frames keep the existing fallback.

FlagPort frames for the common creature generators use the corresponding
adventure-map dwelling animation as their image source. The mapping comes from
`Data/Objects.txt`: generator subtype numbers are the target frame indices.
Built-in frames 7, 13, 16 and 72 use `AVG2ELA`, `AVG2ELE`, `AVG2ELF` and
`AVGWATR0`; frames 14 and 40, and 19 and 39, use each other's source
animations.
Each larger dwelling sprite is aligned to the 50x50 FlagPort guide, then written
with the target frame layout. Missing or rejected source frames fall back to the
original FlagPort image. Player-colored flag fills and their outline are removed
from the dwelling source with a two-pixel boundary, as are semi-transparent
source shadows. The mask builder searches for the recorded 14x7 A/B black
boundary templates and the 20x2 pole template, then falls back to the largest
red flag component. It keeps the fixed 20-row pole length, pole end caps, and
small leftovers connected to the pole. After the nominal pole length, the same
two-pixel stripe is extended only while its color remains distinct from the
neighbors and the aligned guide is transparent at that position. The sprite is scaled uniformly
into the guide's main alpha bounds on a native source-resolution canvas. The
nearest-neighbor guide is the base layer, and the cleaned high-resolution sprite
covers it where opaque.
The aligned guide fills the removed flag and pole pixels at source resolution
before composition, so transparent holes reveal low-resolution building detail
instead of remaining empty. Low-resolution guide pixels mapped to the removal mask are
cleared only where the high-resolution layer is transparent. This removes flag
fragments outside the high-resolution silhouette without eroding the covered
building. Both guide and source resizing use premultiplied Alpha bilinear
interpolation with the same pixel-center mapping as the reference implementation.
The scaled source keeps its edge alpha instead of forcing
partial edge pixels opaque, which would produce a bright one-pixel outline. The
guide's alignment bounds come from its original alpha bounds rather than from the
smoothly scaled image, because interpolation fringes would otherwise enlarge the
target. When a small number of removed pixels fall outside the guide's opaque
pixels, their color is filled from the nearest guide pixel inside the same
removal region. If that fill differs strongly from nearby source pixels, its
channels are scaled toward the surrounding color. Large uncovered regions are
left unfilled instead of spreading one edge color across the hole. Guide alignment searches uniform scales around
the alpha-bound ratio and uses the translation with the highest silhouette IoU.
The native-resolution composition is the Real-ESRGAN input. Its X4 result is
downscaled afterward to four times the guide size. The final alpha channel is
built directly from the nearest-neighbor guide outline, so inference and
resampling cannot move or erode the original silhouette.
The FlagPort implementation is shared by generation and
`test/highres/FlagPortComposerTest.cpp`. Six committed fixtures always run, and
setting `FLAGPORT_FULL_FIXTURES` enables the full 88-frame mask and guide
silhouette regression.

### Optional portrait face restoration

Large hero portraits can optionally pass through GFPGAN after Real-ESRGAN.
The portrait is detected with the bundled `libfacedetection` model, aligned to
the GFPGAN input layout, restored by an ONNX Runtime model, and blended back with
a feathered mask. Small portraits and other image categories are not changed.
The option is disabled by default and remains disabled when no model is
installed. The vendored detector source is `libfacedetection` commit
`acf7b254121927e7dced30e233a2e03119f28ea2` under BSD-3-Clause.

Place a model at `highres/gfpgan/models/GFPGANv1.4.onnx`, or set one of:

```text
-DGFPGAN_MODEL_PATH=<path-to-model.onnx>
-DVCMI_DOWNLOAD_GFPGAN_MODEL=ON
```

The download option uses the pinned `GFPGANv1.4.onnx` release artifact and
verifies its SHA-256 checksum. The model is not stored in the source checkout.
At runtime, `VCMI_HD_FACE_RESTORATION_MODEL` can override the installed model
path. Windows packages use the official DirectML ONNX Runtime 1.18.1 build by default,
including `onnxruntime.dll` and `DirectML.dll`. This supports DX12 GPUs from
NVIDIA, AMD, and Intel without CUDA or cuDNN. The generation dialog exposes
`Auto`, `GPU`, and `CPU`. `Auto` prefers DirectML and falls back to the CPU
provider if DirectML cannot initialize. `GPU` requires DirectML, while `CPU`
always uses the CPU provider. When the dialog uses `Auto`,
`VCMI_FACE_RESTORATION_DEVICE=cpu` can force CPU and `gpu`, `dml`, or `directml`
can force DirectML.
`-DVCMI_USE_ONNXRUNTIME_DIRECTML=OFF` selects the existing CPU ONNX Runtime.
Offline builds can set `VCMI_ONNXRUNTIME_DIRECTML_ROOT` to a normalized directory
containing `include/`, `lib/onnxruntime.lib`, `bin/onnxruntime.dll`, and
`bin/DirectML.dll`, or disable the default NuGet download with
`-DVCMI_FETCH_ONNXRUNTIME_DIRECTML=OFF`.

The launcher uses GFPGAN only. Check the model and training-data licenses before
redistributing a converted model.

Real-ESRGAN resources pass through the generation pipeline, so CPU preparation
and output work can overlap with inference. Component timings are recorded
separately. Generated files are committed atomically, so interruption preserves
the files that already finished.

Resource estimates use the current session's `generation-<timestamp>.csv`. For
each scale and output path, the latest output size and the latest non-zero
timing sample are retained. A resource is an exact sample only after rows exist
for every selected output scale. Exact samples use their recorded output bytes
and duration directly.

For partial samples, per-pixel size and timing coefficients are loaded from
`config/estimation-model-<algorithm>.json`. The launcher checks the `config`
directory next to the executable first and then the VCMI data directories.
`config/estimation-model-realesrgan.json` is checked into the repository; CSV
data is used as a fallback when no external model exists. After the resource
browser is ready, the launcher loads Real-ESRGAN once, performs one warm-up and
ten measured GPU inferences, ten temporary-file read/write passes, and ten CPU
PNG encode/decode/resize passes. Each timing result uses the median of its ten
samples. The loaded model is reused when generation starts. The current session
log records total benchmark time together with speed ratios and sample counts.

Displayed CPU, GPU, and I/O values are speed ratios calculated as reference
time divided by actual time. A value above `1.0` means faster than the estimate;
a value below `1.0` means slower. The generator keeps the inverse time
multipliers internally for workload and ETA calculation.

The external model uses shared source-read, decode, and X4 inference
coefficients within each source-pixel bucket. Output bytes, scale masking, PNG
encoding, and file commit coefficients are stored separately for X2, X3, and
X4. Version 1 models remain readable and apply their scalar coefficients to all
three scales.
Version 4 resource profiles also store the observed X4 backend time for each
profiled resource. Estimated wall time uses the GPU work and the parallel
CPU/I/O pipeline as a critical path instead of adding all three stage totals.
The current model also splits source-read, decode, output-size, encoding, and
commit rates into four compressed-source-density buckets. Static images use
`source_bytes / source_pixels`; animations use
`source_bytes / (source_pixels * frame_count)`. The model stores source
dimensions, animation frame counts, and source sizes for every resource in the
reference generation. Estimates use those profiles before attempting to load
resource contents, which keeps selection estimates responsive and applies the
selected output scales even before the current session CSV has any rows.

Before generation, each selected resource is converted into separate CPU, GPU,
and I/O workloads in microseconds. Static images subtract their complete
workload when finished. Animation workloads are divided across frames, with the
decode and layout remainder subtracted when the animation completes. Actual
component timings from finished work items are accumulated per output item.
Every 100 completed output items, the three correction factors are updated from
the latest window of at most 300 measured samples. The update uses an
exponentially weighted blend so a temporary fast or slow resource batch cannot
replace the correction factor outright. The remaining corrected workload is
normalized to the startup duration, drives weighted progress, and is blended
with the measured weighted-progress rate as execution continues.
The displayed task count includes one task per static image, animation decode,
animation frame, and selected-scale animation layout JSON.

Direct generation uses one session-wide three-stage task pipeline: preprocessing,
Real-ESRGAN inference, and postprocessing. The resource producer continuously
fills the pipeline until every selected resource and animation frame has been
submitted; there is no per-batch barrier. Preprocessing prepares decoded sources
into backend input, alpha masks, and deduplication keys. The inference stage pins
tasks to independent Real-ESRGAN instances so each ncnn/Vulkan network
serializes its own inference. Preprocessing, face restoration, denoise, scale
derivation, PNG encoding, and file commit share one CPU task executor.
Postprocessing submits selected-scale child tasks to the same executor.
Session-wide memory reservations bound the complete source, prepared, mask, and
X4 working set; the task-count queue limits remain a secondary scheduling guard.

Postprocessing first creates one shared X4 base image. A resource then submits
one child task for each selected output scale to the shared CPU executor. The
child tasks share the base image and alpha mask as read-only data and apply
their own resize and encode work. A resource-level counter is decremented as
each scale finishes; when it reaches zero, the X4, X3, and X2 CSV rows are
written together in descending scale order.

X4 inference is deduplicated in two layers. An in-flight hash registry makes
later tasks wait for the first inference of the same content and then continue
to their own postprocessing and output. If the X4 inference fails, the owner
retries once while waiters remain blocked, then the final result is published
to every waiter. A 10 GiB LRU cache serves later
sequential repeats. `non-cacheable-content-hashes.json` lists hashes that
appeared only once in the reference full generation; those hashes skip the
completed-result cache while still participating in in-flight deduplication.
Regenerate this list by treating each static image or animation frame as one
task, ignoring its X4/X3/X2 output rows, and retaining hashes with one task.

The multithreading checkbox enables up to four shared CPU workers with two
independent Real-ESRGAN instances; without it generation uses one CPU worker and
one inference instance. Static images and animation frames share the same
pipeline, and the workers stay alive for the entire generation session.
Each task has a monotonic sequence number. Completed resources are recorded as
soon as their selected-scale group finishes; there is no global commit barrier.
Every file's X4, X3, and X2 rows are emitted together by the generator thread.
Each additional instance loads its own model weights and Vulkan backend state,
and stores its own intermediate buffers.
The inference queue is ordered by sequence among tasks that are already
prepared. If an earlier task is still in preprocessing, the scheduler does not
wait for it; it runs the lowest-sequence task currently ready. This preserves
GPU utilization while keeping inference startup as close to input order as the
available work allows.

DEF layouts use dependency counting instead of global ordering. Every decoded
frame decrements the animation's remaining-frame count. When it reaches zero,
one layout task per selected scale is queued for a dedicated layout worker.
The layout worker writes the JSON file without modifying Qt UI or logging state;
layout completion is then recorded by the generator thread.
`VCMI_HD_GENERATION_THREADS` and `VCMI_HD_REALESRGAN_INSTANCES` can override
those counts for diagnostics while multithreading is selected.
When Vulkan is unavailable, Real-ESRGAN falls back to ncnn CPU inference using
up to four threads per instance. Selecting multithreading loads two CPU
instances while the four shared CPU workers continue to serve every CPU stage.
`VCMI_HD_REALESRGAN_DEVICE=auto|cpu|gpu` can override backend selection for
diagnostics; `gpu` requires Vulkan and does not fall back.
Set `VCMI_HD_BENCHMARK_INSTANCES=1,2,4` to compare independent model instances
during the startup benchmark. Each batch is distributed across the requested
number of workers, and every output is compared with the single-instance
baseline using a per-channel tolerance of one. `VCMI_HD_BENCHMARK_IMAGES`
controls the number of images per sample. `VCMI_HD_BENCHMARK_THREADS` remains
available for comparing worker counts against one shared instance.

Inference uses Vulkan when available. If Vulkan initialization or model upload
fails, the launcher reloads the network with ncnn CPU inference using up to four
threads per instance. CPU mode can use two instances with four workers in each
CPU stage when multithreading is selected. ETA calibration uses one inference
sample in that mode.

The resource preview advances animation frames in all comparison modes. It can
play, pause, stop, step one frame in either direction, jump to a frame, and set
a playback interval from 10 to 5000 milliseconds. The current frame rate is
shown next to the interval. The enlarged preview window provides the same
controls.

Startup calibration always uses one Real-ESRGAN instance. Selecting the
multithreading checkbox queues loading of a second instance immediately. If the
Start button is pressed before it is ready, the dialog waits for preparation to
finish and then starts generation automatically.
Loaded instances remain in memory until the dialog closes. Clearing the
multithreading checkbox changes execution back to one worker per CPU stage and
one instance but does not unload the second model.

Generation does not run a synthetic inference speed test. After 100 completed
work items have actual timings, the generator calculates an overall acceleration
from those samples and the current workload corrections. Acceleration is the
single-instance startup estimate divided by the projected total generation
time, where projected time is generation elapsed time plus the current end-to-end
ETA. The ratio is smoothed and clamped to a practical diagnostic range, so decode,
preparation, encoding, layout writes, and file commits all affect the displayed
value. The ratio is shown in both single-instance and multithreaded runs. During
generation the progress bar shows elapsed time on the left, completed work and
acceleration in the center, and estimated remaining time on the right. The run
summary shows the start time and projected finish time. The pre-start estimate
is labeled as a single-instance baseline when multithreading is selected.

Measured component timings are also accumulated without changing the active
benchmark scales. Every 1000 samples, one aggregate calibration updates the
three scales and writes a single `CALIBRATION` log row. If the startup benchmark
has not succeeded, the UI reports only the estimated output size and marks
timing calibration as pending or failed.

The Qt GUI writes to `AIHD_HighResGenerator.log` in the VCMI user log directory.
The generation core, worker stderr, and core pipeline output write to
`AIHD_HighResGenerator_Core.log`. Each generation session writes its CSV to
a separate `generation-<timestamp>.csv` file under the `highres-generation`
subdirectory. The CSV is created when the first data row is logged, so a
session that produces no data does not leave a header-only file. No older
session logs are read by the launcher or estimation code. The CSV is a single
unified table for static images and DEF animations. Its `kind`
column distinguishes `image`,
`animation_decode`, `animation_frame`, and `animation_layout`. Every row has a
monotonic `no` and a
millisecond-resolution `timestamp`; the session timestamp is already encoded
in the file name. `frame_group` and `frame_index` are populated only for
animation frames; other row kinds leave them empty. `status` is either
`generated` or `reused`. For a resource, X4 is recorded first, followed by X3
and X2. Stages reused from the preceding X4 record use `-1`; stages that do not
apply use `0`. All timing columns use integer microseconds and the `_us` suffix.
Existing `_ns` session files remain readable.
`source_bytes` is the size of the input file. It is recorded on the
`animation_decode` row and set to `0` on rows derived from that shared decode.

For static images, the first X4 row contains source reading, decode and mask
preparation, and Real-ESRGAN inference. X3 and X2 rows set those shared stages
to `-1` and record only scale, encode, and commit work. If X4 output is not
selected, no intermediate X4 row is written; those shared stages are recorded
on the highest selected output scale instead.

For DEF animations, one `animation_decode` row records the shared DEF read and
decode. Each frame then has contiguous X4, X3, and X2 rows. Each selected scale
also writes an `animation_layout` row for its JSON file.

Run-level GPU, CPU, memory, disk, and hardware benchmark information remains in
the current session's `.log` file and `timing-stats.json`; it is not repeated in
every CSV row.

Unseen resources use the average bytes per complete resource in the same
category. Duration uses the average among timed complete resources in that
category. If a category has no samples, estimates use 512 KiB and 150 ms for
an image, or 4 MiB and 1500 ms for an animation. DiffBIR does not estimate
animations because it does not process them.

Output size includes only selected scales. Native x4 inference remains part of
the time model for x2 and x3 outputs, but intermediate x4 bytes are not counted
unless x4 is selected.

`predictionCorrections.outputSize` and `predictionCorrections.wallTime` adjust
the final size and duration estimates without changing the recorded workload
breakdown. They compensate for archive compression, mixed resource batches,
and scheduler overhead that are not represented by the per-pixel model.

The live remaining-time estimate used to calculate acceleration uses a
regression over up to five minutes of weighted progress samples. The workload
model remains the primary estimate and the observed rate contributes at most
half of the blend. Large ETA corrections are rate-limited and smoothed so mixed
fast and slow resource batches do not make the acceleration ratio jump.

The `Expansion` category selects visual resources used only by Armageddon's
Blade and Shadow of Death content. Resources are identified from the RoE entity
index boundaries, AB and SoD campaign definitions, expansion map-object IDs,
and campaign-region prefixes. Files also referenced by RoE configuration stay
in their normal semantic category.

Hard-coded resource families use dedicated categories:

- `HPL` contains large hero portraits; `HPS` contains small hero portraits.
- `PUZ` contains the 48 obelisk puzzle-map pieces for each faction.
- `SP01_` through `SP13_` contain spell-effect DEF animations. `SFZERK` is the
  hard-coded Berserk spell-effect overlay.
- Campaign `_BG` images are map backgrounds. Campaign scenario prefixes with
  `Co`, `En`, or `Se` suffixes, and older `ArC_` names, are map-region overlays.
- `SG*Back` contains siege battlefield backgrounds. Other `SG` assets contain
  siege objects such as walls, towers, gates, and moats.
- `TB*Back` contains town-screen backgrounds. `DATA/TPMAGE*` contains magic
  school images, and `SPRITES/HALL*` contains magic school building images.
- `BO` contains campaign bonus building icons; `CBON` contains campaign
  selection icons.
- `TO` borders and `TZ` area overlays share the building border/area category,
  while `TOWN` contains the town interface background.
- `AvArtif` is the generic artifact map image. Numeric `AVA` files are
  adventure-map object animations.
- `AVLAUTR` contains autumn-tree map obstacles.
- `AF` contains hero player-color flags; `ABF` contains boat player-color
  flags. They use separate flag categories.
- Map-object legacy assets cover legacy `OB` animations that have no entity
  reference in the current configuration.
- Interface legacy assets cover hard-coded window, menu, spellbook, status-bar,
  and dialog resources that are not listed in JSON configuration.
- The terrain-tile category covers the terrain, river, road, river-delta, and
  map-edge tile animations, plus HoTA's numbered Highlands and Wasteland tile
  images (`HGLNT###` and `WSTLT###`). Whether they are selected is controlled
  by the resource tree; the default tree assigns them Terrain Seam HD.
- Battle-effect groups cover projectile and explosion DEFs that do not have a
  stable entity reference. Spell effects use their own category.
- Unknown images use the current `Magic` folder, while unknown animations stay
  in their separate fallback folder.

Classification applies explicit filename-family rules to hard-coded legacy
assets before using configuration references for the remaining resources.
Adventure-map prefixes are split by content: `AVG`/`AVW` creatures, `AVC`
towns, boat resources, and the remaining adventure-map animations.
The terrain-tile category is an explicit asset list; suffix matching must not
add unrelated resources to it.

The resource tree is stored in
`config/aihd/<mod-id>/<config-name>/category.json`. Built-in game resources use
`data` as the mod ID, with `Real-ESRGAN` and `SeedVR2` configurations. The Qt
GUI Config selector chooses the direct subdirectory under the source root.
The built-in game data writes to `Mods/AIHD-<config-name>`, such as
`Mods/AIHD-Real-ESRGAN` and `Mods/AIHD-SeedVR2`; mod sources write to
`Mods/<source-directory>-AIHD-<config-name>`. The format is recursive: every
directory can contain both `dirs` and `files`, with no fixed depth:

```json
{
  "name": "根目录",
  "dirs": [
    {
      "name": "本体",
      "dirs": [
        {
          "name": "英雄",
          "dirs": [
            {
              "name": "大头像",
              "dirs": [],
              "marked": true,
              "files": [
                {"name": "PORTRAITSLARGE/HEROFACE.PCX", "type": 8}
              ]
            }
          ]
        }
      ],
      "files": []
    }
  ],
  "files": []
}
```

The launcher loads this file when the tree is initialized. Missing or invalid
files fall back to a category-keyed three-level tree. Folder names, hierarchy,
and file mappings come from JSON; the launcher does not hard-code the catalog
folders. Sibling order is read directly from each JSON `dirs` array. Any
directory can contain files, including the root. Directories can be moved or
nested without a depth limit. Dragging browser rows onto any directory moves the
file mapping; the Save tree button writes the current structure atomically to
the selected mod's config directory. Legacy `groups`, `folders`, and `children`
files are still readable and are converted to the recursive format on the next
save. Resources found in mounted LOD archives but missing from every JSON node
are appended to the top-level `未分类` node in their base or expansion group.

Generation packs selected resources by the complete directory path. Files placed
directly in the resource tree root are written to the generated mod's root
`content.zip`. Each child directory with files produces its own `content.zip`
submod, nested in the same way as regular VCMI mods. For example, the category
path `本体 / 城镇 / 生物背景` produces
`mods/本体/mods/城镇/mods/生物背景/content.zip`, with a `mod.json` at every
intermediate mod level. Category names are kept as directory names; only
characters invalid in Windows paths are replaced.

File entries may contain an optional `reference` field. Source references use
`path:line`; references found only in maps use `map: ` followed by map file
names. References found in embedded maps of campaign files use
`campaign: <campaign file> / <map file>`. Runtime-assembled names are resolved
to the source line that constructs them. In particular, campaign background and
region overlays point to `lib/campaign/CampaignRegions.cpp:74` and
`lib/campaign/CampaignRegions.cpp:103`. The resource browser displays this
value in the `Reference` column and preserves it when the tree is saved.

The context menu of any directory can toggle `marked`. Marked directories retain
the optional `marked` JSON field and append `Marked` to their visible label.

The tree toolbar can select all resources, select only resources assigned a
non-xBRZ algorithm, or clear the current selection. Resources assigned xBRZ are
treated as not recommended. Use xBRZ for resources where AI upscaling can
introduce seams, layout shifts, or color-mask problems.

The DEF animation categories decode animations frame by frame and write
high-resolution frame images together with VCMI JSON animation layouts under
`SPRITES2X`, `SPRITES3X`, and/or `SPRITES4X`. Generated resource names use
uppercase stems and uppercase `.PNG` or `.JSON` extensions. `mod.json` keeps
its conventional lowercase name because VCMI requires it.

Adventure-map creature animations reuse the corresponding battle animation as
their high-resolution source. The reviewed battle-to-map frame mappings are
stored as a regular configured mapping in
`config/aihd/data/Real-ESRGAN/ADVENTURE_FRAME_MAPPINGS/MAPPING.JSON`. Each target frame is
one `mapping` entry using physical archive references such as
`DATA/H3SPRITE.LOD|AVWPIKE.DEF:0:0`. The shared `process` block sets
`"trim": 16` and `"fit": "ASPECT_FIT"`; mirrored entries add
`"flipX": true`.

Configured mapping `process` also accepts an optional integer `crop` rectangle:

```json
{
  "process": {
    "fit": "ASPECT_FIT",
    "flipX": true,
    "crop": { "x": 8, "y": 6, "width": 52, "height": 58 }
  }
}
```

The fixed order is `crop` or `trim`, the configured fit/cutout/mask pipeline
(or explicit `operations`), then `flipX`. An explicit `crop` overrides an
inherited `trim`. `HighResMappingModel` no longer loads
`config/highres-adventure-frame-mappings.json`; that legacy file remains only
for the direct-animation catalog fallback.

The generator resolves monster object type `54` in `DATA/Objects.txt` to a
creature ID, then resolves that ID through the creature configuration and its
`graphics.animation` path. Resources without a configured mapping keep the
automatic behavior: repeated map frames share one mapping, and the remaining
unique action frames are aligned cyclically to the best of battle groups `0`,
`1` or `2` (`MOVING`, `MOUSEON` or `HOLDING`).
`MOVING` has the lowest selection penalty, and the other groups are used only
when their positioned silhouette and colors match better. All built-in
adventure monster animations have an explicit direction entry in
`AdventureDirectionOverrides.inc`. Additional or modded resources fall back to
the positioned silhouette and RGBA cost, with the same 10% relative confidence
margin for automatic mirroring. Silhouette normalization preserves the aspect
ratio, so a narrow source frame is not stretched to match a wide target.
Lower-confidence fallback resources keep their original orientation and log a
warning. All selected source frames for one animation share a fixed scale and
offset derived from the first mapped frame, with the scale reduced only if a
later pose would leave the common 2x canvas. The transform preserves source-frame
coordinates and bottom-center alignment before Real-ESRGAN processing. This
keeps creature proportions and position stable across the animation while
keeping identical source frames deduplicated. Animations without a battle
movement group continue to use their original frames.

Menu buttons and images placed by `config/mainmenu.json` are composited with
their declared screen background before inference. Fully opaque image plates
key every source pixel that matches the background. Images with a transparent
silhouette derive their boundary from foreground pixels that differ from the
declared background. A closing pass bridges internal gaps, a small dilation
includes edge shadows, and a wider blur rounds the contour. Only pixels outside
that contour become transparent. This removes the cloud-shaped backing while
keeping detailed foreground pixels opaque.

The legacy `MAINMENU` image is an exact crop of the right side of `GAMSELBK`.
Generation therefore runs the full `GAMSELBK` context once and crops
`MAINMENU` from that shared X4 result instead of upscaling the same pixels
independently. This keeps the crop pixel-identical at every output scale.

### H3 special palette entries

The first eight DEF palette entries have engine-defined meanings. They are not
ordinary colors and must be converted before the image is passed to
Real-ESRGAN, because a 32-bit PNG has no palette for VCMI to interpret.

| Index | Require canonical color | Output in generated RGBA |
| --- | --- | --- |
| 0 | No | Fully transparent |
| 1 | No | 25% black shadow |
| 2 | Yes | 25% black shadow |
| 3 | Yes | 50% black shadow |
| 4 | No | 50% black shadow |
| 5 | Yes | Fully transparent selection/flag mask |
| 6 | Yes | 50% black shadow |
| 7 | Yes | 25% black shadow |

Indexes `2`, `3`, `5`, `6`, and `7` are converted only when their RGB values
match the canonical H3 color within the engine tolerance of 8. This preserves
custom palettes that use those positions for ordinary artwork. The conversion
logic lives in `highresgen/core/composition/H3Palette.h` and has direct unit tests in
`test/highres/H3PaletteTest.cpp`.

Successful runs store timing samples in
`<VCMI cache>/hd-mod-generation/timing-stats.json`. Samples are grouped by
algorithm, scale, resource category, and image-size bucket for later analysis
and estimation models. Version 2 files also retain the per-phase timings added
to `generation-log.csv`.

## Sampling generation data

`generation_sampler.py` analyzes an existing session CSV without changing the
generated mod. It accepts the microsecond schema, the previous nanosecond
schema, and legacy CSV files. It removes zero-duration cache records, keeps the latest
timed sample for each output, samples by category, scale, resource type, size
bucket, and animation length, then writes:

- `samples.csv`: sampled resources with stage timings, output sizes, and
  optional image metrics.
- `groups.csv`: P50 and P90 size and timing values for each size group.
- `hardware.json`: CPU, GPU, memory, disk capacity, optional disk throughput,
  and an analysis-host profile identifier.
- `summary.json`: input counts, phase totals, sampling details, and optional
  backend benchmark results.

Example:

```powershell
python highresgen/core/tools/generation_sampler.py `
  --mod-dir "$env:USERPROFILE/Documents/My Games/vcmi/Mods/hero3mod" `
  --output-dir "$env:TEMP/vcmi-generation-sample" `
  --samples 2000
```

Image metrics require Pillow. The disk benchmark creates a temporary file in
the output directory and measures sequential write plus cached read speed.
The sampler does not launch an external Real-ESRGAN process.

The unified CSV does not duplicate hardware fields. The sampler uses the
current analysis-host hardware profile and reads run-level information from
`generation.log` when it is available.

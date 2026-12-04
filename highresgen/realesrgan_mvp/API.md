# Generation API

## Layering

The generator has three separate layers:

```text
GenerationJob
  -> GenerationService
  -> ManifestCodec
  -> core process protocol
```

- `GenerationJob` is the typed in-process model.
- `GenerationService` executes a job and emits typed events.
- `ManifestCodec` converts between `GenerationJob` and manifest JSON.
- The process protocol is an adapter around the same service, not a second
  implementation.

## In-Process API

Use `LocalGenerationService` when the caller can execute the generator in a
worker thread:

```cpp
#include "ManifestRunner.h"

HighResMvp::GenerationJob job;
job.baseDirectory = installDirectory;
job.output.directory = "generated-mod";
job.generation.scales = {2, 3, 4};

class Events final : public HighResMvp::GenerationEventSink
{
public:
    void report(const HighResMvp::GenerationEvent & event) override
    {
        // Forward progress, warnings, errors, and resource events to the UI.
    }
};

HighResPipeline::CancellationToken cancellation;
Events events;
HighResMvp::LocalGenerationService service;
const HighResMvp::GenerationRunSummary result =
    service.run(job, {}, events, cancellation);
```

The caller owns the `GenerationJob`, cancellation token, and event sink. The
service does not install a console control handler or write progress to stdout.

Link the reusable target as:

```cmake
set(HIGHRES_REALESRGAN_BUILD_EXECUTABLES OFF)
set(HIGHRES_REALESRGAN_BUILD_TESTS OFF)
add_subdirectory(highresgen/realesrgan_mvp)
target_link_libraries(vcmihighresgen_gui PRIVATE highres_realesrgan_api)
```

`GenerationEvent` contains:

- event kind
- pipeline stage
- asset identifier
- completed and total work
- output scale
- text message
- optional estimated remaining time in milliseconds

Stage progress events report per-stage work. Overall run progress uses
`stage: "Run"` or `stage: "Pack"`, reports completed and total units for the
whole job, and includes `remainingMs` when an estimate is available. The GUI
calculates percentages from `completed / total`; speedup and acceleration are
not part of the protocol. Log messages use the existing `log` event.

```json
{"type":"progress","stage":"Run","completed":3,"total":10,"remainingMs":24000}
```

## Manifest Codec

`ManifestCodec` is the only JSON boundary:

```cpp
HighResMvp::GenerationJob job =
    HighResMvp::loadGenerationJob("job.json");

const std::string json =
    HighResMvp::encodeGenerationJob(job);
```

GUI code should construct and pass `GenerationJob`. It should not write JSON.
A process adapter may serialize the job internally when crossing a process
boundary.

## Process Adapter

Use `GenerationWorkerClient` when a process boundary is required:

```cpp
HighResMvp::GenerationWorkerClient client(workerExecutable);
const HighResMvp::GenerationRunSummary result =
    client.run(job, {}, events, cancellation);
```

The client starts the worker, sends the job over a duplex named pipe, and
returns typed events to `GenerationEventSink`. Callers do not parse protocol
messages.

`GenerationWorkerClient` starts:

```text
highres_realesrgan_core.exe --control-pipe \\.\pipe\vcmi-highres-...
```

The worker creates one duplex named pipe. The protocol version is `1`.
After connecting:

```text
worker -> GUI: hello
GUI -> worker: helloAck
GUI -> worker: submit
```

The `hello` message is:

```json
{
  "type": "hello",
  "protocolVersion": 1,
  "capabilities": [
    "controlPipe",
    "manifest",
    "realesrgan",
    "pcx",
    "def",
    "alphaMask",
    "quantization",
    "png",
    "zip",
    "lod",
    "mapping",
    "specializedMapping",
    "progressEta",
    "resourceOutput",
    "skippedEvents"
  ]
}
```

`helloAck` contains the same `protocolVersion`. A mismatch fails before any job
is submitted. The client also checks `GenerationJob.requiredCapabilities`
against the advertised capability list before sending `submit`.
The `mapping` capability covers generic resource, frame, composition, cutout,
mask, and metadata mappings. `specializedMapping` is advertised only by the
Qt-enabled runtime and covers the resource-specific mappings listed in
`manifest/MANIFEST.md`.

Each frame is:

```text
4-byte little-endian payload length
UTF-8 JSON payload
```

The worker is the pipe server. `GenerationWorkerClient` is the pipe client.
The default maximum frame size is 64 MiB.

The same pipe carries:

- `hello`
- `helloAck`
- `submit`
- `cancel`
- `progress`
- `resource`
- `skipped`
- `log`
- `warning`
- `error`
- `finished`
- `failed`
- `canceled`

Event types:

```text
progress
resource
skipped
log
warning
error
finished
failed
canceled
```

`resource` events include the final output path in `output`. `skipped` events
include `asset`, `output`, and a short `message` reason such as
`outputComplete`.

Cancellation is a control message on the same duplex pipe. If the worker does
not stop within five seconds, the client terminates it.

The process adapter does not use manifest files, cancel files, stdout, or
stderr for communication. Temporary manifest files are no longer created.

The standalone `--manifest <path> --progress-json` mode remains available for
command-line tools and temporary JSON job files. It is not used by
`GenerationWorkerClient`.

If the caller is in the same process, prefer `LocalGenerationService` directly.
Use the process adapter when GPU or Vulkan failures must not terminate the GUI.

## Large Data

Do not serialize image pixels or animation frames in JSON. A job references
files, directories, and LOD entries. The generator reads them itself and
commits output files atomically.

## Compatibility

The process adapter should translate `GenerationJob` resource selections from
the old GUI into `ManifestInput` entries. The resolver that maps a logical
VCMI `ResourcePath` to a `GenerationSource` with a path and optional entry
belongs to the adapter layer. It is not part of the pipeline.

This keeps the pipeline independent from Qt, VCMI resource IDs, and GUI
lifetime rules.

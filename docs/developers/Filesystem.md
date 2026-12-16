# Resource Filesystem

VCMI accesses game, mod, and user resources through `lib/filesystem/`. Directory loaders and archive loaders implement `ISimpleResourceLoader`, so resource lookup uses normalized names and resource types without exposing the storage format to callers.

## ZIP Archives

`CZipLoader` maps resource names to positions in the ZIP central directory. `CZipStream` owns the opened entry while a caller reads it. For default file I/O, each thread keeps the last closed archive handle for reuse by the next stream from the same archive.

ZIP operations return status codes for archive opening, directory lookup, entry opening, reading, and metadata access. `CZipLoader` converts non-success results to `std::runtime_error` with the archive and entry names. `CZipStream` reports the failed operation and error code, and callers include the resource path in their warning. A handle is closed instead of being cached for reuse when closing an entry fails.

Optional resources must handle these errors and fall back to lower-resolution or generated content. The client uses this behavior for invalid high-resolution animation layouts. Allocation failures remain fatal.

## Tests

`test/filesystem/CZipLoaderTest.cpp` covers sequential reads through a reused archive handle, invalid local headers, and corrupted compressed data.

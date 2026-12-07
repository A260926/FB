# Uploader source workspace

Node 20+ with built-in fetch, File and Blob; no package installation. Build the current src production modules with node tools/build.cjs, then node server/http.cjs and open http://127.0.0.1:8081. UPLOAD_DIR controls storage and PORT controls the listening port. The native HTTP adapter forwards raw octet uploads into the unchanged upstream sample storage core. It does not implement the requested range protocol.

node tests/baseline.cjs runs real Uploader/File/Chunk code with a thin fetch-backed XMLHttpRequest browser shim against the local HTTP server. It uploads fixed chunks, probes them on a second upload and compares assembled bytes. The shim provides browser transport APIs; it does not implement upload scheduling or confirmation logic.

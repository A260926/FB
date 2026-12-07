Environment support only. No clip playback implementation is supplied.

Run `node support/baseline.cjs` from the source root. Node >=22.15 provides
synchronous module hooks; this run used Node 26.0.0. The hooks resolve upstream
extensionless ESM imports and the packaged, unmodified debounce 1.2.1 CJS module.
The baseline sets the same __VERSION__ value as build-config/fragments/common.js.
It calls the production WaveSurfer public play method and actual WebAudio backend.
Only AudioContext nodes and browser globals are controlled; scheduling remains
upstream code. It does not create a full Canvas drawer or verify rendered PCM.

For a future browser example, `node support/serve.cjs 8080` serves source modules.
The page can load /support/version.js first and use an import map mapping
"debounce" to "/support/debounce.mjs", then import /src/wavesurfer.js. This avoids
installing webpack or Karma. The server only handles module delivery; it supplies
no UI, PCM processing, clip scheduler, or target tests. Do not expose this
local development server to a network.

The original BSD-3-Clause LICENSE remains at the root. debounce's original MIT
license, CONTRIBUTORS, source and package metadata are in support/vendor/debounce.
SOURCE_MANIFEST.json records immutable source and package provenance.

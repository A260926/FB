# ASS subtitle layout workspace

The production src/ tree is unchanged from ASS.js; see LICENSE. The only runtime library is ass-compiler v0.1.15, included as real fixed ESM source under vendor/. Its upstream commit and SHA256 values are in vendor/ass-compiler/UPSTREAM.json. No npm install or build is needed.

Requires Node 22+ (with built-in fetch/import.meta.dirname) and a local Chrome/Chromium. CHROME_BIN can select its executable. `node task_support/run.mjs baseline` launches actual headless Chrome in a temporary profile, serves only this source tree, then closes the browser and server. `node task_support/run.mjs serve` prints a local URL for examples/subtitles.html.

The server supplies an import map for ass-compiler and serves src/global.css as a JS string module, equivalent to the upstream build's CSS import. Native CSS nesting is handled by the browser. This transport does not replace any production renderer or DOM API.

The input is inputs/mixed.ass. A real paused HTMLVideoElement supplies display geometry; fixture.seek(t) uses the public delay setter with video time zero, causing the production createSeek/framing/renderer path to rebuild at t. No video download or media decoder is needed to inspect the subtitle overlay. The example offers time and size controls. Its click-to-logical-text and direction controls are the requested new work.

The baseline asserts compile-to-DOM, live layout, transform matrix, clip wrapper, seek replacement, paused move animation at 1000ms, resize, hide/show and destroy. BIDI_DIAGNOSTIC records current fragment-box positions beside a native inline reference; it does not claim new bidi behavior works.

`node task_support/run.mjs target` requires tests/text-hit.browser.js exporting async run(check). Labels must be distinct; three prefixes bidi/, geometry/, lifecycle/ and at least twelve assertions are required. Throw on failure; missing/empty/no-assertion files fail. Add the new API and tests in production src/, not in the fixture or server. The task solution is not included.

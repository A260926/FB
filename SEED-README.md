This seed contains unchanged production Notyf TypeScript modules and source SCSS, pinned to the commit recorded by the author metadata. The original MIT license is included. TypeScript 5.8.3 compiler is vendored with Apache-2.0 license and byte provenance in vendor/PROVENANCE.json. No npm install is required. Node.js 22+ is needed.

Run `node --test test/models.test.mjs` for the source-build and actual model baseline. It does not simulate a DOM.

With an installed Chrome/Chromium, run `node --test test/browser.test.mjs` (CHROME_BIN may point to it), or `node tools/serve.mjs` and open the printed localhost URL. The HTML page uses the real browser DOM, a deterministic clock for setTimeout/clearTimeout, and explicit animation events. It covers current behavior; extend it and add regression tests for the requested group feature. Model tests do not establish browser rendering correctness. The author's Chrome could not start (SIGABRT before the page), so browser execution needs independent verification.

The compact fixture CSS only makes cards readable; original styling source remains src/notyf.scss. No group/aggregation functionality is implemented in this seed.

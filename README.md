Node.js 20+ and a local Chrome/Chromium are required. Set CHROME_BIN when the executable is outside a standard location. No npm install is needed.

Build: `node support/build.mjs`. Baseline: `node support/browser.mjs tests/baseline.mjs`. The baseline documents existing default-mode behavior, including fold collapse. It does not contain the requested feature. The runner sets America/New_York using CDP; TEST_TZ overrides it.

Interactive page: `node support/serve.mjs`, open the printed URL. This uses your browser timezone; use America/New_York to inspect the DST fixtures.

Add tests/translation.mjs exporting async run(check). Target: `node support/build.mjs && node support/browser.mjs tests/translation.mjs`. The runner checks file presence, executes the export in real Chromium and requires at least 10 successful assertions. Production TS is kept unchanged under src and transpiled locally using vendored TypeScript 5.7.3 (Apache-2.0); flatpickr is MIT.

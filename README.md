Node.js 20+ and Chrome/Chromium are required; set CHROME_BIN if needed. There are no npm runtime or build dependencies. Run `node support/build.mjs && node support/browser.mjs tests/baseline.mjs`. The source is unchanged upstream JavaScript. Build only adds explicit relative import extensions for native ES modules, removes the LESS import from emitted index, and uses the upstream precompiled stylesheet plus its two SVG assets.

Run `node support/serve.mjs`, then open the printed examples/merged-grid.html URL for the real editable spreadsheet. B2:C3 and E2:E4 are merged, with one frozen row/column.

Add tests/merged-grid.mjs exporting async run(check), with real assertions. Target: `node support/build.mjs && node support/browser.mjs tests/merged-grid.mjs`. Missing files, missing run exports, exceptions and fewer than 10 assertions fail. Baseline witnesses describe existing behavior, not the requested fix.

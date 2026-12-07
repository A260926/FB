# Directory view laboratory

Run `node tools/run.mjs baseline` using Node 20.19+ (author ran Node 26). Happy DOM 21.0.4 and its exact dependency closure are included under tests/runtime solely for test execution. No installation is needed; the browser application never imports this runtime. Happy DOM includes its upstream public HTTPS fixture certificate unchanged. Provenance and hashes are outside this seed.

Serve the root with any static server and open examples/index.html. The current app uses Superfine to re-evaluate the recursive tree on each click. vendor/superfine/index.js and LICENSE.md are unchanged upstream copies; app and harness code are locally authored.

`node tools/run.mjs target` requires components.js, tests/components.test.js and examples/recursive.js. Test modules export async run(check); the example exports async runExample(host, check). Missing/empty modules, missing exports, no assertions, exceptions, process.exit without a completed report, and timeouts fail. A fixed consumer calls the new component API directly. Every run deletes old artifacts before generating its nonce-bound report.

Optional `node tools/browser.mjs baseline` or target runs the same scenarios in an installed Chrome (CHROME_BIN overrides the path). Chrome startup is unavailable in the author's sandbox, so no real-browser result is claimed. Happy DOM assertions cover DOM structure, events and component scheduling, not browser focus, selection, IME or layout.

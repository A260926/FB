# Sinuous source slice

Node 26 and Chrome/Chromium are required. Set CHROME_BIN to the browser executable when it is not in the default location. No npm install is required. Browser checks use file URLs and disable network resolution through Chromium flags; no server, account or key is used.

Run node task_support/run.mjs baseline for existing observable/transaction, real DOM bindings, list append/removal and cleanup assertions. Open demo/index.html with a browser for the existing component example. demo/input.json is the input for the requested shared-subscription example. The requested implementation belongs in the runtime and its public exports/types; the target check is node task_support/run.mjs and deliberately rejects absent test/workbench.browser.mjs or demo/resource.html.

The upstream source files retain their bytes and notices. Sinuous declares MIT in its package metadata but has no standalone license file at this revision; licenses/MIT-sinuous.txt supplies the standard text with the author's documented name. htm.js is Apache-2.0; see licenses/Apache-2.0.txt and licenses/NOTICE.txt. Build tools, upstream third-party test runners, unrelated hydrate/template/Babel features and their test fixtures are omitted from this source slice.

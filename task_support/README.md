The current src/ files are loaded directly, using a small Node module resolver for
upstream extensionless imports. No dist bundle is used. Node >=22.15 is required.

Run existing production behavior: node task_support/run.mjs task_support/baseline.mjs
Run the new tests after adding them: node task_support/run.mjs tests/structured-clipboard.mjs

Tests use TaskCheck.equal(actual, expected, label), compare identities as boolean
expressions, and call TaskCheck.done() after their assertions. The target runner
also executes the small public consumer against the production event handlers.

happy-dom 20.0.11 (capricorn86/happy-dom, MIT) and its runtime dependency
whatwg-mimetype 3.0.0 (jsdom/whatwg-mimetype, MIT) are bundled under vendor/.
Their LICENSE files are retained. No package installation is needed. Browser
layout, the operating-system clipboard and native undo are outside this DOM runner.

For the interactive page, run node task_support/serve.cjs 8123 and open
http://127.0.0.1:8123/examples/structured-clipboard.html. Import /src/tagify.js
and link /dist/tagify.css. The server resolves extensionless relative JS imports
without changing the upstream files.

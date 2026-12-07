Use Node.js 22+ and Chrome/Chromium. Set CHROME_BIN to your browser executable (or provide chromium on PATH). No npm install is required.

node task_support/browser.mjs --baseline runs the original production HTML-print pipeline in a real iframe. Only the native print dialog call is replaced to keep the run unattended. Native print media pagination is outside this baseline.

node task_support/browser.mjs --serve opens the demo via the printed URL.

node task_support/browser.mjs requires tests/print-preview.test.js, runs baseline first, then imports the new module and calls export async function run(check). Every module must execute check(boolean, message); thrown errors and absent files fail. The module may return a distinct success label. This is an ES module server: it resolves upstream extensionless relative imports without rewriting source files. The production public callable is task_support/entry.js. Add printJS.preview there through production exports; do not implement the feature inside the runner or tests.

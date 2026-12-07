# Browser test support

Production source and original tests are unchanged. `tools/package.json` restricts installation to exact build, local fixture-server and Playwright dependencies needed by these tests. Its lockfile records transitive resolutions. Installation uses the npm registry; this package does not claim offline dependency availability. No browser is downloaded automatically. Install Chrome/Chromium separately and set CHROME_BIN if it is outside the standard paths in playwright.config.mjs.

From the source root: `sh task-support/install.sh`, then `node_modules/.bin/rollup -c` and `node_modules/.bin/playwright test --config task-support/playwright.config.mjs ...`.

The configuration changes only browser discovery, local server port, reporter and test timeout. It does not add assertions or implement the requested form-routing capability. Node.js 22+ is required by this support configuration (`import.meta.dirname`).

Use Node.js 22.x. node22.sh also discovers Homebrew node@22 on macOS; other systems must put Node.js 22 on PATH. `sh task-support/baseline.sh` builds the unmodified complete production bundle and exercises the original local server's 303/422 routes using the real FetchResponse module. This small HTTP baseline supplies only document.baseURI for URL expansion; it does not emulate a browser or validate rendering/history. The optional original browser tests and the future `sh task-support/target.sh` require a working Chrome launch environment. Browser tests were blocked by SIGABRT at process launch in the author sandbox. No target test file or feature implementation is shipped.

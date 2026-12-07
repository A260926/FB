Current-source baseline: `node task_support/baseline.cjs` with Node.js 18+ and no package install.
The fixture implements only event targets and element properties needed by current Pikaday paths; it is not a browser DOM. No Moment is installed.

Add `task_support/target.html` for the requested browser regressions. Load `../pikaday.js` with a script tag. After all assertions actually run, write `<pre id="task-result" data-status="pass">...</pre>` (attributes in that order). Failures must leave status different from pass.
Run `node task_support/browser.mjs target` with local Chromium/Chrome (`BROWSER_BIN` can specify a path). The runner loads a local file, fails when target.html is missing, and uses a five-second virtual-time budget. It installs no packages and supplies no implementation of segmented editing.

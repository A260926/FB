Node.js 22.15+ is required for the local ESM resolver hook. No package installation is used.

Run current production probes: `node task_support/baseline.mjs`.
The probes use small explicit element fixtures, not a DOM implementation; they do not prove native FormData behavior.

For the requested browser regressions, add `task_support/target.html`. After all assertions have really run,
write `<pre id="task-result" data-status="pass">...</pre>` (attributes in that order).
An exception or failure must leave status different from `pass`. The runner fails if the page is absent.
Use `node task_support/browser.mjs target`. A local Chromium/Chrome executable is required;
set `BROWSER_BIN` if it is not in a usual location. The file is loaded locally, with no server or package download.
The runner only supports synchronous assertions or work completed within the five-second virtual-time budget.

The production source uses extensionless ES module specifiers. A browser import map can map each
extensionless source URL to the matching `.js` file; this avoids bundling or rewriting production code.
No implementation of the requested feature is supplied by this directory.

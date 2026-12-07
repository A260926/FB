# Browser workbench

Node.js 22+ and Chrome/Chromium are the only runtime requirements. Set CHROME_BIN when Chrome is not at its macOS default path. No npm install is needed.

Run `node task_support/run.cjs baseline` to build the bundled production source and execute assertions in a real browser. Run `node task_support/run.cjs serve` to open the workbench URL printed by the server. The target mode also imports tests/target.browser.js and examples/target.js after running a fixed production consumer.

The bundle is rebuilt from vendor source on every invocation. dist/ and output/ are disposable outputs. Vendor source is derived from lumino, see vendor/lumino/LICENSE. App, fixtures and task_support are authored integration scaffolding, not upstream files.

The non-rendering model baseline is `node task_support/model-baseline.cjs`. It asserts existing command execution, predicate arguments and notifications, and does not validate browser event behavior. Browser interaction is checked separately by the browser baseline/target modes.

The fixed consumer records event objects without reading cancellation during the target phase. It checks the original event after dispatch, then requires one distinct, unconsumed replay at the original input before notification returns, with no duplicate after the old timeout.

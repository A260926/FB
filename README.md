# Code review workspace

Two real Ace editors share Document text while retaining per-pane EditSession, selection and scroll. Diagnostics switch the active pane directly. Navigation history is the requested extension and has not been implemented.

Node.js 22+ is required. No npm install is needed. Chrome/Chromium is required for the separately served page and browser baseline; CHROME_BIN overrides the default macOS path.

- node task_support/model-baseline.cjs: asserts current sharing, independent view state, text undo/redo and direct document switching using Ace's unmodified mockdom for model imports. This does not validate browser focus or layout.
- node task_support/run.cjs baseline: builds production modules and runs real-browser existing-behavior assertions.
- node task_support/run.cjs serve: prints the demo URL.
- node task_support/target.cjs: future navigation production consumer, added comparisons and example; see docs/navigation.md for the public contract. Missing feature files intentionally fail.

Every browser build is regenerated from vendor and app source according to task_support/bundle-config.json. Declare new modules there. dist/ and output/ are generated and are not initial fixtures. The browser bundle excludes the test mockdom module. Vendor is copied verbatim from Ace, under vendor/ace/LICENSE; app, fixtures, docs, new tests and task_support are authored integration context, not upstream code.

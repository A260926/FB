First run `node task_support/install.mjs` to copy the bundled dependencies from vendor/npm. No network is used.

# Nested block editor core

Node.js 22 or newer. Run the local install command above first. `node examples/replay.mjs` executes the supplied nested document through real ProseMirror state, transforms and history. `node task_support/run.mjs baseline` runs these assertions. This is a headless editor-core demonstration, not a DOM view.

Shipped production JavaScript lives in `vendor/npm/prosemirror-{model,state,transform,history}/dist/index.js` and is copied to node_modules by the local installer; original TypeScript sources and MIT licenses are included. Six fixed runtime packages are present; unused DOM view and build tooling are omitted. Do not run npm install. Implement the sibling-selection feature in `app/sibling-selection.mjs`, using these real modules. The package exports already resolve to the shipped production JavaScript.

After adding `test/sibling-selection.test.mjs`, run `node task_support/run.mjs target`. The runner rejects an absent file, zero tests, skipped tests or missing scenario markers. The feature and its tests are deliberately absent from this starting snapshot.

First run `node task_support/install.mjs` to copy the bundled dependencies from vendor/npm. No network is used.

# Nested block editor core

Node.js 22 or newer. Run the local install command above first. `node examples/replay.mjs` executes the supplied nested document through real ProseMirror state, transforms and history. `node task_support/run.mjs baseline` runs these assertions. This is a headless editor-core demonstration, not a DOM view.

Shipped production JavaScript lives in `vendor/npm/prosemirror-{model,state,transform,history}/dist/index.js` and is copied to node_modules by the local installer; original TypeScript sources and MIT licenses are included. Six fixed runtime packages are present; unused DOM view and build tooling are omitted. Do not run npm install. Implement the sibling-selection feature in `app/sibling-selection.mjs`, using these real modules. The package exports already resolve to the shipped production JavaScript.

`app/sibling-selection.mjs` exports `SiblingSelection` (a ProseMirror `Selection` registered under the JSON type `siblingBlocks`, with block-aware `map` and a custom bookmark) and `replaceSiblingBlocks(state, slice, dispatch)`. `examples/sibling-replay.mjs` replays the reverse bravo/charlie selection, structural mapping, the isolated block replacement with undo/redo, and the `addToHistory=false` prefix flow: `node examples/sibling-replay.mjs`.

After adding `test/sibling-selection.test.mjs`, run `node task_support/run.mjs target`. The runner rejects an absent file, zero tests, skipped tests or missing scenario markers. The feature and its tests are deliberately absent from this starting snapshot.

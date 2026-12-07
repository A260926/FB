This workspace keeps the upstream prosemirror-view TypeScript production sources and CSS. Node.js 26+ is required. Runtime JavaScript dependencies, TypeScript compiler and their licenses are included, so installation and network are unnecessary.

Run `node support/baseline.mjs` to mount two real EditorViews in Happy DOM, update the shared state, map a node decoration and check DOM/model position conversion. This shows existing behavior, not the requested folding feature.

`support/register.mjs` emits the current src/*.ts in memory with a TypeScript Program and resolves prosemirror-view to src/index.ts. It does not import a prebuilt copy of the view package. Transpilation is not static type checking. Other prosemirror packages are vendored runtime dependencies.

Add `test/folding.test.mjs` and run `node support/run-future.mjs test/folding.test.mjs`. The runner checks that the file exists and real tests passed; it rejects a zero-test run. Import production code with `import {EditorView} from 'prosemirror-view'` and use `support/dom.mjs` for deterministic DOM objects. Happy DOM is not a CSS layout engine and cannot prove native browser selection or clipboard behavior. Include a browser example and usage instructions with the requested change.

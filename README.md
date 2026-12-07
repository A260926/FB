This workspace retains the upstream core and native DOM adapter. Node.js 26+ is required. Runtime dependencies are included in node_modules; no installation or network is needed.

Run `node support/baseline.mjs` for the existing variable-height layout and offscreen-unmount behavior. `support/dom.mjs` uses Happy DOM with explicit deterministic layout rectangles; it is not a real browser layout engine.

The requested retained-row feature is absent. Add the new tests at `test/retained-items.test.mjs` and run `node support/run-future.mjs test/retained-items.test.mjs`. The future runner rejects missing/empty files and zero tests. Use the production DOM adapter from source/DOM/VirtualScroller.js, rather than copying layout code into tests.

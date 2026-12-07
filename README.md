# Snabbdom mixed markup workspace

`src/` and `LICENSE` are unchanged upstream Snabbdom files. `SOURCE.md` identifies the fixed source. No future feature implementation is included.

Requires Node.js 20+. TypeScript 5.9.2 and Domino 2.1.6 are supplied in `vendor/`, including licenses. Domino is the published DOM implementation; no hand-written DOM stubs are used. No npm install, browser download, network service or account is needed.

Run `node tools/run.cjs baseline` for current HTML keyed reorder/events, SVG/foreignObject namespaces and ordinary toVNode takeover. The final MathML line is an observation, not a success assertion for future behavior.

Add `workbench/target.js` exporting synchronous `run()`, which checks the requested behavior and returns log strings, then run `node tools/run.cjs target`. The runner transpiles current `src/` into a temporary directory without changing production source. Target checks use Domino for namespaceURI, node identity, listeners and lifecycle assertions; visual layout is outside the DOM test scope. Supply the requested browser demo separately. Temporary build output is removed after each run.

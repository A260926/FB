# Snabbdom mixed markup workspace

`src/` is upstream Snabbdom (see `SOURCE.md` for the fixed commit) plus the
mixed MathML/HTML/SVG namespace integration: `src/ns.ts` resolves `data.ns`
from context, `h`/`toVNode`/`thunk` use it, and `init` treats the namespace as
part of vnode identity so a namespace change rebuilds the subtree.

Requires Node.js 20+. TypeScript 5.9.2 and Domino 2.1.6 are supplied in
`vendor/`, including licenses. Domino is the published DOM implementation; no
hand-written DOM stubs are used. No npm install, browser download, network
service or account is needed.

Run `node tools/run.cjs baseline` for current HTML keyed reorder/events, SVG/foreignObject namespaces and ordinary toVNode takeover. `node tools/run.cjs target` runs the MathML/HTML/SVG namespace checks in `workbench/target.js` (first creation, encoding round trips, middle-key moves, takeover updates, listeners and hook counts).

The browser demo lives in `demo/index.html`; open it directly (file://) after
`node tools/build-demo.cjs`, which bundles the current `src/` into
`demo/snabbdom.js` using the vendored TypeScript. It shows a live formula editor
view with MathML, an HTML caption and an SVG figure sharing one patch, plus
encoding switches, reorders and toVNode takeover.

The runner transpiles current `src/` into a temporary directory without changing production source. Target checks use Domino for namespaceURI, node identity, listeners and lifecycle assertions; visual layout is outside the DOM test scope. Temporary build output is removed after each run.

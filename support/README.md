`node support/run.cjs baseline` rebuilds the three included framework source packages and runs the ordinary event and portal controls.

`node support/run.cjs target` rebuilds, runs those controls, then loads `test/portal-bubbling.cjs`. That module exports `ancestry`, `updates`, and `isolation`, each accepting a Node assert-compatible object. A case must make at least three actual content assertions. Missing cases and exceptions fail the command.

Tests can import `support/environment.cjs` for its `document`, `window`, and `makeEvent(type, init)`. `makeEvent` returns a real Domino Event through a compatibility proxy: it allows Inferno's per-event method extension and Domino's currentTarget bookkeeping. It does not change dispatch paths or invoke handlers. Use DOM `dispatchEvent(makeEvent(...))` to deliver events.

Generated CommonJS modules are in `.task-build/inferno`, `.task-build/inferno-shared`, and `.task-build/inferno-vnode-flags`. They are recreated on every command from the corresponding `packages/*/src` directories. The bundled TypeScript compiler transpiles syntax and resolves only these local package aliases; it does not perform a typecheck.

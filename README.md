# Solid owned asynchronous work

Use Node.js 22+ and Chrome/Chromium. Set CHROME_BIN if Chrome is not installed at a common executable path. No npm install is needed: the browser Solid source, dom-expressions browser renderer and TypeScript compiler are local. The server binds a loopback ephemeral port.

`node support/run.mjs baseline` compiles the current production source and drives an actual headless browser. It checks synchronous ErrorBoundary rendering, error identity, reset, resource rejection/read, nested fallback propagation and owner/context cleanup. These are existing behaviors; createTask is not implemented in this seed.

`node support/run.mjs demo` prints a local URL. Initially it offers an existing resource rejection/reset example. After createTask and examples/tasks.mjs are supplied, it mounts the new task example instead. fixtures/work.json contains the prepare/index/preview input and provider context.

`node support/run.mjs target` requires test/owned-tasks.mjs and examples/tasks.mjs before building. The test exports async run({solid,check,mount,flush,deferred,fixture}), calls check(condition,label) at least ten times, and exercises real source exports and browser objects. solid contains the src/index.ts exports plus render and insert from the production DOM renderer. flush drains several microtasks and one timer turn; deferred returns {promise,resolve,reject}. Tests should control their own task settlement through these gates rather than timing network operations.

The example exports mountDemo({solid,mount,fixture}) and returns a cleanup function. The target mounts it and calls cleanup after confirming it rendered content. The task demonstration controls and assertions belong in that example and test.

src/ is the unmodified browser core from the fixed Solid source. web/client.ts and web/core.ts are unchanged upstream browser adapters. dom-expressions is pinned to the version used by that source tree; only client.js, constants.js and reconcile.js are needed in this browser path. vendor/lock.json records package integrity and the compiler digest. The build replaces Solid's development flag and the server replaces dom-expressions' development flag, following the upstream production build substitutions. DOM behavior runs in Chromium; no DOM library or substitute renderer is supplied. Server rendering, hydration and transitions are outside this task's requested work.

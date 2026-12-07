Use Node.js 20+ and the bundled TypeScript compiler. `node task_support/install.mjs`
copies the fixed vendor/runtime_modules packages into local node_modules and compiles
src/index.ts. It performs no network access. The generated self-package link makes
prosemirror-view resolve this source build of prosemirror-state. The type-only
vendor-types.d.ts bridge exposes upstream Transform.addStep, stripped by the
published declarations but called by Transaction in the preserved source.

`node task_support/run.mjs baseline` exercises original editor behavior.
`node task_support/run.mjs target` additionally requires test/multi-cursor.mjs:
export const cases = [{group: 'geometry', name: 'description', run(check) { ... }}];
Include geometry, formatting and persistence groups. Each case must call at least
one supplied check method: ok, equal, notEqual, deepEqual, notDeepEqual, throws,
doesNotThrow or strictEqual (Node assert/strict argument conventions). Async run
is awaited. Empty cases, skip/todo entries, check.skip(), missing groups and early
process exit fail. The runner creates the check through makeCheck from checks.mjs.

Tests can use createRequire(import.meta.url) to require('../dist/index.js') and
require('prosemirror-model'). The baseline demonstrates real Schema, single-cursor formatting, bookmark mapping and state JSON use.
The absence-of-feature observation is printed only while MultiTextSelection is absent.

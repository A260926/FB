# Offline source runner

Use Node.js 22 or newer. No install command is required. Production Yjs sources are in `src`; fixed published lib0 0.2.114 and isomorphic.js 0.2.5 sources, distributions and licenses are in `vendor/node_modules`. `loader.mjs` resolves those dependencies locally. The loader uses Node's package exports resolution; CJS dependency distributions may be selected, and their exact artifacts are recorded in the private source manifest. Optional upstream test tooling is not needed by this runner.

`node task_support/run.mjs baseline` runs the existing Y.Map concurrent-write, duplicate-update, default-GC restore, and numeric delta checks through production V1/V2 functions.

Add `test/multivalue-map.mjs`, exporting a default async function receiving `{Y, run}`. Await `run(name, async assert => { ... })` for each of `causality`, `updates`, `events`, `lifecycle`, and `compatibility`. Y is imported from the current production source. `assert` provides Node's strict assert methods; every group must execute concrete assertions. Run `node task_support/run.mjs target`.

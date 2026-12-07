# Robot client state-machine workspace

`machine.js`, `debug.js`, `logging.js`, and `index.d.ts` are unchanged files from the Robot core package. They are placed at the workspace root and use the local ES module package configuration. `LICENSE` is the upstream BSD-2-Clause license. No package installation or build is required; use Node.js 18 or newer.

`node task_support/run.cjs baseline` runs actual interpreter entry points, a child-machine completion, a Promise completion after departure, and debug validation. `task_support/target.mjs` is reserved for new checks. Export a default object containing the three functions in `task_support/suites.json`. Each receives counting Node strict assertions such as `c.equal`, `c.deepEqual`, `c.throws`, and `c.rejects`. The runner requires each group to execute assertions and finish, and rejects missing, empty and skipped-only files.

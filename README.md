# Offline reducer and middleware workspace

This workspace contains the unchanged Redux Offline core for outbox state, middleware, send settlement, action tracking and default queue/lens. Browser network detection and redux-persist adapters are outside this subset. `UPSTREAM_README.md` and `typings.d.ts` retain upstream context.

Use Node.js 18 or newer. Run `node task_support/build.cjs` to compile the original Flow files using the bundled Babel 7.26.10 standalone runtime. No npm install is needed. `.task-build/` is disposable. `node task_support/run.cjs baseline` calls the actual exported middleware and enhanced reducer through a minimal synchronous Redux-compatible store fixture.

For new checks create `task_support/target.cjs` exporting the three functions listed in `task_support/suites.json`. Each function receives counting assertions `c` (Node strict assert methods). The runner rejects missing files, zero assertions, skipped-only suites and early process termination.

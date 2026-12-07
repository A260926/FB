# Anchored terminal menu workspace

This source subset contains the original Blessed runtime, MIT license and terminfo data. No npm install is required. Run `node task_support/run.cjs baseline` for the existing layout/paint/mouse checks.

The requested anchorOverlay API, tests and interactive example are intentionally absent. The fixture is ordinary support desk data. `node task_support/run.cjs target` executes the existing baseline, a fixed production API consumer, the new checks and the --replay example. Test modules export three nonempty checking functions in cases: frame, visibility and stacking. Their check callback offers equal and deepEqual. A missing file, zero assertions, skipped function, early exit or failed child process fails the runner. Use Program mouse events and actual Screen cell buffers.

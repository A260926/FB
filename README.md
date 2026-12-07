# Hammer manager workspace

The complete `src/` tree is unchanged Hammer.js production source. `UPSTREAM-Gruntfile.js` records the original concatenation order, but running Grunt or npm is unnecessary. The test loader concatenates current production files in the upstream order and evaluates them in an isolated window. No recognizer or input algorithm is replaced.

Node.js 20+ is the only installed runtime required. Domino 2.1.6, its complete runtime source and BSD license are supplied under `vendor/domino`. No package downloads, browser download, account or service is used. The DOM is Domino, not a hand-written stub. Layout is outside these checks.

Run `node --test workbench/baseline.test.cjs` for ordinary pan/cancel, real TouchInput pinch, deterministic press timers and destroy cleanup. `tools/runtime.cjs` supplies a controlled clock and dispatches DOM events through production input listeners. The final capability observation does not assert suspension support.

Implement the requested feature in production source, add `workbench/target.test.cjs`, then run `node --test workbench/baseline.test.cjs workbench/target.test.cjs`. The target test file and feature are deliberately absent. Add a browser demonstration for the application interaction as requested.

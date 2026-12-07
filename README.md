# Hammer manager workspace

The complete `src/` tree is unchanged Hammer.js production source. `UPSTREAM-Gruntfile.js` records the original concatenation order, but running Grunt or npm is unnecessary. The test loader concatenates current production files in the upstream order and evaluates them in an isolated window. No recognizer or input algorithm is replaced.

Node.js 20+ is the only installed runtime required. Domino 2.1.6, its complete runtime source and BSD license are supplied under `vendor/domino`. No package downloads, browser download, account or service is used. The DOM is Domino, not a hand-written stub. Layout is outside these checks.

Run `node --test workbench/baseline.test.cjs` for ordinary pan/cancel, real TouchInput pinch, deterministic press timers and destroy cleanup. `tools/runtime.cjs` supplies a controlled clock and dispatches DOM events through production input listeners.

## Manager.suspend() / Manager.resume()

The feature added in `src/manager.js` (with a small `abort()` hook on `src/recognizer.js` and a multi-tap-history reset in `src/recognizers/tap.js`) hands the gesture area to an overlay while a modal is open:

- `manager.suspend()` and `manager.resume()` are chainable (`return this`) and each is idempotent via a boolean latch — there is no nesting counter.
- `suspend()` immediately ends gestures that have already started: every active pan/pinch (and any other BEGAN/CHANGED recognizer) gets exactly one `<event>cancel` (`pancancel`/`pinchcancel`). The synthetic cancel is dispatched directly, so it adds no plain `pan`/`pinch` event and no `panleft/panright/...` or `pinchin/pinchout` extra; recognizers that had not started stay quiet. A `suspend()` called from inside a `panstart`/`pinchstart` listener also arms a chain abort: the remainder of that same emission chain and recognizer loop cannot notify the current input.
- All pending tap/doubletap/press timers are cleared and Tap multi-tap history (`count`/`pTime`/`pCenter`) is discarded; a press already emitted for an old finger never produces a later `pressup`.
- DOM listeners stay attached and `options.enable` is never toggled, so PointerEventInput (`store`) and TouchInput (`targetIds`) keep tracking ends/cancels. A contact isolation group is seeded from the live input bookkeeping at suspend and updated by the shared `inputHandler` (`Manager.noteIsolationInput`). Isolation survives `resume()`: contacts still down (old fingers, contacts added while suspended, or new contacts joining before the group drains) keep recognition blocked until every contact has ended/cancelled; only the next brand-new contact starts a fresh session with its own center/delta/scale/timing. `hammer.input` continues to emit raw observations throughout.
- `resume()` does not replay pre-suspension actions and does not change recognizer options or subscriptions. Without calling these methods, upstream `stop`, `enable`, normal cancel and `destroy` behavior is unchanged; suspend followed by `destroy()` still clears timers and listeners.

`workbench/target.test.cjs` replays controlled-clock DOM sequences for both input paths: suspend inside `panstart`/`pinchstart`, the same-chain silence, idempotent chaining, two-finger release-one-then-resume, contacts added during isolation, `pointercancel`/`touchcancel`, pending press/tap/doubletap timers and history, an already-fired press without `pressup`, post-resume group draining, fresh next-group gestures, manager independence, destroy cleanup, and a Domino replay of the demo page.

## Browser demo

`demo/index.html` is a mobile-style gesture area (pan / pinch / tap / double-tap reset / long-press with live feedback) plus a modal dialog with a toggleable mask backdrop and its own buttons, text input and scroll list. Opening the modal calls `manager.suspend()`; closing it calls the same `manager.resume()`.

The page loads `demo/hammer.bundle.js`, a single classic-script concatenation of the current `src/` tree in the upstream order (the split source files cannot be loaded directly because `hammer.prefix.js`/`hammer.suffix.js` wrap the concat in one IIFE). Regenerate it after changing `src/`:

```
node tools/build-demo.cjs
```

Open `demo/index.html` directly in a browser (classic scripts, no server needed), or serve the repo root with the dependency-free static server:

```
node tools/demo-server.cjs          # http://127.0.0.1:8000/demo/
```

## Verification

```
node --test workbench/baseline.test.cjs
node --test workbench/baseline.test.cjs workbench/target.test.cjs
```

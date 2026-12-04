The files here exercise the Gesto production behavior from `../src/`.
`baseline.test.cjs` covers the original drag and pinch/zoom behavior;
`inertia.test.cjs` covers the optional inertia lifecycle added to Gesto
(stationary release, two-axis sequential boundary hits, long frames,
new-touch preemption/continuation, and callback reentrancy).

Install the two existing runtime dependencies and TypeScript from bundled,
unmodified npm archives:

```sh
npm ci --prefix task_support --ignore-scripts --offline --cache .task-npm-cache
node --test task_support/baseline.test.cjs
node --test task_support/inertia.test.cjs
```

The final verification sequence for the inertia change is:

```sh
node --test task_support/inertia.test.cjs && node --test task_support/baseline.test.cjs
```

`build.cjs` compiles the actual `src/` with the upstream tsconfig and a local
dependency path into `task_support/build`. Both test files load `runtime.cjs`,
which runs that build first. The event target in `runtime.cjs` only dispatches
DOM-shaped events; it does not compute positions, velocity, scaling or
gestures. It does not emulate native browser rendering.

`inertia.test.cjs` installs a deterministic clock and a manually driven
`requestAnimationFrame` queue on the fake window, so frame timing (16ms vs
40ms scheduling, long frames) is exact and synchronous.

The local touch demo lives in `../demo/inertia/`. Its offline browser bundle is
built from the compiled `src/` and the vendored runtime archives with:

```sh
node task_support/build.cjs
node task_support/bundle-demo.cjs
```

The archives include upstream licenses. See `vendor/DEPENDENCIES.json` for
versions, original URLs and integrity hashes. No root dependency declarations
or vendored archive contents have been changed.

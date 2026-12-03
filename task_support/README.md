The files here only exercise existing production behavior. They add no inertia.

Install the two existing runtime dependencies and TypeScript from bundled, unmodified npm archives:

```sh
npm ci --prefix task_support --ignore-scripts --offline --cache .task-npm-cache
node --test task_support/baseline.test.cjs
```

`build.cjs` compiles the actual `src/` with the upstream tsconfig and a local dependency path. The event target in `runtime.cjs` only dispatches DOM-shaped events. It does not compute positions, velocity, scaling or gestures. It does not emulate native browser rendering.

The archives include upstream licenses. See `vendor/DEPENDENCIES.json` for versions, original URLs and integrity hashes. No root dependency declarations or upstream implementation files have been changed.

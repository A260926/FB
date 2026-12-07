`node task_support/install.cjs` copies the two bundled runtime dependencies to
local `node_modules`. It does not access a registry. Production code starts at
`index.js`. `node task_support/baseline.mjs` checks existing default behavior;
its diamond and bounded cycle observations describe that default mode only.

Implement the requested feature and add `checks/linked-imports.mjs`, exporting
`cases`, a nonempty array of `{group, name, async run(check) { ... }}` objects.
Use the groups `linking`, `initialization`, and `lifecycle`, with at least one
case and one assertion in each. Each case must make an assertion through
`check.ok/equal/deepEqual/notEqual/throws/rejects/match/fail`. `skip` and `todo`
properties are rejected. Use the check methods directly; `equal` is strict.

`node task_support/run.mjs target` runs that file in a bounded child process,
checks completion and assertion counts, then runs the default-mode baseline.
Missing files, empty exports, assertion-free cases, skipped cases, early exit
and a stalled callback fail. The future feature file is intentionally absent.

Use in-memory loaders and explicitly released callbacks for filter and loader
work. Check intermediate completion counts, initialization counts and the
uninitialized-export error fields as well as final HTML. Include a cyclic pair
whose macros call each other only after module initialization, a cycle that
reads a pending set export, a diamond with delayed initialization, two renders
finishing in reverse order, a failed render followed by a successful retry, and
the same cyclic module pair loaded from precompiled code. Retain a default-mode
case. Add a runnable page example and document `linkedImports` alongside it.

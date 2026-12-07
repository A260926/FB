This snapshot contains Busboy's unmodified production modules and upstream tests,
plus streamsearch 1.1.0 in vendor/runtime_modules. Both libraries use the MIT license.
No package installation or network request is needed.

Run the current behavior checks from the source root:

    NODE_PATH=./vendor/runtime_modules node task_support/baseline.mjs

The capability line reports what the nestedMultipart option currently does. It is
an observation, not a requirement to preserve the missing feature. The ordinary
checks and upstream tests must continue to pass after the feature is added.

For new behavior, create checks/contracts.mjs exporting a nonempty cases array.
Each entry has {group, name, async run(check)}; group is nesting, flow, or limits.
Use check.ok/equal/deepEqual/notEqual/throws/rejects/match/fail for real assertions.
Every case must assert at least once and all three groups must execute. skip/todo,
empty files, missing groups and early successful process exits fail the runner.
No target tests or target implementation are supplied in this initial snapshot.

    NODE_PATH=./vendor/runtime_modules node task_support/run.mjs target

This command runs the new cases and then the original behavior checks. Keep the
baseline and runner in place. Put the new offline example in examples/nested.cjs.

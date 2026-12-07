This is a self-contained copy of the Tern language-service core. The optional
bootstrap/HTTP launcher and other plugins are outside this snapshot. The upstream
package.json is retained as provenance; do not run npm install or npm test here.
Node runs the unchanged lib/tern.js Server and plugin/es_modules.js. Parser
packages with their licenses are in vendor/runtime_modules. No network is used.

Run `node task_support/install.mjs` to verify bundled versions.
`node task_support/run.mjs baseline` checks existing normal queries and records the
original star-export behavior. Its defect observations describe the starting
version and are not post-fix assertions.

For the requested change, add `test/export-resolution.mjs` exporting a nonempty
`cases` array. Every case has `group`, unique nonempty `name`, and async
`run(check)`. Use the supplied check object: ok, equal, notEqual, deepEqual,
notDeepEqual, throws, doesNotThrow, strictEqual, rejects, doesNotReject.
Await asynchronous assertions. The required groups are resolution, queries,
incremental. Each executed case must perform at least one assertion. skip/todo,
empty cases, duplicate names within a group, and early process exit fail.
`node task_support/run.mjs target` executes these cases against the production
modules; it does not rerun observations that intentionally describe the old bug.
Tests should use the existing Server.request interface and mutable in-memory
getFile source providers, not execute the analyzed JavaScript. For file deletion,
remove the matching provider entry as well. Use a bounded sequence of requests
before Tern's independent periodic reset policy, and count beforeLoad events for
an unrelated loaded file to check that an edit does not reanalyze it.

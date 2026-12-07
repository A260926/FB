# Eta source slice

Node 26 is the only runtime prerequisite; there are no npm dependencies, services or credentials. Run node task_support/run.mjs baseline to run existing production-path assertions and the recursive page demo. The runner uses Node permissions: filesystem reads under the restored root are allowed, network and filesystem writes are not granted to tests/demo. No child-test processes are needed.

src/*.ts and LICENSE are exact upstream copies. task_support/register.mjs uses Node's built-in TypeScript eraser. Node 26 does not lower constructor parameter properties, so the loader expands only the original Cacher constructor parameter property into the equivalent property plus this.cache assignment before erasing types. No template compiler, error path, or render implementation is replaced. The source file itself stays unchanged.

demo/input.json and demo/views/ contain recursive includes, a layout, a parallel async include pair with explicit gates, and a throwing leaf. demo/existing.mjs renders the real page. Output indentation/newlines come from the templates. The requested public context helper, structured error frames, target tests and context demo are not implemented.

The target command is node task_support/run.mjs. It requires test/workbench.test.mjs and demo/context.mjs, executes the explicit new test file together with the existing baseline, and checks the context demo's ETA_CONTEXT_DEMO assertion marker. New tests should use node:test and assert; use caller-controlled Promises for async branch order.

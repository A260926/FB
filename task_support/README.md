Node >=22.15. No npm installation is needed. The runner combines the current
src files in build/fragments/source-references.js order, with the original
upstream wrapper fragments, into a new VM context on every invocation. No
build/output artifact or old binary is used.

node task_support/run.mjs task_support/baseline.mjs
node task_support/run.mjs tests/keyed-selection.mjs

Tests use TaskCheck.equal(actual, expected, label) and TaskCheck.done(). Compare
object identities as boolean expressions. The target also executes consumer.mjs
against production bindings. The bundled happy-dom 20.0.11 and whatwg-mimetype
3.0.0 are MIT licensed; their complete JavaScript runtime, TS source where
published, package metadata and licenses are retained under vendor/.
The DOM runner does not validate browser layout or operating-system UI behavior.

For the interactive page, run node task_support/serve.cjs 8123 and open
http://127.0.0.1:8123/examples/keyed-selection.html. The script URL
/task_support/knockout.js combines the current production source fragments on
each request, in their upstream order.

OGL transparent instance workspace

Use Node.js >=22 and a local Chrome/Chromium with WebGL2. CHROME_BIN selects a nonstandard installation. No npm install or network access is needed. The runner uses local loopback HTTP and actual Chromium WebGL through ANGLE/SwiftShader when available. It fails if no real WebGL2 context can be created.

node support/run.mjs baseline
node support/run.mjs serve
node support/run.mjs target

serve prints the URL for demo/transparency.html. target requires test/transparent-segments.browser.js exporting async run(check), with at least 20 distinct assertions spanning order/, segments/, attributes/, views/, lifetime/. Missing or empty files and missing assertion groups fail. The wrappers in support/fixture.js forward calls to native WebGL and only record draw parameters. They do not simulate GL, compute submissions or sort instances. The reference over() computes scalar source-over color independently of production order.

Core, math, InstancedMesh and their type declarations are unchanged upstream OGL sources. package.json retains the upstream Unlicense declaration and authorship; see LICENSE-NOTICE.md. Direct source imports avoid asset loaders and build tools. src/index.js and unrelated extras are omitted from this focused package; entry imports are explicit. The baseline demonstrates existing whole-mesh sorting, actual pixels, data uploads, instance frustum culling and indexed/non-indexed draws; it does not implement global interleaving.

The source under src/ and the existing upstream tests are unchanged Mergely
8075912b1b9c04c9ad2b83a1e5b6efa5039be31e. The upstream LICENSE remains at root.
SOURCE_MANIFEST.json lists upstream provenance and hashes.

Node.js 20+ is sufficient for the commands below. No npm install is needed.

    node task_support/build.cjs
    node task_support/baseline.cjs

The first command generates task_support/dist/index.html and its JS/CSS.
Open index.html in a browser to use the existing two-column block navigation.
Edit task_support/browser.html when adding controls; regenerate after source edits.
The adapter handles this source tree's static CommonJS, CSS and worker imports.
It does not provide a general webpack replacement. The CodeMirror runtime is
vendored under vendor/codemirror (5.65.12, MIT, within upstream's declared range).
The original lockfile resolves CodeMirror 5.65.16; this offline entry does not
execute that lockfile or upstream's development/webpack scripts.

The second command executes original diff, parser, virtual-document and view
navigation code. It uses controlled CodeMirror import and editor boundaries for
Node-only checks. It does not instantiate a browser DOM or assert visual layout.
The original Karma/Chai test suite is preserved, but its dev dependencies are not
part of this offline closure. Do not run npm ci as an offline setup step.

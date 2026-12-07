Glide direction workspace

Node.js >=22 and a locally installed Chrome/Chromium are required. Set CHROME_BIN if it is not in a standard location. No package installation or network download is needed. The host only serves files from this directory on a loopback port and resolves the upstream extensionless JavaScript imports by appending .js; it does not transform the production source.

node support/run.mjs baseline
node support/run.mjs serve
node support/run.mjs target

serve prints the local URL for demo/direction.html. target requires test/direction.browser.js exporting async run(check). Assertions need unique descriptive labels, at least 20 total, spanning input/, transport/, controls/, transition/, responsive/. A missing/empty file, failed assertion or missing group fails the command. support/existing.browser.js exercises real Glide source, DOM layout, mouse/keyboard input and clone wrapping. It does not implement direction transport.

Production src and entry/entry-complete.js are retained from Glide under LICENSE. support/layout.css is a plain CSS translation of the included core SCSS plus fixture styling. Production module edits take effect directly in both the demo and browser checks; no dist bundle is substituted.

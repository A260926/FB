This support uses the unmodified upstream source and existing browser specs.
It avoids installing upstream publishing and release tooling.

Install: `npm ci --prefix task_support --ignore-scripts`.
Existing minimal behavior: `node task_support/browser.mjs --build-only && node task_support/baseline.cjs`.
The first command bundles the real editor, CodeMirror, upstream specs and a Blob Worker with esbuild;
the second executes the production diff engine and normal-form coordinate parser.
Neither implements multi-block selection, preview or history behavior.

Existing browser suite: `node task_support/browser.mjs`.
Future selection feature: `node task_support/browser.mjs --target`.
Target mode requires `test/merge-selection.spec.js` and at least four passing cases from that file,
alongside the existing upstream suite. Missing files, zero tests, failures and pending cases fail.
Use installed Google Chrome, or set `CHROME_BIN` to a compatible Chromium executable.
No browser is downloaded by this support.

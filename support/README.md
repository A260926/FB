# Source checks

Production has no npm runtime dependencies. The added normal-path checker uses
jsdom 25.0.1 and its 59 transitive packages, locked in tools/package-lock.json:

```
npm ci --prefix support/tools --ignore-scripts --no-audit --no-fund --cache .npm-cache
node support/dom-baseline.mjs
```

The DOM baseline uses deterministic rectangles and hit-testing to exercise the
existing fallback move, arrays, sort, indices, identity and listeners. It also
checks the browser-platform slot assignment provided by jsdom. It does not test
new slot-mode functionality or real rendering. dom-build.mjs copies the complete
production src/plugins tree, replaces only the package version JSON import with
its literal value, and marks those copies as ES modules. No production behavior
is rewritten. Generated .dom-modules/ is disposable.

For real-browser execution, install Chrome or Chromium and set CHROME_BIN to its
executable (the default is the standard macOS Google Chrome path):

```
node support/browser.mjs baseline
node support/browser.mjs target
```

The target command actually imports tests/slot-mode.browser.js and runs its
exported asynchronous run({Sortable,check,drag}). That file is to be added with
the implementation. check accepts (boolean, message). drag accepts a source DOM
element and a destination {x,y} in client coordinates and sends mouse input over
CDP. At least one check must execute. Assertions throw on failure. The HTTP
server serves the production sources, replacing only the same version import.
No external service or account is used. The normal fixture is also available in
support/baseline.browser.js. The upstream TestCafe suites remain untouched;
their tooling is not installed by the commands above.

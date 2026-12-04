This support directory exercises existing React Modal production code under jsdom 26.1.0.
It does not implement asynchronous close confirmation. Upstream Chrome/Karma tests
remain unmodified and require a browser which can launch in the host environment.
Run from the repository root: npm ci --ignore-scripts && npm --prefix task_support ci --ignore-scripts
Then: NODE_ENV=test BABEL_DISABLE_CACHE=1 node task_support/baseline.cjs
jsdom is a baseline-only development dependency, not a production runtime dependency.

## Close-request verification (local, no browser port needed)

The asynchronous `beforeRequestClose` / `requestClose()` feature also has two
jsdom-based checks used when Karma/Chrome cannot bind a local port in the
sandbox. The authoritative browser suite is `specs/Modal.closeRequest.spec.js`,
run with `npm run test:close-request` (Karma + ChromeHeadless).

1. Imperative scenario matrix against `src` (no webpack build needed):

       NODE_ENV=test BABEL_DISABLE_CACHE=1 node task_support/close-request.verify.cjs

2. The real Karma spec bundle executed by a small Mocha shim. Build the bundle
   first (webpack 4 on Node 17+ needs the legacy OpenSSL provider) and run:

       NODE_OPTIONS=--openssl-legacy-provider NODE_ENV=test \
         node_modules/.bin/webpack --config scripts/webpack.close-request.config.js
       node task_support/close-request.spec-run.cjs

3. The built dual-modal example (`examples/close_request`) driven end-to-end:

       NODE_OPTIONS=--openssl-legacy-provider NODE_ENV=test \
         node_modules/.bin/webpack --config scripts/webpack.config.js
       node task_support/close-request.example-run.cjs

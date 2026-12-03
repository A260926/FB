This support directory exercises existing React Modal production code under jsdom 26.1.0.
It does not implement asynchronous close confirmation. Upstream Chrome/Karma tests
remain unmodified and require a browser which can launch in the host environment.
Run from the repository root: npm ci --ignore-scripts && npm --prefix task_support ci --ignore-scripts
Then: NODE_ENV=test BABEL_DISABLE_CACHE=1 node task_support/baseline.cjs
jsdom is a baseline-only development dependency, not a production runtime dependency.

Baseline-only DOM support (jsdom 26.1.0). No createHotkeys/dispose implementation.
Run npm ci --ignore-scripts then npm --prefix task_support ci --ignore-scripts.
Build production bundles with npm run build:lib; run node task_support/baseline.cjs.
jsdom is a development check dependency, not an application runtime dependency.

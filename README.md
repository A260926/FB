# WindowScroller workspace

Node.js 20+ is required. All runtime/compiler packages are under vendor/node_modules;
no dependency installation is needed. Run `node --test tests/baseline.test.cjs`.
This runs real WindowScroller -> List -> Grid SSR paths and compiles a real browser
example. It does not simulate DOM geometry or certify client scrolling behavior.
Run `node tools/demo.cjs`, then open http://127.0.0.1:4309/ in a real browser.
The controls move one mounted WindowScroller between A, null and B; the page and
other container subscriptions remain active. The example contains existing
upstream behavior, not a host-isolation implementation.

Source: https://github.com/bvaughn/react-virtualized
Commit: 14fcf1d446eb9fd6e20cfb94a9e35bb577914925 (v9.22.4), MIT.
Production source/**/*.js files are unchanged upstream. Test/example files requiring
upstream developer tooling are omitted. Credits in vendor/detectElementResize.js
are retained. Vendor package-lock.json records versions and tarball integrity.
Flow is stripped by Sucrase 3.35.1; esbuild-wasm 0.25.12 bundles the browser example.
React/ReactDOM 18.3.1, clsx 1.2.1, dom-helpers 5.2.1 and
react-lifecycles-compat 3.0.4 are bundled with their dependencies and licenses.

# Calendar source seed

Node.js 20+ and tar. All runtime/build dependencies, including portable esbuild-wasm, are bundled in vendor/runtime.tgz; no npm installation or account is needed. Source is FullCalendar v6.1.19 (MIT), with core, timegrid, daygrid, interaction and luxon3 retained unchanged. Vendor package licenses are inside the archive.

Install: `tar -xzf vendor/runtime.tgz`.
Existing behavior: `node scripts/build.mjs && node scripts/baseline.mjs`.
Browser: run build and open index.html; the script uses the same bundled source.
Future checks: `node scripts/demo.mjs` requires tests/elapsed-axis.test.mjs with at least five passing Node test cases (no skipped or todo cases). This test file is intentionally absent from the starting source. The helper rebuilds production code first. DOM setup is in scripts/dom.mjs; it does not simulate geometry.

The small build adapter expands upstream package-name/version templates and uses TypeScript assignment-style class fields. It bundles the original CSS imports (stripping upstream inline comments) and TypeScript without changing source files.

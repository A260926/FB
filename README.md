Requires Node.js 22+ and Chrome/Chromium (set CHROME_BIN when not auto-detected).
Run `node tools/serve.mjs` and open the printed loopback URL. Source modules are compiled in memory using the bundled TypeScript 5.7.3 compiler; no package install or internet is used.
`node tools/run.mjs tests/baseline.browser.mjs` checks existing behavior in a real browser.
`node tools/run.mjs examples/repro.browser.mjs` prints the current focus transitions.
Implement changes in src/ and add tests/virtual-focus.browser.mjs exporting a default async function that throws on failure; run `node tools/run.mjs tests/virtual-focus.browser.mjs`.
Browser test runner blocks every non-loopback page resource through CDP Fetch interception. Browser profile is temporary. The two trees use examples/nodes.json, including 160 Design note rows.

Requires Node.js 22+ and Chrome/Chromium; use CHROME_BIN when needed.
Run `node tools/serve.mjs`, open the printed URL and drag cards between the two columns. Both lists and the outer frame scroll. Nested geometry uses positive non-uniform scale and borders; Plain geometry is a control case.
`node tools/run.mjs tests/baseline.browser.mjs` exercises the actual fallback drag, DOM reordering and public callbacks in Chromium.
`node tools/run.mjs examples/repro.browser.mjs` reports pick-point displacement before/after ancestor scrolling.
Add tests/nested-scroll.browser.mjs exporting an async default function, throw on contract failures, and run `node tools/run.mjs tests/nested-scroll.browser.mjs`.
No package install is required. src and AutoScroll are fixed upstream source. The loopback server only replaces the package.json version import with its literal metadata value; production algorithms remain untouched. The CDP runner blocks resources outside its own loopback origin. Browser binary is a platform prerequisite, not a bundled dependency.

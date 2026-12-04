/* eslint-disable no-console */
// Runs the drag-handle component tests from test/height-drag.tsx.
//
// - Bundles the test together with the component source using esbuild.
// - Provides jsdom globals and a layout stub (test/layout-dom.cjs).
// - Exits non-zero when an assertion fails.

const path = require('node:path');
const fs = require('node:fs');
const esbuild = require('esbuild');
const { createDom } = require('./layout-dom.cjs');

const ROOT = path.resolve(__dirname, '..');
// Keep build artifacts inside the repo so the test works without a writable
// temp directory outside it.
const OUTPUT = path.resolve(ROOT, '.tmp', 'height-drag-test.mjs');

async function build() {
  await esbuild.build({
    entryPoints: [path.resolve(__dirname, 'height-drag.tsx')],
    bundle: true,
    platform: 'node',
    format: 'esm',
    target: 'node20',
    outfile: OUTPUT,
    logLevel: 'silent',
    define: { 'process.env.NODE_ENV': '"development"' },
  });
}

function setupGlobals() {
  const dom = createDom();

  global.window = dom.window;
  global.document = dom.window.document;
  global.navigator = dom.window.navigator;
  global.HTMLElement = dom.window.HTMLElement;
  global.Element = dom.window.Element;
  global.Node = dom.window.Node;
  global.Event = dom.window.Event;
  global.PointerEvent = dom.window.PointerEvent;
  global.KeyboardEvent = dom.window.KeyboardEvent;
  global.requestAnimationFrame = dom.window.requestAnimationFrame.bind(dom.window);
  global.cancelAnimationFrame = dom.window.cancelAnimationFrame.bind(dom.window);
  global.IS_REACT_ACT_ENVIRONMENT = true;

  dom.window.matchMedia = (query) => ({
    matches: false,
    media: query,
    onchange: null,
    addListener() {},
    removeListener() {},
    addEventListener() {},
    removeEventListener() {},
    dispatchEvent() {
      return false;
    },
  });
}

async function main() {
  fs.mkdirSync(path.dirname(OUTPUT), { recursive: true });
  setupGlobals();
  await build();

  const module = await import(`${OUTPUT}?t=${Date.now()}`);
  await module.runTests();

  // jsdom keeps timers and event sources alive; exit explicitly once all
  // checks passed so a stray timer cannot keep the process running.
  process.exit(0);
}

main().catch((error) => {
  console.error(error);
  process.exit(1);
});

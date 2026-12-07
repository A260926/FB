// Mirrors the pre-existing Cypress suite (cypress/e2e/animate-height.cy.js)
// against the real component in jsdom, so the classic animation behaviour
// keeps having an automated check in environments where Cypress can't run.
//
// This file is picked up by test/height-drag/run.mjs.

import assert from 'node:assert/strict';
import React from 'react';
import { createEnvironment, installGlobals, uninstallGlobals, setGeometry } from './environment.mjs';

globalThis.IS_REACT_ACT_ENVIRONMENT = true;

const env = createEnvironment();
installGlobals(env);

const { createRoot } = await import('react-dom/client');
const { act } = React;
const AnimateHeight = (await import('../../src/index.tsx')).default;

const duration = 100;
const log = [];
const contentRef = React.createRef();
const container = env.document.createElement('div');
env.document.body.appendChild(container);
let setHeight;

function App() {
  const [height, setHeightState] = React.useState(0);
  setHeight = setHeightState;

  return React.createElement(
    AnimateHeight,
    {
      id: 'legacy',
      height,
      duration,
      contentRef,
      onHeightAnimationStart: (value) => log.push(['start', value]),
      onHeightAnimationEnd: (value) => log.push(['end', value]),
    },
    React.createElement('div', { id: 'legacy-content' }, 'text'),
  );
}

let root;
act(() => {
  root = createRoot(container);
  root.render(React.createElement(App));
});

const panel = container.querySelector('#legacy');
const content = contentRef.current;
setGeometry(content, { height: 300 });

function discreteHeight() {
  return parseFloat(panel.style.height);
}

async function wait(ms) {
  await act(async () => {
    await new Promise((resolve) => setTimeout(resolve, ms));
  });
}

assert.equal(discreteHeight(panel), 0);
assert.match(panel.className, /rah-static--height-zero/);

// 0 -> auto
act(() => setHeight('auto'));
await wait(70);
assert.match(panel.className, /rah-animating--to-height-auto/);
assert.equal(content.style.display, '');
await wait(duration + 80);
assert.equal(panel.style.height, 'auto');
assert.match(panel.className, /rah-static--height-auto/);
assert.equal(panel.getAttribute('aria-hidden'), 'false');
// For 0 -> auto the component reports the measured pixel height for both
// callbacks (and then settles the inline style at `auto`).
assert.deepEqual(
  log.map((entry) => entry[1]),
  [300, 300],
);

// auto -> 0
log.length = 0;
act(() => setHeight(0));
await wait(10);
assert.match(panel.className, /rah-animating--up/);
await wait(duration + 80);
assert.equal(discreteHeight(panel), 0);
assert.match(panel.className, /rah-static--height-zero/);
assert.equal(panel.getAttribute('aria-hidden'), 'true');
assert.equal(content.style.display, 'none');
// auto -> 0 starts from a fixed pixel height, so both callbacks report 0.
assert.deepEqual(
  log.map((entry) => entry[1]),
  [0, 0],
);

// 0 -> 100
log.length = 0;
act(() => setHeight(100));
await wait(10);
assert.match(panel.className, /rah-animating--down/);
assert.match(panel.className, /rah-animating--to-height-specific/);
await wait(duration + 80);
assert.equal(discreteHeight(panel), 100);
assert.match(panel.className, /rah-static--height-specific/);
assert.equal(content.style.display, '');
assert.deepEqual(
  log.map((entry) => entry[1]),
  [100, 100],
);

// 100 -> '50%'
log.length = 0;
act(() => setHeight('50%'));
await wait(duration + 80);
assert.equal(panel.style.height, '50%');
assert.equal(panel.getAttribute('aria-hidden'), 'false');
assert.deepEqual(
  log.map((entry) => entry[1]),
  ['50%', '50%'],
);

act(() => {
  root.unmount();
});

uninstallGlobals();
env.destroy();

console.log('LEGACY_PARITY assertions passed=18 component=src/index.tsx');

// Smoke test for docs/sidebar-drag.tsx: renders the real page component in
// jsdom and drives a drag through it. This guards the docs example from
// drifting away from the component API.

import assert from 'node:assert/strict';
import React from 'react';
import { createEnvironment, installGlobals, uninstallGlobals, setGeometry } from './environment.mjs';

globalThis.IS_REACT_ACT_ENVIRONMENT = true;

const env = createEnvironment();
installGlobals(env);

const { createRoot } = await import('react-dom/client');
const { act } = React;
const SidebarExample = (await import('../../docs/sidebar-drag.tsx')).default;

const container = env.document.createElement('div');
env.document.body.appendChild(container);

act(() => {
  globalThis.__docsRoot = createRoot(container);
  globalThis.__docsRoot.render(React.createElement(SidebarExample));
});

const panel = container.querySelector('#sidebar-detail');
const handle = container.querySelector('#sidebar-drag-handle');
const content = panel.firstElementChild;
const status = container.querySelector('#sidebar-status');

assert.ok(panel, 'docs example renders the panel');
assert.ok(handle, 'docs example renders the handle outside the panel');
assert.equal(panel.contains(handle), false, 'handle must not be inside the collapsible content');

setGeometry(content, { height: 260 });

function fire(type, init = {}) {
  act(() => {
    env.firePointer(handle, type, { clientY: 0, ...init });
  });
}

// The panel starts at 120px.
assert.equal(parseFloat(panel.style.height), 120);

fire('pointerdown', { clientY: 300 });
assert.equal(panel.style.transition, 'none', 'preview has no transition');

fire('pointermove', { clientY: 350 });
assert.equal(parseFloat(panel.style.height), 170);

fire('pointerup', { clientY: 350 });
assert.equal(parseFloat(panel.style.height), 170, 'page adopted the candidate');
assert.match(status.textContent, /Adopted 170px/);

await act(async () => {
  await new Promise((resolve) => setTimeout(resolve, 100));
});

// Drag while the page collapses the panel: the page request wins, and the late
// release must not commit a candidate.
fire('pointerdown', { clientY: 300 });
fire('pointermove', { clientY: 400 });
assert.equal(parseFloat(panel.style.height), 260, 'clamped to natural height');

act(() => {
  container.querySelector('#sidebar-detail-toggle').click();
});

assert.equal(panel.style.transition === 'none', false, 'preview terminated');
assert.equal(parseFloat(panel.style.height), 0, 'page request wins');

fire('pointerup', { clientY: 400 });
assert.doesNotMatch(status.textContent, /Adopted 260px/, 'late release does not commit');

act(() => {
  globalThis.__docsRoot.unmount();
});

uninstallGlobals();
env.destroy();

console.log('DOCS_SIDEBAR assertions passed=1 component=docs/sidebar-drag.tsx');

'use strict';

/*
 * Workbench overlay example.
 *
 * The workbench shell owns the floating-layer container; the page renders its popup into that
 * container with createPortal. One click produces three independent records:
 *
 *   source  - delegated synthetic handlers in the page's own component tree (the logical chain)
 *   shell   - delegated synthetic handlers of the application that physically owns the container
 *   native  - raw addEventListener listeners, which still see the untouched browser event path
 *
 * Run with: node examples/workbench-overlay.cjs
 * (it rebuilds the local packages first, exactly like support/run.cjs)
 */

require('../support/build.cjs')();

const { document: doc, makeEvent } = require('../support/environment.cjs');
const {
  render,
  createPortal,
  newVNode,
} = require('../.task-build/inferno/index.js');
const { VNodeFlags } = require('../.task-build/inferno-vnode-flags/index.js');

const el = (tag, children, props = null, key = null) =>
  newVNode(VNodeFlags.HtmlElement, tag, null, children, props, key);

const sourceLog = [];
const shellLog = [];
const nativeLog = [];

// --- The shell application: it owns the workbench and the floating-layer container -----------
const shellRoot = doc.createElement('div');
shellRoot.className = 'shell-root';
doc.body.appendChild(shellRoot);

render(
  el('div', [
    el(
      'div',
      [
        el('button', 'shell action', {
          onClick: () => shellLog.push('shell-button (shell app)'),
        }),
        // The floating layer: page popups are portaled into this shell-owned element.
        // Its delegated handler only fires for the shell's own nodes, never for portal content.
      ],
      { onClick: () => shellLog.push('overlay-host (shell app)') },
    ),
  ]),
  shellRoot,
);

const overlayHost = shellRoot.firstChild.firstChild;

// Native listeners keep receiving the ordinary browser bubbling path, unchanged by Inferno.
overlayHost.addEventListener('click', (event) => {
  nativeLog.push(
    `native host listener (target=${event.target.textContent.trim()})`,
  );
});
doc.addEventListener('click', (event) => {
  nativeLog.push(
    `native document listener (target=${event.target.textContent.trim()})`,
  );
});

// --- The page application: its popup is portaled into the shell's floating layer --------------
const pageRoot = doc.createElement('div');
pageRoot.className = 'page-root';
doc.body.appendChild(pageRoot);

render(
  el(
    'section',
    createPortal(
      el(
        'div',
        el('button', 'open popup', {
          onClick: () => sourceLog.push('popup button (source page)'),
        }),
        { onClick: () => sourceLog.push('popup overlay (source page)') },
      ),
      overlayHost,
    ),
    { onClick: () => sourceLog.push('page section (source page)') },
  ),
  pageRoot,
);

const popupButton = overlayHost.querySelectorAll('button')[1];
const shellButton = overlayHost.querySelectorAll('button')[0];

function show(title) {
  console.log('\n=== ' + title + ' ===');
  console.log('source (synthetic, logical chain):', sourceLog.length ? sourceLog : '(none)');
  console.log('shell  (synthetic, container owner):', shellLog.length ? shellLog : '(none)');
  console.log('native (raw browser propagation):', nativeLog.length ? nativeLog : '(none)');
}

// Click the portal button: synthetic handlers follow the source tree, native listeners still
// observe the physical path through the shell container.
popupButton.dispatchEvent(makeEvent('click', { bubbles: true, cancelable: true }));
show('click on the portaled popup button');

sourceLog.length = 0;
shellLog.length = 0;
nativeLog.length = 0;

// Click the shell's own button: ordinary delegated handling for a node that genuinely belongs
// to the shell application still works.
shellButton.dispatchEvent(makeEvent('click', { bubbles: true, cancelable: true }));
show('click on the shell application button');

render(null, pageRoot);
render(null, shellRoot);

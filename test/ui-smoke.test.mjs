/**
 * Headless smoke check for the DOM binding layer.
 *
 * Runs WorkbenchApp against a tiny in-memory DOM/Canvas stub so the wiring
 * (equations list, equilibrium table, continuation timer, failure panel,
 * system switch) is exercised by `npm test` without a browser.
 */

import test from 'node:test';
import assert from 'node:assert/strict';

function makeContext() {
  const noop = () => {};
  return {
    setTransform: noop, save: noop, restore: noop, beginPath: noop, moveTo: noop,
    lineTo: noop, arc: noop, fill: noop, stroke: noop, fillRect: noop, strokeRect: noop,
    closePath: noop, setLineDash: noop, fillText: noop, clearRect: noop, translate: noop,
    rotate: noop, quadraticCurveTo: noop, bezierCurveTo: noop, ellipse: noop, rect: noop,
    measureText: () => ({ width: 40 }),
    getTransform: () => ({ a: 1, d: 1 }),
    lineWidth: 1, globalAlpha: 1, font: '', textAlign: 'left', textBaseline: 'alphabetic',
  };
}

function makeElement(tag = 'div', id = '') {
  const element = {
    tagName: tag, id, children: [], _listeners: {}, _rows: [],
    textContent: '', value: '', checked: true, dataset: {}, style: {},
    hidden: false, disabled: false, className: '', clientWidth: 640, clientHeight: 420,
  };
  let html = '';
  Object.defineProperty(element, 'innerHTML', {
    get: () => html,
    // Real tables drop their rows when innerHTML is assigned; mirror that so
    // repeated renders replace rather than accumulate rows.
    set: (value) => {
      html = String(value);
      if (html === '') element._rows.length = 0;
    },
  });
  element.append = (...children) => { element.children.push(...children); };
  element.addEventListener = (type, fn) => { (element._listeners[type] ??= []).push(fn); };
  element.removeEventListener = () => {};
  element.dispatch = (type) => (element._listeners[type] ?? []).forEach((fn) => fn({ target: element }));
  element.querySelector = (selector) => globalThis.__select(selector);
  element.querySelectorAll = () => [];
  element.insertRow = () => {
    const row = makeElement('tr');
    row.insertCell = () => {
      const cell = makeElement('td');
      row.children.push(cell);
      return cell;
    };
    element._rows.push(row);
    return row;
  };
  element.setAttribute = () => {};
  element.getBoundingClientRect = () => ({ left: 0, top: 0, width: 640, height: 420 });
  element.setPointerCapture = () => {};
  element.releasePointerCapture = () => {};
  element.getContext = (kind) => (kind === '2d' ? makeContext() : null);
  return element;
}

function installDom() {
  globalThis.__nodes = new Map();
  globalThis.__nodes.set('#document-body', makeElement('body'));
  globalThis.__select = (selector) => {
    if (!globalThis.__nodes.has(selector)) {
      globalThis.__nodes.set(selector, makeElement('div', selector));
    }
    return globalThis.__nodes.get(selector);
  };
  globalThis.document = {
    readyState: 'complete',
    body: globalThis.__nodes.get('#document-body'),
    activeElement: null,
    createElement: (tag) => makeElement(tag),
    addEventListener: () => {},
    querySelector: (selector) => globalThis.__select(selector),
  };
  globalThis.window = {
    devicePixelRatio: 2,
    addEventListener: () => {},
    matchMedia: () => ({ matches: false }),
  };
  globalThis.requestAnimationFrame = (fn) => { fn(); return 1; };
  globalThis.ResizeObserver = class { observe() {} disconnect() {} };
  globalThis.setInterval = () => 0;
  globalThis.clearInterval = () => {};
}

test('DOM binding renders systems, tables, continuation and failure banner', async () => {
  installDom();
  const { WorkbenchSession } = await import('../src/session.js');
  const { WorkbenchApp } = await import('../ui/app.js');

  const root = globalThis.document.body;
  const session = new WorkbenchSession('saddleNode');
  const app = new WorkbenchApp(root, session);

  // Full equations are listed, not an expression input.
  const equationsHtml = root.querySelector('#equations').innerHTML;
  assert.match(equationsHtml, /μ − x²/);
  assert.match(equationsHtml, /−y/);
  assert.equal(root.querySelector('#equations').children.length, 0); // innerHTML path
  assert.equal(root.querySelector('#system-select')._listeners.change.length, 1);

  // Equilibrium table has one row per equilibrium (2 at μ = 1).
  app.renderAll();
  assert.equal(root.querySelector('#equilibria-body')._rows.length, 2);

  // Row 0 selected through the session, then run continuation.
  session.selectEquilibriumAt(0);
  app.toggleContinuationRun();
  for (let i = 0; i < 25; i += 1) app.continuationTick();
  assert.ok(session.branch.entries.length > 5);
  assert.equal(root.querySelector('#continuation-status').dataset.state, 'ok');
  assert.ok(root.querySelector('#branch-summary').textContent.includes('收敛点'));

  // Force a failure and confirm the last converged point + reason are shown.
  session.startContinuation({ direction: -1, ds: 0.1, maxPoints: 1 });
  app.continuationTick();
  const statusHtml = root.querySelector('#continuation-status').innerHTML;
  assert.match(statusHtml, /失败，已停在最后一个收敛点/);
  assert.match(statusHtml, /最大点数/);
  assert.match(statusHtml, /弧长/);

  // Switching systems updates equations and clears continuation.
  root.querySelector('#system-select').value = 'hopf';
  root.querySelector('#system-select').dispatch('change');
  assert.equal(app.session.systemId, 'hopf');
  assert.match(root.querySelector('#equations').innerHTML, /μx − y/);
  assert.equal(app.session.branch, null);
});

test('changing step size and direction through the controls reaches the run', async () => {
  installDom();
  const { WorkbenchSession } = await import('../src/session.js');
  const { WorkbenchApp } = await import('../ui/app.js');

  const root = globalThis.document.body;
  const session = new WorkbenchSession('saddleNode', { mu: 1 });
  const app = new WorkbenchApp(root, session);
  session.selectEquilibriumAt(0);
  app.renderAll();

  // Choose the positive-μ direction and a 0.3 step through the inputs.
  const direction = root.querySelector('#continuation-direction');
  direction.value = 'positive';
  direction.dispatch('change');
  assert.equal(session.branchDirection, 1);
  const dsInput = root.querySelector('#continuation-ds');
  dsInput.value = '0.3';
  dsInput.dispatch('change');
  assert.equal(session.branchDs, 0.3);

  app.toggleContinuationRun();
  for (let i = 0; i < 5; i += 1) app.continuationTick();
  assert.ok(session.branch.entries.length > 2);
  // Continuing toward larger μ from the right branch never folds.
  assert.equal(session.branch.folds.length, 0);
  assert.ok(session.branch.points.every((point) => point.mu > 0.5));

  // A step-size failure at an artificially small budget must pause the run,
  // keep the iterator's last point, and leave the run resumable.
  app.stopContinuation();
  const last = session.branch.current.point;
  const outcome = session.startContinuation({
    direction: 1,
    ds: 1,
    maxPoints: 1,
    maxAttempts: 1,
    maxIterations: 1,
  });
  assert.equal(outcome.ok, true);
  const failed = session.stepContinuation();
  assert.equal(failed.ok, false);
  assert.equal(session.branchRunning, false);
  assert.equal(failed.lastConvergedPoint.arclength, 0);
  assert.ok(failed.failure.reason);
  assert.ok(last.mu > 0.5);
});

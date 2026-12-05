/**
 * Rendering sanity checks with a recording 2D-context.
 *
 * The real browser is the final authority on visuals, but these tests catch
 * geometry bugs that produce NaN/Infinity coordinates or empty projections
 * for either built-in system and every parameter value we offer.
 */

import test from 'node:test';
import assert from 'node:assert/strict';
import { PhasePlaneRenderer } from '../ui/phase-plane.js';
import { BifurcationRenderer } from '../ui/bifurcation.js';
import { WorkbenchApp } from '../ui/app.js';
import { WorkbenchSession } from '../src/session.js';

const NUMERIC_METHODS = new Set([
  'moveTo', 'lineTo', 'arc', 'fillRect', 'strokeRect', 'rect', 'fillText',
  'setTransform', 'translate', 'rotate', 'scale', 'ellipse', 'quadraticCurveTo',
  'bezierCurveTo', 'setLineDash', 'clearRect',
]);

function makeCanvas() {
  const calls = [];
  const context = {};
  const record = (name) => (...args) => {
    if (!NUMERIC_METHODS.has(name)) return undefined;
    for (const value of args) {
      if (Array.isArray(value)) {
        for (const item of value) {
          assert.ok(Number.isFinite(item), `${name} array argument ${item}`);
        }
      } else if (typeof value === 'number') {
        assert.ok(Number.isFinite(value), `${name} numeric argument ${value}`);
      } else if (typeof value !== 'string' && value !== undefined && value !== null) {
        calls.push({ name, value });
      }
    }
    return undefined;
  };
  for (const name of [
    'setTransform', 'save', 'restore', 'beginPath', 'moveTo', 'lineTo', 'arc', 'fill',
    'stroke', 'fillRect', 'strokeRect', 'closePath', 'setLineDash', 'fillText',
    'clearRect', 'translate', 'rotate', 'scale', 'ellipse', 'quadraticCurveTo',
    'bezierCurveTo', 'rect', 'clip',
  ]) {
    context[name] = record(name);
  }
  context.measureText = () => ({ width: 40 });
  context.getTransform = () => ({ a: 1, d: 1 });
  const canvas = {
    width: 0, height: 0, style: {},
    getContext: () => context,
  };
  return { canvas, context };
}

test('phase-plane world/screen conversion round-trips', () => {
  const { canvas } = makeCanvas();
  const renderer = new PhasePlaneRenderer(canvas);
  renderer.resize(640, 420, 1);
  renderer.setView({ minX: -3.1, maxX: 3.1, minY: -3.1, maxY: 3.1 });
  for (const point of [
    { x: 0, y: 0 },
    { x: 2.5, y: -1.7 },
    { x: -3.0, y: 3.0 },
  ]) {
    const screen = renderer.worldToScreen(point.x, point.y);
    const world = renderer.screenToWorld(screen.x, screen.y);
    assert.ok(Math.abs(world.x - point.x) < 1e-9);
    assert.ok(Math.abs(world.y - point.y) < 1e-9);
  }
  // Origin must be inside the plot when the view contains it.
  const area = renderer.plotArea();
  const origin = renderer.worldToScreen(0, 0);
  assert.ok(origin.x > area.x && origin.x < area.x + area.width);
  assert.ok(origin.y > area.y && origin.y < area.y + area.height);
});

test('phase-plane hit testing picks the nearest initial point', () => {
  const { canvas } = makeCanvas();
  const renderer = new PhasePlaneRenderer(canvas);
  renderer.resize(640, 420, 1);
  renderer.setView({ minX: -3.1, maxX: 3.1, minY: -3.1, maxY: 3.1 });
  const points = {
    A: { id: 'A', x: 1.55, y: 0.75, color: '#2f9e44' },
    B: { id: 'B', x: -0.55, y: 0.75, color: '#e8590c' },
  };
  const a = renderer.worldToScreen(1.55, 0.75);
  assert.equal(renderer.hitTestInitial(a.x, a.y, points, ['A', 'B'])?.id, 'A');
  const b = renderer.worldToScreen(-0.55, 0.75);
  assert.equal(renderer.hitTestInitial(b.x, b.y, points, ['A', 'B'])?.id, 'B');
  assert.equal(renderer.hitTestInitial(10, 10, points, ['A', 'B']), null);
});

test('bifurcation projection is finite across the full parameter range', () => {
  const { canvas } = makeCanvas();
  const renderer = new BifurcationRenderer(canvas);
  renderer.resize(640, 320, 1);
  for (const range of [
    { muMin: -2, muMax: 2, xMin: -3, xMax: 3 },
    { muMin: -12, muMax: 12, xMin: -4, xMax: 4 },
    { muMin: 0, muMax: 0.001, xMin: -0.01, xMax: 0.01 },
  ]) {
    renderer.setRange(range);
    for (const mu of [range.muMin, (range.muMin + range.muMax) / 2, range.muMax]) {
      const screen = renderer.muToScreen(mu, 0);
      assert.ok(Number.isFinite(screen.x) && Number.isFinite(screen.y));
    }
  }
  // Degenerate-looking but valid range (tiny span) must not divide by zero.
  renderer.setRange({ muMin: 1, muMax: 1, xMin: 0, xMax: 0 });
  const point = renderer.muToScreen(1, 0);
  assert.ok(Number.isFinite(point.x) && Number.isFinite(point.y));
});

test('full render sweep emits only finite canvas geometry', async () => {
  installDomWithRecordingContext();
  const session = new WorkbenchSession('saddleNode');
  const root = globalThis.document.body;
  const app = new WorkbenchApp(root, session);

  const sweep = (systemId, mus) => {
    session.setSystem(systemId);
    app.bifurcation.autoRange = true;
    for (const mu of mus) {
      session.setMu(mu);
      app.equilibriumCache = null;
      app.renderAll();
    }
  };

  sweep('saddleNode', [-2, -0.1, 0, 1e-9, 0.01, 0.5, 1, 2]);
  sweep('hopf', [-2, -0.5, -1e-9, 0, 1e-9, 0.5, 1, 2]);

  // Continue both systems and re-render at each step.
  for (const [systemId, direction] of [['saddleNode', -1], ['hopf', -1]]) {
    session.setSystem(systemId);
    app.bifurcation.autoRange = true;
    app.renderAll();
    const eq = session.equilibria();
    if (!eq.length) continue;
    session.selectEquilibriumAt(0);
    assert.equal(session.startContinuation({ direction, ds: 0.2 }).ok, true);
    for (let i = 0; i < 25; i += 1) {
      session.stepContinuation();
      app.renderAll();
      app.bifurcation.fitToBranch(session.branch);
      app.renderAll();
    }
  }

  // Every recorded numeric argument was asserted finite inside the recorder.
});

function installDomWithRecordingContext() {
  const nodes = new Map();
  const select = (selector) => {
    if (!nodes.has(selector)) nodes.set(selector, makeElement('div', selector));
    return nodes.get(selector);
  };
  const body = makeElement('body');
  globalThis.__selectNode = select;
  body.querySelector = select;
  globalThis.document = {
    readyState: 'complete',
    body,
    activeElement: null,
    createElement: (tag) => makeElement(tag),
    addEventListener: () => {},
    querySelector: select,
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

function makeElement(tag = 'div', id = '') {
  const { canvas, context } = makeCanvas();
  const element = {
    tagName: tag, id, children: [], _listeners: {}, _rows: [],
    textContent: '', value: '', checked: true, dataset: {}, style: {},
    hidden: false, disabled: false, className: '', clientWidth: 640, clientHeight: 420,
    _canvas: canvas,
    _context: context,
  };
  let html = '';
  Object.defineProperty(element, 'innerHTML', {
    get: () => html,
    set: (value) => {
      html = String(value);
      if (html === '') element._rows.length = 0;
    },
  });
  element.append = (...children) => { element.children.push(...children); };
  element.addEventListener = (type, fn) => { (element._listeners[type] ??= []).push(fn); };
  element.removeEventListener = () => {};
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
  element.getContext = () => context;
  element.getBoundingClientRect = () => ({ left: 0, top: 0, width: 640, height: 420 });
  element.setPointerCapture = () => {};
  element.releasePointerCapture = () => {};
  element.setAttribute = () => {};
  element.querySelector = (selector) => globalThis.__selectNode?.(selector);
  return element;
}

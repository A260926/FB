// End-to-end-ish DOM test for the editor's static panels, using a minimal
// hand-rolled DOM shim.  Exercises the drawing paths that do not require a
// real browser (list construction, lock grid, solve report rendering) against
// API response data produced by the Go solver (golden JSON captured here).

import assert from 'node:assert/strict';

// Very small DOM shim ------------------------------------------------------
class ClassList {
  constructor(node) { this.node = node; this.items = new Set(); }
  add(...names) { for (const n of names) if (n) this.items.add(n); }
  remove(...names) { for (const n of names) this.items.delete(n); }
  toggle(name, force) {
    const on = force === undefined ? !this.items.has(name) : force;
    if (on) this.items.add(name); else this.items.delete(name);
    return on;
  }
  contains(name) { return this.items.has(name); }
  get value() { return [...this.items].join(' '); }
  set value(v) { this.items = new Set(String(v).split(/\s+/).filter(Boolean)); }
}
class Node {
  constructor(tag) {
    this.tagName = String(tag).toUpperCase();
    this.children = [];
    this.parentNode = null;
    this.attributes = new Map();
    this.style = {};
    this.dataset = {};
    this._text = '';
    this.classList = new ClassList(this);
    this.value = '';
    this.checked = false;
    this.listeners = {};
    this._className = '';
    this.classNameGet = 0;
  }
  appendChild(child) { child.parentNode = this; this.children.push(child); return child; }
  removeChild(child) { const i = this.children.indexOf(child); if (i >= 0) this.children.splice(i, 1); child.parentNode = null; }
  get firstChild() { return this.children[0] || null; }
  set className(v) { this._className = String(v); this.classList.value = String(v); }
  get className() { return this._className; }
  setAttribute(k, v) {
    this.attributes.set(k, String(v));
    if (k === 'class') { this.className = String(v); this.classList.value = String(v); }
  }
  getAttribute(k) { return this.attributes.has(k) ? this.attributes.get(k) : null; }
  set textContent(v) { this._text = String(v); this.children = []; }
  get textContent() { return this._text + this.children.map((c) => c.textContent).join(''); }
  set innerHTML(v) { this._text = ''; this.children = []; }
  addEventListener(type, fn) { (this.listeners[type] ||= []).push(fn); }
  querySelector() { return null; }
  querySelectorAll() { return []; }
  set onchange(fn) { this.addEventListener('change', fn); }
}
class SVGNode extends Node {
  constructor(tag) { super(tag); this.namespaceURI = 'http://www.w3.org/2000/svg'; }
}
const registry = new Map();
globalThis.document = {
  getElementById(id) { return registry.get(id) || null; },
  createElement(tag) { return new Node(tag); },
  createElementNS(ns, tag) { return new SVGNode(tag); },
  querySelectorAll() { return []; },
  querySelector() { return null; },
  body: new Node('body'),
};
function register(id) { const n = new Node('div'); n.id = id; registry.set(id, n); return n; }
for (const id of [
  'svg-host', 'canvas', 'layer-routes', 'layer-edges', 'layer-nodes', 'layer-overlay',
  'legend', 'course-name', 'team-count', 'leg-count', 'course-desc', 'limits-live',
  'cp-count', 'cp-list', 'edge-count', 'edge-list', 'forbid-count', 'forbid-list',
  'leg-list', 'route-browser', 'lock-grid', 'lock-team', 'tool-hint', 'btn-fit', 'btn-del', 'btn-new', 'btn-import', 'btn-export', 'file-input', 'btn-reset-legs', 'btn-solve', 'btn-play-leg', 'btn-play-team', 'btn-stop', 'btn-clear-locks', 'btn-export', 'preview-team', 'preview-leg',
  'solve-state', 'solve-summary', 'usage-table', 'conflict-report', 'unbalanced-report',
  'toast', 'fixture-select', 'file-input', 'preview-readout', 'preview-steps', 'preview-teams',
]) register(id);

const { drawPanels } = await import('./render.js');
const { drawSolveResult } = await import('./report.js');

// Golden-ish solver response for the equal-total-but-unbalanced fixture.
const state = {
  scenario: {
    name: 'counterexample',
    course: {
      teams: 2,
      legs: [
        { number: 1, start: 'S', finish: 'F' },
        { number: 2, start: 'S', finish: 'F' },
      ],
      checkpoints: [
        { id: 'S', name: '起点', x: 0, y: 0 },
        { id: 'A', name: '北', x: 300, y: 100 },
        { id: 'B', name: '南', x: 300, y: 400 },
        { id: 'F', name: '终点', x: 600, y: 0 },
      ],
      edges: [
        { id: 'N1', from: 'S', to: 'A', length: 180, directions: ['forward'] },
        { id: 'N2', from: 'A', to: 'F', length: 180, directions: ['forward'] },
        { id: 'S1', from: 'S', to: 'B', length: 180, directions: ['forward'] },
        { id: 'S2', from: 'B', to: 'F', length: 180, directions: ['forward'] },
      ],
      forbiddenPairs: [],
    },
    locks: [
      { team: 1, leg: 1, routeId: 'L1:N1f>N2f' },
      { team: 1, leg: 2, routeId: 'L2:N1f>N2f' },
      { team: 2, leg: 1, routeId: 'L1:S1f>S2f' },
      { team: 2, leg: 2, routeId: 'L2:S1f>S2f' },
    ],
  },
  selection: { kind: null, id: null },
  routes: {
    ok: true,
    legs: [
      { leg: { number: 1, start: 'S', finish: 'F' }, routes: [
        { id: 'L1:N1f>N2f', length: 360, steps: [{ edgeId: 'N1', direction: 'forward' }] },
        { id: 'L1:S1f>S2f', length: 360, steps: [{ edgeId: 'S1', direction: 'forward' }] },
      ] },
      { leg: { number: 2, start: 'S', finish: 'F' }, routes: [
        { id: 'L2:N1f>N2f', length: 360, steps: [{ edgeId: 'N1', direction: 'forward' }] },
        { id: 'L2:S1f>S2f', length: 360, steps: [{ edgeId: 'S1', direction: 'forward' }] },
      ] },
    ],
  },
  routesStatus: 'ok',
  solveResult: {
    code: 'no-fair-combination',
    status: 'unsat',
    reason: '保留全部锁定项时不存在公平组合。',
    fairness: { criterion: 'per-edge-usage-counts', balanced: false, maxSpread: 2, sumSpread: 8 },
    locksPreserved: true,
    allLocksSatisfied: true,
    lengthCheck: { equalTotals: true, countsEqual: false, minTotal: 720, maxTotal: 720, detail: '' },
    solverSteps: 9,
    usage: [
      { edgeId: 'N1', from: 'S', to: 'A', directions: ['forward'], counts: [2, 0], max: 2, min: 0, spread: 2, balanced: false },
      { edgeId: 'N2', from: 'A', to: 'F', directions: ['forward'], counts: [2, 0], max: 2, min: 0, spread: 2, balanced: false },
      { edgeId: 'S1', from: 'S', to: 'B', directions: ['forward'], counts: [0, 2], max: 2, min: 0, spread: 2, balanced: false },
      { edgeId: 'S2', from: 'B', to: 'F', directions: ['forward'], counts: [0, 2], max: 2, min: 0, spread: 2, balanced: false },
    ],
    unbalancedEdges: [
      { edgeId: 'N1', from: 'S', to: 'A', directions: ['forward'], length: 180, teamCounts: [2, 0], spread: 2, commonValues: [1], unavoidable: false, forcedByLock: true, reason: '锁定迫使' },
      { edgeId: 'N2', from: 'A', to: 'F', directions: ['forward'], length: 180, teamCounts: [2, 0], spread: 2, commonValues: [1], unavoidable: false, forcedByLock: true, reason: '锁定迫使' },
      { edgeId: 'S1', from: 'S', to: 'B', directions: ['forward'], length: 180, teamCounts: [0, 2], spread: 2, commonValues: [1], unavoidable: false, forcedByLock: false, reason: '组合选择' },
      { edgeId: 'S2', from: 'B', to: 'F', directions: ['forward'], length: 180, teamCounts: [0, 2], spread: 2, commonValues: [1], unavoidable: false, forcedByLock: false, reason: '组合选择' },
    ],
    conflicts: {
      conflictLocks: [
        { team: 2, leg: 2, routeId: 'L2:S1f>S2f', invalidRoute: false, individuallyBlocking: false, inMinimalReleaseSet: true, reason: '属于最小释放候选' },
      ],
      individuallyBlockingLocks: [],
      minimalReleaseSet: [{ team: 2, leg: 2, routeId: 'L2:S1f>S2f' }],
      allLocksReleasedFair: true,
      intrinsicUnfairness: false,
      note: '求解器未自动删除或改写任何锁定。',
      evaluations: 7,
    },
    reference: {
      label: '最接近公平的合法组合',
      teams: [
        { team: 1, totalLength: 720, legs: [{ leg: 1, routeId: 'L1:N1f>N2f', length: 360 }] },
        { team: 2, totalLength: 720, legs: [{ leg: 1, routeId: 'L1:S1f>S2f', length: 360 }] },
      ],
    },
  },
};

drawPanels(state);
drawSolveResult(state);
const usage = registry.get('usage-table');
assert.ok(usage.textContent.includes('逐段累计使用次数'), 'usage heading');
assert.ok(usage.textContent.includes('N1'), 'usage edge');
const conflict = registry.get('conflict-report');
assert.ok(conflict.textContent.includes('最小释放候选'), 'conflict report');
assert.ok(conflict.textContent.includes('队2'), 'conflict lock named');
const unbalanced = registry.get('unbalanced-report');
assert.ok(unbalanced.textContent.includes('失衡路段'), 'unbalanced heading');
assert.ok(unbalanced.textContent.includes('锁定迫使'), 'forced verdict');

// Equal totals warning must be rendered.
const summary = registry.get('solve-summary');
const warnText = '总距离相等，但逐段使用次数不相等；本系统不会因为总距离相等就判定公平。';
assert.ok(summary.textContent.includes('总距离相等'), 'equal-total warning');

// Lock grid shows each team × leg.
const grid = registry.get('lock-grid');
assert.ok(grid.children.length === 2, 'two team cards');
const firstCard = grid.children[0];
assert.ok(firstCard.textContent.includes('队 1'), 'team card label');

assert.ok(registry.get('solve-state').classList.contains('unsat'), 'unsat pill');

console.log('EDITOR_TESTS_OK');

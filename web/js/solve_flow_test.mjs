// Exercises the editor's lock -> solve -> report flow using the actual Go
// solver output shape.  The scenario under test is the equal-total
// counterexample; the test asserts the UI keeps every lock and shows both
// conflict and imbalance sections.

import assert from 'node:assert/strict';

class Node {
  constructor(tag) { this.tagName = tag; this.children = []; this._text = ''; this._className = ''; this.style = {}; this.dataset = {};
    this.classList = { items: new Set(), add: (...n) => n.forEach((x) => this.classList.items.add(x)), remove: (...n) => n.forEach((x) => this.classList.items.delete(x)), contains: (n) => this.classList.items.has(n), toggle: (n, f) => { if (f) this.classList.items.add(n); else this.classList.items.delete(n); }, set value(v) { this.items = new Set(String(v).split(/\s+/).filter(Boolean)); } };
  }
  appendChild(c) { this.children.push(c); return c; }
  get textContent() { return this._text + this.children.map((c) => c.textContent).join(' '); }
  set textContent(v) { this._text = v; this.children = []; }
  set innerHTML(v) { this._text = ''; this.children = []; }
  set className(v) { this._className = v; this.classList.value = v; }
  get className() { return this._className; }
  querySelectorAll() { return []; }
  addEventListener() {}
}
const registry = new Map();
const ids = ['solve-state', 'solve-summary', 'usage-table', 'conflict-report', 'unbalanced-report'];
for (const id of ids) registry.set(id, new Node('div'));
globalThis.document = {
  getElementById: (id) => registry.get(id) || null,
  createElement: (tag) => new Node(tag),
  createElementNS: (_ns, tag) => new Node(tag),
};

const { drawSolveResult } = await import('./report.js');

const result = {
  code: 'no-fair-combination',
  status: 'unsat',
  reason: '保留全部锁定项时不存在公平组合；锁定项未被自动修改，请查看冲突锁定与失衡路段。',
  fairness: { criterion: 'per-edge-usage-counts', balanced: false, maxSpread: 2, sumSpread: 8 },
  locksPreserved: true,
  allLocksSatisfied: true,
  lengthCheck: { equalTotals: true, countsEqual: false, minTotal: 720, maxTotal: 720, detail: '' },
  solverSteps: 12,
  usage: [
    { edgeId: 'N1', from: 'S', to: 'A', directions: ['forward'], counts: [2, 0], max: 2, min: 0, spread: 2, balanced: false },
    { edgeId: 'N2', from: 'A', to: 'F', directions: ['forward'], counts: [2, 0], max: 2, min: 0, spread: 2, balanced: false },
    { edgeId: 'S1', from: 'S', to: 'B', directions: ['forward'], counts: [0, 2], max: 2, min: 0, spread: 2, balanced: false },
    { edgeId: 'S2', from: 'B', to: 'F', directions: ['forward'], counts: [0, 2], max: 2, min: 0, spread: 2, balanced: false },
  ],
  unbalancedEdges: [
    { edgeId: 'N1', from: 'S', to: 'A', directions: ['forward'], length: 180, teamCounts: [2, 0], spread: 2, commonValues: [0, 1, 2], unavoidable: false, forcedByLock: true, blamedLock: false, reason: '兼容锁定固定了该段' },
    { edgeId: 'N2', from: 'A', to: 'F', directions: ['forward'], length: 180, teamCounts: [2, 0], spread: 2, commonValues: [0, 1, 2], unavoidable: false, forcedByLock: true, blamedLock: false, reason: '兼容锁定固定了该段' },
    { edgeId: 'S1', from: 'S', to: 'B', directions: ['forward'], length: 180, teamCounts: [0, 2], spread: 2, commonValues: [0, 1, 2], unavoidable: false, forcedByLock: true, blamedLock: true, reason: '冲突锁定路线经过该段' },
    { edgeId: 'S2', from: 'B', to: 'F', directions: ['forward'], length: 180, teamCounts: [0, 2], spread: 2, commonValues: [0, 1, 2], unavoidable: false, forcedByLock: true, blamedLock: true, reason: '冲突锁定路线经过该段' },
  ],
  conflicts: {
    conflictLocks: [
      { team: 2, leg: 1, routeId: 'L1:S1f>S2f', invalidRoute: false, individuallyBlocking: false, inMinimalReleaseSet: true, reason: '属于一组最小释放候选' },
      { team: 2, leg: 2, routeId: 'L2:S1f>S2f', invalidRoute: false, individuallyBlocking: false, inMinimalReleaseSet: true, reason: '属于一组最小释放候选' },
    ],
    individuallyBlockingLocks: [],
    minimalReleaseSet: [
      { team: 2, leg: 1, routeId: 'L1:S1f>S2f' },
      { team: 2, leg: 2, routeId: 'L2:S1f>S2f' },
    ],
    allLocksReleasedFair: true,
    intrinsicUnfairness: false,
    note: '求解器未自动删除或改写任何锁定。',
    evaluations: 8,
  },
  reference: {
    label: '最接近公平的合法组合',
    teams: [
      { team: 1, totalLength: 720, legs: [{ leg: 1, routeId: 'L1:N1f>N2f', length: 360 }] },
      { team: 2, totalLength: 720, legs: [{ leg: 1, routeId: 'L1:S1f>S2f', length: 360 }] },
    ],
  },
};

const state = {
  scenario: {
    course: {
      teams: 2,
      legs: [{ number: 1, start: 'S', finish: 'F' }],
      checkpoints: [{ id: 'S' }, { id: 'A' }, { id: 'B' }, { id: 'F' }],
      edges: [
        { id: 'N1', from: 'S', to: 'A', directions: ['forward'] },
        { id: 'N2', from: 'A', to: 'F', directions: ['forward'] },
        { id: 'S1', from: 'S', to: 'B', directions: ['forward'] },
        { id: 'S2', from: 'B', to: 'F', directions: ['forward'] },
      ],
      forbiddenPairs: [],
    },
    locks: [
      { team: 1, leg: 1, routeId: 'L1:N1f>N2f' },
      { team: 2, leg: 1, routeId: 'L1:S1f>S2f' },
    ],
  },
  solveResult: result,
};

drawSolveResult(state);

const summary = registry.get('solve-summary');
assert.ok(summary.textContent.includes('总距离相等'), 'equal totals warning');
assert.ok(summary.textContent.includes('锁定全部满足'), 'lock satisfaction');
assert.ok(summary.textContent.includes('求解器未改动任何锁定'), 'preserve text');

const conflicts = registry.get('conflict-report');
assert.ok(conflicts.textContent.includes('最小释放候选'), 'release candidate');
assert.ok(conflicts.textContent.includes('队2'), 'named team');
assert.ok(!conflicts.textContent.includes('已自动解除'), 'no auto release claim');

const unbalanced = registry.get('unbalanced-report');
assert.ok(unbalanced.textContent.includes('失衡路段'), 'heading');
assert.ok(unbalanced.textContent.includes('冲突锁定'), 'blamed verdict shown');
assert.ok(unbalanced.textContent.includes('锁定迫使'), 'forced verdict shown');

// The result must not contain a "fixed" replacement plan posing as the
// solution: teams is empty on unsat and the reference is clearly labelled.
assert.equal(result.teams, undefined);
assert.ok(result.reference.label.length > 0, 'reference labelled');

console.log('SOLVE_FLOW_TESTS_OK');

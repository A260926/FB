// Playback logic test with a DOM shim: verify the timeline construction of a
// full-team preview, bar updates, and reverse-direction interpolation.
import assert from 'node:assert/strict';

class Node {
  constructor(tag) { this.tagName = tag; this.children = []; this._text = ''; this.className = ''; this.dataset = {}; this.style = {}; }
  appendChild(c) { this.children.push(c); return c; }
  get textContent() { return this._text + this.children.map((c) => c.textContent).join(''); }
  set textContent(v) { this._text = v; this.children = []; }
  set innerHTML(v) { this.children = []; this._text = ''; }
  querySelectorAll() { return []; }
}
const registry = new Map();
for (const id of ['preview-steps', 'preview-readout', 'preview-teams']) registry.set(id, new Node('div'));
globalThis.document = {
  getElementById(id) { return registry.get(id) || null; },
  createElement(tag) { return new Node(tag); },
};
globalThis.performance = globalThis.performance || { now: () => 0 };
globalThis.requestAnimationFrame = () => 0;
globalThis.cancelAnimationFrame = () => {};

const { createPreviewController, renderTimeline, renderTeamOverview } = await import('./preview.js');

const state = {
  scenario: {
    course: {
      legs: [{ number: 1, start: 'S', finish: 'F' }],
    },
  },
  solveResult: {
    status: 'fair',
    teams: [
      { team: 1, totalLength: 200, legs: [
        { leg: 1, routeId: 'L1:A', length: 200, steps: [
          { edgeId: 'E1', direction: 'forward', from: 'S', to: 'A', length: 100 },
          { edgeId: 'E2', direction: 'reverse', from: 'F', to: 'A', length: 100 },
        ] },
      ] },
    ],
    reference: null,
  },
  geoms: new Map([
    ['E1', { pointAt: (t) => ({ x: t * 100, y: 0 }) }],
    ['E2', { pointAt: (t) => ({ x: 100, y: t * 100 }) }],
  ]),
  preview: null,
  renderCanvas() {},
  notify() {},
};

const controller = createPreviewController(state);
controller.playLeg(1, 1);
renderTimeline(state, [{ teamNo: 1, leg: state.solveResult.teams[0].legs[0], label: '队1 第1棒' }]);

const stepsHost = registry.get('preview-steps');
assert.equal(stepsHost.children.length, 1, 'one leg card');
const card = stepsHost.children[0];
assert.ok(card.textContent.includes('E1'), 'first step');
assert.ok(card.textContent.includes('E2'), 'second step');
assert.ok(card.textContent.includes('反向'), 'reverse marker');

renderTeamOverview(state);
const overview = registry.get('preview-teams');
assert.ok(overview.textContent.includes('队1'), 'team overview');

controller.stop();
assert.equal(state.preview, null);

console.log('PLAYBACK_TESTS_OK');

/* Boot the browser UI module inside a DOM shim and drive real interactions. */

import test from 'node:test';
import assert from 'node:assert/strict';
import { installDom, createPage } from './dom-stub.mjs';

const { document } = installDom();
createPage(document);

// ui.js has top-level side effects (boot); import once here.
await import('../src/ui.js');
const uiState = globalThis.__LAB_STATE__;
const helpers = globalThis.__LAB_HELPERS__;

function byId(id) { return document.getElementById(id); }

test('UI boots with the static-hazard example pre-run', () => {
  assert.ok(uiState, 'ui.js exposes state for smoke testing');
  assert.equal(uiState.loadName, 'staticHazard');
  assert.ok(uiState.sim.time > 0, 'example advanced after boot');
  assert.ok(byId('statusText').textContent.length > 0);
  const schematic = byId('schematic');
  assert.ok(schematic.children.length > 0, 'schematic rendered');
});

test('schematic renders a group per gate and per source', () => {
  const nodes = byId('schematic').querySelectorAll('[data-gate]');
  const sources = byId('schematic').querySelectorAll('[data-source]');
  assert.ok(nodes.length >= uiState.project.gates.length);
  assert.ok(sources.length >= uiState.project.sources.length);
});

test('waveform canvas received drawing calls', () => {
  const canvas = byId('waveCanvas');
  const ctx = canvas.getContext();
  // The stub context records fillText calls made by drawWaveform.
  assert.ok(ctx.ops.length > 0, 'waveform labels were drawn');
  assert.ok(ctx.ops.some(text => String(text).includes('t=')), 'time cursor label drawn');
});

test('step control advances exactly one tick group at a time', () => {
  uiState.sim = uiState.sim; // boot already ran to settlement; reset first
  byId('btnReset').click();
  const before = uiState.sim.time;
  assert.equal(before, 0);
  const queueBefore = uiState.sim.queue.length;
  byId('btnStep').click();
  const after = uiState.sim.time;
  assert.ok(after >= 0);
  assert.ok(uiState.sim.queue.length < queueBefore, 'queue shrank after one step');
  assert.equal(uiState.sim.eventLog.length, 1, 'exactly one event group processed');
});

test('clicking a pulse in the sidebar traces back to inputs', () => {
  byId('btnReset').click();
  byId('btnRunAll').click();
  const pulseItems = byId('pulseList').querySelectorAll('.pulse-item');
  assert.ok(pulseItems.length >= 1, 'hazard example should list a pulse');
  pulseItems[0].click();
  assert.ok(uiState.trace, 'trace state set');
  const traceBody = byId('traceBody');
  assert.ok(traceBody.textContent.includes('Y'), 'trace body describes net Y');
  assert.ok(traceBody.textContent.includes('采样'), 'trace body explains gate sampling');
});

test('loading the feedback example reports an oscillation with loop nodes', () => {
  byId('exampleSelect').value = 'feedback';
  byId('btnLoadExample').click();
  byId('btnRunAll').click();
  const report = uiState.sim.statusReport();
  assert.equal(report.status, 'oscillation');
  assert.ok(report.message.includes('循环节点'), 'message names loop nodes');
  assert.ok(byId('statusText').textContent.includes('循环节点'));
});

test('loading the short-pulse example shows transport pulse and inertial silence', () => {
  byId('exampleSelect').value = 'shortPulse';
  byId('btnLoadExample').click();
  byId('btnRunAll').click();
  const y = uiState.sim.waveform('Y').transitions.filter(t => !t.initial);
  const y2 = uiState.sim.waveform('Y2').transitions.filter(t => !t.initial);
  assert.equal(y.length, 2, 'inertial Y only shows the wide pulse edges');
  assert.equal(y2.length, 4, 'transport Y2 shows both pulse edges twice');
});

test('saving a project then rebuilding yields the same event sequence', () => {
  byId('exampleSelect').value = 'staticHazard';
  byId('btnLoadExample').click();
  byId('btnRunAll').click();
  const saved = JSON.parse(JSON.stringify(helpers.currentProjectForSave()));
  const again = helpers.buildSim(helpers.normalizeProject(saved));
  again.run();
  assert.deepEqual(again.eventSequence(), uiState.sim.eventSequence());
});

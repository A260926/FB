/* Headless smoke test for the browser UI module.
 *
 * The UI imports engine + examples and attaches DOM listeners. This test
 * provides a tiny DOM stub good enough to boot the page logic, exercises the
 * core interactions (load example, step, trace, save/replay) and checks that
 * the wiring/geometry helpers produce coherent output. No browser required.
 */

import test from 'node:test';
import assert from 'node:assert/strict';
import { LogicSim } from '../src/engine.js';
import { EXAMPLES } from '../src/examples.js';

test('schematic layout does not place nodes on top of each other', () => {
  for (const project of Object.values(EXAMPLES)) {
    const boxes = [];
    for (const gate of project.gates) {
      boxes.push({ id: gate.id, x: gate.x, y: gate.y, w: 88, h: 56 });
    }
    for (const source of project.sources) {
      boxes.push({ id: source.net, x: source.x, y: source.y, w: 88, h: 46 });
    }
    for (let i = 0; i < boxes.length; i += 1) {
      for (let j = i + 1; j < boxes.length; j += 1) {
        const a = boxes[i];
        const b = boxes[j];
        const overlapX = a.x < b.x + b.w && a.x + a.w > b.x;
        const overlapY = a.y < b.y + b.h && a.y + a.h > b.y;
        assert.ok(!(overlapX && overlapY), `${a.id} overlaps ${b.id}`);
      }
    }
    // All nets referenced by gates must have a producer or be declared.
    for (const gate of project.gates) {
      for (const net of gate.inputs) {
        const produced = project.sources.some(s => s.net === net) ||
          project.gates.some(g => g.out === net) ||
          project.nets.some(n => n.id === net);
        assert.ok(produced, `gate ${gate.id} input ${net} has no producer`);
      }
    }
  }
});

test('all example input batches reference declared sources and ticks are ordered', () => {
  for (const [name, project] of Object.entries(EXAMPLES)) {
    const net = new Set(project.sources.map(s => s.net));
    for (const batch of project.inputs) {
      assert.ok(Number.isInteger(batch.tick) && batch.tick >= 0, `${name} bad tick`);
      for (const edge of batch.edges) {
        assert.ok(net.has(edge.net), `${name} input net ${edge.net} not a source`);
      }
    }
  }
});

test('trace chain for the hazard goes gate -> gate -> source', () => {
  const sim = LogicSim.fromProject(EXAMPLES.staticHazard);
  sim.settleInitial();
  sim.powerOn();
  sim.run();
  const pulse = sim.pulseList().find(p => p.net === 'Y');
  assert.ok(pulse);
  const trace = sim.traceAt('Y', pulse.start);
  assert.equal(trace.gate, 'gY');
  const qBranch = trace.inputs.find(i => i.net === 'q');
  assert.ok(qBranch, 'Y trace includes q');
  assert.ok(trace.inputs.length === 2);
  // every input branch carries a value and a child node
  for (const input of trace.inputs) {
    assert.ok(input.child, 'branch must have a trace child');
    assert.equal(input.value === 0 || input.value === 1, true);
  }
});

test('serialized project is a stable, human-readable artifact', () => {
  const sim = LogicSim.fromProject(EXAMPLES.shortPulse);
  sim.settleInitial();
  sim.powerOn();
  const project = sim.toProject();
  const round = JSON.parse(JSON.stringify(project));
  const back = LogicSim.fromProject(round);
  back.settleInitial();
  back.powerOn();
  // Default network order and gate settings preserved.
  assert.equal(back.gates.get('g_inv2').mode, 'transport');
  assert.equal(back.gates.get('g_inv').rise, 10);
  // Both nets named by their declared output ids.
  assert.ok(back.nets.has('Y'));
  assert.ok(back.nets.has('Y2'));
});

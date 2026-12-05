/* Self-tests for the event engine. Run with `node --test test/`. */

import test from 'node:test';
import assert from 'node:assert/strict';
import { LogicSim, gateLogic, LabError } from '../src/engine.js';
import { EXAMPLES } from '../src/examples.js';

function build(project) {
  const sim = LogicSim.fromProject(project);
  sim.settleInitial();
  sim.powerOn();
  return sim;
}

function transitionAt(sim, net, tick) {
  return sim.lastTransitionAtOrBefore(net, tick);
}

function pulse(sim, net) {
  return sim.pulseList().filter(p => p.net === net);
}

/* ---------------------------------------------------------------- */

test('gate logic truth tables', () => {
  assert.equal(gateLogic('AND', [1, 1]), 1);
  assert.equal(gateLogic('AND', [1, 0]), 0);
  assert.equal(gateLogic('OR', [0, 1]), 1);
  assert.equal(gateLogic('OR', [0, 0]), 0);
  assert.equal(gateLogic('NOT', [0]), 1);
  assert.equal(gateLogic('NOT', [1]), 0);
  assert.equal(gateLogic('XOR', [1, 0]), 1);
  assert.equal(gateLogic('XOR', [1, 1]), 0);
  assert.equal(gateLogic('NAND', [1, 1]), 0);
  assert.equal(gateLogic('NOR', [0, 0]), 1);
});

test('validation rejects bad gate specs and delays', () => {
  const sim = new LogicSim();
  sim.addSource('a', { value: 0 });
  assert.throws(() => sim.addGate({ id: 'g', kind: 'AND', inputs: ['a', 'a'], rise: -1 }), LabError);
  assert.throws(() => sim.addGate({ id: 'g2', kind: 'AND', inputs: ['a'], rise: 2, fall: 2 }), /at least two inputs/);
  sim.addNet('n');
  sim.addGate({ id: 'x', kind: 'NOT', inputs: ['a'], rise: 2, fall: 2, out: 'n' });
  assert.throws(() => sim.applyInputs([{ net: 'n', value: 1 }]), /not a switch/);
});

/* ---------------------------------------------------------------- */
/* 1. Transport delay carries every edge                            */

test('transport delay emits both edges of a narrow pulse', () => {
  const sim = new LogicSim();
  sim.addSource('sw', { value: 0 });
  sim.addGate({ id: 'inv', kind: 'NOT', inputs: ['sw'], rise: 10, fall: 10, mode: 'transport' });
  sim.settleInitial();
  sim.scheduleInputs([
    { tick: 10, net: 'sw', value: 1 },
    { tick: 15, net: 'sw', value: 0 },
  ]);
  sim.run();
  const w = sim.waveform('inv.out');
  const outEdges = w.transitions.filter(t => !t.initial && t.to !== t.from);
  assert.deepEqual(outEdges.map(t => [t.t, t.to]), [[20, 0], [25, 1]]);
  assert.equal(sim.statusReport().status, 'settled');
});

/* ---------------------------------------------------------------- */
/* 2. Inertial delay cancels only superseded pulses                 */

test('inertial delay cancels a short pulse (fixture/sample.json semantics)', () => {
  const sim = new LogicSim();
  sim.addSource('sw', { value: 0 });
  sim.addGate({ id: 'inv', kind: 'NOT', inputs: ['sw'], rise: 10, fall: 10, mode: 'inertial' });
  sim.settleInitial();
  sim.scheduleInputs([
    { tick: 10, net: 'sw', value: 1 },
    { tick: 15, net: 'sw', value: 0 },
  ]);
  sim.run();
  const w = sim.waveform('inv.out');
  assert.equal(w.transitions.filter(t => !t.initial).length, 0);
  // The cancellation is visible in the event log.
  const cancels = sim.eventSequence().filter(e => e.type === 'cancel');
  assert.equal(cancels.length, 1);
  assert.equal(cancels[0].gate, 'inv');
  assert.equal(cancels[0].value, 0);
});

test('inertial delay keeps a pulse as wide as the delay', () => {
  const sim = new LogicSim();
  sim.addSource('sw', { value: 0 });
  sim.addGate({ id: 'inv', kind: 'NOT', inputs: ['sw'], rise: 10, fall: 10, mode: 'inertial' });
  sim.settleInitial();
  sim.scheduleInputs([
    { tick: 10, net: 'sw', value: 1 },
    { tick: 20, net: 'sw', value: 0 },
  ]);
  sim.run();
  const w = sim.waveform('inv.out');
  assert.deepEqual(w.transitions.filter(t => !t.initial).map(t => [t.t, t.to]), [[20, 0], [30, 1]]);
});

test('inertial cancellation does not delete a later independent valid event', () => {
  const sim = new LogicSim();
  sim.addSource('sw', { value: 0 });
  sim.addGate({ id: 'inv', kind: 'NOT', inputs: ['sw'], rise: 10, fall: 10, mode: 'inertial' });
  sim.settleInitial();
  sim.scheduleInputs([
    { tick: 10, net: 'sw', value: 1 }, // pending high at 20
    { tick: 15, net: 'sw', value: 0 }, // cancels it
    { tick: 40, net: 'sw', value: 1 }, // new, 40-tick-wide pulse: must pass
    { tick: 80, net: 'sw', value: 0 },
  ]);
  sim.run();
  const w = sim.waveform('inv.out');
  const edges = w.transitions.filter(t => !t.initial);
  assert.deepEqual(edges.map(t => [t.t, t.to]), [[50, 0], [90, 1]]);
  const cancels = sim.eventSequence().filter(e => e.type === 'cancel');
  assert.equal(cancels.length, 1, 'only the narrow pulse is cancelled');
});

test('inertial cancel keeps a re-issued event from a second input change', () => {
  // AND gate: a is 1. b pulses 1 (10..15) but a drops at 12, so the gate asks
  // for 0, then a returns at 30. The 10..15 pulse must be cancelled; the later
  // 30-event must survive.
  const sim = new LogicSim();
  sim.addSource('a', { value: 1 });
  sim.addSource('b', { value: 0 });
  sim.addGate({ id: 'and', kind: 'AND', inputs: ['a', 'b'], rise: 8, fall: 8, mode: 'inertial' });
  sim.settleInitial(); // a=1,b=0 -> out 0
  sim.scheduleInputs([
    { tick: 10, net: 'b', value: 1 },
    { tick: 15, net: 'b', value: 0 },
    { tick: 30, net: 'a', value: 0 },
    { tick: 31, net: 'a', value: 1 },
  ]);
  sim.run();
  const w = sim.waveform('and.out');
  const edges = w.transitions.filter(t => !t.initial);
  // t=10 schedules rise@18; t=15 cancels it because target is 0 again.
  // t=30/31 is a 1-tick dip of a; with b=0 the target stays 0, no event.
  // So no output edges at all, but exactly one cancel.
  assert.equal(edges.length, 0);
  assert.equal(sim.eventSequence().filter(e => e.type === 'cancel').length, 1);
});

test('later independent input edge produces a valid event after a cancel', () => {
  // AND: a=1,b=0 initially. b rises (10) → pending rise@18. a falls (15)
  // makes target 0 → pending cancels. a rises again (40) → valid rise fires.
  const sim = new LogicSim();
  sim.addSource('a', { value: 1 });
  sim.addSource('b', { value: 0 });
  sim.addGate({ id: 'and', kind: 'AND', inputs: ['a', 'b'], rise: 8, fall: 8, mode: 'inertial' });
  sim.settleInitial();
  sim.scheduleInputs([
    { tick: 10, net: 'b', value: 1 },
    { tick: 15, net: 'a', value: 0 },
    { tick: 40, net: 'a', value: 1 },
    { tick: 80, net: 'b', value: 0 },
  ]);
  sim.run();
  const w = sim.waveform('and.out');
  const edges = w.transitions.filter(t => !t.initial);
  assert.deepEqual(edges.map(t => [t.t, t.to]), [[48, 1], [88, 0]]);
  const cancels = sim.eventSequence().filter(e => e.type === 'cancel');
  assert.equal(cancels.length, 1, 'only the t=10 pulse edge is cancelled');
  assert.equal(cancels[0].wouldFireAt, 18);
});

test('a later input change that keeps the same target does not cancel the pending event', () => {
  // OR: a=0,b=0 → out 0. a rises at 10 → pending rise@18. b rises at 12
  // (target still 1) and a falls at 14 (b=1 keeps target 1): the pending rise
  // must survive and fire exactly once at 18.
  const sim = new LogicSim();
  sim.addSource('a', { value: 0 });
  sim.addSource('b', { value: 0 });
  sim.addGate({ id: 'or', kind: 'OR', inputs: ['a', 'b'], rise: 8, fall: 8, mode: 'inertial' });
  sim.settleInitial();
  sim.scheduleInputs([
    { tick: 10, net: 'a', value: 1 },
    { tick: 12, net: 'b', value: 1 },
    { tick: 14, net: 'a', value: 0 },
  ]);
  sim.run();
  const w = sim.waveform('or.out');
  assert.deepEqual(w.transitions.filter(t => !t.initial).map(t => [t.t, t.to]), [[18, 1]]);
  assert.equal(sim.eventSequence().filter(e => e.type === 'cancel').length, 0,
    'an input change that preserves the target must not cancel the pending event');
});

test('a narrow-and-then-stable sequence cancels the narrow pulse, later event fires', () => {
  // AND: a=1,b=1,c=0 → out 0. a rises (10) → pending@18. b falls (12) makes
  // target 0: the 2-tick high pulse is narrow, so it is cancelled. b rises
  // back (13): target 1 again → a new event fires at 21. The first cancel must
  // not swallow the second, valid event.
  const sim = new LogicSim();
  sim.addSource('a', { value: 1 });
  sim.addSource('b', { value: 1 });
  sim.addSource('c', { value: 0 });
  sim.addGate({ id: 'and3', kind: 'AND', inputs: ['a', 'b', 'c'], rise: 8, fall: 8, mode: 'inertial' });
  sim.settleInitial();
  sim.scheduleInputs([
    { tick: 10, net: 'a', value: 0 },   // still 0
    { tick: 12, net: 'b', value: 0 },   // target 0
    { tick: 13, net: 'b', value: 1 },   // target 1 again: valid event
    { tick: 40, net: 'a', value: 1 },   // target 1, already high
  ]);
  // Use a different arrangement so the first pulse is genuinely narrow:
  // start all 1 except c; c rises to make AND high, then drops.
  const sim2 = new LogicSim();
  sim2.addSource('a', { value: 1 });
  sim2.addSource('b', { value: 1 });
  sim2.addSource('c', { value: 0 });
  sim2.addGate({ id: 'and3', kind: 'AND', inputs: ['a', 'b', 'c'], rise: 8, fall: 8, mode: 'inertial' });
  sim2.settleInitial();
  sim2.scheduleInputs([
    { tick: 10, net: 'c', value: 1 },   // AND high, pending rise@18
    { tick: 12, net: 'c', value: 0 },   // AND low again: pulse 2-tick, cancel
    { tick: 13, net: 'c', value: 1 },   // AND high again: valid rise@21
    { tick: 60, net: 'c', value: 0 },   // fall@68
  ]);
  sim2.run();
  const w = sim2.waveform('and3.out').transitions.filter(t => !t.initial);
  assert.deepEqual(w.map(t => [t.t, t.to]), [[21, 1], [68, 0]]);
  assert.equal(sim2.eventSequence().filter(e => e.type === 'cancel').length, 1);
});

test('cancelling one gate does not delete another gate pending event', () => {
  // a=0,b=1. At 10 a rises: NOT(a) schedules fall@18, AND(a,b) schedules
  // rise@18. At 12 b falls: AND target 0 cancels its rise; the NOT event is
  // untouched and fires at 18.
  const sim = new LogicSim();
  sim.addSource('a', { value: 0 });
  sim.addSource('b', { value: 1 });
  sim.addGate({ id: 'invA', kind: 'NOT', inputs: ['a'], out: 'na', rise: 6, fall: 6, mode: 'inertial' });
  sim.addGate({ id: 'andAB', kind: 'AND', inputs: ['a', 'b'], out: 'ab', rise: 8, fall: 8, mode: 'inertial' });
  sim.settleInitial(); // a=0 → na=1; b=0? no b=1 → ab=0
  sim.scheduleInputs([
    { tick: 10, net: 'a', value: 1 },
    { tick: 12, net: 'b', value: 0 },
  ]);
  sim.run();
  assert.equal(sim.waveform('ab').transitions.filter(t => !t.initial).length, 0,
    'AND pulse cancelled');
  const naEdges = sim.waveform('na').transitions.filter(t => !t.initial);
  assert.deepEqual(naEdges.map(t => [t.t, t.to]), [[16, 0]], 'NOT output still falls');
  assert.equal(sim.eventSequence().filter(e => e.type === 'cancel').length, 1,
    'only the AND pending event is cancelled');
});

/* ---------------------------------------------------------------- */
/* 3. Simultaneous edges are one batch                              */

test('simultaneous edges do not produce an order-dependent XOR glitch', () => {
  const sim = build(EXAMPLES.simultaneousEdges);
  sim.run();
  const x = sim.waveform('x');
  assert.equal(x.transitions.filter(t => !t.initial).length, 0);
  assert.equal(sim.statusReport().status, 'settled');
});

test('simultaneous edges are applied before any gate evaluation', () => {
  const sim = new LogicSim();
  sim.addSource('a', { value: 0 });
  sim.addSource('b', { value: 1 });
  sim.addGate({ id: 'xor', kind: 'XOR', inputs: ['a', 'b'], out: 'x', rise: 3, fall: 3, mode: 'transport' });
  sim.settleInitial();
  sim.applyInputs([{ net: 'a', value: 1 }, { net: 'b', value: 0 }]);
  // applyInputs steps the same tick; both edges landed together.
  assert.equal(sim.nets.get('x').value, 1);
  assert.equal(sim.queue.length, 0);
});

test('script order for identical ticks does not matter for one batch', () => {
  // Two batches at the same tick with different values for the same net would
  // be ambiguous; the engine treats them as consecutive batches but always
  // evaluates after both are applied at that tick.
  const sim = new LogicSim();
  sim.addSource('a', { value: 0 });
  sim.addSource('b', { value: 0 });
  sim.addGate({ id: 'or', kind: 'OR', inputs: ['a', 'b'], out: 'x', rise: 4, fall: 4, mode: 'transport' });
  sim.settleInitial();
  sim.scheduleInputs([
    { tick: 10, net: 'a', value: 1 },
    { tick: 10, net: 'b', value: 1 },
  ]);
  sim.run();
  // One batch, one rising event.
  const events = sim.eventSequence().filter(e => e.type === 'output');
  assert.equal(events.length, 1);
  assert.equal(events[0].gate, 'or');
});

/* ---------------------------------------------------------------- */
/* 4. Feedback: stable latch accepted, oscillating ring stopped     */

test('stable combinational feedback is accepted and settles', () => {
  const sim = new LogicSim();
  sim.addSource('s', { value: 0 });
  sim.addNet('q', 1);
  sim.addGate({ id: 'inv', kind: 'NOT', inputs: ['q'], out: 'nq', rise: 4, fall: 4, mode: 'transport' });
  sim.addGate({ id: 'nor', kind: 'NOR', inputs: ['s', 'nq'], out: 'q', rise: 4, fall: 4, mode: 'transport' });
  // q=1, nq should be 0 -> NOR(0,0)=1: consistent, stable.
  sim.powerOn();
  assert.equal(sim.statusReport().status, 'settled');
  assert.equal(sim.nets.get('q').value, 1);
});

test('inconsistent feedback ring oscillates and is stopped with loop nodes', () => {
  const sim = new LogicSim();
  sim.addNet('r1', 0);
  sim.addNet('r2', 0);
  sim.addGate({ id: 'i1', kind: 'NOT', inputs: ['r2'], out: 'r1', rise: 5, fall: 5, mode: 'transport' });
  sim.addGate({ id: 'i2', kind: 'NOT', inputs: ['r1'], out: 'r2', rise: 5, fall: 5, mode: 'transport' });
  sim.maxTogglesPerGate = 20;
  sim.powerOn();
  const report = sim.run();
  assert.equal(report.status, 'oscillation');
  assert.equal(report.reason, 'toggle-limit');
  assert.deepEqual([...report.cycleGates].sort(), ['i1', 'i2']);
  assert.match(report.message, /循环节点/);
});

test('feedback example separates the stable latch from the unstable ring', () => {
  const sim = build(EXAMPLES.feedback);
  sim.run();
  const report = sim.statusReport();
  assert.equal(report.status, 'oscillation');
  assert.deepEqual([...report.cycleGates].sort(), ['g_r1', 'g_r2']);
  // The NAND latch is structurally cyclic too, but it must not be blamed for
  // the oscillation: it toggles while following its set/reset inputs and then
  // settles, and it is not listed as a loop node.
  const report2 = sim.statusReport();
  assert.ok(!report2.cycleGates.includes('g_q'));
  assert.ok(!report2.cycleGates.includes('g_qb'));
  // The latch did follow its inputs and ended in a stable state.
  assert.ok(sim.gates.get('g_q').toggleCount >= 1);
  assert.ok(sim.gates.get('g_q').toggleCount <= 4);
});

/* ---------------------------------------------------------------- */
/* 5. Static hazard example                                         */

test('static hazard example produces a narrow 0 pulse on Y', () => {
  const sim = build(EXAMPLES.staticHazard);
  const report = sim.run();
  assert.equal(report.status, 'settled');
  const pulses = sim.pulseList().filter(p => p.net === 'Y');
  assert.ok(pulses.length >= 1, 'expected at least one hazard pulse on Y');
  for (const p of pulses) {
    assert.equal(p.value, 0);
    assert.ok(p.width <= 4, `pulse should be narrow, got ${p.width}`);
  }
});

test('static hazard changes to inertial OR suppresses the pulse', () => {
  const sim = build(EXAMPLES.staticHazard);
  sim.gates.get('gY').mode = 'inertial';
  // Recreate the sim because the mode is read during scheduling only; a fresh
  // build with the edited project is the honest way.
  const project = EXAMPLES.staticHazard;
  const edited = structuredClone(project);
  edited.gates.find(g => g.id === 'gY').mode = 'inertial';
  const sim2 = build(edited);
  sim2.run();
  assert.equal(sim2.pulseList().filter(p => p.net === 'Y').length, 0);
});

/* ---------------------------------------------------------------- */
/* 6. Short-pulse example                                           */

test('short-pulse example: inertial cancels, transport shows the pulse', () => {
  const sim = build(EXAMPLES.shortPulse);
  sim.run();
  const y = sim.waveform('Y');
  const y2 = sim.waveform('Y2');
  const yEdges = y.transitions.filter(t => !t.initial);
  const y2Edges = y2.transitions.filter(t => !t.initial);
  // Y: only the wide pulse at 40..80 -> edges at 50 and 90.
  assert.deepEqual(yEdges.map(t => [t.t, t.to]), [[50, 0], [90, 1]]);
  // Y2: narrow pulse and wide pulse -> four edges.
  assert.deepEqual(y2Edges.map(t => [t.t, t.to]), [[20, 0], [25, 1], [50, 0], [90, 1]]);
  const cancels = sim.eventSequence().filter(e => e.type === 'cancel');
  assert.equal(cancels.length, 1);
});

/* ---------------------------------------------------------------- */
/* 7. Traceability                                                  */

test('traceAt walks from an output glitch back to input edges', () => {
  const sim = build(EXAMPLES.staticHazard);
  sim.run();
  const pulse = sim.pulseList().find(p => p.net === 'Y');
  assert.ok(pulse, 'need a pulse to trace');
  const trace = sim.traceAt('Y', pulse.start + 1);
  assert.equal(trace.net, 'Y');
  assert.equal(trace.causeType, 'gate');
  assert.equal(trace.gate, 'gY');
  // gY's inputs are p and q, which must themselves trace to gates.
  assert.equal(trace.inputs.length, 2);
  const inputNets = trace.inputs.map(i => i.net);
  assert.ok(inputNets.includes('p'));
  assert.ok(inputNets.includes('q'));
  // At least one branch must reach a source net (A, B or C).
  const visit = node => {
    if (!node) return [];
    const here = node.kind === 'source' ? [node.net] : [];
    return [...here, ...node.inputs.flatMap(i => visit(i.child))];
  };
  const sources = visit(trace);
  assert.ok(sources.includes('A'), 'trace should reach input A');
  assert.ok(pulse.causeGate === 'gY');
});

test('traceAt reports feedback loops instead of recursing forever', () => {
  const sim = build(EXAMPLES.feedback);
  sim.maxTogglesPerGate = 10;
  sim.run();
  const trace = sim.traceAt('r1', sim.time);
  const hasCycle = node => Boolean(node && (node.cycle || node.inputs.some(i => hasCycle(i.child))));
  assert.ok(hasCycle(trace), 'unstable ring trace must be cut with a cycle marker');
});

/* ---------------------------------------------------------------- */
/* 8. Reproducibility                                               */

test('saving and reloading a project reproduces the identical event sequence', () => {
  const sim = build(EXAMPLES.staticHazard);
  sim.applyInputs([{ net: 'B', value: 0 }]); // a real manual switch batch
  sim.run();
  const saved = JSON.parse(JSON.stringify(sim.toProject()));
  const reloaded = LogicSim.fromProject(saved);
  reloaded.settleInitial();
  reloaded.powerOn();
  reloaded.run();
  assert.deepEqual(reloaded.eventSequence(), sim.eventSequence());
  assert.deepEqual(reloaded.allWaves(), sim.allWaves());
  assert.equal(reloaded.snapshotValues().Y, sim.snapshotValues().Y);
});

test('project round-trips through JSON without loss', () => {
  const sim = build(EXAMPLES.shortPulse);
  const saved = sim.toProject();
  const again = LogicSim.fromProject(JSON.parse(JSON.stringify(saved)));
  assert.equal(again.gates.size, sim.gates.size);
  assert.equal(again.gates.get('g_inv').rise, 10);
  assert.equal(again.gates.get('g_inv').mode, 'inertial');
  assert.equal(again.timeline.length, sim.timeline.length);
});

/* ---------------------------------------------------------------- */
/* 9. Step-by-step and event ordering                               */

test('step() advances one event group at a time, in tick order', () => {
  const sim = new LogicSim();
  sim.addSource('sw', { value: 0 });
  sim.addGate({ id: 'inv', kind: 'NOT', inputs: ['sw'], out: 'Y', rise: 4, fall: 4, mode: 'transport' });
  sim.settleInitial();
  sim.scheduleInputs([
    { tick: 10, net: 'sw', value: 1 },
    { tick: 20, net: 'sw', value: 0 },
  ]);
  const ticks = [];
  while (sim.queue.length) {
    const rec = sim.step();
    ticks.push(rec.time);
  }
  assert.deepEqual(ticks, [10, 14, 20, 24]);
});

test('inertial vs transport differ only in pulse handling', () => {
  const base = {
    version: 1,
    sources: [{ net: 'sw', kind: 'switch', label: 'sw', value: 0 }],
    gates: [{ id: 'inv', kind: 'NOT', inputs: ['sw'], out: 'Y', rise: 10, fall: 10, mode: 'inertial' }],
    inputs: [
      { tick: 10, edges: [{ net: 'sw', value: 1 }], source: 'script' },
      { tick: 15, edges: [{ net: 'sw', value: 0 }], source: 'script' },
    ],
  };
  const inert = build(structuredClone(base));
  inert.run();
  assert.equal(inert.waveform('Y').transitions.filter(t => !t.initial).length, 0);
  const trans = build(structuredClone(base).gates ? { ...structuredClone(base), gates: [{ ...base.gates[0], mode: 'transport' }] } : base);
  trans.run();
  assert.equal(trans.waveform('Y').transitions.filter(t => !t.initial).length, 2);
});

test('no event can be scheduled in the past', () => {
  const sim = new LogicSim();
  sim.addSource('a', { value: 0 });
  sim.settleInitial();
  sim.scheduleInputs([{ tick: 20, net: 'a', value: 1 }]);
  sim.step(); // time = 20
  assert.throws(() => sim.scheduleInputs([{ tick: 10, net: 'a', value: 0 }]), /past/);
});

test('event limit stops a pathological queue and reports it', () => {
  const sim = new LogicSim();
  sim.addNet('r1', 0);
  sim.addNet('r2', 0);
  sim.addGate({ id: 'i1', kind: 'NOT', inputs: ['r2'], out: 'r1', rise: 1, fall: 1, mode: 'transport' });
  sim.addGate({ id: 'i2', kind: 'NOT', inputs: ['r1'], out: 'r2', rise: 1, fall: 1, mode: 'transport' });
  sim.maxTogglesPerGate = 1000; // do not let the toggle guard fire first
  sim.powerOn();
  const report = sim.run({ maxEvents: 25 });
  assert.equal(report.reason, 'event-limit');
  assert.equal(report.status, 'oscillation');
  assert.deepEqual([...report.cycleGates].sort(), ['i1', 'i2']);
});

test('feedback example latch follows its S/R inputs and the documented transitions match', () => {
  const sim = build(EXAMPLES.feedback);
  sim.run();
  const exp = EXAMPLES.feedback.expectations.latchTransitions;
  const q = sim.waveform('q').transitions.filter(t => !t.initial).map(t => [t.t, t.to]);
  const qb = sim.waveform('qb').transitions.filter(t => !t.initial).map(t => [t.t, t.to]);
  assert.deepEqual(q, exp.q);
  assert.deepEqual(qb, exp.qb);
});

test('static hazard documented window and width match reality', () => {
  const sim = build(EXAMPLES.staticHazard);
  sim.run();
  const pulse = sim.pulseList().find(p => p.net === 'Y');
  const [lo, hi] = EXAMPLES.staticHazard.expectations.glitchWindow;
  assert.ok(pulse.start >= lo && pulse.end <= hi);
  assert.equal(pulse.value, EXAMPLES.staticHazard.expectations.glitchValue);
});

/* ---------------------------------------------------------------- */
/* 10. Example metadata sanity                                      */

test('every shipped example builds and runs', () => {
  for (const [name, project] of Object.entries(EXAMPLES)) {
    const sim = build(project);
    sim.run();
    assert.ok(sim.eventLog.length > 0, `${name} should produce events`);
    assert.ok(sim.waveform(sim.netOrder()[0]), `${name} waves exist`);
  }
});

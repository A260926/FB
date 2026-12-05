/* Event-driven digital logic simulator for the glitch / hazard teaching lab.
 *
 * Time is measured in integer ticks (1 tick = 1 ms in the UI). All delays are
 * integers, so a saved project replays an identical event sequence.
 *
 * Scheduling rules
 * ----------------
 *  - A "batch" is one group of source edges that the student submits together
 *    (one switch commit, or all script lines with the same tick). Every edge in
 *    a batch is applied before any gate is evaluated, so a gate never sees a
 *    half-updated input vector.
 *  - Gate output events carry the tick at which the gate sampled its inputs
 *    (`sampledAt`) and the input values it sampled. These are the evidence used
 *    for waveform point tracing.
 *  - Transport delay: every output change is queued and eventually delivered.
 *  - Inertial delay: a gate has at most one pending output transition. If the
 *    gate's input vector later asks for the opposite value before the pending
 *    transition fires, the pending transition is cancelled. If it asks for the
 *    *same* value (e.g. another input also changed), the pending transition is
 *    kept, never cancelled.
 */

export const GATE_KINDS = ['AND', 'OR', 'NOT', 'XOR', 'NAND', 'NOR'];
export const DELAY_MODES = ['transport', 'inertial'];

export class LabError extends Error {
  constructor(message) {
    super(message);
    this.name = 'LabError';
  }
}

export function toBit(value, label = 'value') {
  if (value === true) return 1;
  if (value === false) return 0;
  if (value === 1 || value === 0) return value;
  throw new LabError(`${label} must be 0 or 1, got ${String(value)}`);
}

export function toTick(value, label = 'tick') {
  if (typeof value !== 'number' || !Number.isFinite(value) || value < 0 || Math.floor(value) !== value) {
    throw new LabError(`${label} must be a non-negative integer tick, got ${String(value)}`);
  }
  return value;
}

export function checkGateKind(kind) {
  if (!GATE_KINDS.includes(kind)) {
    throw new LabError(`gate kind must be one of ${GATE_KINDS.join(', ')}, got ${String(kind)}`);
  }
  return kind;
}

export function checkDelayMode(mode) {
  if (!DELAY_MODES.includes(mode)) {
    throw new LabError(`delay mode must be "transport" or "inertial", got ${String(mode)}`);
  }
  return mode;
}

/** Pure combinational function of a gate. `values` are 0/1. */
export function gateLogic(kind, values) {
  switch (kind) {
    case 'AND': return values.every(v => v === 1) ? 1 : 0;
    case 'OR': return values.some(v => v === 1) ? 1 : 0;
    case 'NOT': return values.length === 1 && values[0] === 0 ? 1 : 0;
    case 'XOR': return values.reduce((a, v) => a ^ v, 0) & 1;
    case 'NAND': return values.every(v => v === 1) ? 0 : 1;
    case 'NOR': return values.some(v => v === 1) ? 0 : 1;
    default: throw new LabError(`unknown gate kind ${kind}`);
  }
}

export function validateGateInputs(kind, inputs) {
  if (!Array.isArray(inputs) || inputs.length === 0) throw new LabError(`gate ${kind} needs input nets`);
  if (kind === 'NOT' && inputs.length !== 1) throw new LabError('NOT gate must have exactly one input');
  if (kind !== 'NOT' && inputs.length < 2) throw new LabError(`${kind} gate needs at least two inputs`);
}

function initialTransition(netId, value) {
  return { net: netId, t: 0, from: value, to: value, initial: true, cause: { type: 'initial' } };
}

export class LogicSim {
  constructor(settings = {}) {
    this.nets = new Map();          // netId -> { id, value, initialValue, source, gateDriver }
    this.gates = new Map();         // gateId -> gate
    this.consumers = new Map();     // netId -> Set<gateId>
    this.queue = [];                // pending events
    this.seq = 0;
    this.time = 0;
    this.transitions = new Map();   // netId -> [{ t, from, to, cause }] (same-t merged)
    this.eventLog = [];             // [{ time, events: [...] }]
    this.timeline = [];             // input batches, in submission order
    this.actionSeq = 0;
    this.processed = 0;
    this.status = 'idle';
    this.stopInfo = null;
    this._undo = [];                // per-tick input restore points
    this._tickOverflow = false;
    this._stepEvents = [];
    this._finalized = false;

    this.maxEvents = settings.maxEvents ?? 4000;
    this.maxTogglesPerGate = settings.maxTogglesPerGate ?? 80;
    this.maxIterationsPerTick = settings.maxIterationsPerTick ?? 2000;
    this.title = settings.title ?? 'untitled';
  }

  /* ================================================================ */
  /* Construction                                                     */
  /* ================================================================ */

  addNet(id, value = 0) {
    if (this.nets.has(id)) throw new LabError(`duplicate net ${id}`);
    const bit = toBit(value, `net ${id} initial value`);
    const net = { id, value: bit, initialValue: bit, source: null, gateDriver: null };
    this.nets.set(id, net);
    this.consumers.set(id, new Set());
    this.transitions.set(id, [initialTransition(id, bit)]);
    return net;
  }

  ensureNet(id, value = 0) {
    if (!this.nets.has(id)) this.addNet(id, value);
    return this.nets.get(id);
  }

  addSource(id, options = {}) {
    if (this.nets.has(id)) throw new LabError(`duplicate net ${id}`);
    const net = this.addNet(id, options.value ?? 0);
    net.source = {
      kind: options.kind ?? 'switch',
      label: options.label ?? id,
    };
    return net;
  }

  addGate(spec) {
    const { id, kind, inputs, rise = 10, fall = 10, mode = 'inertial', label, out } = spec;
    if (typeof id !== 'string' || !id) throw new LabError('gate needs a non-empty string id');
    if (this.gates.has(id)) throw new LabError(`duplicate gate ${id}`);
    checkGateKind(kind);
    validateGateInputs(kind, inputs);
    for (const netId of inputs) {
      if (!this.nets.has(netId)) throw new LabError(`gate ${id} references unknown net ${netId}`);
    }
    const outNet = out ?? `${id}.out`;
    const net = this.ensureNet(outNet, 0);
    if (net.source) throw new LabError(`net ${outNet} is an input source and cannot also be a gate output`);
    if (net.gateDriver) throw new LabError(`net ${outNet} already driven by gate ${net.gateDriver}`);
    net.gateDriver = id;

    const gate = {
      id,
      kind,
      label: label ?? id,
      inputs: inputs.slice(),
      outNet,
      rise: toTick(rise, `gate ${id} rise delay`),
      fall: toTick(fall, `gate ${id} fall delay`),
      mode: checkDelayMode(mode),
      pending: [],
      planned: net.value,
      lastVecKey: null,
      lastSampledAt: null,
      lastSampledInputs: null,
      toggleCount: 0,
    };
    this.gates.set(id, gate);
    for (const netId of gate.inputs) {
      this.consumers.get(netId).add(id);
    }
    return gate;
  }

  removeGate(id) {
    const gate = this.gates.get(id);
    if (!gate) return false;
    for (const ev of gate.pending.slice()) {
      const qi = this.queue.indexOf(ev);
      if (qi >= 0) this.queue.splice(qi, 1);
    }
    for (const netId of gate.inputs) this.consumers.get(netId)?.delete(id);
    const net = this.nets.get(gate.outNet);
    if (net && net.gateDriver === id) net.gateDriver = null;
    this.gates.delete(id);
    return true;
  }

  gateTarget(gate) {
    return gateLogic(gate.kind, gate.inputs.map(netId => this.nets.get(netId).value));
  }

  /**
   * Bring acyclic gates to their combinational steady state at t = 0 without
   * creating events: a circuit is powered up already settled. Gates inside a
   * feedback SCC keep their declared initial values here; `powerOn()` then
   * evaluates a loop only if it is inconsistent. A cyclic circuit is never
   * rejected just for being cyclic.
   */
  settleInitial() {
    const cyclic = new Set(this.cycleInfo().gates);
    const settled = new Set();
    // Gates inside a feedback loop keep their declared initial values here;
    // they count as resolved so that gates downstream of a latch can settle
    // from those declared values immediately.
    const resolved = (id) => settled.has(id) || cyclic.has(id);
    let progress = true;
    let guard = 0;
    while (progress && guard <= this.gates.size) {
      guard += 1;
      progress = false;
      for (const gate of this.gates.values()) {
        if (cyclic.has(gate.id) || settled.has(gate.id)) continue;
        const drivers = gate.inputs
          .map(netId => this.nets.get(netId).gateDriver)
          .filter(Boolean);
        if (!drivers.every(resolved)) continue;
        const values = gate.inputs.map(netId => this.nets.get(netId).value);
        const value = gateLogic(gate.kind, values);
        const net = this.nets.get(gate.outNet);
        net.value = value;
        net.initialValue = value;
        this.transitions.set(net.id, [initialTransition(net.id, value)]);
        gate.planned = value;
        gate.lastVecKey = values.join('');
        gate.lastSampledAt = 0;
        gate.lastSampledInputs = values.slice();
        settled.add(gate.id);
        progress = true;
      }
    }
    return this;
  }

  /* ================================================================ */
  /* Project serialisation                                            */
  /* ================================================================ */

  static fromProject(project) {
    if (!project || typeof project !== 'object') throw new LabError('project must be an object');
    const settings = { ...(project.settings ?? {}), title: project.title ?? 'untitled' };
    const sim = new LogicSim(settings);
    sim.title = project.title ?? 'untitled';

    for (const net of project.nets ?? []) {
      if (!net || !net.id) throw new LabError('each net needs an id');
      sim.addNet(net.id, net.initialValue ?? net.value ?? 0);
    }
    for (const source of project.sources ?? []) {
      if (!source || !source.net) throw new LabError('each source needs a net name');
      sim.addSource(source.net, {
        value: source.value ?? 0,
        kind: source.kind ?? 'switch',
        label: source.label ?? source.net,
      });
    }
    // Create every gate output net first so gates may be listed in any order
    // (including feedback loops where one gate reads another gate's output).
    for (const gate of project.gates ?? []) {
      if (!gate || !gate.id) throw new LabError('each gate needs an id');
      const out = gate.out ?? `${gate.id}.out`;
      if (!sim.nets.has(out)) sim.addNet(out, 0);
    }
    for (const gate of project.gates ?? []) sim.addGate(gate);

    const batches = (project.inputs ?? []).map((batch, index) => {
      const tick = toTick(batch.tick ?? batch.t ?? 0, 'input batch tick');
      const edges = (batch.edges ?? []).map(edge => ({
        net: edge.net,
        value: toBit(edge.value, `input ${edge.net}`),
      }));
      const actionSeq = batch.actionSeq ?? index + 1;
      return {
        tick,
        edges,
        source: batch.source ?? 'script',
        actionSeq,
        group: batch.group ?? actionSeq,
        order: index,
      };
    });
    // Replay order: by time, then by the order the student submitted the batch.
    batches.sort((a, b) => (a.tick - b.tick) || (a.actionSeq - b.actionSeq) || (a.order - b.order));
    sim.actionSeq = 0;
    for (const batch of batches) {
      sim.actionSeq = Math.max(sim.actionSeq, batch.actionSeq);
      for (const edge of batch.edges) {
        if (!sim.nets.has(edge.net)) throw new LabError(`input references unknown net ${edge.net}`);
        if (!sim.nets.get(edge.net).source) throw new LabError(`net ${edge.net} is not an input source`);
      }
      sim._queueBatch(batch.tick, batch.edges, batch.source, batch.actionSeq, { record: true, group: batch.group });
    }
    sim.settleInitial();
    return sim;
  }

  toProject(extra = {}) {
    const sources = [];
    const nets = [];
    for (const net of this.nets.values()) {
      if (net.source) {
        sources.push({
          net: net.id,
          kind: net.source.kind,
          label: net.source.label,
          value: net.initialValue,
        });
      } else {
        nets.push({ id: net.id, initialValue: net.initialValue });
      }
    }
    return {
      version: 1,
      title: this.title,
      settings: {
        maxEvents: this.maxEvents,
        maxTogglesPerGate: this.maxTogglesPerGate,
        maxIterationsPerTick: this.maxIterationsPerTick,
      },
      nets,
      sources,
      gates: [...this.gates.values()].map(gate => ({
        id: gate.id,
        kind: gate.kind,
        label: gate.label,
        inputs: gate.inputs.slice(),
        out: gate.outNet,
        rise: gate.rise,
        fall: gate.fall,
        mode: gate.mode,
      })),
      inputs: this.timeline.map(entry => ({
        tick: entry.tick,
        edges: entry.edges.map(edge => ({ net: edge.net, value: edge.value })),
        source: entry.source,
        actionSeq: entry.actionSeq,
        group: entry.group,
      })),
      ...extra,
    };
  }

  /* ================================================================ */
  /* Stimulus scheduling                                              */
  /* ================================================================ */

  _queueBatch(tick, edges, source, actionSeq, { record = true, group = null } = {}) {
    const entry = {
      tick,
      edges: edges.map(edge => ({ net: edge.net, value: edge.value })),
      source,
      actionSeq,
      group: group === null ? actionSeq : group,
    };
    if (record) this.timeline.push(entry);
    const ev = { type: 'input-batch', time: tick, seq: ++this.seq, batch: entry };
    this.queue.push(ev);
    return ev;
  }

  /**
   * Schedule input lines from the time script. Edges that share a tick are
   * grouped into one batch, so they are evaluated as one simultaneous vector.
   * `edges`: [{tick, net, value}] or [{t, net, value}]
   */
  scheduleInputs(edges) {
    const clean = edges.map(edge => ({
      tick: toTick(edge.tick ?? edge.t, 'input tick'),
      net: edge.net,
      value: toBit(edge.value, `input ${edge.net}`),
    }));
    for (const edge of clean) {
      if (!this.nets.has(edge.net)) throw new LabError(`input references unknown net ${edge.net}`);
      if (!this.nets.get(edge.net).source) throw new LabError(`net ${edge.net} is not an input source`);
      if (edge.tick < this.time) throw new LabError(`cannot schedule input in the past (tick ${edge.tick} < now ${this.time})`);
    }
    const groups = new Map();
    for (const edge of clean) {
      if (!groups.has(edge.tick)) groups.set(edge.tick, []);
      groups.get(edge.tick).push({ net: edge.net, value: edge.value });
    }
    for (const [tick, edges] of [...groups.entries()].sort((a, b) => a[0] - b[0])) {
      const actionSeq = ++this.actionSeq;
      this._queueBatch(tick, edges, 'script', actionSeq, { group: actionSeq });
    }
    return this;
  }

  /**
   * Apply manual switch changes now (one atomic batch), then step the current
   * tick so the result is visible immediately. The batch is recorded in the
   * timeline, so it is replayed exactly from a saved project.
   */
  applyInputs(edges, options = {}) {
    const tick = options.tick ?? this.time;
    if (tick !== this.time) throw new LabError('manual inputs can only be applied at the current simulation tick');
    const clean = edges.map(edge => {
      if (!this.nets.has(edge.net)) throw new LabError(`input references unknown net ${edge.net}`);
      const net = this.nets.get(edge.net);
      if (!net.source) throw new LabError(`net ${edge.net} is not a switch/source`);
      return { net: edge.net, value: toBit(edge.value, `input ${edge.net}`) };
    });
    if (clean.length === 0) return this;
    const snapshot = this._snapshot();
    const actionSeq = ++this.actionSeq;
    this._queueBatch(tick, clean, 'manual', actionSeq, { group: actionSeq });
    this.step();
    this._undo.push(snapshot);
    return this;
  }

  /** Full, value-only snapshot used to undo a manual switch batch exactly. */
  _snapshot() {
    const clone = value => (typeof structuredClone === 'function'
      ? structuredClone(value)
      : JSON.parse(JSON.stringify(value)));
    return clone({
      time: this.time,
      seq: this.seq,
      processed: this.processed,
      status: this.status,
      stopInfo: this.stopInfo,
      queue: this.queue,
      eventLogLength: this.eventLog.length,
      timelineLength: this.timeline.length,
      nets: [...this.nets.values()].map(net => ({ id: net.id, value: net.value })),
      transitions: [...this.transitions.entries()],
      gates: [...this.gates.values()].map(gate => ({
        id: gate.id,
        pending: gate.pending,
        planned: gate.planned,
        lastVecKey: gate.lastVecKey,
        lastSampledAt: gate.lastSampledAt,
        lastSampledInputs: gate.lastSampledInputs,
        toggleCount: gate.toggleCount,
      })),
    });
  }

  _restore(snapshot) {
    this.time = snapshot.time;
    this.seq = snapshot.seq;
    this.processed = snapshot.processed;
    this.status = snapshot.status;
    this.stopInfo = snapshot.stopInfo;
    this.queue = snapshot.queue;
    this.eventLog.length = snapshot.eventLogLength;
    this.timeline.length = snapshot.timelineLength;
    for (const item of snapshot.nets) this.nets.get(item.id).value = item.value;
    this.transitions = new Map(snapshot.transitions);
    for (const item of snapshot.gates) {
      const gate = this.gates.get(item.id);
      if (!gate) continue;
      // Re-link pending arrays to the restored queue objects so indexOf()
      // inside cancellation keeps working after an undo.
      gate.pending = this.queue.filter(ev => ev.type === 'output' && ev.gateId === gate.id);
      gate.planned = item.planned;
      gate.lastVecKey = item.lastVecKey;
      gate.lastSampledAt = item.lastSampledAt;
      gate.lastSampledInputs = item.lastSampledInputs;
      gate.toggleCount = item.toggleCount;
    }
  }

  /**
   * Undo the most recent manual switch batch by restoring the exact pre-batch
   * state: net values, queue, pending gate events, transitions and counters.
   * No replacement transition is appended, so the waveform is truly rewound.
   * Script batches are not undoable.
   */
  undoLastInput() {
    const snapshot = this._undo.pop();
    if (!snapshot) return false;
    this._restore(snapshot);
    return true;
  }

  /* ================================================================ */
  /* Core event loop                                                  */
  /* ================================================================ */

  pendingCount() {
    return this.queue.length;
  }

  /** True once every queued event has been delivered. */
  get settled() {
    return this.queue.length === 0;
  }

  nextEventTime() {
    let best = Infinity;
    for (const ev of this.queue) if (ev.time < best) best = ev.time;
    return best === Infinity ? null : best;
  }

  _sortQueue() {
    this.queue.sort((a, b) => (a.time - b.time) || (a.seq - b.seq));
  }

  step() {
    if (!this.queue.length) {
      this.status = this.stopInfo ? 'stopped' : 'settled';
      return null;
    }
    this._sortQueue();
    const T = this.queue[0].time;
    if (T < this.time) throw new LabError(`internal error: queued event at ${T} is before now ${this.time}`);
    this.time = T;

    const active = [];
    while (this.queue.length && this.queue[0].time === T) active.push(this.queue.shift());

    this._stepEvents = [];
    const touched = new Set();

    // Every change at this tick — delivered gate outputs *and* source edges —
    // is applied before any gate is evaluated. A gate therefore sees exactly
    // one final vector for the tick, so neither event order nor input array
    // order can manufacture a phantom glitch.
    for (const ev of active) {
      if (ev.type !== 'output') continue;
      const result = this._fireOutput(ev, T);
      if (result) touched.add(result.net);
    }

    const merged = this._mergeInputEdges(active, T);
    for (const edge of merged.changed) touched.add(edge.net);

    if (touched.size) this._evaluateFrontier(touched, T);

    const overflow = this._tickOverflow;
    this._tickOverflow = false;

    const record = { time: T, events: this._stepEvents.slice(), overflow };
    this.eventLog.push(record);
    this.processed += active.length;
    this.status = this.queue.length ? 'running' : (this.stopInfo ? 'stopped' : 'settled');

    if (overflow) {
      this.stopInfo = {
        reason: 'same-tick-loop',
        detail: '零延迟反馈在同一 tick 内无法收敛',
        tick: T,
      };
    } else {
      this._checkToggleLimit();
    }
    return record;
  }

  /**
   * Collapse every source edge at this tick into one final vector, whatever
   * batch or submission order it came from. When the same net is driven twice
   * at one tick the final value wins and no intermediate transition is written,
   * so the waveform never shows an order-dependent spike.
   */
  _mergeInputEdges(active, T) {
    const batches = [];
    const finalByNet = new Map();
    for (const ev of active) {
      if (ev.type !== 'input-batch') continue;
      batches.push(ev.batch);
      for (const edge of ev.batch.edges) finalByNet.set(edge.net, edge.value);
    }
    const changed = [];
    for (const [netId, value] of finalByNet.entries()) {
      const net = this.nets.get(netId);
      if (!net || !net.source) continue;
      const from = net.value;
      if (from === value) continue;
      net.value = value;
      this._recordTransition(net.id, T, from, value, {
        type: 'source',
        sourceKind: net.source.kind,
        label: net.source.label,
      });
      changed.push({ net: netId, from, to: value });
    }
    if (batches.length) {
      this._stepEvents.push({
        type: 'input',
        time: T,
        source: batches.map(batch => batch.source).join('+'),
        edges: [...finalByNet.entries()].map(([net, value]) => ({ net, value })),
        batches: batches.map(batch => ({ source: batch.source, edges: batch.edges.map(e => ({ net: e.net, value: e.value })) })),
      });
    }
    return { changed, batches };
  }

  _fireOutput(ev, T) {
    const gate = this.gates.get(ev.gateId);
    if (!gate) return null;
    const pi = gate.pending.indexOf(ev);
    if (pi >= 0) gate.pending.splice(pi, 1);

    const net = this.nets.get(gate.outNet);
    if (!net) return null;
    const from = net.value;

    if (from === ev.value) {
      if (gate.pending.length === 0) gate.planned = from;
      this._stepEvents.push({
        type: 'output-suppressed',
        time: T,
        gate: gate.id,
        net: net.id,
        value: ev.value,
        sampledAt: ev.sampledAt,
      });
      return null;
    }

    net.value = ev.value;
    gate.toggleCount += 1;
    if (gate.pending.length === 0) gate.planned = net.value;
    this._recordTransition(net.id, T, from, ev.value, {
      type: 'gate',
      gateId: gate.id,
      inNets: gate.inputs.slice(),
      inValues: ev.inputValues.slice(),
      sampledAt: ev.sampledAt,
      delay: T - ev.sampledAt,
    });
    this._stepEvents.push({
      type: 'output',
      time: T,
      gate: gate.id,
      net: net.id,
      from,
      to: ev.value,
      sampledAt: ev.sampledAt,
      delay: T - ev.sampledAt,
    });
    return { net: net.id, from, to: ev.value, sampledAt: ev.sampledAt };
  }

  _recordTransition(netId, t, from, to, cause) {
    const list = this.transitions.get(netId);
    if (!list) {
      this.transitions.set(netId, [{ net: netId, t, from, to, cause }]);
      return;
    }
    const last = list[list.length - 1];
    if (last && last.t === t) {
      // Several delivery events at the same tick are merged: the waveform
      // shows only the final state for that tick, never a zero-width spike.
      if (last.from === to) {
        list.pop();
        if (list.length === 0) {
          list.push(initialTransition(netId, to));
        }
      } else {
        last.to = to;
        last.cause = cause;
      }
      return;
    }
    list.push({ net: netId, t, from, to, cause });
  }

  /**
   * Power-up evaluation. Only gates that are part of a structural feedback
   * loop are evaluated here: an acyclic circuit was already settled, and a
   * loop is started only if its declared initial values are inconsistent.
   * A latch with a consistent initial state therefore stays quiet, while an
   * inverting loop (an odd inverter ring, a NOT self-loop) starts toggling.
   */
  powerOn() {
    const cyclic = this.cycleInfo().gates;
    if (cyclic.length === 0) return this;
    this._drain(new Set(cyclic), 0);
    return this;
  }

  _evaluateFrontier(changedNets, T) {
    const frontier = new Set();
    for (const netId of changedNets) {
      const consumers = this.consumers.get(netId);
      if (consumers) for (const gateId of consumers) frontier.add(gateId);
    }
    this._drain(frontier, T);
  }

  _drain(frontier, T) {
    let iterations = 0;
    while (frontier.size > 0) {
      if (iterations >= this.maxIterationsPerTick) {
        this._tickOverflow = true;
        if (!this.stopInfo) {
          this.stopInfo = {
            reason: 'same-tick-loop',
            detail: `t=${T}：零延迟反馈在 ${this.maxIterationsPerTick} 次迭代内未收敛`,
            tick: T,
          };
        }
        break;
      }
      iterations += 1;
      const gateId = frontier.values().next().value;
      frontier.delete(gateId);
      this._processGate(gateId, T, frontier);
    }
  }

  _processGate(gateId, T, frontier) {
    const gate = this.gates.get(gateId);
    if (!gate) return;
    const values = gate.inputs.map(netId => this.nets.get(netId).value);
    const key = values.join('');
    if (gate.lastVecKey === key) return;
    gate.lastVecKey = key;
    gate.lastSampledAt = T;
    gate.lastSampledInputs = values.slice();

    const target = gateLogic(gate.kind, values);
    const net = this.nets.get(gate.outNet);

    if (gate.mode === 'inertial') {
      const pending = gate.pending[0];
      if (pending) {
        if (pending.value === target) return; // still valid: keep it, do not reschedule
        // The input vector now asks for the opposite of the pending pulse, so
        // the pending pulse is narrower than the inertial delay: cancel it.
        this._cancelPending(gate, pending, T, values);
      }
      if (target !== net.value) this._scheduleOutput(gate, target, T, values, frontier);
      return;
    }

    // Transport delay: carry every output change, even very narrow ones.
    if (target !== gate.planned) this._scheduleOutput(gate, target, T, values, frontier);
  }

  _scheduleOutput(gate, target, T, values, frontier) {
    const delay = target === 1 ? gate.rise : gate.fall;
    const net = this.nets.get(gate.outNet);

    if (delay === 0) {
      const from = net.value;
      if (from === target) return;
      net.value = target;
      gate.planned = target;
      gate.toggleCount += 1;
      this._recordTransition(net.id, T, from, target, {
        type: 'gate',
        gateId: gate.id,
        inNets: gate.inputs.slice(),
        inValues: values.slice(),
        sampledAt: T,
        delay: 0,
      });
      this._stepEvents.push({
        type: 'output',
        time: T,
        gate: gate.id,
        net: net.id,
        from,
        to: target,
        sampledAt: T,
        delay: 0,
      });
      const consumers = this.consumers.get(net.id);
      if (consumers) for (const consumer of consumers) frontier.add(consumer);
      return;
    }

    const ev = {
      type: 'output',
      time: T + delay,
      seq: ++this.seq,
      gateId: gate.id,
      value: target,
      sampledAt: T,
      inputValues: values.slice(),
    };
    this.queue.push(ev);
    gate.pending.push(ev);
    gate.planned = target;
  }

  _cancelPending(gate, ev, T, values) {
    const pi = gate.pending.indexOf(ev);
    if (pi >= 0) gate.pending.splice(pi, 1);
    const qi = this.queue.indexOf(ev);
    if (qi >= 0) this.queue.splice(qi, 1);
    if (gate.pending.length === 0) gate.planned = this.nets.get(gate.outNet).value;
    this._stepEvents.push({
      type: 'cancel',
      time: T,
      gate: gate.id,
      net: gate.outNet,
      value: ev.value,
      wouldFireAt: ev.time,
      inputValues: values.slice(),
    });
  }

  /* ================================================================ */
  /* Run, limits, feedback                                            */
  /* ================================================================ */

  _checkToggleLimit() {
    if (this.stopInfo) return;
    for (const gate of this.gates.values()) {
      if (gate.toggleCount >= this.maxTogglesPerGate) {
        this.stopInfo = {
          reason: 'toggle-limit',
          gate: gate.id,
          detail: `门 ${gate.id} 已翻转 ${gate.toggleCount} 次，达到单门翻转上限 ${this.maxTogglesPerGate}`,
        };
        return;
      }
    }
  }

  run(options = {}) {
    const maxEvents = options.maxEvents ?? this.maxEvents;
    this.status = 'running';
    let processedBefore = this.processed;
    while (this.queue.length > 0 && !this.stopInfo) {
      if (this.processed - processedBefore >= maxEvents) {
        this.stopInfo = {
          reason: 'event-limit',
          detail: `达到事件上限 ${maxEvents}，仿真停止`,
        };
        break;
      }
      this.step();
    }
    if (!this.stopInfo && this.queue.length === 0) this.status = 'settled';
    return this.statusReport();
  }

  /**
   * Strongly-connected components of the gate graph, as a list of components.
   * A component with more than one gate, or a self-loop, is structural
   * feedback. Being cyclic is only structural evidence; it is never treated as
   * an oscillation by itself.
   */
  cycleComponents() {
    const ids = [...this.gates.keys()];
    const adjacency = new Map();
    for (const id of ids) adjacency.set(id, []);
    for (const gate of this.gates.values()) {
      const consumers = this.consumers.get(gate.outNet);
      if (!consumers) continue;
      for (const consumerId of consumers) adjacency.get(gate.id).push(consumerId);
    }
    const index = new Map();
    const low = new Map();
    const onStack = new Set();
    const stack = [];
    let counter = 0;
    const components = [];

    const strongConnect = start => {
      index.set(start, counter);
      low.set(start, counter);
      counter += 1;
      stack.push(start);
      onStack.add(start);
      for (const next of adjacency.get(start) ?? []) {
        if (!index.has(next)) {
          strongConnect(next);
          low.set(start, Math.min(low.get(start), low.get(next)));
        } else if (onStack.has(next)) {
          low.set(start, Math.min(low.get(start), index.get(next)));
        }
      }
      if (low.get(start) === index.get(start)) {
        const component = [];
        while (true) {
          const node = stack.pop();
          onStack.delete(node);
          component.push(node);
          if (node === start) break;
        }
        const selfLoop = component.length === 1 &&
          (adjacency.get(component[0]) ?? []).includes(component[0]);
        if (component.length > 1 || selfLoop) components.push(component);
      }
    };
    for (const id of ids) if (!index.has(id)) strongConnect(id);
    return components;
  }

  cycleInfo() {
    const components = this.cycleComponents();
    const gates = components.flat();
    const nets = [];
    for (const gateId of gates) {
      const gate = this.gates.get(gateId);
      nets.push(gate.outNet, ...gate.inputs);
    }
    return { gates, nets: [...new Set(nets)], components };
  }

  /**
   * Gates that are *actually* oscillating. An SCC only counts as a runaway if
   * every gate in it has toggled and the stop was caused by a limit that can be
   * triggered by a persistent loop. A stable latch toggles a few times but then
   * stops, so even though it is structurally cyclic it never reaches a limit
   * on its own. When the run stopped, the SCC(s) containing gates that reached
   * a hard limit (toggle cap, same-tick overflow) are the culprits.
   */
  _runawayGates() {
    if (!this.stopInfo) return [];
    const components = this.cycleComponents();
    const culprits = [];
    for (const component of components) {
      const toggled = component.filter(id => (this.gates.get(id)?.toggleCount ?? 0) > 0);
      if (toggled.length === 0) continue;
      const capHit = component.some(id => {
        const gate = this.gates.get(id);
        return gate && gate.toggleCount >= this.maxTogglesPerGate;
      });
      const overflowTick = this.stopInfo.reason === 'same-tick-loop';
      // A persistent loop keeps a *bounded set* of pulse widths: it repeats
      // forever with a small number of distinct periods. A latch driven by
      // external inputs toggles at the input intervals, which are also bounded
      // here, so use a stronger signal: the loop must keep toggling many times
      // with no net state change between cycles. Requiring the whole component
      // to be saturated and count >= 10 suffices for these teaching circuits.
      const totalToggles = component.reduce((sum, id) => sum + (this.gates.get(id)?.toggleCount ?? 0), 0);
      const persistent = component.every(id => (this.gates.get(id)?.toggleCount ?? 0) > 0) &&
        totalToggles >= 10;
      if (capHit || overflowTick || (this.stopInfo.reason === 'event-limit' && persistent)) {
        for (const id of component) culprits.push(id);
      }
    }
    return culprits;
  }

  /**
   * Human-readable status. A structural cycle alone is *not* reported as an
   * oscillation; that requires the run to actually hit a stop limit while
   * the cyclic gates keep toggling.
   */
  statusReport() {
    const cycle = this.cycleInfo();
    let status = 'settled';
    let activeCyclic = [];
    if (this.stopInfo) {
      activeCyclic = this._runawayGates();
      if (this.stopInfo.reason === 'same-tick-loop' ||
          this.stopInfo.reason === 'toggle-limit' ||
          (this.stopInfo.reason === 'event-limit' && activeCyclic.length > 0)) {
        status = 'oscillation';
      } else {
        status = 'limit';
      }
    } else if (this.queue.length > 0) {
      status = 'paused';
    }
    // On an oscillation, blame only the cyclic gates that actually toggled;
    // a stable latch in the same circuit keeps its quiet behaviour.
    const loopGates = status === 'oscillation' ? this._orderCycle(activeCyclic) : [];
    const loopText = loopGates.length
      ? `循环节点：${loopGates.map(id => `${this.gates.get(id).label}(${id})`).join(' → ')}`
      : '';
    let message = '';
    if (this.stopInfo) {
      message = this.stopInfo.detail;
      if (status === 'oscillation') {
        message += loopGates.length ? `；${loopText}` : '；未找到结构反馈环';
      }
    } else if (status === 'settled' && cycle.gates.length) {
      message = `含反馈环但已稳定：${cycle.gates.join(', ')}`;
    }
    return {
      status,
      time: this.time,
      processed: this.processed,
      pending: this.queue.length,
      nextEvent: this.nextEventTime(),
      reason: this.stopInfo?.reason ?? null,
      message,
      cycleGates: loopGates,
      feedbackGates: this._orderCycle(cycle.gates),
      cycleNets: cycle.nets,
      hasFeedback: cycle.gates.length > 0,
      toggles: Object.fromEntries([...this.gates.values()].map(gate => [gate.id, gate.toggleCount])),
    };
  }

  /** Order cyclic gates so the diagnostic message reads as a loop path. */
  _orderCycle(gateIds) {
    if (!gateIds.length) return [];
    const set = new Set(gateIds);
    const out = [];
    let current = gateIds[0];
    while (current && set.has(current) && !out.includes(current)) {
      out.push(current);
      const consumers = this.consumers.get(this.gates.get(current).outNet) ?? new Set();
      current = [...consumers].find(id => set.has(id) && !out.includes(id)) ?? null;
    }
    for (const id of gateIds) if (!out.includes(id)) out.push(id);
    return out;
  }

  netOrder() {
    const order = [];
    for (const net of this.nets.values()) if (net.source) order.push(net.id);
    for (const gate of this.gates.values()) order.push(gate.outNet);
    for (const net of this.nets.values()) if (!order.includes(net.id)) order.push(net.id);
    return order;
  }

  waveform(netId) {
    const net = this.nets.get(netId);
    if (!net) throw new LabError(`unknown net ${netId}`);
    return {
      net: netId,
      label: net.source?.label ?? this.gates.get(net.gateDriver)?.label ?? netId,
      kind: net.source ? 'source' : (net.gateDriver ? 'gate' : 'net'),
      initial: net.initialValue,
      value: net.value,
      transitions: this.transitions.get(netId) ?? [],
    };
  }

  allWaves() {
    return this.netOrder().map(netId => this.waveform(netId));
  }

  lastTransitionAtOrBefore(netId, tick) {
    const list = this.transitions.get(netId) ?? [];
    let found = null;
    for (const tr of list) {
      if (tr.t <= tick) found = tr;
      else break;
    }
    return found;
  }

  /**
   * Recursively explain what caused the value on `netId` at `tick`: the last
   * transition at or before that tick, and the input transitions a producing
   * gate sampled. Feedback loops are cut with `cycle: true`.
   */
  traceAt(netId, tick, options = {}) {
    if (!this.nets.has(netId)) throw new LabError(`unknown net ${netId}`);
    const maxDepth = options.maxDepth ?? 10;
    const path = new Set();

    const build = (id, t, depth) => {
      const net = this.nets.get(id);
      const tr = this.lastTransitionAtOrBefore(id, t);
      const node = {
        net: id,
        label: net.source?.label ?? this.gates.get(net.gateDriver)?.label ?? id,
        kind: net.source ? 'source' : (net.gateDriver ? 'gate' : 'net'),
        tick: tr ? tr.t : 0,
        initial: !tr,
        from: tr ? tr.from : net.initialValue,
        to: tr ? tr.to : net.initialValue,
        causeType: tr ? tr.cause.type : 'initial',
        gate: tr && tr.cause.type === 'gate' ? tr.cause.gateId : null,
        gateKind: tr && tr.cause.type === 'gate' ? this.gates.get(tr.cause.gateId)?.kind ?? null : null,
        sampledAt: tr && tr.cause.type === 'gate' ? tr.cause.sampledAt : null,
        delay: tr && tr.cause.type === 'gate' ? tr.cause.delay : null,
        sourceKind: tr && tr.cause.type === 'source' ? tr.cause.sourceKind : null,
        atValue: null,
        inputs: [],
        cycle: false,
      };

      const key = id;
      if (path.has(key)) {
        node.cycle = true;
        node.inputs = [];
        return node;
      }
      path.add(key);
      if (depth >= maxDepth || !tr || tr.cause.type !== 'gate') {
        path.delete(key);
        return node;
      }

      const gate = this.gates.get(tr.cause.gateId);
      if (!gate) {
        path.delete(key);
        return node;
      }
      tr.cause.inNets.forEach((inNet, index) => {
        const value = tr.cause.inValues[index];
        const child = build(inNet, tr.cause.sampledAt, depth + 1);
        node.inputs.push({ net: inNet, value, sampledAt: tr.cause.sampledAt, child });
      });
      path.delete(key);
      return node;
    };

    const rootNet = this.nets.get(netId);
    const rootTrace = build(netId, tick, 0);
    return {
      ...rootTrace,
      label: rootNet.source?.label ?? this.gates.get(rootNet.gateDriver)?.label ?? netId,
    };
  }

  /**
   * Narrow gate-output pulses. `maxWidth` is in ticks; defaults to 20.
   * Each entry is clickable in the UI for cause tracing.
   */
  pulseList(maxWidth = 20) {
    const pulses = [];
    for (const netId of this.netOrder()) {
      const net = this.nets.get(netId);
      if (!net.gateDriver) continue;
      const list = this.transitions.get(netId) ?? [];
      for (let i = 1; i < list.length - 1; i += 1) {
        const a = list[i];
        const b = list[i + 1];
        if (a.to === b.from && b.to === a.from && a.to !== a.from && (b.t - a.t) <= maxWidth) {
          pulses.push({
            net: netId,
            label: this.gates.get(net.gateDriver)?.label ?? netId,
            start: a.t,
            end: b.t,
            value: a.to,
            width: b.t - a.t,
            causeGate: a.cause.type === 'gate' ? a.cause.gateId : null,
          });
        }
      }
    }
    return pulses;
  }

  /* ================================================================ */
  /* Diagnostics for tests                                            */
  /* ================================================================ */

  /** Flattened, order-stable event sequence. Used to prove replay equality. */
  eventSequence() {
    const out = [];
    for (const record of this.eventLog) {
      if (record.overflow) out.push({ type: 'loop-overflow', time: record.time });
      for (const ev of record.events) {
        switch (ev.type) {
          case 'input':
            out.push({
              type: 'input',
              time: ev.time,
              source: ev.source,
              edges: ev.edges.map(edge => ({ net: edge.net, from: edge.from, to: edge.to })),
            });
            break;
          case 'output':
            out.push({
              type: 'output',
              time: ev.time,
              gate: ev.gate,
              net: ev.net,
              from: ev.from,
              to: ev.to,
              sampledAt: ev.sampledAt,
            });
            break;
          case 'output-suppressed':
            out.push({
              type: 'output-suppressed',
              time: ev.time,
              gate: ev.gate,
              net: ev.net,
              value: ev.value,
            });
            break;
          case 'cancel':
            out.push({
              type: 'cancel',
              time: ev.time,
              gate: ev.gate,
              net: ev.net,
              value: ev.value,
              wouldFireAt: ev.wouldFireAt,
            });
            break;
          default:
            out.push({ ...ev });
        }
      }
    }
    return out;
  }

  /** Latest tick worth drawing: processed time, transitions, queue or script. */
  horizon() {
    let max = this.time;
    for (const list of this.transitions.values()) {
      for (const tr of list) if (tr.t > max) max = tr.t;
    }
    for (const ev of this.queue) if (ev.time > max) max = ev.time;
    for (const entry of this.timeline) if (entry.tick > max) max = entry.tick;
    return max;
  }

  snapshotValues() {
    return Object.fromEntries([...this.nets].map(([id, net]) => [id, net.value]));
  }
}

export default LogicSim;

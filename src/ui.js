/* Interactive front end: SVG wiring, Canvas waveforms, step control and
 * click-to-trace. The engine is DOM-free; this file only presents it. */

import { LogicSim, LabError } from './engine.js';
import { EXAMPLES } from './examples.js';
import { assignLayout } from './layout.js';

const $ = id => document.getElementById(id);

const state = {
  project: null,      // editable project (source of truth for rebuilds)
  sim: null,          // current simulation instance
  baseInputs: [],     // authored inputs, restored by 重置
  selected: null,     // { type: 'gate'|'source', id }
  pendingWire: null,  // { net }
  zoom: 1,
  view: { panTick: 0 },
  trace: null,
  autoTimer: null,
  drag: null,
  loadName: 'staticHazard',
};

/* ------------------------------------------------------------------ */
/* Project helpers                                                     */
/* ------------------------------------------------------------------ */

function clone(value) {
  return JSON.parse(JSON.stringify(value));
}

function defaultLayout(project) {
  return assignLayout(project);
}

function normalizeProject(raw) {
  const project = clone(raw);
  project.version = project.version ?? 1;
  project.sources = project.sources ?? [];
  project.gates = project.gates ?? [];
  project.nets = project.nets ?? [];
  project.inputs = project.inputs ?? [];
  project.settings = project.settings ?? {};
  project.settings.maxEvents = project.settings.maxEvents ?? 4000;
  project.settings.maxTogglesPerGate = project.settings.maxTogglesPerGate ?? 80;
  project.settings.maxIterationsPerTick = project.settings.maxIterationsPerTick ?? 2000;
  defaultLayout(project);
  return project;
}

function buildSim(project) {
  const sim = LogicSim.fromProject(project);
  sim.settleInitial();
  sim.powerOn();
  return sim;
}

/** Rebuild after an edit, replaying queued inputs up to the current tick.
 *  Future scripted batches stay queued, so editing a gate mid-run does not
 *  throw away the rest of the timeline. */
function rebuildTo(cutoff) {
  const savedTime = cutoff ?? state.sim?.time ?? 0;
  try {
    const project = clone(state.project);
    const sim = buildSim(project);
    while (sim.queue.length && sim.nextEventTime() <= savedTime) sim.step();
    state.sim = sim;
    syncProjectInputs();
    afterSimChange();
  } catch (error) {
    // A dangling wire or a gate that now reads a deleted net: keep the old
    // simulation and tell the student rather than blanking the page.
    flash('无法重建电路：' + error.message, 'bad');
  }
}

function syncProjectInputs() {
  if (!state.sim) return;
  // Only add manual switch batches to the authored timeline, so a rebuild
  // starts from the script and re-applies manual input on top of it.
  const authored = state.sim.toProject().inputs;
  const existing = state.project.inputs ?? [];
  const manual = authored.filter(batch => batch.source === 'manual');
  const seen = new Set(existing.map(batch => `${batch.tick}:${batch.actionSeq}:${batch.group}`));
  for (const batch of manual) {
    const key = `${batch.tick}:${batch.actionSeq}:${batch.group}`;
    if (!seen.has(key)) {
      existing.push(batch);
      seen.add(key);
    }
  }
  existing.sort((a, b) => (a.tick - b.tick) || (a.actionSeq - b.actionSeq));
  state.project.inputs = existing;
}

function availableNets() {
  const names = [];
  for (const source of state.project.sources ?? []) names.push(source.net);
  for (const net of state.project.nets ?? []) if (net.id) names.push(net.id);
  for (const gate of state.project.gates ?? []) if (gate.out) names.push(gate.out);
  return [...new Set(names)];
}

function nextGateId() {
  let n = 1;
  while (state.project.gates.some(g => g.id === 'g' + n)) n += 1;
  return 'g' + n;
}

function nextSwitchNet() {
  let n = 1;
  while (state.project.sources.some(s => s.net === 's' + n)) n += 1;
  return 's' + n;
}

function ensureTwoSources() {
  while (state.project.sources.length < 2) {
    const net = nextSwitchNet();
    state.project.sources.push({ net, kind: 'switch', label: net, value: 0, x: 40, y: 70 + state.project.sources.length * 90 });
  }
}

/* ------------------------------------------------------------------ */
/* Canvas waveform                                                     */
/* ------------------------------------------------------------------ */

const WAVE = {
  labelWidth: 138,
  topPad: 30,
  bottomPad: 20,
  rowGap: 6,
  rowHeight: 26,
};

function pxPerTick() {
  return 4 * state.zoom;
}

/** Shared row geometry so the Canvas and hit-testing agree exactly. */
function waveGeometry(cssHeight, netCount) {
  const plotTop = WAVE.topPad;
  const plotBottom = cssHeight - WAVE.bottomPad;
  const rowH = Math.min(WAVE.rowHeight, Math.max(16, (plotBottom - plotTop) / Math.max(1, netCount) - WAVE.rowGap));
  return { plotTop, plotBottom, rowH, rowSpace: rowH + WAVE.rowGap };
}

function drawWaveform() {
  const canvas = $('waveCanvas');
  if (!canvas || !state.sim) return;
  const dpr = window.devicePixelRatio || 1;
  const cssWidth = canvas.clientWidth || 800;
  const cssHeight = 300;
  if (canvas.width !== Math.round(cssWidth * dpr) || canvas.height !== Math.round(cssHeight * dpr)) {
    canvas.width = Math.round(cssWidth * dpr);
    canvas.height = Math.round(cssHeight * dpr);
  }
  const ctx = canvas.getContext('2d');
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, cssWidth, cssHeight);
  ctx.fillStyle = '#0d1117';
  ctx.fillRect(0, 0, cssWidth, cssHeight);

  const sim = state.sim;
  const nets = sim.netOrder();
  const horizon = Math.max(sim.horizon(), sim.time + 5, 30);
  const plotLeft = WAVE.labelWidth;
  const plotRight = cssWidth - 16;
  const plotWidth = Math.max(80, plotRight - plotLeft);
  const ppt = pxPerTick();
  const pan = state.view.panTick;
  const geom = waveGeometry(cssHeight, nets.length);
  const plotTop = geom.plotTop;
  const plotBottom = geom.plotBottom;
  const rowH = geom.rowH;

  const xOf = tick => plotLeft + (tick - pan) * ppt;
  const rowY = index => plotTop + index * (rowH + WAVE.rowGap);

  // background grid + ticks
  ctx.strokeStyle = '#1a2230';
  ctx.fillStyle = '#6f7d93';
  ctx.font = '10px ui-monospace, monospace';
  const tickStep = ppt > 8 ? 5 : ppt > 4 ? 10 : ppt > 2 ? 20 : 50;
  const startTick = Math.floor(pan / tickStep) * tickStep;
  for (let t = startTick; t <= pan + plotWidth / ppt + tickStep; t += tickStep) {
    const x = Math.round(xOf(t)) + 0.5;
    if (x < plotLeft || x > plotRight) continue;
    ctx.beginPath();
    ctx.moveTo(x, plotTop - 4);
    ctx.lineTo(x, plotBottom);
    ctx.stroke();
    ctx.fillText(String(t), x - 6, cssHeight - 6);
  }

  // current time cursor
  if (sim.time >= pan && xOf(sim.time) <= plotRight) {
    const x = Math.round(xOf(sim.time)) + 0.5;
    ctx.strokeStyle = '#4f9dff88';
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.moveTo(x, plotTop - 10);
    ctx.lineTo(x, plotBottom);
    ctx.stroke();
  }

  // pulses (glitch candidates) shaded
  const pulses = safePulses();
  pulses.forEach((pulse, i) => {
    const row = nets.indexOf(pulse.net);
    if (row < 0) return;
    const y = rowY(row);
    const x1 = xOf(pulse.start);
    const x2 = xOf(pulse.end);
    if (x2 < plotLeft || x1 > plotRight) return;
    ctx.fillStyle = 'rgba(255, 95, 109, 0.20)';
    ctx.fillRect(Math.max(plotLeft, x1), y - 2, Math.min(plotRight, x2) - Math.max(plotLeft, x1), rowH + 4);
    ctx.strokeStyle = 'rgba(255, 95, 109, 0.45)';
    ctx.beginPath();
    ctx.moveTo(x1, y - 2);
    ctx.lineTo(x2, y - 2);
    ctx.stroke();
  });

  // rows
  nets.forEach((netId, row) => {
    const wave = sim.waveform(netId);
    const y = rowY(row);
    const highY = y + 3;
    const lowY = y + rowH - 3;

    // label
    ctx.fillStyle = wave.kind === 'source' ? '#9adfd0' : '#9fb6d9';
    ctx.font = '11.5px ui-monospace, monospace';
    ctx.fillText(truncate(wave.label ?? netId, 15), 8, y + rowH / 2 + 4);
    ctx.fillStyle = '#4a566b';
    ctx.font = '9.5px ui-monospace, monospace';
    ctx.fillText(truncate(netId, 14), 8, y + rowH / 2 + 16);

    let lastTick = 0;
    let lastValue = wave.initial;
    ctx.lineWidth = 2;
    ctx.strokeStyle = wave.kind === 'source' ? '#29c6a3' : '#5fa8ff';

    const begin = Math.max(0, pan);
    const x0 = xOf(begin);
    if (begin > 0) {
      const at = sim.lastTransitionAtOrBefore(netId, begin);
      lastValue = at ? at.to : wave.initial;
      lastTick = begin;
    }
    ctx.beginPath();
    ctx.moveTo(plotLeft < x0 ? plotLeft : x0, lastValue ? highY : lowY);
    for (const tr of wave.transitions) {
      if (tr.t < begin) { lastValue = tr.to; lastTick = tr.t; continue; }
      if (tr.t > pan + plotWidth / ppt + 2) break;
      const x = xOf(tr.t);
      if (x < plotLeft) continue;
      ctx.lineTo(x, lastValue ? highY : lowY);
      ctx.lineTo(x, tr.to ? highY : lowY);
      lastValue = tr.to;
      lastTick = tr.t;
    }
    const endX = Math.min(plotRight, xOf(sim.horizon() + 5));
    ctx.lineTo(endX, lastValue ? highY : lowY);
    ctx.stroke();

    // clock transition dots
    ctx.fillStyle = wave.kind === 'source' ? '#29c6a3' : '#5fa8ff';
    for (const tr of wave.transitions) {
      if (tr.t < pan || tr.t > pan + plotWidth / ppt) continue;
      const x = xOf(tr.t);
      if (x < plotLeft || x > plotRight) continue;
      ctx.beginPath();
      ctx.arc(x, tr.to ? highY : lowY, 1.6, 0, Math.PI * 2);
      ctx.fill();
    }
  });

  // horizontal separators
  ctx.strokeStyle = '#151d29';
  for (let i = 1; i < nets.length; i += 1) {
    const y = rowY(i) - WAVE.rowGap / 2;
    ctx.beginPath();
    ctx.moveTo(8, y);
    ctx.lineTo(plotRight, y);
    ctx.stroke();
  }

  // current-value legend
  ctx.fillStyle = '#6f7d93';
  ctx.font = '10.5px ui-monospace, monospace';
  ctx.fillText(`t=${sim.time}  ·  显示 ${Math.round(pan)}–${Math.round(pan + plotWidth / ppt)} tick`, plotLeft, 14);
}

function truncate(text, max) {
  const value = String(text ?? '');
  return value.length > max ? value.slice(0, max - 1) + '…' : value;
}

function safePulses() {
  try { return state.sim.pulseList(20); } catch { return []; }
}

/* ------------------------------------------------------------------ */
/* SVG schematic                                                       */
/* ------------------------------------------------------------------ */

const SVG_NS = 'http://www.w3.org/2000/svg';
const GATE_W = 88;
const GATE_H = 56;
const SRC_W = 88;
const SRC_H = 46;

function svg(tag, attrs = {}, text = null) {
  const el = document.createElementNS(SVG_NS, tag);
  for (const [key, value] of Object.entries(attrs)) el.setAttribute(key, value);
  if (text !== null) el.textContent = text;
  return el;
}

function producerOfNet(netName) {
  const source = (state.project.sources ?? []).find(s => s.net === netName);
  if (source) return { kind: 'source', id: source.net };
  const gate = (state.project.gates ?? []).find(g => g.out === netName);
  if (gate) return { kind: 'gate', id: gate.id };
  return null;
}

function gateInputPort(gate, index) {
  const n = gate.inputs.length || 1;
  const offset = (index - (n - 1) / 2) * 18;
  return { x: gate.x - 8, y: gate.y + GATE_H / 2 + offset };
}

function gateOutputPort(gate) {
  return { x: gate.x + GATE_W, y: gate.y + GATE_H / 2 };
}

function sourceOutputPort(source) {
  return { x: source.x + SRC_W, y: source.y + SRC_H / 2 };
}

function gateShape(gate, selected) {
  const group = svg('g', { class: 'gate-node', 'data-gate': gate.id, transform: `translate(${gate.x},${gate.y})` });
  if (selected) {
    group.appendChild(svg('rect', {
      x: -6, y: -6, width: GATE_W + 12, height: GATE_H + 12, rx: 10,
      fill: 'none', stroke: '#4f9dff', 'stroke-width': 1.5, 'stroke-dasharray': '4 3',
    }));
  }
  const isNot = gate.kind === 'NOT';
  const body = svg('rect', {
    class: 'gate-body', x: 0, y: 0, width: GATE_W, height: GATE_H, rx: 10,
    fill: selected ? '#1d2c42' : '#1a2230', stroke: selected ? '#4f9dff' : '#33415a',
  });
  group.appendChild(body);

  // gate symbol block
  const bubble = gate.kind === 'NAND' || gate.kind === 'NOR' || isNot;
  const symbol = gate.kind === 'NAND' ? 'NAND' : gate.kind === 'NOR' ? 'NOR' : gate.kind;
  group.appendChild(svg('text', {
    class: 'gate-kind',
    x: bubble ? GATE_W / 2 - 8 : GATE_W / 2,
    y: 22,
    'text-anchor': 'middle',
    fill: '#e6ebf5',
    'font-family': 'ui-monospace, monospace',
    'font-size': 15,
    'font-weight': 600,
  }, symbol));
  group.appendChild(svg('text', {
    class: 'gate-label',
    x: bubble ? GATE_W / 2 - 8 : GATE_W / 2,
    y: 40,
    'text-anchor': 'middle',
    fill: '#8fa3c2',
    'font-family': 'ui-monospace, monospace',
    'font-size': 10.5,
  }, truncate(gate.label ?? gate.id, 12)));
  if (bubble) {
    group.appendChild(svg('circle', {
      cx: GATE_W + 7, cy: GATE_H / 2, r: 6,
      fill: '#0d1117', stroke: '#4c5d7a',
    }));
  }
  // mode tag
  group.appendChild(svg('circle', {
    cx: 10, cy: 10, r: 3.2,
    fill: gate.mode === 'inertial' ? '#ffb547' : '#4f9dff',
    opacity: 0.9,
  }));
  group.appendChild(svg('title', {}, `${gate.label ?? gate.id} · ${gate.kind} · 上升${gate.rise} / 下降${gate.fall} · ${gate.mode === 'inertial' ? '惯性' : '传输'}`));

  // input ports
  const n = gate.inputs.length || 1;
  for (let i = 0; i < n; i += 1) {
    const p = gateInputPort(gate, i);
    group.appendChild(svg('circle', {
      class: 'port input-port',
      'data-gate': gate.id,
      'data-input-index': String(i),
      cx: -8, cy: p.y - gate.y, r: 6,
      fill: '#0f1622', stroke: '#4b5d7b', 'stroke-width': 1.4,
    }));
  }
  // output port
  const out = gateOutputPort(gate);
  group.appendChild(svg('circle', {
    class: 'port output-port',
    'data-net': gate.out,
    'data-from': 'gate:' + gate.id,
    cx: out.x - gate.x, cy: out.y - gate.y, r: 6,
    fill: '#0f1622', stroke: '#2f7fc4', 'stroke-width': 1.4,
  }));
  return group;
}

function sourceShape(source, selected, value) {
  const group = svg('g', { class: 'source-node', 'data-source': source.net, transform: `translate(${source.x},${source.y})` });
  if (selected) {
    group.appendChild(svg('rect', {
      x: -6, y: -6, width: SRC_W + 12, height: SRC_H + 12, rx: 10,
      fill: 'none', stroke: '#29c6a3', 'stroke-width': 1.5, 'stroke-dasharray': '4 3',
    }));
  }
  group.appendChild(svg('rect', {
    class: 'source-body', x: 0, y: 0, width: SRC_W, height: SRC_H, rx: 9,
    fill: selected ? '#162d2b' : '#18222c', stroke: selected ? '#29c6a3' : '#2b4050',
  }));
  group.appendChild(svg('circle', {
    cx: 18, cy: SRC_H / 2, r: 7,
    fill: value ? '#29c6a3' : '#26303f',
    stroke: value ? '#29c6a3' : '#3b4c62',
  }));
  group.appendChild(svg('text', {
    x: 32, y: 20,
    fill: '#dbe7f5', 'font-family': 'ui-monospace, monospace', 'font-size': 12.5,
  }, truncate(source.label ?? source.net, 7)));
  group.appendChild(svg('text', {
    x: 32, y: 34,
    fill: '#77889f', 'font-family': 'ui-monospace, monospace', 'font-size': 9.5,
  }, `t=${state.sim?.time ?? 0} · ${value}`));
  group.appendChild(svg('circle', {
    class: 'port output-port',
    'data-net': source.net,
    'data-from': 'source:' + source.net,
    cx: SRC_W, cy: SRC_H / 2, r: 6,
    fill: '#0f1622', stroke: '#2f9c85', 'stroke-width': 1.4,
  }));
  return group;
}

function drawConnections(layer) {
  const gates = state.project.gates ?? [];
  for (const gate of gates) {
    gate.inputs.forEach((netName, index) => {
      const producer = producerOfNet(netName);
      if (!producer) return;
      let start;
      if (producer.kind === 'source') {
        const src = state.project.sources.find(s => s.net === producer.id);
        start = sourceOutputPort(src);
      } else {
        const pg = gates.find(g => g.id === producer.id);
        start = gateOutputPort(pg);
      }
      const end = gateInputPort(gate, index);
      const mid = (start.x + end.x) / 2;
      const hot = state.sim && state.sim.nets.get(netName)?.value === 1;
      layer.appendChild(svg('path', {
        d: `M ${start.x + 6} ${start.y} C ${mid} ${start.y}, ${mid} ${end.y}, ${end.x - 6} ${end.y}`,
        class: 'wire',
        stroke: hot ? '#4f9dff' : '#5d6d86',
        'stroke-width': hot ? 2.2 : 1.6,
        fill: 'none',
        'stroke-linecap': 'round',
      }));
    });
  }
}

function drawSchematic() {
  const root = $('schematic');
  if (!root) return;
  root.replaceChildren();
  const valueOf = netName => state.sim?.nets.get(netName)?.value ?? 0;

  const defs = svg('defs');
  const marker = svg('marker', { id: 'dot', markerWidth: 4, markerHeight: 4, refX: 2, refY: 2 });
  marker.appendChild(svg('circle', { cx: 2, cy: 2, r: 2, fill: '#4f9dff' }));
  defs.appendChild(marker);
  root.appendChild(defs);

  const wires = svg('g', { class: 'wires' });
  root.appendChild(wires);
  drawConnections(wires);

  for (const gate of state.project.gates ?? []) {
    const selected = state.selected && state.selected.type === 'gate' && state.selected.id === gate.id;
    root.appendChild(gateShape(gate, selected));
  }
  for (const source of state.project.sources ?? []) {
    const selected = state.selected && state.selected.type === 'source' && state.selected.id === source.net;
    root.appendChild(sourceShape(source, selected, valueOf(source.net)));
  }

  if (state.pendingWire) {
    // highlight every gate input port as a possible landing point
    const targets = svg('g', { class: 'port-target' });
    for (const gate of state.project.gates ?? []) {
      gate.inputs.forEach((_, index) => {
        const p = gateInputPort(gate, index);
        targets.appendChild(svg('circle', {
          cx: p.x, cy: p.y, r: 10, fill: 'rgba(79,157,255,0.12)',
          stroke: '#4f9dff', 'stroke-width': 1.2, 'stroke-dasharray': '3 2',
        }));
      });
    }
    root.appendChild(targets);
    const hint = $('wireHint');
    hint.textContent = `待接线：${state.pendingWire.net} → 点击某个门的输入端点完成（点空白取消）`;
    hint.classList.add('active');
  } else {
    $('wireHint').textContent = '拖动节点可移动；点输出端 → 点输入端接线；点空白取消。';
    $('wireHint').classList.remove('active');
  }
}

/* ------------------------------------------------------------------ */
/* Sidebar: switches, inspector, pulses                                */
/* ------------------------------------------------------------------ */

function drawSwitches() {
  const list = $('sourceList');
  list.replaceChildren();
  if (!state.sim) return;
  for (const source of state.project.sources ?? []) {
    const net = state.sim.nets.get(source.net);
    const value = net?.value ?? 0;
    const row = document.createElement('div');
    row.className = 'source-row';
    const name = document.createElement('span');
    name.className = 'name';
    name.textContent = source.label ?? source.net;
    const toggle = document.createElement('button');
    toggle.className = 'switch-btn' + (value ? ' on' : '');
    toggle.title = `切换 ${source.net}（t=${state.sim.time} 提交为一批输入）`;
    toggle.setAttribute('aria-pressed', value ? 'true' : 'false');
    toggle.addEventListener('click', () => {
      stopAuto();
      state.sim.applyInputs([{ net: source.net, value: value ? 0 : 1 }]);
      syncProjectInputs();
      afterSimChange();
    });
    const val = document.createElement('span');
    val.className = 'val';
    val.textContent = `= ${value}`;
    row.append(name, val, toggle);
    list.appendChild(row);
  }
  if (!state.project.sources.length) {
    list.innerHTML = '<span class="muted">没有开关。用左侧“添加元件”。</span>';
  }
}

function drawInspector() {
  const box = $('inspector');
  box.replaceChildren();
  if (!state.selected) {
    box.className = 'inspector muted';
    box.textContent = '在接线区选择一个门或开关。';
    return;
  }
  box.className = 'inspector';
  const gate = state.selected.type === 'gate' ? state.project.gates.find(g => g.id === state.selected.id) : null;
  const source = state.selected.type === 'source' ? state.project.sources.find(s => s.net === state.selected.id) : null;

  if (source) {
    box.appendChild(text('div', 'title', `开关 ${source.net}`));
    const row = document.createElement('div');
    row.className = 'row';
    row.append(text('span', 'muted', '当前值：'));
    row.append(text('span', '', String(state.sim?.nets.get(source.net)?.value ?? 0)));
    box.appendChild(row);
    box.appendChild(hintText('开关的切换会作为当前 tick 的一批输入记录，保存工程后可复现。'));
    return;
  }

  if (!gate) return;
  box.appendChild(text('div', 'title', `${gate.label ?? gate.id}  ·  ${gate.kind}`));

  const netList = availableNets();
  const wireBox = document.createElement('div');
  wireBox.className = 'wire-edit';
  wireBox.appendChild(text('div', 'muted', '输入网络（点接线区端点也可改）'));
  gate.inputs.forEach((netName, index) => {
    const row = document.createElement('div');
    row.className = 'row';
    row.append(text('label', '', `in${index + 1}`));
    const select = document.createElement('select');
    for (const name of netList) {
      const opt = document.createElement('option');
      opt.value = name;
      opt.textContent = name;
      opt.selected = name === netName;
      select.appendChild(opt);
    }
    select.addEventListener('change', () => {
      gate.inputs[index] = select.value;
      stopAuto();
      rebuildTo(state.sim.time);
    });
    row.append(select);
    wireBox.appendChild(row);
  });
  box.appendChild(wireBox);

  box.appendChild(labelInput('上升延迟 (tick)', gate.rise, value => {
    gate.rise = value;
    stopAuto();
    rebuildTo(state.sim.time);
  }));
  box.appendChild(labelInput('下降延迟 (tick)', gate.fall, value => {
    gate.fall = value;
    stopAuto();
    rebuildTo(state.sim.time);
  }));

  const modeRow = document.createElement('div');
  modeRow.className = 'row';
  modeRow.append(text('label', '', '延迟模式'));
  const mode = document.createElement('select');
  for (const [value, label] of [['inertial', '惯性 (短脉冲取消)'], ['transport', '传输 (全部通过)']]) {
    const opt = document.createElement('option');
    opt.value = value;
    opt.textContent = label;
    opt.selected = gate.mode === value;
    mode.appendChild(opt);
  }
  mode.addEventListener('change', () => {
    gate.mode = mode.value;
    stopAuto();
    rebuildTo(state.sim.time);
  });
  modeRow.append(mode);
  box.appendChild(modeRow);

  const del = document.createElement('button');
  del.className = 'btn small btn-danger';
  del.textContent = '删除此门';
  del.addEventListener('click', () => {
    const removedNet = gate.out;
    state.project.gates = state.project.gates.filter(g => g.id !== gate.id);
    for (const other of state.project.gates) {
      if (!other.inputs.some(net => net === removedNet)) continue;
      const fallback = state.project.sources[0]?.net ?? state.project.nets[0]?.id ?? null;
      other.inputs = other.inputs.map(net => (net === removedNet ? fallback : net));
    }
    state.selected = null;
    stopAuto();
    rebuildTo(state.sim.time);
  });
  box.appendChild(del);
}

function text(tag, className, content) {
  const el = document.createElement(tag);
  if (className) el.className = className;
  el.textContent = content;
  return el;
}

function hintText(content) {
  return text('p', 'hint', content);
}

function labelInput(label, value, onCommit) {
  const row = document.createElement('div');
  row.className = 'row';
  row.append(text('label', '', label));
  const input = document.createElement('input');
  input.type = 'number';
  input.min = '0';
  input.step = '1';
  input.value = String(value);
  input.addEventListener('change', () => {
    const parsed = Number(input.value);
    if (!Number.isFinite(parsed) || parsed < 0 || Math.floor(parsed) !== parsed) {
      input.value = String(value);
      flash('延迟必须是非负整数 tick', 'bad');
      return;
    }
    onCommit(parsed);
  });
  row.append(input);
  return row;
}

function drawPulses() {
  const list = $('pulseList');
  list.replaceChildren();
  const pulses = safePulses();
  if (!pulses.length) {
    list.className = 'pulse-list muted';
    list.textContent = state.sim && state.sim.eventLog.length
      ? '没有检测到宽度 ≤ 20 tick 的门输出窄脉冲。'
      : '运行后列出窄脉冲；点击可溯源。';
    return;
  }
  list.className = 'pulse-list';
  for (const pulse of pulses) {
    const item = document.createElement('div');
    item.className = 'pulse-item';
    item.append(text('span', 'net', `${pulse.label} → ${pulse.value ? '1' : '0'}`));
    item.append(text('span', 'muted', `${pulse.start}–${pulse.end} (${pulse.width} tick)`));
    item.addEventListener('click', () => selectTrace(pulse.net, pulse.start + 0.5));
    list.appendChild(item);
  }
}

/* ------------------------------------------------------------------ */
/* Trace                                                               */
/* ------------------------------------------------------------------ */

function selectTrace(netId, tick) {
  const sim = state.sim;
  if (!sim) return;
  let trace;
  try {
    trace = sim.traceAt(netId, tick);
  } catch (error) {
    flash(error.message, 'bad');
    return;
  }
  state.trace = { net: netId, tick, data: trace };
  drawTrace();
  drawWaveform();
}

function drawTrace() {
  const body = $('traceBody');
  body.replaceChildren();
  if (!state.trace) {
    body.className = 'trace-body muted';
    body.textContent = '尚未点选波形。运行仿真后点击某条波形，或点击毛刺清单中的条目。';
    $('traceMeta').textContent = '';
    return;
  }
  body.className = 'trace-body';
  const { net, tick, data } = state.trace;
  $('traceMeta').textContent = `网络 ${net} · 观察时刻 t=${tick}`;
  const tree = document.createElement('div');
  tree.className = 'trace-tree';
  tree.appendChild(traceNode(data, 0));
  body.appendChild(tree);
}

function traceNode(node, depth) {
  const wrap = document.createElement('div');
  const kind = node.kind === 'source' ? 'source' : node.gate ? 'gate' : '';
  const cls = ['trace-node', kind, node.cycle ? 'cycle' : ''].filter(Boolean).join(' ');
  wrap.className = cls;

  const head = document.createElement('div');
  head.className = 'head';
  let label = `${node.label ?? node.net} = ${node.to}`;
  if (node.cycle) label += ' ↺ 反馈环（回溯在此截断）';
  head.textContent = label;
  wrap.appendChild(head);

  const detail = document.createElement('div');
  detail.className = 'detail';
  if (node.initial || (!node.gate && node.kind !== 'source')) {
    detail.textContent = `初始值 ${node.to}（t=0）`;
  } else if (node.kind === 'source') {
    detail.textContent = `输入边沿 t=${node.tick}：${node.from} → ${node.to}`;
  } else if (node.gate) {
    detail.textContent =
      `门 ${node.label} (${node.gateKind}) 在 t=${node.sampledAt} 采样输入，` +
      `延迟 ${node.delay} tick，于 t=${node.tick} 输出 ${node.from} → ${node.to}`;
  }
  wrap.appendChild(detail);

  if (node.inputs && node.inputs.length) {
    const children = document.createElement('div');
    children.className = 'trace-children';
    for (const input of node.inputs) {
      if (depth < 9) children.appendChild(traceNode(input.child, depth + 1));
    }
    wrap.appendChild(children);
  }
  return wrap;
}

/* ------------------------------------------------------------------ */
/* Event log                                                           */
/* ------------------------------------------------------------------ */

function describeRecord(record) {
  const parts = [];
  for (const ev of record.events) {
    if (ev.type === 'input') {
      const edges = ev.edges.map(e => (e.changed ? `${e.net}:${e.from}→${e.to}` : `${e.net}=${e.to}`)).join(' ');
      parts.push(`输入批 [${ev.source}] ${edges}`);
    } else if (ev.type === 'output') {
      parts.push(`门 ${ev.gate} 输出 ${ev.net}: ${ev.from}→${ev.to}（t=${ev.sampledAt} 采样 +${ev.delay}）`);
    } else if (ev.type === 'output-suppressed') {
      parts.push(`门 ${ev.gate} 输出 ${ev.net} 已同值，忽略`);
    } else if (ev.type === 'cancel') {
      parts.push(`惯性取消：门 ${ev.gate} 原定 t=${ev.wouldFireAt} 的 ${ev.value} 脉冲`);
    }
  }
  if (record.overflow) parts.push('零延迟反馈在同 tick 内未收敛');
  if (!parts.length) parts.push('（无输出变化）');
  return parts.join('；');
}

function drawEventLog() {
  const box = $('eventLog');
  box.replaceChildren();
  const sim = state.sim;
  if (!sim || !sim.eventLog.length) {
    box.className = 'event-log muted';
    box.textContent = '尚无事件。点击“单步”推进第一个事件组。';
    return;
  }
  box.className = 'event-log';
  const records = sim.eventLog.slice(-80);
  for (const record of records) {
    const row = document.createElement('div');
    row.className = 'event-row';
    const t = document.createElement('span');
    t.className = 't';
    t.textContent = `t=${record.time}`;
    const desc = document.createElement('span');
    desc.className = 'desc';
    desc.textContent = describeRecord(record);
    row.append(t, desc);
    box.appendChild(row);
  }
  box.scrollTop = box.scrollHeight;
}

/* ------------------------------------------------------------------ */
/* Status                                                              */
/* ------------------------------------------------------------------ */

function setStatus(kind, text, time) {
  const pill = $('statusPill');
  const map = {
    idle: ['', '就绪'],
    running: ['run', '推进中'],
    settled: ['ok', '已稳定'],
    paused: ['run', '暂停'],
    oscillation: ['bad', '振荡终止'],
    limit: ['warn', '到达上限'],
    error: ['bad', '错误'],
  };
  const [cls, label] = map[kind] ?? ['', kind];
  pill.className = 'pill ' + cls;
  pill.textContent = label;
  $('statusText').textContent = text;
  if (time !== undefined) $('timeText').textContent = `t = ${time}`;
}

function flash(message, kind = 'warn') {
  setStatus(kind === 'bad' ? 'error' : kind, message, state.sim?.time);
}

function refreshStatus() {
  if (!state.sim) return;
  const report = state.sim.statusReport();
  let kind = report.status;
  if (kind === 'settled' && report.hasFeedback) {
    // settled feedback is legitimate, not a refusal
  }
  let text = report.message;
  if (!text) {
    if (report.status === 'settled') text = report.hasFeedback
      ? '含反馈环，已稳定。'
      : '事件队列已清空，电路稳定。';
    else if (report.status === 'paused' || report.status === 'running') {
      text = `队列中还有 ${report.pending} 个事件，下一个事件在 t=${report.nextEvent}。`;
    }
  }
  if (kind === 'settled') kind = 'settled';
  setStatus(kind, text, report.time);
}

function afterSimChange() {
  drawSchematic();
  drawSwitches();
  drawInspector();
  drawPulses();
  drawEventLog();
  drawWaveform();
  if (state.trace) {
    const trace = safeTrace(state.trace.net, state.trace.tick);
    if (trace) {
      state.trace.data = trace;
      drawTrace();
    }
  }
  refreshStatus();
  updateTraceMeta();
}

function updateTraceMeta() {
  if (!state.trace) return;
  $('traceMeta').textContent = `网络 ${state.trace.net} · 观察时刻 t=${state.trace.tick}`;
}

function safeTrace(netId, tick) {
  try { return state.sim.traceAt(netId, tick); } catch { return null; }
}

/* ------------------------------------------------------------------ */
/* Simulation controls                                                 */
/* ------------------------------------------------------------------ */

function stopAuto() {
  if (state.autoTimer) {
    clearInterval(state.autoTimer);
    state.autoTimer = null;
    $('btnRun').classList.remove('btn-primary');
  }
}

function stepOnce() {
  if (!state.sim || !state.sim.queue.length) {
    flash('没有待处理事件：可重置或修改脚本/开关。', 'warn');
    return false;
  }
  state.sim.step();
  afterSimChange();
  return true;
}

function runAll() {
  stopAuto();
  if (!state.sim) return;
  const report = state.sim.run();
  afterSimChange();
  if (report.status === 'oscillation') {
    flash(report.message || '组合反馈振荡，已停止。', 'bad');
  }
}

function toggleAuto() {
  if (state.autoTimer) {
    stopAuto();
    refreshStatus();
    return;
  }
  if (!state.sim || !state.sim.queue.length) {
    flash('队列为空，先重置或应用脚本。', 'warn');
    return;
  }
  $('btnRun').classList.add('btn-primary');
  state.autoTimer = setInterval(() => {
    if (!state.sim.queue.length || state.sim.stopInfo) {
      stopAuto();
      afterSimChange();
      return;
    }
    state.sim.step();
    afterSimChange();
  }, 320);
}

function resetSim() {
  stopAuto();
  state.project.inputs = clone(state.baseInputs);
  state.sim = buildSim(state.project);
  state.trace = null;
  state.view.panTick = 0;
  afterSimChange();
  drawTrace();
  flash('已重置到 t=0：脚本输入已排队，等待单步或运行。', 'warn');
}

/* ------------------------------------------------------------------ */
/* Examples / project I/O                                             */
/* ------------------------------------------------------------------ */

function loadExample(name) {
  const example = EXAMPLES[name];
  if (!example) return;
  stopAuto();
  state.loadName = name;
  state.project = normalizeProject(example);
  state.baseInputs = clone(state.project.inputs);
  state.selected = null;
  state.pendingWire = null;
  state.trace = null;
  state.view.panTick = 0;
  state.sim = buildSim(state.project);
  afterSimChange();
  drawTrace();
  applyScriptTextbox();
  $('exampleSelect').value = name;
}

function applyScriptTextbox() {
  const box = $('scriptInput');
  const lines = [];
  for (const batch of state.baseInputs) {
    for (const edge of batch.edges) {
      lines.push(`${batch.tick} ${edge.net} ${edge.value}`);
    }
  }
  box.value = lines.join('\n');
}

function parseScript(text) {
  const trimmed = text.trim();
  if (!trimmed) return [];
  if (trimmed.startsWith('[')) {
    const parsed = JSON.parse(trimmed);
    if (!Array.isArray(parsed)) throw new LabError('脚本数组格式不正确');
    return parsed.map(item => ({
      tick: Number(item.tick),
      net: String(item.net),
      value: Number(item.value),
    }));
  }
  const edges = [];
  const lines = trimmed.split(/\r?\n/);
  lines.forEach((raw, index) => {
    const line = raw.trim();
    if (!line || line.startsWith('#')) return;
    const parts = line.split(/[\s,]+/);
    if (parts.length < 3) throw new LabError(`第 ${index + 1} 行应写成：tick 网络名 值`);
    const tick = Number(parts[0]);
    const net = parts[1];
    const value = Number(parts[2]);
    if (!Number.isInteger(tick) || tick < 0) throw new LabError(`第 ${index + 1} 行 tick 必须是非负整数`);
    if (!(value === 0 || value === 1)) throw new LabError(`第 ${index + 1} 行值必须是 0 或 1`);
    edges.push({ tick, net, value });
  });
  return edges;
}

function applyScript() {
  let edges;
  try {
    edges = parseScript($('scriptInput').value);
  } catch (error) {
    flash('脚本解析失败：' + error.message, 'bad');
    return;
  }
  stopAuto();
  try {
    for (const edge of edges) {
      if (!state.project.sources.some(s => s.net === edge.net)) {
        throw new LabError(`网络 ${edge.net} 不是开关输入`);
      }
    }
    // Rebuild from scratch with just the new script, grouped per tick.
    const authored = [];
    const groups = new Map();
    for (const edge of edges) {
      if (!groups.has(edge.tick)) groups.set(edge.tick, []);
      groups.get(edge.tick).push({ net: edge.net, value: edge.value });
    }
    let seq = 0;
    for (const [tick, group] of [...groups.entries()].sort((a, b) => a[0] - b[0])) {
      seq += 1;
      authored.push({ tick, edges: group, source: 'script', actionSeq: seq, group: seq });
    }
    state.baseInputs = authored;
    state.project.inputs = clone(authored);
    state.sim = buildSim(state.project);
    while (state.sim.queue.length && state.sim.nextEventTime() <= 0) state.sim.step();
    state.trace = null;
    afterSimChange();
    drawTrace();
    flash(`脚本已应用：${edges.length} 个输入边沿，${authored.length} 个批次。`, 'warn');
  } catch (error) {
    flash(error.message, 'bad');
  }
}

function clearScript() {
  stopAuto();
  $('scriptInput').value = '';
  state.baseInputs = [];
  state.project.inputs = [];
  state.sim = buildSim(state.project);
  state.trace = null;
  afterSimChange();
  drawTrace();
}

function currentProjectForSave() {
  const project = state.sim.toProject();
  // carry over the authoring metadata that the engine does not track
  project.title = state.project.title;
  project.description = state.project.description;
  project.expectations = state.project.expectations;
  if (state.project.layout) project.layout = clone(state.project.layout);
  // merge current UI layout
  if (!project.layout) {
    const layout = {};
    for (const gate of state.project.gates) if (gate.x !== undefined) layout[gate.id] = { x: gate.x, y: gate.y };
    for (const source of state.project.sources) if (source.x !== undefined) layout[source.net] = { x: source.x, y: source.y };
    project.layout = layout;
  }
  return project;
}

function saveProject() {
  const project = currentProjectForSave();
  const withLayout = {
    ...project,
    gates: project.gates.map(g => ({ ...g, ...(project.layout?.[g.id] ?? {}) })),
    sources: project.sources.map(s => ({ ...s, ...(project.layout?.[s.net] ?? {}) })),
  };
  delete withLayout.layout;
  const blob = new Blob([JSON.stringify(withLayout, null, 2)], { type: 'application/json' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = `${(state.project.title || 'logic-lab').replace(/[^\w\-]+/g, '_')}.json`;
  a.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
  flash('工程已保存：重新载入会按相同输入批次复现事件序列。', 'settled');
}

function loadProjectFile(file) {
  const reader = new FileReader();
  reader.onload = () => {
    try {
      const raw = JSON.parse(String(reader.result));
      const project = normalizeProject(raw);
      // layout may be supplied as `layout` map
      if (raw.layout) {
        for (const gate of project.gates) {
          if (raw.layout[gate.id]) Object.assign(gate, raw.layout[gate.id]);
        }
        for (const source of project.sources) {
          if (raw.layout[source.net]) Object.assign(source, raw.layout[source.net]);
        }
      }
      state.project = project;
      state.baseInputs = clone(project.inputs);
      state.selected = null;
      state.trace = null;
      state.view.panTick = 0;
      state.sim = buildSim(project);
      afterSimChange();
      drawTrace();
      applyScriptTextbox();
      flash('工程已载入。点击“跑到稳定/上限”或“单步”复现事件。', 'settled');
    } catch (error) {
      flash('载入失败：' + error.message, 'bad');
    }
  };
  reader.readAsText(file);
}

function verifyReplay() {
  const project = currentProjectForSave();
  const plain = { ...project };
  delete plain.layout;
  delete plain.expectations;
  const a = buildSim(clone(plain));
  const b = buildSim(clone(plain));
  a.run();
  b.run();
  const seqA = a.eventSequence();
  const seqB = b.eventSequence();
  const same = JSON.stringify(seqA) === JSON.stringify(seqB);
  const valuesSame = JSON.stringify(a.snapshotValues()) === JSON.stringify(b.snapshotValues());
  if (same && valuesSame) {
    flash(`复现校验通过：两次独立载入均产生 ${seqA.length} 个事件，序列与终值完全一致。`, 'settled');
  } else {
    flash('复现校验失败：两次载入的事件序列不一致（这不应发生）。', 'bad');
  }
}

/* ------------------------------------------------------------------ */
/* Schematic interaction                                              */
/* ------------------------------------------------------------------ */

function pointerToSvg(event) {
  const svgEl = $('schematic');
  const ctm = svgEl.getScreenCTM();
  if (!ctm) return { x: 0, y: 0 };
  const point = new DOMPoint(event.clientX, event.clientY).matrixTransform(ctm.inverse());
  return { x: point.x, y: point.y };
}

function nodeAtPoint(x, y) {
  for (const gate of state.project.gates ?? []) {
    if (x >= gate.x && x <= gate.x + GATE_W && y >= gate.y && y <= gate.y + GATE_H) {
      return { type: 'gate', id: gate.id };
    }
  }
  for (const source of state.project.sources ?? []) {
    if (x >= source.x && x <= source.x + SRC_W && y >= source.y && y <= source.y + SRC_H) {
      return { type: 'source', id: source.net };
    }
  }
  return null;
}

function setupSchematicHandlers() {
  const root = $('schematic');

  root.addEventListener('pointerdown', event => {
    if (event.button !== 0) return;
    const point = pointerToSvg(event);
    const target = event.target;

    if (target.classList?.contains('output-port')) {
      const net = target.getAttribute('data-net');
      state.pendingWire = { net };
      drawSchematic();
      event.preventDefault();
      return;
    }
    if (target.classList?.contains('input-port')) {
      if (state.pendingWire) {
        const gateId = target.getAttribute('data-gate');
        const index = Number(target.getAttribute('data-input-index'));
        const gate = state.project.gates.find(g => g.id === gateId);
        const net = state.pendingWire.net;
        gate.inputs[index] = net;
        state.pendingWire = null;
        stopAuto();
        // Warn about a direct combinational self-loop before rebuilding; a
        // deliberate feedback loop is still allowed and simulated.
        if (gate.out === net && gate.kind === 'NOT') {
          flash(`注意：${gate.id} 的输入直接接到了自己的输出（自环），会立即振荡。`, 'warn');
        }
        rebuildTo(state.sim.time);
      }
      event.preventDefault();
      return;
    }

    const node = nodeAtPoint(point.x, point.y);
    if (node) {
      state.selected = node;
      state.drag = {
        node,
        start: point,
        originX: node.type === 'gate'
          ? state.project.gates.find(g => g.id === node.id).x
          : state.project.sources.find(s => s.net === node.id).x,
        originY: node.type === 'gate'
          ? state.project.gates.find(g => g.id === node.id).y
          : state.project.sources.find(s => s.net === node.id).y,
        moved: false,
      };
      drawInspector();
      drawSchematic();
      event.preventDefault();
      return;
    }

    state.pendingWire = null;
    state.selected = null;
    state.drag = null;
    drawSchematic();
    drawInspector();
  });

  root.addEventListener('pointermove', event => {
    if (!state.drag) return;
    const point = pointerToSvg(event);
    const dx = point.x - state.drag.start.x;
    const dy = point.y - state.drag.start.y;
    if (Math.abs(dx) + Math.abs(dy) > 2) state.drag.moved = true;
    const target = state.drag.node.type === 'gate'
      ? state.project.gates.find(g => g.id === state.drag.node.id)
      : state.project.sources.find(s => s.net === state.drag.node.id);
    target.x = state.drag.originX + dx;
    target.y = state.drag.originY + dy;
    drawSchematic();
  });

  window.addEventListener('pointerup', () => {
    if (state.drag && state.drag.moved) {
      drawSchematic();
    }
    state.drag = null;
  });

  // wave canvas interactions
  const canvas = $('waveCanvas');
  let waveDrag = null;
  canvas.addEventListener('pointerdown', event => {
    waveDrag = { x: event.clientX, pan: state.view.panTick, moved: false };
  });
  canvas.addEventListener('pointermove', event => {
    if (!waveDrag) return;
    const dx = event.clientX - waveDrag.x;
    if (Math.abs(dx) > 3) {
      waveDrag.moved = true;
      state.view.panTick = Math.max(0, waveDrag.pan - dx / pxPerTick());
      drawWaveform();
    }
  });
  window.addEventListener('pointerup', event => {
    if (waveDrag && !waveDrag.moved) handleWaveClick(event);
    waveDrag = null;
  });
  canvas.addEventListener('wheel', event => {
    event.preventDefault();
    const before = state.zoom;
    state.zoom = clamp(state.zoom * (event.deltaY > 0 ? 0.9 : 1.1), 0.5, 8);
    $('zoomRange').value = String(Math.min(4, state.zoom));
    if (state.zoom !== before) drawWaveform();
  }, { passive: false });
}

function clamp(value, min, max) {
  return Math.min(max, Math.max(min, value));
}

function handleWaveClick(event) {
  if (!state.sim) return;
  const canvas = $('waveCanvas');
  const rect = canvas.getBoundingClientRect();
  const mx = event.clientX - rect.left;
  if (mx < WAVE.labelWidth - 8) return;
  const nets = state.sim.netOrder();
  if (!nets.length) return;
  const geom = waveGeometry(300, nets.length);
  const row = clamp(Math.floor((event.clientY - rect.top - geom.plotTop) / geom.rowSpace), 0, nets.length - 1);
  const tick = state.view.panTick + (mx - WAVE.labelWidth) / pxPerTick();
  selectTrace(nets[row], Math.round(tick));
}

/* ------------------------------------------------------------------ */
/* Palette / toolbar                                                  */
/* ------------------------------------------------------------------ */

function setupToolbar() {
  $('btnLoadExample').addEventListener('click', () => loadExample($('exampleSelect').value));
  $('btnStep').addEventListener('click', () => { stopAuto(); stepOnce(); });
  $('btnRun').addEventListener('click', toggleAuto);
  $('btnRunAll').addEventListener('click', runAll);
  $('btnReset').addEventListener('click', resetSim);
  $('btnSave').addEventListener('click', saveProject);
  $('btnLoad').addEventListener('click', () => $('fileInput').click());
  $('fileInput').addEventListener('change', event => {
    const file = event.target.files?.[0];
    if (file) loadProjectFile(file);
    event.target.value = '';
  });
  $('btnVerify').addEventListener('click', verifyReplay);
  $('btnApplyScript').addEventListener('click', applyScript);
  $('btnClearScript').addEventListener('click', clearScript);
  $('btnUndoSwitch').addEventListener('click', () => {
    if (!state.sim || !state.sim.undoLastInput()) {
      flash('没有可撤销的开关操作。', 'warn');
      return;
    }
    const manualNow = state.sim.toProject().inputs.filter(batch => batch.source === 'manual');
    state.project.inputs = state.project.inputs.filter(batch => batch.source !== 'manual').concat(manualNow);
    state.project.inputs.sort((a, b) => (a.tick - b.tick) || (a.actionSeq - b.actionSeq));
    afterSimChange();
  });

  $('zoomRange').addEventListener('input', event => {
    state.zoom = Number(event.target.value);
    drawWaveform();
  });

  document.querySelectorAll('[data-add-gate]').forEach(button => {
    button.addEventListener('click', () => {
      const kind = button.getAttribute('data-add-gate');
      ensureTwoSources();
      const id = nextGateId();
      const inputs = kind === 'NOT'
        ? [state.project.sources[0].net]
        : [state.project.sources[0].net, state.project.sources[1].net];
      const gate = {
        id, kind, label: id, inputs,
        out: `${id}.out`, rise: 5, fall: 5, mode: 'inertial',
        x: 260, y: 70 + state.project.gates.length * 100,
      };
      state.project.gates.push(gate);
      state.selected = { type: 'gate', id };
      stopAuto();
      rebuildTo(state.sim.time);
    });
  });

  document.querySelectorAll('[data-add-source]').forEach(button => {
    button.addEventListener('click', () => {
      const net = nextSwitchNet();
      state.project.sources.push({
        net, kind: 'switch', label: net, value: 0,
        x: 40, y: 70 + state.project.sources.length * 90,
      });
      state.selected = { type: 'source', id: net };
      rebuildTo(state.sim.time);
    });
  });

  document.addEventListener('keydown', event => {
    if (event.key === 'Escape') {
      state.pendingWire = null;
      drawSchematic();
    }
    if (event.key === 'Delete' && state.selected && !/INPUT|TEXTAREA/.test(document.activeElement.tagName)) {
      if (state.selected.type === 'gate') {
        const removed = state.selected.id;
        const removedNet = state.project.gates.find(g => g.id === removed)?.out;
        state.project.gates = state.project.gates.filter(g => g.id !== removed);
        // Dangling wires: re-point gates that consumed the removed output.
        for (const gate of state.project.gates) {
          if (!gate.inputs.some(net => net === removedNet)) continue;
          const fallback = state.project.sources[0]?.net ?? state.project.nets[0]?.id ?? null;
          gate.inputs = gate.inputs.map(net => (net === removedNet ? fallback : net));
        }
        state.selected = null;
        rebuildTo(state.sim.time);
      }
    }
  });

  window.addEventListener('resize', () => drawWaveform());
}

/* ------------------------------------------------------------------ */
/* Boot                                                               */
/* ------------------------------------------------------------------ */

function boot() {
  normalizeProject({});
  state.project = normalizeProject(EXAMPLES.staticHazard);
  state.baseInputs = clone(state.project.inputs);
  state.sim = buildSim(state.project);

  setupToolbar();
  setupSchematicHandlers();
  afterSimChange();
  drawTrace();
  applyScriptTextbox();
  // Settle the demo so the waveform is immediately readable.
  runAll();
  setStatus('settled', '静态冒险示例已跑完：Y 上有一段红色窄脉冲，点击波形或毛刺清单即可溯源。', state.sim.time);
}

boot();

// Test hooks: expose state and a few pure helpers without affecting the page.
if (typeof globalThis !== 'undefined') {
  globalThis.__LAB_STATE__ = state;
  globalThis.__LAB_HELPERS__ = {
    buildSim,
    normalizeProject,
    currentProjectForSave,
    parseScript,
  };
}

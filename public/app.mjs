// 浏览器端工作台逻辑：原生 SVG 渲染与交互，复用服务端同一套 src/core.mjs 算法。
import {
  analyzeKnot,
  traceStateLoops,
  directedComponents,
  reverseComponent,
  polyToString,
  jonesSubstitution,
  PORT_COORDS,
} from '/src/core.mjs';

const SVG_NS = 'http://www.w3.org/2000/svg';
const R_NODE = 26;
const R_PORT = 33;
const PALETTE = ['#dc2626', '#2563eb', '#16a34a', '#9333ea', '#ea580c', '#0891b2', '#be185d', '#4d7c0f', '#a16207', '#475569'];

// 屏幕坐标：数学 y 轴向上，SVG y 轴向下，故端口偏移 y 取反。
const PORT_SCREEN = PORT_COORDS.map((c) => ({ x: c.x, y: -c.y }));

const SAMPLE = {
  crossings: [
    { id: 'a', over: 0, incoming: [0, 1], x: 240, y: 250 },
    { id: 'b', over: 1, incoming: [1, 2], x: 500, y: 250 },
  ],
  edges: [
    [['a', 0], ['b', 0]],
    [['a', 1], ['b', 3]],
    [['a', 2], ['b', 2]],
    [['a', 3], ['b', 1]],
  ],
  freeLoops: 0,
};
const CURL_SAMPLE = {
  crossings: [{ id: 'c', over: 0, incoming: [0, 3], x: 380, y: 250 }],
  edges: [[['c', 0], ['c', 1]], [['c', 2], ['c', 3]]],
  freeLoops: 0,
};

const state = {
  crossings: [],
  edges: [],
  freeLoops: 0,
  mode: 'edit', // edit | connect | delete
  pendingPort: null,
  selectedId: null,
  undo: [],
  analysis: null,
  selectedState: null,
  compare: { L: null, R: null },
};

const $ = (id) => document.getElementById(id);
const el = (tag, attrs = {}, children = []) => {
  const node = document.createElementNS(SVG_NS, tag);
  for (const [k, v] of Object.entries(attrs)) {
    if (k === 'text') node.textContent = v;
    else node.setAttribute(k, v);
  }
  for (const ch of children) node.appendChild(ch);
  return node;
};
const htmlEl = (tag, attrs = {}, text) => {
  const node = document.createElement(tag);
  Object.entries(attrs).forEach(([k, v]) => node.setAttribute(k, v));
  if (text !== undefined) node.textContent = text;
  return node;
};

function crossingById(id) {
  return state.crossings.find((c) => c.id === id);
}
function portPos(id, port) {
  const c = crossingById(id);
  const v = PORT_SCREEN[port];
  return { x: c.x + v.x * R_PORT, y: c.y + v.y * R_PORT };
}
function topologyGraph() {
  return {
    crossings: state.crossings.map((c) => ({ id: c.id, over: c.over, incoming: [...c.incoming] })),
    edges: state.edges.map((e) => e.map((pt) => [pt[0], pt[1]])),
    freeLoops: state.freeLoops,
  };
}
function occupiedPorts() {
  const set = new Set();
  state.edges.forEach((e) => e.forEach(([id, p]) => set.add(`${id}:${p}`)));
  return set;
}
function flash(message, kind = '') {
  const m = $('message');
  m.textContent = message;
  m.className = `message ${kind}`;
}

// ---------- 渲染：画布 ----------

function renderCanvas() {
  const edgeLayer = $('edgeLayer');
  const nodeLayer = $('nodeLayer');
  const smoothLayer = $('smoothLayer');
  edgeLayer.replaceChildren();
  nodeLayer.replaceChildren();
  smoothLayer.replaceChildren();

  const hl = currentHighlight();
  const edgeColors = new Map();
  if (hl) {
    hl.cycles.forEach((cycle, i) => {
      const color = PALETTE[i % PALETTE.length];
      cycle.edges.forEach((eIdx) => edgeColors.set(eIdx, color));
    });
  }

  state.edges.forEach((e, idx) => {
    const a = portPos(e[0][0], e[0][1]);
    const b = portPos(e[1][0], e[1][1]);
    const color = edgeColors.get(idx);
    const line = el('line', {
      x1: a.x, y1: a.y, x2: b.x, y2: b.y,
      class: `edge-line${color ? ' hl' : ''}`,
      'data-edge': idx,
    });
    if (color) line.setAttribute('stroke', color);
    if (state.mode === 'delete') {
      line.style.cursor = 'pointer';
      line.addEventListener('click', (ev) => {
        ev.stopPropagation();
        deleteEdge(idx);
      });
    }
    edgeLayer.appendChild(line);
  });

  // 自由圆没有交叉几何，用虚线小圆作为符号展示。
  for (let i = 0; i < state.freeLoops; i++) {
    const color = hl ? PALETTE[(hl.cycles.length + i) % PALETTE.length] : '#7c3aed';
    const cx = 34;
    const cy = 30 + i * 30;
    smoothLayer.appendChild(el('circle', { cx, cy, r: 11, class: 'free-loop', stroke: color }));
    const t = el('text', { x: cx + 16, y: cy + 4, text: `自由圆 ${i + 1}` });
    smoothLayer.appendChild(t);
  }

  state.crossings.forEach((c) => nodeLayer.appendChild(renderCrossing(c)));

  if (state.pendingPort) {
    const p = portPos(state.pendingPort[0], state.pendingPort[1]);
    nodeLayer.appendChild(el('circle', { cx: p.x, cy: p.y, r: 8, fill: 'none', stroke: '#2563eb', 'stroke-width': 2, class: 'pending' }));
  }
}

function renderCrossing(c) {
  const g = el('g', { class: `crossing-node${state.selectedId === c.id ? ' selected' : ''}`, 'data-id': c.id });
  g.appendChild(el('circle', { cx: c.x, cy: c.y, r: R_NODE, class: 'body', fill: '#ffffff', stroke: '#9ca3af', 'stroke-width': 1.5 }));

  const chord = (p, q, extra = {}) => {
    const a = { x: c.x + PORT_SCREEN[p].x * (R_NODE - 2), y: c.y + PORT_SCREEN[p].y * (R_NODE - 2) };
    const b = { x: c.x + PORT_SCREEN[q].x * (R_NODE - 2), y: c.y + PORT_SCREEN[q].y * (R_NODE - 2) };
    return el('line', { x1: a.x, y1: a.y, x2: b.x, y2: b.y, ...extra });
  };
  const evenStrand = [0, 2];
  const oddStrand = [1, 3];
  const upperIsEven = c.over === 0;
  const underPorts = upperIsEven ? oddStrand : evenStrand;
  const overPorts = upperIsEven ? evenStrand : oddStrand;
  g.appendChild(chord(underPorts[0], underPorts[1], { stroke: '#374151', 'stroke-width': 2.4 }));
  // 上股白色光晕在视觉上截断下股，表达 over/under。
  g.appendChild(chord(overPorts[0], overPorts[1], { stroke: '#ffffff', 'stroke-width': 7 }));
  g.appendChild(chord(overPorts[0], overPorts[1], { stroke: '#111827', 'stroke-width': 2.4 }));

  // 方向箭头：incoming 端口的股朝点内行进。
  c.incoming.forEach((p) => {
    const v = PORT_SCREEN[p];
    const from = { x: c.x + v.x * 19, y: c.y + v.y * 19 };
    const to = { x: c.x + v.x * 9, y: c.y + v.y * 9 };
    g.appendChild(el('line', { x1: from.x, y1: from.y, x2: to.x, y2: to.y, stroke: '#2563eb', 'stroke-width': 1.8, 'marker-end': 'url(#arrow)' }));
  });

  const label = el('text', { x: c.x, y: c.y - R_NODE - 8, 'text-anchor': 'middle', class: 'cid', text: c.id });
  g.appendChild(label);

  for (let p = 0; p < 4; p++) {
    const pos = { x: c.x + PORT_SCREEN[p].x * R_PORT, y: c.y + PORT_SCREEN[p].y * R_PORT };
    const isIn = c.incoming.includes(p);
    const dot = el('circle', {
      cx: pos.x, cy: pos.y, r: 5,
      fill: isIn ? '#2563eb' : '#ffffff',
      stroke: '#374151', 'stroke-width': 1.2,
      class: 'port-dot', 'data-port': `${c.id}:${p}`,
    });
    const t = el('text', {
      x: c.x + PORT_SCREEN[p].x * (R_PORT + 13),
      y: c.y + PORT_SCREEN[p].y * (R_PORT + 13) + 3.5,
      'text-anchor': 'middle', text: String(p),
    });
    dot.addEventListener('click', (ev) => {
      ev.stopPropagation();
      onPortClick(c.id, p);
    });
    g.appendChild(dot);
    g.appendChild(t);
  }

  g.addEventListener('click', (ev) => {
    ev.stopPropagation();
    state.selectedId = c.id;
    renderAll();
  });
  attachDrag(g, c);
  return g;
}

function attachDrag(g, c) {
  let dragging = false;
  const svg = $('canvas');
  const toSvg = (ev) => {
    const pt = svg.createSVGPoint();
    pt.x = ev.clientX;
    pt.y = ev.clientY;
    return pt.matrixTransform(svg.getScreenCTM().inverse());
  };
  g.addEventListener('pointerdown', (ev) => {
    if (state.mode !== 'edit') return;
    dragging = true;
    g.setPointerCapture(ev.pointerId);
  });
  g.addEventListener('pointermove', (ev) => {
    if (!dragging) return;
    const p = toSvg(ev);
    c.x = Math.max(60, Math.min(700, p.x));
    c.y = Math.max(60, Math.min(460, p.y));
    renderCanvas();
  });
  g.addEventListener('pointerup', () => {
    dragging = false;
  });
}

function currentHighlight() {
  if (state.selectedState === null || !state.analysis || state.analysis.status !== 'ok') return null;
  const choices = state.analysis.states[state.selectedState].choices;
  return traceStateLoops(topologyGraph(), choices);
}

// ---------- 编辑操作 ----------

function onPortClick(id, port) {
  if (state.mode !== 'connect') return;
  const key = `${id}:${port}`;
  const occupied = occupiedPorts();
  if (!state.pendingPort) {
    if (occupied.has(key)) return flash(`端口 ${id}/${port} 已被占用，请选空闲端口`, 'err');
    state.pendingPort = [id, port];
    flash(`已选起点 ${id}/${port}，再点一个空闲端口完成连线`);
    renderCanvas();
    return;
  }
  const [id2, port2] = state.pendingPort;
  if (id2 === id && port2 === port) {
    state.pendingPort = null;
    return renderCanvas();
  }
  if (occupied.has(key)) {
    flash(`端口 ${id}/${port} 已被占用`, 'err');
    state.pendingPort = null;
    return renderCanvas();
  }
  if (id2 === id && port2 === port) return;
  const edge = [[id2, port2], [id, port]];
  state.edges.push(edge);
  state.undo.push({ type: 'edge', action: 'add', edge });
  state.pendingPort = null;
  flash(`已连线 ${id2}/${port2} ↔ ${id}/${port}（屏幕布线，不产生新交叉点）`, 'ok');
  afterStructuralEdit();
}

function deleteEdge(idx) {
  const [edge] = state.edges.splice(idx, 1);
  state.undo.push({ type: 'edge', action: 'delete', edge });
  flash('已删除连线，可用撤销恢复', 'ok');
  afterStructuralEdit();
}

function undo() {
  const entry = state.undo.pop();
  if (!entry) return flash('没有可撤销的操作', 'err');
  if (entry.type === 'edge') {
    if (entry.action === 'add') {
      const i = state.edges.findIndex((e) => JSON.stringify(e) === JSON.stringify(entry.edge));
      if (i >= 0) state.edges.splice(i, 1);
    } else {
      state.edges.push(entry.edge);
    }
  } else if (entry.type === 'crossing') {
    state.crossings.push(entry.crossing);
    state.edges.push(...entry.edges);
  } else if (entry.type === 'direction') {
    for (const [id, incoming] of entry.before) crossingById(id).incoming = incoming;
  }
  flash('已撤销，组合图恢复一致', 'ok');
  afterStructuralEdit();
}

// 任何改变组合拓扑/方向的操作后：若已计算过就重算，保证结果与图始终一致。
function afterStructuralEdit() {
  if (state.analysis) runAnalysis();
  else renderAll();
}

function addCrossing() {
  if (state.crossings.length >= 10) return flash('最多 10 个交叉点', 'err');
  let i = state.crossings.length + 1;
  let id = `c${i}`;
  const existing = new Set(state.crossings.map((c) => c.id));
  while (existing.has(id)) id = `c${++i}`;
  const col = state.crossings.length % 3;
  const row = Math.floor(state.crossings.length / 3);
  state.crossings.push({ id, over: 0, incoming: [0, 1], x: 150 + col * 220, y: 120 + row * 170 });
  state.selectedId = id;
  afterStructuralEdit();
}

function deleteSelected() {
  if (!state.selectedId) return;
  const c = crossingById(state.selectedId);
  const attached = state.edges.filter((e) => e.some(([id]) => id === c.id));
  state.edges = state.edges.filter((e) => !attached.includes(e));
  state.crossings = state.crossings.filter((x) => x.id !== c.id);
  state.undo.push({ type: 'crossing', crossing: c, edges: attached });
  state.selectedId = null;
  flash('已删除交叉点及其连线（可用撤销整体恢复）', 'ok');
  afterStructuralEdit();
}

function setMode(mode) {
  state.mode = mode;
  state.pendingPort = null;
  $('connectMode').classList.toggle('active', mode === 'connect');
  $('connectMode').textContent = `🔗 连线模式：${mode === 'connect' ? '开' : '关'}`;
  $('deleteMode').classList.toggle('active', mode === 'delete');
  $('deleteMode').textContent = `✂ 删边模式：${mode === 'delete' ? '开' : '关'}`;
  renderCanvas();
}

// ---------- 检查器 / 分量 ----------

function renderInspector() {
  const box = $('inspector');
  box.replaceChildren();
  const c = state.selectedId ? crossingById(state.selectedId) : null;
  if (!c) {
    box.appendChild(htmlEl('p', { class: 'muted' }, '点击画布上的交叉点进行编辑；拖动可移动（坐标仅用于显示）。'));
    return;
  }
  const kv = htmlEl('dl', { class: 'kv' });
  const idWrap = htmlEl('div');
  idWrap.appendChild(htmlEl('span', { class: 'small' }, 'id：'));
  const idInput = htmlEl('input', { value: c.id, maxlength: 12 });
  idInput.addEventListener('change', () => {
    const next = idInput.value.trim();
    if (!/^[\x00-\x7F]+$/.test(next) || !next) return flash('id 必须是非空 ASCII 字符串', 'err');
    if (state.crossings.some((x) => x.id === next)) return flash('id 重复', 'err');
    state.edges.forEach((e) => e.forEach((pt) => { if (pt[0] === c.id) pt[0] = next; }));
    c.id = next;
    state.selectedId = next;
    afterStructuralEdit();
  });
  idWrap.appendChild(idInput);
  box.appendChild(idWrap);

  const overWrap = htmlEl('div');
  overWrap.appendChild(htmlEl('span', { class: 'small' }, '过穿 over：'));
  const btn = htmlEl('button', { type: 'button' }, `over=${c.over}（${c.over === 0 ? '偶数端口股在上' : '奇数端口股在上'}，点击切换）`);
  btn.addEventListener('click', () => { c.over = 1 - c.over; afterStructuralEdit(); });
  overWrap.appendChild(btn);
  box.appendChild(overWrap);

  const inWrap = htmlEl('div');
  inWrap.appendChild(htmlEl('div', { class: 'small' }, 'incoming 进入端口（须一偶一奇）：'));
  for (let p = 0; p < 4; p++) {
    const pb = htmlEl('button', { type: 'button', class: `port-btn${c.incoming.includes(p) ? ' in' : ''}` }, `${p}${c.incoming.includes(p) ? ' ✓' : ''}`);
    pb.addEventListener('click', () => {
      if (c.incoming.includes(p)) c.incoming = c.incoming.filter((x) => x !== p);
      else if (c.incoming.length < 2) c.incoming.push(p);
      else return flash('每个交叉点恰好两个 incoming 端口', 'err');
      c.incoming.sort();
      afterStructuralEdit();
    });
    inWrap.appendChild(pb);
  }
  box.appendChild(inWrap);

  const del = htmlEl('button', { type: 'button', class: 'danger' }, '删除该交叉点');
  del.addEventListener('click', deleteSelected);
  box.appendChild(del);
}

function renderComponents() {
  const box = $('components');
  box.replaceChildren();
  if (!state.analysis || state.analysis.status !== 'ok' || state.crossings.length === 0) {
    box.appendChild(htmlEl('p', { class: 'muted' }, state.freeLoops > 0 ? `另有 ${state.freeLoops} 个无交叉自由圆。` : '计算后列出每个定向分量。'));
    return;
  }
  const comps = directedComponents(topologyGraph());
  comps.forEach((comp, i) => {
    const row = htmlEl('div', { style: 'margin:6px 0' });
    row.appendChild(htmlEl('span', { class: 'small' }, `分量 ${i + 1}：经过 ${comp.crossingIds.join(', ')}；边段 ${comp.edges.length} 条。`));
    const b = htmlEl('button', { type: 'button', style: 'margin-left:8px' }, '反转整条分量方向');
    b.addEventListener('click', () => {
      const before = comp.crossingIds.map((id) => [id, [...crossingById(id).incoming]]);
      const reversed = reverseComponent(topologyGraph(), i);
      reversed.crossings.forEach((rc) => {
        crossingById(rc.id).incoming = [...rc.incoming];
      });
      state.undo.push({ type: 'direction', before });
      flash('整条分量方向已反转：相关 incoming 同时换到对侧端口，方向保持连续；可撤销恢复', 'ok');
      afterStructuralEdit();
    });
    row.appendChild(b);
    box.appendChild(row);
  });
  if (state.freeLoops > 0) box.appendChild(htmlEl('p', { class: 'small' }, `另有 ${state.freeLoops} 个无交叉自由圆（无方向可反转）。`));
}

// ---------- 计算结果 ----------

function runAnalysis() {
  const graph = topologyGraph();
  const result = analyzeKnot(graph);
  state.analysis = result;
  state.selectedState = null;
  renderErrors(result);
  renderSummary(result);
  renderStates(result);
  renderMerge(result);
  renderComponents();
  renderCanvas();
  if (result.status === 'ok') flash('计算完成：括号多项式已按全部平滑态逐项合并', 'ok');
  else flash(`图无效：${result.errors.length} 个校验问题`, 'err');
}

function renderErrors(result) {
  const ul = $('errors');
  ul.replaceChildren();
  if (result.status === 'ok') {
    ul.appendChild(htmlEl('li', { style: 'color:var(--ok)' }, '校验通过：端口唯一占用、方向连续、旋转系统平面性 V-E+F=2。'));
    return;
  }
  result.errors.forEach((e) => ul.appendChild(htmlEl('li', {}, e)));
}

function jonesText(poly) {
  if (!poly.length) return '0';
  return jonesSubstitution(poly)
    .map(({ exponent, coefficient }) => {
      const den = 4;
      const num = Math.round(exponent * 4);
      let exp;
      if (num === 0) exp = '';
      else if (num % den === 0) exp = `t^${num / den}`;
      else exp = `t^(${num}/${den})`;
      return `${coefficient}${exp}`;
    })
    .join(' + ');
}

function renderSummary(result) {
  const box = $('summary');
  box.replaceChildren();
  if (result.status !== 'ok') {
    box.appendChild(htmlEl('p', { class: 'muted' }, '无效图，无不变量输出。'));
    return;
  }
  const dl = htmlEl('dl', { class: 'kv' });
  const rows = [
    ['扭数 w', String(result.writhe)],
    ['括号多项式 ⟨D⟩', polyToString(result.bracket)],
    ['归一化 F(A)=(-A³)^(-w)⟨D⟩', polyToString(result.normalized)],
    ['Jones 形式换元 V(t)（A=t^(-1/4)，不舍入）', jonesText(result.normalized)],
    ['平滑态总数', String(result.states.length)],
  ];
  rows.forEach(([k, v]) => {
    dl.appendChild(htmlEl('dt', {}, k));
    dl.appendChild(htmlEl('dd', { class: 'poly' }, v));
  });
  box.appendChild(dl);
}

function renderStates(result) {
  const table = $('statesTable');
  table.replaceChildren();
  const thead = htmlEl('thead');
  const hr = htmlEl('tr');
  ['#', 'choices（按 id 排序）', '#A', '#B', '闭环数 l', '贡献 A^(#A-#B)·δ^(l-1)'].forEach((h) => hr.appendChild(htmlEl('th', {}, h)));
  thead.appendChild(hr);
  table.appendChild(thead);
  const tbody = htmlEl('tbody');
  if (result.status !== 'ok') {
    table.appendChild(tbody);
    return;
  }
  result.states.forEach((s, i) => {
    const tr = htmlEl('tr', { class: `state-row${state.selectedState === i ? ' selected' : ''}` });
    [String(i), s.choices.join(' '), String(s.aCount), String(s.bCount), String(s.loops), polyToString(s.contribution)].forEach((v) =>
      tr.appendChild(htmlEl('td', { class: 'poly' }, v)),
    );
    tr.addEventListener('click', () => {
      state.selectedState = state.selectedState === i ? null : i;
      $('stateInfo').textContent = state.selectedState === null ? '' : `已选第 ${i} 态：${s.choices.join('')}，沿 ${s.loops} 个闭环高亮（含自由圆）`;
      renderCanvas();
      renderStates(result);
    });
    tbody.appendChild(tr);
  });
  table.appendChild(tbody);
}

function renderMerge(result) {
  const table = $('mergeTable');
  table.replaceChildren();
  const thead = htmlEl('thead');
  const hr = htmlEl('tr');
  ['步骤', '本态贡献', '合并后累计多项式', '消去/变化说明'].forEach((h) => hr.appendChild(htmlEl('th', {}, h)));
  thead.appendChild(hr);
  table.appendChild(thead);
  const tbody = htmlEl('tbody');
  if (result.status !== 'ok') {
    table.appendChild(tbody);
    return;
  }
  const running = new Map();
  result.states.forEach((s, i) => {
    const before = new Map(running);
    const notes = [];
    for (const term of s.contribution) {
      const e = term.exponent;
      const c = BigInt(term.coefficient);
      const next = (running.get(e) ?? 0n) + c;
      if (next === 0n) {
        running.delete(e);
        notes.push(`指数 ${e}：${before.get(e)} + (${c}) = 0，零项移除`);
      } else {
        running.set(e, next);
        notes.push(`指数 ${e}：${before.has(e) ? before.get(e) : '0'} + (${c}) = ${next}`);
      }
    }
    const tr = htmlEl('tr');
    tr.appendChild(htmlEl('td', {}, `#${i} ${s.choices.join('')}`));
    tr.appendChild(htmlEl('td', { class: 'poly' }, polyToString(s.contribution)));
    tr.appendChild(htmlEl('td', { class: 'poly' }, polyToString([...running.entries()].sort((a, b) => a[0] - b[0]).map(([exponent, coefficient]) => ({ exponent, coefficient: coefficient.toString() })))));
    tr.appendChild(htmlEl('td', { class: 'poly' }, notes.join('；')));
    tbody.appendChild(tr);
  });
  const finalTr = htmlEl('tr');
  finalTr.appendChild(htmlEl('td', {}, '最终括号'));
  finalTr.appendChild(htmlEl('td', {}, ''));
  finalTr.appendChild(htmlEl('td', { class: 'poly' }, polyToString(result.bracket)));
  finalTr.appendChild(htmlEl('td', { class: 'poly' }, '同指数已合并、零项已移除，指数递增排列'));
  tbody.appendChild(finalTr);
  table.appendChild(tbody);
}

// ---------- 服务端保存 / 比较 ----------

async function api(path, options) {
  const res = await fetch(path, {
    headers: { 'content-type': 'application/json' },
    ...options,
  });
  const body = await res.json();
  if (!res.ok) throw new Error((body.errors || ['请求失败']).join('；'));
  return body;
}

async function saveGraph() {
  const name = $('graphName').value.trim() || `图 ${new Date().toLocaleTimeString()}`;
  try {
    const saved = await api('/api/graphs', { method: 'POST', body: JSON.stringify({ name, graph: topologyGraph() }) });
    flash(`已保存为「${name}」版本 v${saved.version}，拓扑哈希 ${saved.topologyHash.slice(0, 12)}…`, 'ok');
    await refreshSaved();
  } catch (e) {
    flash(`保存被拒：${e.message}`, 'err');
  }
}

async function refreshSaved() {
  const list = await api('/api/graphs');
  const table = $('savedTable');
  table.replaceChildren();
  const thead = htmlEl('thead');
  const hr = htmlEl('tr');
  ['名称', '版本', 'w', '归一化 F(A)', '拓扑哈希', '操作'].forEach((h) => hr.appendChild(htmlEl('th', {}, h)));
  thead.appendChild(hr);
  table.appendChild(thead);
  const tbody = htmlEl('tbody');
  list.forEach((g) => {
    g.versions.forEach((v) => {
      const tr = htmlEl('tr');
      tr.appendChild(htmlEl('td', {}, g.name));
      tr.appendChild(htmlEl('td', {}, `v${v.version}`));
      tr.appendChild(htmlEl('td', {}, String(v.analysis.writhe)));
      tr.appendChild(htmlEl('td', { class: 'poly' }, polyToString(v.analysis.normalized)));
      tr.appendChild(htmlEl('td', { class: 'poly' }, v.topologyHash.slice(0, 10) + '…'));
      const actions = htmlEl('td');
      const load = htmlEl('button', { type: 'button' }, '载入编辑器');
      load.addEventListener('click', () => loadIntoEditor(g.id, v.version));
      const toL = htmlEl('button', { type: 'button' }, '→左图');
      toL.addEventListener('click', () => loadCompareSlot('L', g.id, v.version));
      const toR = htmlEl('button', { type: 'button' }, '→右图');
      toR.addEventListener('click', () => loadCompareSlot('R', g.id, v.version));
      actions.append(load, toL, toR);
      tr.appendChild(actions);
      tbody.appendChild(tr);
    });
  });
  table.appendChild(tbody);
}

async function loadIntoEditor(id, version) {
  const doc = await api(`/api/graphs/${id}/versions/${version}`);
  const g = doc.graph;
  state.crossings = g.crossings.map((c, i) => ({ ...c, x: 150 + (i % 3) * 220, y: 120 + Math.floor(i / 3) * 170 }));
  state.edges = g.edges.map((e) => e.map((pt) => [...pt]));
  state.freeLoops = g.freeLoops;
  $('freeLoops').value = String(g.freeLoops);
  state.selectedId = null;
  state.undo = [];
  runAnalysis();
  flash('已从服务端载入该版本（按端口拓扑恢复，画布坐标重新布局）', 'ok');
}

async function loadCompareSlot(slot, id, version) {
  const doc = await api(`/api/graphs/${id}/versions/${version}`);
  state.compare[slot] = doc;
  renderCompare();
}

function miniSvg(container, doc) {
  const svg = el('svg', { viewBox: '0 0 300 220', xmlns: SVG_NS });
  const g = doc.graph;
  const placed = new Map(g.crossings.map((c, i) => [c.id, { x: 70 + (i % 2) * 150, y: 70 + Math.floor(i / 2) * 90 }]));
  const pos = (id, p) => {
    const c = placed.get(id);
    return { x: c.x + PORT_SCREEN[p].x * 20, y: c.y + PORT_SCREEN[p].y * 20 };
  };
  g.edges.forEach((e) => {
    const a = pos(e[0][0], e[0][1]);
    const b = pos(e[1][0], e[1][1]);
    svg.appendChild(el('line', { x1: a.x, y1: a.y, x2: b.x, y2: b.y, stroke: '#374151', 'stroke-width': 1.8 }));
  });
  g.crossings.forEach((c) => {
    const p = placed.get(c.id);
    svg.appendChild(el('circle', { cx: p.x, cy: p.y, r: 15, fill: '#fff', stroke: '#9ca3af' }));
    const t = el('text', { x: p.x, y: p.y + 4, 'text-anchor': 'middle', text: c.id });
    svg.appendChild(t);
  });
  for (let i = 0; i < g.freeLoops; i++) {
    svg.appendChild(el('circle', { cx: 20, cy: 20 + i * 22, r: 8, class: 'free-loop' }));
  }
  container.appendChild(svg);
}

function renderCompare() {
  const verdict = $('compareVerdict');
  for (const slot of ['L', 'R']) {
    const box = $(`slot${slot}`);
    box.replaceChildren();
    box.appendChild(htmlEl('h3', {}, slot === 'L' ? '左图' : '右图'));
    const doc = state.compare[slot];
    if (!doc) {
      box.appendChild(htmlEl('p', { class: 'muted' }, '从已保存列表“载入到左图/右图”。'));
      continue;
    }
    miniSvg(box, doc);
    const dl = htmlEl('dl', { class: 'kv' });
    [
      ['拓扑哈希', doc.topologyHash.slice(0, 16) + '…'],
      ['w', String(doc.analysis.writhe)],
      ['括号', polyToString(doc.analysis.bracket)],
      ['归一化', polyToString(doc.analysis.normalized)],
    ].forEach(([k, v]) => {
      dl.appendChild(htmlEl('dt', {}, k));
      dl.appendChild(htmlEl('dd', { class: 'poly' }, v));
    });
    box.appendChild(dl);
  }
  const { L, R } = state.compare;
  if (!L || !R) {
    verdict.textContent = '尚未载入两侧。';
    verdict.className = 'verdict muted';
    return;
  }
  const sameNorm = JSON.stringify(L.analysis.normalized) === JSON.stringify(R.analysis.normalized);
  const sameTopo = L.topologyHash === R.topologyHash;
  verdict.classList.remove('muted', 'diff', 'same');
  if (sameTopo) {
    verdict.classList.add('same');
    verdict.textContent = '两侧端口拓扑哈希相同：是同一个组合图（可能为不同版本）。';
  } else if (sameNorm) {
    verdict.classList.add('same');
    verdict.textContent = '归一化多项式相同，但拓扑哈希不同：该不变量不能区分这两个图，这不构成变形等价证明。';
  } else {
    verdict.classList.add('diff');
    verdict.textContent = '归一化多项式不同：两个图不等价（归一化是纽结不变量）。';
  }
}

// ---------- 总渲染与事件 ----------

function renderAll() {
  renderCanvas();
  renderInspector();
  if (state.analysis) {
    renderErrors(state.analysis);
    renderSummary(state.analysis);
    renderStates(state.analysis);
    renderMerge(state.analysis);
  }
}

function loadSample(sample) {
  state.crossings = sample.crossings.map((c) => ({ ...c, incoming: [...c.incoming] }));
  state.edges = sample.edges.map((e) => e.map((pt) => [...pt]));
  state.freeLoops = sample.freeLoops;
  $('freeLoops').value = String(sample.freeLoops);
  state.undo = [];
  state.selectedId = null;
  runAnalysis();
}

$('addCrossing').addEventListener('click', addCrossing);
$('connectMode').addEventListener('click', () => setMode(state.mode === 'connect' ? 'edit' : 'connect'));
$('deleteMode').addEventListener('click', () => setMode(state.mode === 'delete' ? 'edit' : 'delete'));
$('undoEdge').addEventListener('click', undo);
$('freeLoops').addEventListener('change', (ev) => {
  const v = Number(ev.target.value);
  state.freeLoops = Math.max(0, Math.min(4, Number.isInteger(v) ? v : 0));
  ev.target.value = String(state.freeLoops);
  afterStructuralEdit();
});
$('analyze').addEventListener('click', runAnalysis);
$('loadSample').addEventListener('click', () => loadSample(SAMPLE));
$('loadCurl').addEventListener('click', () => loadSample(CURL_SAMPLE));
$('selectAllA').addEventListener('click', () => {
  if (state.analysis?.status === 'ok') {
    state.selectedState = 0;
    renderCanvas();
    renderStates(state.analysis);
  }
});
$('clearState').addEventListener('click', () => {
  state.selectedState = null;
  $('stateInfo').textContent = '';
  renderCanvas();
  if (state.analysis) renderStates(state.analysis);
});
$('saveGraph').addEventListener('click', saveGraph);
$('refreshSaved').addEventListener('click', () => refreshSaved().catch((e) => flash(e.message, 'err')));
$('canvas').addEventListener('click', () => {
  state.selectedId = null;
  renderAll();
});

loadSample(SAMPLE);
refreshSaved().catch(() => {});

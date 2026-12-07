// public/app.js — 乐谱排练路线编辑器客户端（原生 JS + SVG，无框架/无依赖）。
// 编译直接复用服务端同源提供的 src/core.mjs，页面解释与编译结果来自同一次编译。
import { compileRoadmap } from '/src/core.mjs';

/* ================= 常量与状态 ================= */

const REPEAT_COLORS = ['#2563eb', '#7c3aed', '#0891b2', '#be185d'];
const MARK_COLORS = { segno: '#4f46e5', coda: '#0d9488' };
const NAV_STYLE = {
  dc: { bg: '#6d28d9', label: 'D.C.' },
  ds: { bg: '#7c3aed', label: 'D.S.' },
  toCoda: { bg: '#0d9488', label: 'To Coda' },
  fine: { bg: '#e11d48', label: 'Fine' },
};
const REASON_INFO = {
  start: { label: '起点 start', cls: 'reason-start', text: '路线第一次实际发生：从边界 0 进入第一小节，passPath 为初始反复栈。' },
  linear: { label: '线性 linear', cls: 'reason-linear', text: '由前一小节顺序推进到达；进入边是普通的 p+1，没有非线性跳转。' },
  repeat: { label: '反复 repeat', cls: 'reason-repeat', text: '某段反复尚未走完总遍数，执行 repeat-back 回到该段 start 并保留帧；本小节是回跳后第一次实际发生。若回跳后先遇到被略过的房子，该原因会保留到下一次实际发生。' },
  dc: { label: 'D.C. dc', cls: 'reason-dc', text: 'D.C. 指令在其所在小节确实发生后立刻执行：跳到开头边界 0，清空活动反复栈，置 afterJump 与 al 模式；该指令此后只是谱面标记。' },
  ds: { label: 'D.S. ds', cls: 'reason-ds', text: 'D.S. 指令在其所在小节确实发生后立刻执行：跳到 Segno 目标边界，清空活动反复栈，置 afterJump 与 al 模式；该指令只执行一次。' },
  coda: { label: 'Coda coda', cls: 'reason-coda', text: '只有 mode=coda（由 al=coda 的 D.C./D.S. 激活）时 To Coda 才跳转：跳到 Coda 目标边界并清空反复栈，mode 回到 none；coda 跳转不重置 afterJump，也不重新授权 D.C./D.S.。' },
};
const KIND_LABEL = {
  'repeat-enter': '进入反复', 'repeat-back': '反复回跳', 'repeat-exit': '反复退出',
  'ending-skip': '略过房子', dc: 'D.C.', ds: 'D.S.', coda: 'To Coda', fine: 'Fine',
};

const $ = (sel, root = document) => root.querySelector(sel);
const $$ = (sel, root = document) => [...root.querySelectorAll(sel)];
const clone = (v) => JSON.parse(JSON.stringify(v));

function esc(s) {
  return String(s ?? '').replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
}
function formatTime(iso) {
  if (!iso) return '—';
  const d = new Date(iso);
  if (Number.isNaN(d.getTime())) return String(iso);
  return d.toLocaleString('zh-CN', { month: '2-digit', day: '2-digit', hour: '2-digit', minute: '2-digit' });
}

function normalizeDoc(d) {
  const doc = d && typeof d === 'object' ? clone(d) : {};
  if (!Array.isArray(doc.measures) || doc.measures.length === 0) {
    doc.measures = [{ id: 'm1', label: '1' }];
  }
  doc.repeats = Array.isArray(doc.repeats) ? doc.repeats : [];
  doc.segno = doc.segno && typeof doc.segno === 'object' ? doc.segno : {};
  doc.coda = doc.coda && typeof doc.coda === 'object' ? doc.coda : {};
  doc.navigation = doc.navigation && typeof doc.navigation === 'object' ? doc.navigation : {};
  if (doc.repeatsAfterJump !== 'replay') doc.repeatsAfterJump = 'ignore';
  if (!Number.isInteger(doc.maxOccurrences)) doc.maxOccurrences = 512;
  return doc;
}

// doc：当前可编辑输入；meta：版本来源；route：最近一次同次编译结果
let doc = normalizeDoc(null);
const meta = { versionId: null, name: '内置样例', savedAt: null, source: 'seed', dirty: false };
let route = null; // { result, compiledAt }
let cursor = 0;
let selectedMeasureId = null;
let activeTab = 'edit';
let eventsFilterSkip = false;
let houseFocusKey = null;

// 编辑历史（按手势快照；撤销/重做只作用于 doc）
let past = [];
let future = [];
const HISTORY_LIMIT = 120;

/* ================= 通用 UI ================= */

let toastTimer = null;
function toast(message, type = 'info') {
  const el = $('#toast');
  el.textContent = message;
  el.classList.toggle('error', type === 'error');
  el.classList.add('show');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => el.classList.remove('show'), 2800);
}

async function api(path, options = {}) {
  const res = await fetch(path, {
    headers: { 'content-type': 'application/json' },
    ...options,
    body: options.body ? JSON.stringify(options.body) : undefined,
  });
  let data = null;
  try { data = await res.json(); } catch { /* 非 JSON */ }
  if (!res.ok) throw new Error(data?.message || `HTTP ${res.status}`);
  return data;
}

function switchTab(name) {
  activeTab = name;
  $$('.tab').forEach((b) => b.classList.toggle('active', b.dataset.tab === name));
  $$('.tab-pane').forEach((p) => { p.hidden = p.id !== `tab-${name}`; });
}

/* ================= 历史 ================= */

const snapshot = () => JSON.stringify(doc);

function captureHistory() {
  const s = snapshot();
  if (past[past.length - 1] !== s) {
    past.push(s);
    if (past.length > HISTORY_LIMIT) past.shift();
  }
  future = [];
  updateHistoryButtons();
}

function updateHistoryButtons() {
  $('#btn-undo').disabled = past.length === 0;
  $('#btn-redo').disabled = future.length === 0;
}

function undo() {
  if (!past.length) return;
  future.push(snapshot());
  doc = JSON.parse(past.pop());
  meta.dirty = true;
  afterHistoryRestore();
  toast('已撤销');
}

function redo() {
  if (!future.length) return;
  past.push(snapshot());
  doc = JSON.parse(future.pop());
  meta.dirty = true;
  afterHistoryRestore();
  toast('已重做');
}

function afterHistoryRestore() {
  renderEditor();
  updateVersionChrome();
  recompile({ resetCursor: true });
  updateHistoryButtons();
}

/* ================= 编译与派生渲染 ================= */

function recompile() {
  const result = compileRoadmap(doc);
  route = { result, compiledAt: new Date() };
  cursor = 0; // 新结果绝不套用旧发生游标
  if (selectedMeasureId && !doc.measures.some((m) => m.id === selectedMeasureId)) {
    selectedMeasureId = null;
  }
  renderScore();
  renderOccStrip();
  renderNavigator();
  renderDetail();
  renderEvents();
  renderRouteBar();
  updateHistoryButtons();
}

function currentOccurrence() {
  return route?.result?.occurrences?.[cursor] || null;
}

function setCursor(i, opts = {}) {
  const n = route?.result?.occurrences?.length || 0;
  if (n === 0) { cursor = 0; renderNavigator(); renderScore(); renderDetail(); renderOccStrip(); return; }
  cursor = Math.max(0, Math.min(n - 1, i));
  renderNavigator();
  renderOccStrip();
  renderScore();
  renderDetail();
  if (opts.scroll !== false) scrollCursorIntoView();
}

function scrollCursorIntoView() {
  const occ = currentOccurrence();
  if (!occ) return;
  const mi = doc.measures.findIndex((m) => m.id === occ.measureId);
  if (mi < 0) return;
  const scroller = $('#score-scroll');
  const X0 = 78;
  const MW = 118;
  const target = X0 + mi * MW + MW / 2;
  const left = scroller.scrollLeft;
  const right = left + scroller.clientWidth;
  if (target < left + 40) scroller.scrollLeft = Math.max(0, target - 80);
  else if (target > right - 40) scroller.scrollLeft = target - scroller.clientWidth + 80;
}

/* ================= 路线来源条 ================= */

function renderRouteBar() {
  const prov = $('#route-provenance');
  const statusEl = $('#route-status');
  if (!route) {
    prov.innerHTML = '尚未编译';
    statusEl.innerHTML = '<span class="pill pill-muted">无路线</span>';
    return;
  }
  const { result, compiledAt } = route;
  let sourceHtml;
  if (meta.source === 'seed' || !meta.versionId) {
    sourceHtml = `<b>路线来源：</b>内置样例编辑（未保存为版本）<br><span class="muted">编译于 ${formatTime(compiledAt.toISOString())} · 新编译游标已归零</span>`;
  } else {
    const saved = meta.dirty
      ? `基于已保存版本「${esc(meta.name)}」<code>${esc(meta.versionId.slice(0, 8))}</code> 的<b>未保存编辑</b>`
      : `已保存版本「${esc(meta.name)}」<code>${esc(meta.versionId.slice(0, 8))}</code> · ${formatTime(meta.savedAt)}`;
    sourceHtml = `<b>路线来源：</b>${saved}<br><span class="muted">编译于 ${formatTime(compiledAt.toISOString())}；路线是该版本输入的派生结果</span>`;
  }
  prov.innerHTML = sourceHtml;

  if (result.status === 'ok') {
    const stop = result.stoppedBy === 'fine' ? 'Fine 终止' : '自然走到末尾';
    statusEl.innerHTML = `<span class="pill pill-ok">编译通过 · ${stop} · ${result.occurrences.length} 次发生 · ${result.transitions.length} 个事件</span>`;
  } else if (result.status === 'limit') {
    statusEl.innerHTML = `<span class="pill pill-limit">预算截断 · 前缀 ${result.occurrences.length} 次（非完整路线）</span>`;
  } else {
    statusEl.innerHTML = `<span class="pill pill-invalid">结构错误 · ${result.errors.length} 处 · 无发生结果</span>`;
  }
}

function updateVersionChrome() {
  const nameInput = $('#version-name');
  if (document.activeElement !== nameInput) nameInput.value = meta.name || '';
  $('#btn-save').textContent = meta.versionId ? '保存当前版本' : '保存版本';
}

/* ================= SVG 谱面渲染 ================= */

const SVG_NS = 'http://www.w3.org/2000/svg';
const LAYOUT = { X0: 78, MW: 118, H: 352, STAFF_TOP: 190, GAP: 9, CELL_Y: 176, CELL_H: 68 };

function svgEl(tag, attrs = {}, text) {
  const node = document.createElementNS(SVG_NS, tag);
  for (const [k, v] of Object.entries(attrs)) {
    if (v !== undefined && v !== null) node.setAttribute(k, String(v));
  }
  if (text !== undefined) node.textContent = text;
  return node;
}

function repeatDepthMap(repeats) {
  const contains = (o, i) => o.start <= i.start && i.end <= o.end && !(o.start === i.start && o.end === i.end);
  const map = new Map();
  repeats.forEach((r, ri) => {
    const containers = repeats.filter((q, qi) => qi !== ri && contains(q, r));
    map.set(r.id, 1 + containers.length);
  });
  return map;
}

function renderScore() {
  const svg = $('#score-svg');
  svg.replaceChildren();
  const { X0, MW, H, STAFF_TOP, GAP, CELL_Y, CELL_H } = LAYOUT;
  const N = doc.measures.length;
  const W = X0 * 2 + N * MW + 40;
  svg.setAttribute('viewBox', `0 0 ${W} ${H}`);
  svg.style.width = `${W}px`;
  svg.style.height = `${H}px`;

  const xOf = (b) => X0 + b * MW;
  const depthMap = repeatDepthMap(doc.repeats);
  const occCounts = new Map();
  for (const o of route?.result?.occurrences || []) {
    occCounts.set(o.measureId, (occCounts.get(o.measureId) || 0) + 1);
  }
  const cursorOcc = currentOccurrence();
  const cursorMeasureIdx = cursorOcc ? doc.measures.findIndex((m) => m.id === cursorOcc.measureId) : -1;

  // 背景纸
  svg.appendChild(svgEl('rect', { x: 0, y: 0, width: W, height: H, fill: '#fffdf7' }));

  // 五线谱 + 小节单元格 + 边界线
  doc.measures.forEach((m, i) => {
    const x = xOf(i);
    const g = svgEl('g', { class: 'measure-group', 'data-measure-id': m.id, 'data-flash': `measure-idx-${i}` });
    const isSelected = selectedMeasureId === m.id;
    const isCursor = cursorMeasureIdx === i;
    if (isSelected) g.classList.add('selected');
    if (isCursor) g.classList.add('cursor');

    g.appendChild(svgEl('rect', {
      class: 'measure-cell', x: x + 1, y: CELL_Y, width: MW - 2, height: CELL_H, rx: 7,
      fill: isCursor ? 'rgba(234,88,12,.10)' : isSelected ? 'rgba(37,99,235,.07)' : '#ffffff',
      stroke: '#c9c2b2', 'stroke-width': 1.2,
    }));
    for (let k = 0; k < 5; k++) {
      g.appendChild(svgEl('line', {
        x1: x + 4, y1: STAFF_TOP + k * GAP, x2: x + MW - 4, y2: STAFF_TOP + k * GAP,
        stroke: '#3a352c', 'stroke-width': 1,
      }));
    }
    g.appendChild(svgEl('text', { x: x + 8, y: CELL_Y - 6, 'font-size': 15, 'font-weight': 700, fill: '#2b2620' }, m.label));
    g.appendChild(svgEl('text', { x: x + MW - 8, y: CELL_Y - 6, 'font-size': 10.5, fill: '#8a8172', 'text-anchor': 'end', 'font-family': 'ui-monospace, Menlo, monospace' }, m.id));

    // 到达次数 chip
    const count = occCounts.get(m.id) || 0;
    if (count > 0) {
      const chipW = 58;
      const cx = x + MW / 2;
      const chipY = CELL_Y + CELL_H + 6;
      const chip = svgEl('g', { 'data-measure-id': m.id });
      chip.appendChild(svgEl('rect', { x: cx - chipW / 2, y: chipY, width: chipW, height: 18, rx: 9, fill: isCursor ? '#ea580c' : '#1f2937' }));
      chip.appendChild(svgEl('text', { x: cx, y: chipY + 13, 'font-size': 10.5, fill: '#fff', 'text-anchor': 'middle', 'font-weight': 700 }, `到达 ×${count}`));
      g.appendChild(chip);
    }

    // 透明点击热区（整列）
    g.appendChild(svgEl('rect', {
      class: 'measure-hit', x, y: 150, width: MW, height: 190, fill: 'transparent',
    }));
    svg.appendChild(g);
  });

  // 所有边界小节线（含首尾）
  for (let b = 0; b <= N; b++) {
    const x = xOf(b);
    const isFinal = b === N;
    svg.appendChild(svgEl('line', {
      x1: x, y1: CELL_Y - 2, x2: x, y2: CELL_Y + CELL_H + 2,
      stroke: isFinal ? '#2b2620' : '#6f675c', 'stroke-width': isFinal ? 2.4 : 1.4,
    }));
    if (isFinal) {
      svg.appendChild(svgEl('line', { x1: x + 5, y1: CELL_Y - 2, x2: x + 5, y2: CELL_Y + CELL_H + 2, stroke: '#2b2620', 'stroke-width': 1.2 }));
    }
  }

  // ---------- Segno / Coda 标记 ----------
  const drawMark = (kind, name, boundary) => {
    const color = MARK_COLORS[kind];
    const x = xOf(boundary);
    const g = svgEl('g', {
      class: 'mark-group', 'data-mark-kind': kind, 'data-mark-name': name,
      'data-flash': `mark-${kind}-${name}`,
    });
    g.appendChild(svgEl('line', { x1: x, y1: 48, x2: x, y2: CELL_Y - 4, stroke: color, 'stroke-width': 1.2, 'stroke-dasharray': '3 4', opacity: 0.55 }));
    g.appendChild(svgEl('text', { x, y: 14, 'font-size': 11, 'font-weight': 700, fill: color, 'text-anchor': 'middle' }, `${kind === 'segno' ? 'Segno' : 'Coda'} ${name}`));
    const badge = svgEl('g', { class: 'mark-badge' });
    badge.appendChild(svgEl('circle', { cx: x, cy: 32, r: 15, fill: kind === 'segno' ? '#eef2ff' : '#ecfdf5', stroke: color, 'stroke-width': 2 }));
    badge.appendChild(svgEl('text', { x, y: 37.5, 'font-size': 13, 'font-weight': 800, fill: color, 'text-anchor': 'middle' }, kind === 'segno' ? 'S' : 'C'));
    g.appendChild(badge);
    svg.appendChild(g);
  };
  for (const [name, b] of Object.entries(doc.segno || {})) {
    if (Number.isInteger(b) && b >= 0 && b < N) drawMark('segno', name, b);
  }
  for (const [name, b] of Object.entries(doc.coda || {})) {
    if (Number.isInteger(b) && b >= 0 && b < N) drawMark('coda', name, b);
  }

  // ---------- 反复括号 + 反复点 ----------
  doc.repeats.forEach((r, ri) => {
    const color = REPEAT_COLORS[ri % REPEAT_COLORS.length];
    const depth = depthMap.get(r.id) || 1;
    const y = 70 + (depth - 1) * 26;
    const x1 = xOf(r.start);
    const x2 = xOf(r.end);
    const g = svgEl('g', { class: 'repeat-group', 'data-repeat-id': r.id, 'data-flash': `repeat-${ri}` });
    const bracketPath = `M ${x1} ${y + 10} L ${x1} ${y} L ${x2} ${y} L ${x2} ${y + 10}`;
    g.appendChild(svgEl('path', { class: 'repeat-bracket', d: bracketPath, fill: 'none', stroke: color, 'stroke-width': 2.6, 'stroke-linecap': 'round' }));
    g.appendChild(svgEl('text', { x: (x1 + x2) / 2, y: y - 7, 'font-size': 12, 'font-weight': 700, fill: color, 'text-anchor': 'middle' }, `${r.id} · 反复 ×${r.times}`));
    // 反复起止点（五线谱内的双点）
    const dotYs = [STAFF_TOP + GAP * 1.5, STAFF_TOP + GAP * 2.5];
    for (const dy of dotYs) {
      g.appendChild(svgEl('circle', { cx: x1 + 7, cy: dy, r: 2.1, fill: color }));
      g.appendChild(svgEl('circle', { cx: x2 - 7, cy: dy, r: 2.1, fill: color }));
    }
    svg.appendChild(g);
  });

  // ---------- 房子(volta) ----------
  doc.repeats.forEach((r, ri) => {
    const color = REPEAT_COLORS[ri % REPEAT_COLORS.length];
    (r.endings || []).forEach((e, ei) => {
      const x1 = xOf(e.start);
      const x2 = xOf(e.end);
      const key = `${r.id}:${e.start}-${e.end}`;
      const focused = houseFocusKey === key;
      const g = svgEl('g', {
        class: `house-group house-hit${focused ? ' house-focus' : ''}`,
        'data-house-key': key, 'data-repeat-id': r.id,
        'data-flash': `house-${ri}-${ei}`,
      });
      g.appendChild(svgEl('rect', {
        x: x1, y: CELL_Y, width: x2 - x1, height: CELL_H, rx: 6,
        fill: focused ? 'rgba(217,119,6,.22)' : 'rgba(217,119,6,.09)',
        stroke: focused ? '#d97706' : 'none', 'stroke-width': 2,
      }));
      const hy = 152;
      g.appendChild(svgEl('path', {
        class: 'house-bracket',
        d: `M ${x1} ${hy + 14} L ${x1} ${hy} L ${x2} ${hy} L ${x2} ${hy + 14}`,
        fill: 'none', stroke: '#d97706', 'stroke-width': 2.4, 'stroke-linecap': 'round',
      }));
      g.appendChild(svgEl('text', { x: (x1 + x2) / 2, y: hy - 6, 'font-size': 11.5, 'font-weight': 700, fill: '#b45309', 'text-anchor': 'middle' }, `房子 ${e.passes.join('·')} 遍`));
      // 点击热区
      g.appendChild(svgEl('rect', { x: x1, y: 132, width: x2 - x1, height: 120, fill: 'transparent' }));
      svg.appendChild(g);
    });
  });

  // ---------- 导航指令徽章 ----------
  for (const [measureId, instr] of Object.entries(doc.navigation || {})) {
    const mi = doc.measures.findIndex((m) => m.id === measureId);
    if (mi < 0 || !NAV_STYLE[instr.kind]) continue;
    const x = xOf(mi) + MW / 2;
    const style = NAV_STYLE[instr.kind];
    let detail = '';
    if (instr.kind === 'ds') detail = `→ ${instr.target} · al ${instr.al || 'none'}`;
    else if (instr.kind === 'dc') detail = `al ${instr.al || 'none'}`;
    else if (instr.kind === 'toCoda') detail = `→ ${instr.target}`;
    else detail = 'mode=fine 时终止';
    const g = svgEl('g', { class: 'nav-badge', 'data-measure-id': measureId });
    const bw = MW - 18;
    const by = 282;
    g.appendChild(svgEl('rect', { x: x - bw / 2, y: by, width: bw, height: 38, rx: 8, fill: style.bg }));
    g.appendChild(svgEl('text', { x, y: by + 16, 'font-size': 11.5, 'font-weight': 800, fill: '#fff', 'text-anchor': 'middle' }, style.label));
    g.appendChild(svgEl('text', { x, y: by + 30, 'font-size': 9.5, fill: 'rgba(255,255,255,.92)', 'text-anchor': 'middle' }, detail));
    svg.appendChild(g);
  }

  // 当前发生的定位三角
  if (cursorOcc && cursorMeasureIdx >= 0) {
    const x = xOf(cursorMeasureIdx) + MW / 2;
    svg.appendChild(svgEl('path', {
      d: `M ${x - 7} 168 L ${x + 7} 168 L ${x} 176 Z`, fill: '#ea580c',
      'data-measure-id': cursorOcc.measureId,
    }));
  }
}

function flashSvgKey(key) {
  const node = $('#score-svg').querySelector(`[data-flash="${CSS.escape(key)}"]`);
  if (!node) return;
  node.classList.add('flash');
  setTimeout(() => node.classList.remove('flash'), 1500);
}

/* ================= 发生序列条 / 导航器 ================= */

function renderOccStrip() {
  const strip = $('#occ-strip');
  const occs = route?.result?.occurrences || [];
  strip.replaceChildren();
  if (!occs.length) {
    strip.innerHTML = '<span class="muted">当前编译没有发生记录（结构错误或预算为 0 的输入不会产生前缀之外的内容）。</span>';
    return;
  }
  occs.forEach((o, i) => {
    const b = document.createElement('button');
    b.type = 'button';
    b.className = `occ-chip${i === cursor ? ' active' : ''}`;
    b.dataset.occI = String(i);
    b.title = `${o.id}｜第 ${o.visit} 次到达｜reason=${o.reason}｜passPath=${o.passPath.map((f) => `${f.repeatId}:${f.pass}`).join('>') || '空'}`;
    b.innerHTML = `<span class="dot dot-${o.reason}"></span><span>${i + 1}. ${esc(o.measureId)}</span>`;
    strip.appendChild(b);
  });
  const active = strip.querySelector('.occ-chip.active');
  if (active) active.scrollIntoView({ inline: 'center', block: 'nearest' });
}

function renderNavigator() {
  const n = route?.result?.occurrences?.length || 0;
  const slider = $('#occ-slider');
  slider.max = String(Math.max(0, n - 1));
  slider.value = String(Math.min(cursor, Math.max(0, n - 1)));
  slider.disabled = n === 0;
  $('#btn-prev').disabled = cursor <= 0 || n === 0;
  $('#btn-next').disabled = cursor >= n - 1 || n === 0;
  const occ = currentOccurrence();
  $('#occ-counter').textContent = n ? `${cursor + 1} / ${n}${occ ? ` · ${occ.id}` : ''}` : '0 / 0';
}

/* ================= 到达详情 ================= */

function passPathHtml(occ) {
  if (!occ.passPath.length) {
    const mi = doc.measures.findIndex((m) => m.id === occ.measureId);
    const insideRepeat = doc.repeats.some((r) => r.start <= mi && mi < r.end);
    const note = insideRepeat
      ? '当前小节位于某段反复区间内，但栈为空：这是 D.C./D.S. 跳转后 repeatsAfterJump=ignore 的余程——不推入反复帧、不回跳，房子按所属段 times（最终遍）过滤。'
      : '当前小节不在任何活动反复栈中（位于反复区间之外，或相关反复已全部退出），空栈正常。';
    return `<div class="stack-empty">∅ 空栈。${esc(note)}</div>`;
  }
  const frames = occ.passPath.map((f) => {
    const r = doc.repeats.find((x) => x.id === f.repeatId);
    const times = r ? r.times : '?';
    return `<div class="stack-frame"><span>反复 <b>${esc(f.repeatId)}</b></span><span class="frame-pass">第 ${f.pass} / ${times} 遍</span></div>`;
  }).join('');
  return `<div class="stack" aria-label="反复栈（外到内）">${frames}</div>`;
}

function relatedNavText(reason) {
  const navs = Object.values(doc.navigation || {});
  if (reason === 'ds') {
    const d = navs.find((x) => x.kind === 'ds');
    return d ? `关联指令：D.S. → Segno「${esc(d.target)}」，al=${esc(d.al || 'none')}。` : '';
  }
  if (reason === 'dc') {
    const d = navs.find((x) => x.kind === 'dc');
    return d ? `关联指令：D.C.（→ 边界 0），al=${esc(d.al || 'none')}。` : '';
  }
  if (reason === 'coda') {
    const d = navs.find((x) => x.kind === 'toCoda');
    return d ? `关联指令：To Coda → Coda「${esc(d.target)}」。` : '';
  }
  return '';
}

function renderDetail() {
  const body = $('#detail-body');
  const result = route?.result;
  if (!result) {
    body.innerHTML = '<p class="muted">尚未编译。</p>';
    return;
  }

  let html = '';

  // 当前游标对应的到达卡片
  const occ = currentOccurrence();
  if (occ) {
    const info = REASON_INFO[occ.reason] || REASON_INFO.linear;
    const mi = doc.measures.findIndex((m) => m.id === occ.measureId);
    const measure = doc.measures[mi];
    html += `
      <div class="detail-card">
        <h4><span class="occ-id">${esc(occ.id)}</span>
          <span class="reason-badge ${info.cls}">${info.label}</span>
        </h4>
        <div class="detail-meta">
          <span>小节：${esc(occ.measureId)}（显示「${esc(measure?.label ?? '')}」，边界 [${mi},${mi + 1})）</span>
          <span>该小节第 <b>${occ.visit}</b> 次实际发生</span>
        </div>
        <div class="reason-explain">${esc(info.text)}${relatedNavText(occ.reason) ? `<br>${relatedNavText(occ.reason)}` : ''}</div>
        <div class="detail-meta" style="margin-bottom:4px">当时的反复栈 passPath（外→内）：</div>
        ${passPathHtml(occ)}
      </div>`;
  } else if (result.status === 'invalid') {
    html += `<div class="diag diag-error">当前输入结构无效，编译器未产生 occurrence。请在「事件与跳过」页查看字段位置并修正。</div>`;
  }

  // 选中小节的全部到达次数
  if (selectedMeasureId) {
    const mi = doc.measures.findIndex((m) => m.id === selectedMeasureId);
    const m = doc.measures[mi];
    const visits = result.occurrences.map((o, i) => ({ o, i })).filter(({ o }) => o.measureId === selectedMeasureId);
    html += `
      <div class="detail-card">
        <h4>小节 ${esc(selectedMeasureId)}
          <span class="muted">显示「${esc(m?.label ?? '')}」· 边界 [${mi},${mi + 1}) · 本次路线共 ${visits.length} 次到达</span>
        </h4>`;
    if (!visits.length) {
      html += `<p class="muted">该小节在当前编译前缀中没有实际发生（可能整段被房子过滤、位于未展开部分，或编译无效/截断）。</p>`;
    } else {
      html += '<ul class="visit-list">';
      for (const { o, i } of visits) {
        const info = REASON_INFO[o.reason] || REASON_INFO.linear;
        const pathText = o.passPath.length ? o.passPath.map((f) => `${f.repeatId}#${f.pass}`).join(' › ') : '空栈';
        html += `
          <li>
            <button type="button" class="visit-row${i === cursor ? ' active' : ''}" data-occ-i="${i}">
              <span class="visit-num">#${o.visit}</span>
              <span class="visit-main">
                <span class="vid">${esc(o.id)}</span>
                <span class="vpath">${esc(pathText)}</span>
              </span>
              <span class="reason-badge ${info.cls}" style="font-size:10px">${info.label.split(' ')[0]}</span>
              <span class="visit-go">定位 →</span>
            </button>
          </li>`;
      }
      html += '</ul>';
    }
    html += '</div>';
  } else if (!occ) {
    html += '<p class="muted">点击谱面上的任意小节，这里会列出它在本次路线中的所有到达次数；再点某次到达，可查看当时的反复栈与进入原因。</p>';
  }

  body.innerHTML = html;
}

/* ================= 事件 / 诊断 ================= */

function describeTransition(t) {
  const ft = (v) => `<span class="ev-fromto">${v}</span>`;
  switch (t.kind) {
    case 'repeat-enter':
      return `进入反复「${esc(t.repeatId)}」，pass=1（边界 ${t.from}）${ft(`[${t.from},${t.to})`)}`;
    case 'repeat-back':
      return `反复「${esc(t.repeatId)}」第 ${t.pass} 遍未达总遍数，回跳至起始边界 ${t.to}：${ft(`${t.from} → ${t.to}`)}，帧保留`;
    case 'repeat-exit':
      return `反复「${esc(t.repeatId)}」第 ${t.pass} 遍结束，弹出活动帧：${ft(`边界 ${t.from}`)}`;
    case 'ending-skip':
      return `略过房子 [${t.endingStart},${t.endingEnd})（passes=[${t.passes.join(',')}]）：小节「${esc(t.measureId)}」在「${esc(t.repeatId)}」第 ${t.pass} 遍不属于演奏遍，只记 skip、不产生 occurrence、不执行导航；逐边界推进仍经过该段结束边界。${ft(`p ${t.from} → ${t.to}`)}`;
    case 'dc':
      return `D.C. 在小节边界 ${t.from} 实际发生后执行：跳到开头 ${t.to}，清空反复栈，afterJump=true，mode=${esc(t.al || 'none')}${ft(` ${t.from} → ${t.to}`)}`;
    case 'ds':
      return `D.S.「${esc(t.targetName)}」在小节边界 ${t.from} 实际发生后执行：跳到 Segno 边界 ${t.to}，清空反复栈，mode=${esc(t.al || 'none')}（仅一次）${ft(` ${t.from} → ${t.to}`)}`;
    case 'coda':
      return `mode=coda，To Coda「${esc(t.targetName)}」生效：跳到 Coda 边界 ${t.to}，清空栈，mode→none（afterJump 不重置）${ft(` ${t.from} → ${t.to}`)}`;
    case 'fine':
      return `mode=fine，Fine 在边界 ${t.from} 的小节实际发生后终止路线${ft('（to=null）')}`;
    default:
      return esc(t.kind);
  }
}

function renderEvents() {
  const diag = $('#diagnostics');
  const list = $('#events-list');
  const result = route?.result;
  if (!result) { diag.innerHTML = ''; list.innerHTML = ''; return; }

  if (result.status === 'invalid') {
    diag.innerHTML = result.errors.map((e) =>
      `<div class="diag diag-error"><b>[${esc(e.field || '根')}]</b> <code>${esc(e.code || '')}</code> ${esc(e.message)}</div>`).join('');
  } else if (result.status === 'limit') {
    diag.innerHTML = `<div class="diag diag-warn"><b>预算截断</b> <code>budget.exceeded</code> ${esc(result.errors[0]?.message || '')}</div>`;
  } else {
    diag.innerHTML = `<div class="diag diag-ok">编译通过：status=ok，stoppedBy=${result.stoppedBy}，occurrences=${result.occurrences.length}，transitions=${result.transitions.length}。</div>`;
  }

  const rows = result.transitions
    .map((t, idx) => ({ t, idx }))
    .filter(({ t }) => !eventsFilterSkip || t.kind === 'ending-skip');

  if (!rows.length) {
    list.innerHTML = `<li class="muted" style="padding:8px 4px">${eventsFilterSkip ? '本次编译没有 ending-skip 事件。' : '没有过渡事件（例如只有单小节且无反复/导航）。'}</li>`;
    return;
  }
  list.innerHTML = rows.map(({ t, idx }) => `
    <li class="event-row${t.kind === 'ending-skip' ? ' skip' : ''}" data-event-i="${idx}" title="点击在谱面中高亮并定位相关发生">
      <span class="event-at">@${t.at}</span>
      <span class="event-kind kind-${t.kind}">${KIND_LABEL[t.kind] || t.kind}</span>
      <span class="event-desc">${describeTransition(t)}</span>
    </li>`).join('');
}

/* ================= 结构编辑器 ================= */

function setPath(obj, path, value) {
  const parts = path.split('.');
  let cur = obj;
  for (let i = 0; i < parts.length - 1; i++) {
    const key = /^\d+$/.test(parts[i]) ? Number(parts[i]) : parts[i];
    cur = cur[key];
  }
  const last = parts[parts.length - 1];
  cur[/^\d+$/.test(last) ? Number(last) : last] = value;
}

function getPath(obj, path) {
  return path.split('.').reduce((cur, key) => cur?.[/^\d+$/.test(key) ? Number(key) : key], obj);
}

function optionHtml(value, current) {
  return String(value) === String(current) ? 'selected' : '';
}

function renderEditor() {
  const form = $('#editor-form');
  const N = doc.measures.length;
  const navEntries = Object.entries(doc.navigation || {});
  const navKindOf = (mid) => doc.navigation[mid]?.kind || '';

  let html = `
  <div class="form-section">
    <h3>播放策略与路线预算</h3>
    <label>跳转后反复策略 repeatsAfterJump
      <select data-path="repeatsAfterJump">
        <option value="ignore" ${optionHtml('ignore', doc.repeatsAfterJump)}>ignore — 余程忽略回跳，房子按所属段最终遍筛选</option>
        <option value="replay" ${optionHtml('replay', doc.repeatsAfterJump)}>replay — 清栈后按正常反复结构重新进入</option>
      </select>
    </label>
    <label>发生次数预算 maxOccurrences（1..512）
      <input type="number" min="1" max="512" step="1" data-path="maxOccurrences" data-type="int" value="${esc(doc.maxOccurrences)}">
    </label>
  </div>

  <div class="form-section">
    <h3>小节 measures（1..16；边界 i 占 [i,i+1)）</h3>
    ${doc.measures.map((m, i) => `
      <div class="edit-row">
        <span class="bound">[${i},${i + 1})</span>
        <input class="id-input" data-rename-id="${i}" value="${esc(m.id)}" aria-label="小节 id（唯一 ASCII）" title="小节 id（失焦后改名并迁移导航引用）">
        <input data-path="measures.${i}.label" value="${esc(m.label)}" aria-label="小节显示文字" placeholder="显示文字">
        <button type="button" class="btn mini-btn danger" data-action="remove-measure" data-i="${i}" ${N <= 1 ? 'disabled' : ''}>删除</button>
      </div>`).join('')}
    <button type="button" class="btn" data-action="add-measure" ${N >= 16 ? 'disabled' : ''}>＋ 添加小节</button>
  </div>

  <div class="form-section">
    <h3>反复 repeats（0..4 段；深度≤2；每段 2 或 3 遍）</h3>
    ${doc.repeats.map((r, ri) => `
      <div class="repeat-card" style="border-left-color:${REPEAT_COLORS[ri % REPEAT_COLORS.length]}">
        <div class="card-head">
          <span style="color:${REPEAT_COLORS[ri % REPEAT_COLORS.length]}">反复 ${ri + 1} · ${esc(r.id)}</span>
          <button type="button" class="btn mini-btn danger" data-action="remove-repeat" data-i="${ri}">删除该段</button>
        </div>
        <div class="grid-fields">
          <label>id
            <input data-path="repeats.${ri}.id" value="${esc(r.id)}">
          </label>
          <label>start 边界
            <input type="number" min="0" max="${Math.max(0, N - 1)}" step="1" data-path="repeats.${ri}.start" data-type="int" value="${esc(r.start)}">
          </label>
          <label>end 边界
            <input type="number" min="1" max="${N}" step="1" data-path="repeats.${ri}.end" data-type="int" value="${esc(r.end)}">
          </label>
          <label>times 遍数
            <select data-path="repeats.${ri}.times" data-type="int">
              <option value="2" ${optionHtml(2, r.times)}>2 遍</option>
              <option value="3" ${optionHtml(3, r.times)}>3 遍</option>
            </select>
          </label>
        </div>
        <div class="endings">
          <div class="muted" style="margin:6px 0 2px">房子 endings（子区间；passes=第几遍演奏；同段不重叠）</div>
          ${(r.endings || []).map((e, ei) => `
            <div class="ending-row">
              <input type="number" min="${r.start}" max="${r.end - 1}" step="1" data-path="repeats.${ri}.endings.${ei}.start" data-type="int" value="${esc(e.start)}" aria-label="房子 start">
              <span>–</span>
              <input type="number" min="${r.start + 1}" max="${r.end}" step="1" data-path="repeats.${ri}.endings.${ei}.end" data-type="int" value="${esc(e.end)}" aria-label="房子 end">
              <span class="pass-checks">遍:
                ${Array.from({ length: r.times || 2 }, (_, k) => k + 1).map((p) => `
                  <label><input type="checkbox" data-ending-pass data-ri="${ri}" data-ei="${ei}" value="${p}" ${(e.passes || []).includes(p) ? 'checked' : ''}>${p}</label>
                `).join('')}
              </span>
              <button type="button" class="btn mini-btn danger" data-action="remove-ending" data-ri="${ri}" data-ei="${ei}">删房子</button>
            </div>`).join('')}
          <button type="button" class="btn mini-btn ending-add" data-action="add-ending" data-ri="${ri}">＋ 添加房子</button>
        </div>
      </div>`).join('')}
    <button type="button" class="btn" data-action="add-repeat" ${doc.repeats.length >= 4 || N < 2 ? 'disabled' : ''}>＋ 添加反复段</button>
  </div>

  <div class="form-section">
    <h3>Segno / Coda 标记（名字 → 小节起始边界 0..${Math.max(0, N - 1)}；不得在反复严格内部）</h3>
    <div class="muted" style="margin-bottom:4px">Segno</div>
    ${Object.entries(doc.segno).map(([name, b]) => `
      <div class="mark-row">
        <input type="text" data-mark-name="segno" data-name="${esc(name)}" value="${esc(name)}" aria-label="Segno 名字">
        <select data-mark-boundary="segno" data-name="${esc(name)}" aria-label="Segno 边界">
          ${doc.measures.map((m, i) => `<option value="${i}" ${Number(b) === i ? 'selected' : ''}>边界 ${i} · ${esc(m.id)}（${esc(m.label)}）</option>`).join('')}
        </select>
        <button type="button" class="btn mini-btn danger" data-action="remove-mark" data-kind="segno" data-name="${esc(name)}">删</button>
      </div>`).join('')}
    <button type="button" class="btn mini-btn" data-action="add-mark" data-kind="segno">＋ 添加 Segno</button>
    <div class="muted" style="margin:8px 0 4px">Coda</div>
    ${Object.entries(doc.coda).map(([name, b]) => `
      <div class="mark-row">
        <input type="text" data-mark-name="coda" data-name="${esc(name)}" value="${esc(name)}" aria-label="Coda 名字">
        <select data-mark-boundary="coda" data-name="${esc(name)}" aria-label="Coda 边界">
          ${doc.measures.map((m, i) => `<option value="${i}" ${Number(b) === i ? 'selected' : ''}>边界 ${i} · ${esc(m.id)}（${esc(m.label)}）</option>`).join('')}
        </select>
        <button type="button" class="btn mini-btn danger" data-action="remove-mark" data-kind="coda" data-name="${esc(name)}">删</button>
      </div>`).join('')}
    <button type="button" class="btn mini-btn" data-action="add-mark" data-kind="coda">＋ 添加 Coda</button>
  </div>

  <div class="form-section">
    <h3>导航指令（按小节；全文档至多一个 D.C./D.S.、一个 To Coda、一个 Fine）</h3>
    ${doc.measures.map((m) => {
      const instr = doc.navigation[m.id];
      const kind = instr?.kind || '';
      let cond = '';
      if (kind === 'dc' || kind === 'ds') {
        cond += `<label>al 模式
          <select data-nav-field="al" data-nav-key="${esc(m.id)}">
            <option value="none" ${optionHtml('none', instr.al || 'none')}>none（跳转后正常）</option>
            <option value="fine" ${optionHtml('fine', instr.al)}>fine（之后 Fine 终止）</option>
            <option value="coda" ${optionHtml('coda', instr.al)}>coda（之后 To Coda 生效）</option>
          </select></label>`;
      }
      if (kind === 'ds') {
        cond += `<label>Segno 目标
          <select data-nav-field="target" data-nav-key="${esc(m.id)}">
            ${Object.keys(doc.segno).length ? Object.keys(doc.segno).map((n) => `<option value="${esc(n)}" ${optionHtml(n, instr.target)}>${esc(n)}（边界 ${doc.segno[n]}）</option>`).join('') : '<option value="">（请先添加 Segno）</option>'}
          </select></label>`;
      }
      if (kind === 'toCoda') {
        cond += `<label>Coda 目标
          <select data-nav-field="target" data-nav-key="${esc(m.id)}">
            ${Object.keys(doc.coda).length ? Object.keys(doc.coda).map((n) => `<option value="${esc(n)}" ${optionHtml(n, instr.target)}>${esc(n)}（边界 ${doc.coda[n]}）</option>`).join('') : '<option value="">（请先添加 Coda）</option>'}
          </select></label>`;
      }
      if (kind === 'fine') cond += '<span class="muted">Fine 仅在 mode=fine（被 al=fine 的 D.C./D.S. 激活）且本小节实际发生时终止。</span>';
      return `
      <div class="nav-row">
        <div class="nav-line">
          <span class="nav-measure">${esc(m.id)}<small>显示 ${esc(m.label)}</small></span>
          <select data-nav-key-select="${esc(m.id)}" aria-label="小节 ${esc(m.id)} 的导航指令">
            <option value="" ${kind === '' ? 'selected' : ''}>无指令（谱面标记）</option>
            <option value="dc" ${kind === 'dc' ? 'selected' : ''}>D.C.（回开头）</option>
            <option value="ds" ${kind === 'ds' ? 'selected' : ''}>D.S.（回 Segno）</option>
            <option value="toCoda" ${kind === 'toCoda' ? 'selected' : ''}>To Coda</option>
            <option value="fine" ${kind === 'fine' ? 'selected' : ''}>Fine</option>
          </select>
        </div>
        ${cond ? `<div class="nav-cond">${cond}</div>` : ''}
      </div>`;
    }).join('')}
  </div>
  `;
  form.innerHTML = html;
  updateVersionChrome();
}

/* ================= 编辑器事件委托 ================= */

function bindEditor() {
  const form = $('#editor-form');

  form.addEventListener('focusin', (e) => {
    if (e.target.closest('input, select, textarea, button')) captureHistory();
  });

  // 文本/数字实时输入（不入历史，历史在 focus 时已快照）
  form.addEventListener('input', (e) => {
    const t = e.target;
    if (t.dataset.renameId !== undefined) return; // id 改名在 change 时迁移引用
    const path = t.dataset.path;
    if (!path) return;
    let value = t.value;
    if (t.dataset.type === 'int') value = t.value === '' ? '' : Number(t.value);
    setPath(doc, path, value);
    meta.dirty = true;
    recompile();
  });

  form.addEventListener('change', (e) => {
    const t = e.target;

    // 小节 id 改名：迁移 navigation 的键
    if (t.dataset.renameId !== undefined) {
      const i = Number(t.dataset.renameId);
      const oldId = doc.measures[i]?.id;
      const newId = t.value.trim();
      if (!newId || newId === oldId) { renderEditor(); return; }
      if (doc.measures.some((m, j) => j !== i && m.id === newId)) {
        toast(`小节 id「${newId}」已存在，改名取消`, 'error');
        renderEditor();
        return;
      }
      doc.measures[i].id = newId;
      if (doc.navigation[oldId] !== undefined) {
        doc.navigation[newId] = doc.navigation[oldId];
        delete doc.navigation[oldId];
      }
      if (selectedMeasureId === oldId) selectedMeasureId = newId;
      meta.dirty = true;
      renderEditor();
      recompile();
      return;
    }

    // 房子遍数复选框
    if (t.dataset.endingPass !== undefined) {
      const ri = Number(t.dataset.ri);
      const ei = Number(t.dataset.ei);
      const r = doc.repeats[ri];
      const checked = [...form.querySelectorAll(`input[data-ending-pass][data-ri="${ri}"][data-ei="${ei}"]:checked`)]
        .map((c) => Number(c.value)).sort((a, b) => a - b);
      r.endings[ei].passes = checked;
      meta.dirty = true;
      renderEditor();
      recompile();
      return;
    }

    // 标记名字改名（失焦/选择后提交）
    if (t.dataset.markName) {
      const kind = t.dataset.markName; // 注意：属性名是 data-mark-name，值存的是 kind？见模板 data-mark-name="segno"
      const oldName = t.dataset.name;
      const newName = t.value.trim();
      const store = kind === 'segno' ? doc.segno : doc.coda;
      if (!newName || newName === oldName) { renderEditor(); return; }
      const other = kind === 'segno' ? doc.coda : doc.segno;
      if (store[newName] !== undefined || other[newName] !== undefined) {
        toast(`标记名字「${newName}」已存在（Segno/Coda 名字全局唯一）`, 'error');
        renderEditor();
        return;
      }
      store[newName] = store[oldName];
      delete store[oldName];
      // 迁移导航引用
      for (const instr of Object.values(doc.navigation)) {
        if ((kind === 'segno' && instr.kind === 'ds' && instr.target === oldName) ||
            (kind === 'coda' && instr.kind === 'toCoda' && instr.target === oldName)) {
          instr.target = newName;
        }
      }
      meta.dirty = true;
      renderEditor();
      recompile();
      return;
    }

    // 标记边界
    if (t.dataset.markBoundary) {
      const kind = t.dataset.markBoundary;
      const name = t.dataset.name;
      const store = kind === 'segno' ? doc.segno : doc.coda;
      store[name] = Number(t.value);
      meta.dirty = true;
      recompile();
      return;
    }

    // 导航条件字段（al / target）
    if (t.dataset.navField) {
      const key = t.dataset.navKey;
      const instr = doc.navigation[key];
      if (instr) {
        instr[t.dataset.navField] = t.dataset.navField === 'al' ? t.value : t.value;
        meta.dirty = true;
        recompile();
      }
      return;
    }

    // 导航指令种类选择（含全家唯一性迁移）
    if (t.dataset.navKeySelect) {
      const mid = t.dataset.navKeySelect;
      const kind = t.value;
      captureHistory();
      if (!kind) {
        delete doc.navigation[mid];
      } else {
        const family = (k) => (kind === 'dc' || kind === 'ds') ? (k === 'dc' || k === 'ds') : k === kind;
        for (const [otherId, instr] of Object.entries(doc.navigation)) {
          if (otherId !== mid && family(instr.kind)) delete doc.navigation[otherId];
        }
        if (kind === 'dc') doc.navigation[mid] = { kind: 'dc', al: 'none' };
        else if (kind === 'ds') doc.navigation[mid] = { kind: 'ds', target: Object.keys(doc.segno)[0] || '', al: 'none' };
        else if (kind === 'toCoda') doc.navigation[mid] = { kind: 'toCoda', target: Object.keys(doc.coda)[0] || '' };
        else if (kind === 'fine') doc.navigation[mid] = { kind: 'fine' };
      }
      meta.dirty = true;
      renderEditor();
      recompile();
      return;
    }

    // 普通 data-path 下拉（times 变化需要重建房子复选框）
    const path = t.dataset.path;
    if (path && t.tagName === 'SELECT') {
      setPath(doc, path, t.dataset.type === 'int' ? Number(t.value) : t.value);
      meta.dirty = true;
      if (path.endsWith('.times')) renderEditor();
      recompile();
    }
  });

  // 按钮动作
  form.addEventListener('click', (e) => {
    const btn = e.target.closest('button[data-action]');
    if (!btn || btn.disabled) return;
    const action = btn.dataset.action;
    captureHistory();

    if (action === 'add-measure') {
      const used = new Set(doc.measures.map((m) => m.id));
      let k = doc.measures.length + 1;
      while (used.has(`m${k}`)) k++;
      doc.measures.push({ id: `m${k}`, label: String(doc.measures.length + 1) });
    } else if (action === 'remove-measure') {
      const i = Number(btn.dataset.i);
      if (doc.measures.length <= 1) return;
      const [removed] = doc.measures.splice(i, 1);
      delete doc.navigation[removed.id];
      if (selectedMeasureId === removed.id) selectedMeasureId = null;
    } else if (action === 'add-repeat') {
      if (doc.repeats.length >= 4 || doc.measures.length < 2) return;
      const used = new Set(doc.repeats.map((r) => r.id));
      let k = doc.repeats.length + 1;
      while (used.has(`R${k}`)) k++;
      doc.repeats.push({ id: `R${k}`, start: 0, end: doc.measures.length, times: 2, endings: [] });
    } else if (action === 'remove-repeat') {
      doc.repeats.splice(Number(btn.dataset.i), 1);
    } else if (action === 'add-ending') {
      const ri = Number(btn.dataset.ri);
      const r = doc.repeats[ri];
      r.endings = r.endings || [];
      r.endings.push({ start: r.start, end: Math.min(r.start + 1, r.end), passes: [1] });
    } else if (action === 'remove-ending') {
      const ri = Number(btn.dataset.ri);
      doc.repeats[ri].endings.splice(Number(btn.dataset.ei), 1);
    } else if (action === 'add-mark') {
      const kind = btn.dataset.kind;
      const store = kind === 'segno' ? doc.segno : doc.coda;
      const other = kind === 'segno' ? doc.coda : doc.segno;
      const prefix = kind === 'segno' ? 'S' : 'C';
      let k = 1;
      while (store[`${prefix}${k}`] !== undefined || other[`${prefix}${k}`] !== undefined) k++;
      store[`${prefix}${k}`] = 0;
    } else if (action === 'remove-mark') {
      const kind = btn.dataset.kind;
      const name = btn.dataset.name;
      const store = kind === 'segno' ? doc.segno : doc.coda;
      delete store[name];
      for (const instr of Object.values(doc.navigation)) {
        if ((kind === 'segno' && instr.kind === 'ds' && instr.target === name) ||
            (kind === 'coda' && instr.kind === 'toCoda' && instr.target === name)) {
          instr.target = '';
        }
      }
    }
    meta.dirty = true;
    renderEditor();
    recompile();
  });
}

/* ================= SVG / 序列 / 事件交互 ================= */

function bindScoreInteractions() {
  $('#score-svg').addEventListener('click', (e) => {
    const house = e.target.closest('[data-house-key]');
    if (house) {
      houseFocusKey = house.dataset.houseKey;
      eventsFilterSkip = true;
      $('#filter-skip').checked = true;
      switchTab('events');
      renderEvents();
      renderScore();
      toast(`已聚焦房子 ${house.dataset.houseKey}；事件列表只显示略过记录`);
      return;
    }
    const mark = e.target.closest('[data-mark-kind]');
    if (mark) {
      const kind = mark.dataset.markKind;
      const name = mark.dataset.markName;
      const b = (kind === 'segno' ? doc.segno : doc.coda)[name];
      switchTab('edit');
      toast(`${kind === 'segno' ? 'Segno' : 'Coda'}「${name}」位于小节起始边界 ${b}（第 ${b + 1} 小节前）`);
      return;
    }
    const measureNode = e.target.closest('[data-measure-id]');
    if (measureNode) {
      selectedMeasureId = measureNode.dataset.measureId;
      switchTab('detail');
      renderDetail();
      renderScore();
    }
  });

  $('#occ-strip').addEventListener('click', (e) => {
    const chip = e.target.closest('[data-occ-i]');
    if (!chip) return;
    setCursor(Number(chip.dataset.occI));
    switchTab('detail');
  });

  $('#detail-body').addEventListener('click', (e) => {
    const row = e.target.closest('[data-occ-i]');
    if (!row) return;
    setCursor(Number(row.dataset.occI));
  });

  $('#events-list').addEventListener('click', (e) => {
    const row = e.target.closest('[data-event-i]');
    if (!row || !route) return;
    const t = route.result.transitions[Number(row.dataset.eventI)];
    if (!t) return;
    // 高亮谱面相关元素
    if (t.kind === 'repeat-enter' || t.kind === 'repeat-back' || t.kind === 'repeat-exit') {
      const ri = doc.repeats.findIndex((r) => r.id === t.repeatId);
      if (ri >= 0) flashSvgKey(`repeat-${ri}`);
    } else if (t.kind === 'ending-skip') {
      const ri = doc.repeats.findIndex((r) => r.id === t.repeatId);
      const ei = doc.repeats[ri]?.endings?.findIndex((en) => en.start === t.endingStart && en.end === t.endingEnd) ?? -1;
      if (ri >= 0 && ei >= 0) flashSvgKey(`house-${ri}-${ei}`);
    } else if (t.kind === 'ds') {
      flashSvgKey(`mark-segno-${t.targetName}`);
    } else if (t.kind === 'coda') {
      flashSvgKey(`mark-coda-${t.targetName}`);
    } else if (t.kind === 'dc' || t.kind === 'fine') {
      flashSvgKey(`measure-idx-${t.from}`);
    }
    // at 是记录时已有 occurrence 数，即该过渡之后下一次发生的下标
    const n = route.result.occurrences.length;
    if (n > 0) setCursor(Math.min(t.at, n - 1), { scroll: true });
  });

  $('#filter-skip').addEventListener('change', (e) => {
    eventsFilterSkip = e.target.checked;
    renderEvents();
  });
}

/* ================= 版本保存 / 打开 ================= */

async function loadVersionList(selectId) {
  const select = $('#version-select');
  try {
    const versions = await api('/api/versions');
    select.innerHTML = '<option value="">（选择已保存版本后打开）</option>' +
      versions.map((v) => `<option value="${esc(v.id)}">${esc(v.name)} · ${formatTime(v.updatedAt)} · ${v.measureCount ?? '?'}小节</option>`).join('');
    if (selectId) select.value = selectId;
  } catch (err) {
    select.innerHTML = '<option value="">（版本库不可用）</option>';
  }
}

async function loadVersion(id) {
  if (!id) return;
  if (meta.dirty && !window.confirm('当前编辑有未保存改动，打开其他版本将放弃这些改动。确定继续？')) {
    $('#version-select').value = meta.versionId || '';
    return;
  }
  try {
    const rec = await api(`/api/versions/${encodeURIComponent(id)}`);
    doc = normalizeDoc(rec.input);
    meta.versionId = rec.id;
    meta.name = rec.name;
    meta.savedAt = rec.updatedAt;
    meta.source = 'version';
    meta.dirty = false;
    past = []; future = [];
    selectedMeasureId = null;
    houseFocusKey = null;
    $('#version-name').value = rec.name;
    renderEditor();
    updateVersionChrome();
    recompile();
    updateHistoryButtons();
    toast(`已打开版本「${rec.name}」（${formatTime(rec.updatedAt)}）`);
  } catch (err) {
    toast(`打开版本失败：${err.message}`, 'error');
  }
}

async function saveVersion(asNew) {
  const name = $('#version-name').value.trim() || meta.name || '未命名版本';
  try {
    let rec;
    if (asNew || !meta.versionId) {
      const finalName = asNew ? (window.prompt('另存为新版本，请输入名称：', name) || name) : name;
      if (asNew && !finalName.trim()) return;
      rec = await api('/api/versions', { method: 'POST', body: { name: finalName.trim(), input: doc } });
      toast(`已保存为新版本「${rec.name}」`);
    } else {
      rec = await api(`/api/versions/${encodeURIComponent(meta.versionId)}`, { method: 'PUT', body: { name, input: doc } });
      toast(`已保存版本「${rec.name}」`);
    }
    meta.versionId = rec.id;
    meta.name = rec.name;
    meta.savedAt = rec.updatedAt;
    meta.source = 'version';
    meta.dirty = false;
    $('#version-name').value = rec.name;
    updateVersionChrome();
    await loadVersionList(rec.id);
    renderRouteBar(); // 路线来源标签更新为已保存版本
  } catch (err) {
    toast(`保存失败：${err.message}`, 'error');
  }
}

function bindVersionChrome() {
  $('#btn-save').addEventListener('click', () => saveVersion(false));
  $('#btn-save-as').addEventListener('click', () => saveVersion(true));
  $('#btn-open-version').addEventListener('click', () => loadVersion($('#version-select').value));
  $('#version-select').addEventListener('change', (e) => { if (e.target.value) loadVersion(e.target.value); });
  $('#version-name').addEventListener('input', (e) => {
    meta.name = e.target.value;
    meta.dirty = true;
    renderRouteBar();
  });
  $('#btn-undo').addEventListener('click', undo);
  $('#btn-redo').addEventListener('click', redo);
  $('#btn-prev').addEventListener('click', () => setCursor(cursor - 1));
  $('#btn-next').addEventListener('click', () => setCursor(cursor + 1));
  $('#occ-slider').addEventListener('input', (e) => setCursor(Number(e.target.value), { scroll: false }));
  $('#btn-recompile').addEventListener('click', () => { recompile(); toast('已按当前编辑重新编译，发生游标重置到第 1 次'); });
  $$('.tab').forEach((b) => b.addEventListener('click', () => switchTab(b.dataset.tab)));

  window.addEventListener('keydown', (e) => {
    const target = e.target;
    const typing = target instanceof HTMLElement && (target.tagName === 'INPUT' || target.tagName === 'TEXTAREA' || target.tagName === 'SELECT' || target.isContentEditable);
    const mod = e.ctrlKey || e.metaKey;
    if (mod && e.key.toLowerCase() === 'z') {
      if (typing) return; // 输入框内保留原生撤销
      e.preventDefault();
      if (e.shiftKey) redo(); else undo();
      return;
    }
    if (mod && e.key.toLowerCase() === 'y') {
      if (typing) return;
      e.preventDefault(); redo(); return;
    }
    if (mod && e.key.toLowerCase() === 's') {
      e.preventDefault(); saveVersion(false); return;
    }
    if (!typing && (e.key === 'ArrowLeft' || e.key === 'ArrowRight')) {
      e.preventDefault();
      setCursor(cursor + (e.key === 'ArrowRight' ? 1 : -1));
    }
  });
}

/* ================= 启动 ================= */

async function bootstrap() {
  bindEditor();
  bindScoreInteractions();
  bindVersionChrome();
  renderEditor();
  updateHistoryButtons();

  try {
    const seed = await api('/api/seed');
    doc = normalizeDoc(seed);
    meta.source = 'seed';
    meta.versionId = null;
    meta.name = '样例：D.S. → Segno → To Coda';
    meta.savedAt = null;
    meta.dirty = false;
    $('#version-name').value = meta.name;
  } catch (err) {
    toast('未能从服务读取内置样例，已使用最小空白谱面：' + err.message, 'error');
    doc = normalizeDoc(null);
    meta.name = '未命名谱面';
    $('#version-name').value = meta.name;
  }

  await loadVersionList();
  renderEditor(); // 用拉取到的 seed（或兜底谱面）重建编辑表单
  recompile();
}

bootstrap();

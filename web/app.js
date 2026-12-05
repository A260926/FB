// app.js —— 离线同传控制台前端（原生 ES Module + WebAudio，无任何外部依赖）。
// 职责：
//  1. 轮询 /api/state 渲染六席位、实际通路图、事件顺序；
//  2. 维护“方案草稿”（基于 revision 的乐观并发），冲突时保留草稿并支持 rebase；
//  3. WebAudio 为每个监听点维护一条振荡器声音，换源时原子切断旧音再启新音，
//     从机制上保证听众不会听到新旧两路叠音；
//  4. 内置“完整演示剧本”，以可控消息顺序覆盖成环、插话期间换源、提交冲突。
import {
  FLOOR, findCycles, flowChain, candidateRoutes, diffEdits, formatCycle,
} from './routing-core.js';

const $ = (sel, root = document) => root.querySelector(sel);
const $$ = (sel, root = document) => Array.from(root.querySelectorAll(sel));

function escapeHtml(s) {
  return String(s ?? '').replace(/[&<>"']/g, (c) => ({
    '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;',
  }[c]));
}

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

/* ============================ API 封装 ============================ */

class ApiError extends Error {
  constructor(status, body) {
    super(body?.error || `HTTP ${status}`);
    this.status = status;
    this.body = body;
  }
}

async function api(path, options = {}) {
  const res = await fetch(path, {
    ...options,
    headers: { 'Content-Type': 'application/json', ...(options.headers || {}) },
  });
  const text = await res.text();
  let body = null;
  try { body = text ? JSON.parse(text) : null; } catch { body = text; }
  if (!res.ok) throw new ApiError(res.status, body);
  return body;
}

const postJSON = (path, payload) =>
  api(path, { method: 'POST', body: JSON.stringify(payload) });

/* ============================ 音频引擎 ============================ */

class AudioEngine {
  constructor() {
    this.ctx = null;
    this.master = null;
    this.enabled = false;
    this.volume = 0.16;
    // key = 监听目标席位 ID；每个监听点至多一条“当前通路”声音。
    this.voices = new Map();
    // key -> 最近一次换音时间，用于 UI 闪烁提示。
    this.flash = new Map();
  }

  async enable() {
    if (!this.ctx) {
      const AC = window.AudioContext || window.webkitAudioContext;
      if (!AC) throw new Error('当前浏览器不支持 WebAudio');
      this.ctx = new AC();
      const comp = this.ctx.createDynamicsCompressor();
      comp.threshold.value = -22;
      comp.ratio.value = 6;
      this.master = this.ctx.createGain();
      this.master.gain.value = this.volume;
      this.master.connect(comp);
      comp.connect(this.ctx.destination);
    }
    if (this.ctx.state === 'suspended') await this.ctx.resume();
    this.enabled = true;
  }

  setVolume(v) {
    this.volume = v;
    if (this.master && this.ctx) {
      this.master.gain.setTargetAtTime(v, this.ctx.currentTime, 0.02);
    }
  }

  /**
   * 按最新解析结果同步所有监听点。
   * 通道频率不变时什么都不做（绝不重启）；变化时走 replace 原子换音。
   */
  sync(monitored, resolved, specForAudible) {
    if (!this.enabled || !this.ctx) return;
    for (const target of monitored) {
      const r = resolved[target];
      const ch = specForAudible(r?.audibleSource);
      if (!ch) { this.stop(target); continue; }
      const v = this.voices.get(target);
      if (v && v.freq === ch.freq && v.wave === ch.wave) continue;
      this.replace(target, ch);
      this.flash.set(target, performance.now());
    }
    for (const key of [...this.voices.keys()]) {
      if (!monitored.has(key)) this.stop(key);
    }
  }

  /**
   * 原子换源：先在同一时间片立即停止旧振荡器并断开整条旧支路，
   * 再创建新振荡器。旧音不存在淡出交叠，因此不可能出现新旧两路叠音。
   * 新音做 25ms 淡入仅用于消除硬启动爆音。
   */
  replace(key, ch) {
    const now = this.ctx.currentTime;
    const old = this.voices.get(key);
    if (old) {
      try { old.osc.onended = null; old.osc.stop(now); } catch { /* 已停止 */ }
      try { old.osc.disconnect(); } catch { /* noop */ }
      try { old.gain.disconnect(); } catch { /* noop */ }
      this.voices.delete(key);
    }
    const osc = this.ctx.createOscillator();
    osc.type = ch.wave || 'sine';
    osc.frequency.setValueAtTime(ch.freq, now);
    const gain = this.ctx.createGain();
    gain.gain.setValueAtTime(0.0001, now);
    gain.gain.linearRampToValueAtTime(0.5, now + 0.025);
    osc.connect(gain);
    gain.connect(this.master);
    osc.start(now);
    this.voices.set(key, { osc, gain, freq: ch.freq, wave: ch.wave });
  }

  stop(key) {
    const v = this.voices.get(key);
    if (!v || !this.ctx) return;
    const now = this.ctx.currentTime;
    try { v.osc.onended = null; v.osc.stop(now); } catch { /* noop */ }
    try { v.osc.disconnect(); } catch { /* noop */ }
    try { v.gain.disconnect(); } catch { /* noop */ }
    this.voices.delete(key);
  }

  /** 一次性试听某个频道（用户点击“试听”），独立于监听通路。 */
  async preview(ch, duration = 1.5) {
    await this.enable();
    this.setVolume(Number($('#volume').value));
    const now = this.ctx.currentTime;
    const osc = this.ctx.createOscillator();
    osc.type = ch.wave || 'sine';
    osc.frequency.value = ch.freq;
    const gain = this.ctx.createGain();
    gain.gain.setValueAtTime(0.0001, now);
    gain.gain.linearRampToValueAtTime(0.5, now + 0.03);
    gain.gain.setValueAtTime(0.5, now + Math.max(0.1, duration - 0.1));
    gain.gain.linearRampToValueAtTime(0.0001, now + duration);
    osc.connect(gain);
    gain.connect(this.master);
    osc.start(now);
    osc.stop(now + duration + 0.05);
  }
}

const audio = new AudioEngine();

/* ============================ 全局界面状态 ============================ */

let state = null;
let gridBuilt = false;
const monitored = new Set();
let graphFocus = 'ja';
let operator = localStorage.getItem('ric_operator') || '译员甲';

// 草稿：edits 只记录本次触碰过的席位；baseRevision 是草稿第一次编辑时所基于的方案版本。
// 冲突响应不会覆盖本对象 —— 这就是“过时方案被拒绝且草稿保留”的前端保证。
const draft = { baseRevision: null, edits: {} };
let draftMessage = { kind: '', text: '' };

// 冲突实验室（剧本第五幕，单页内模拟两名译员的受控消息顺序）。
const lab = {
  visible: false,
  a: { name: '译员 A（左席）', base: null, seat: 'de', source: 'en', verdict: '', preserved: false },
  b: { name: '译员 B（右席）', base: null, seat: 'de', source: 'ja', verdict: '', preserved: false },
};

let eventSig = '';
let graphSig = '';
let toastTimer = null;

function currentOperator() {
  return $('#operatorName').value.trim() || '控制台操作员';
}

function seatById(id) {
  return state?.seats.find((s) => s.id === id) || null;
}

function channelSpecForAudible(audible) {
  if (!state || !audible) return null;
  if (audible === FLOOR) {
    return { key: FLOOR, freq: state.floor.freq, wave: state.floor.wave || 'sine', label: state.floor.name };
  }
  if (audible === 'offline') return null;
  const s = seatById(audible);
  return s ? { key: s.id, freq: s.freq, wave: s.wave || 'sine', label: `${s.name}·${s.lang}` } : null;
}

function sourceLabel(id) {
  if (id === FLOOR) return `会场原声 ${state.floor.freq.toFixed(1)}Hz`;
  const s = seatById(id);
  return s ? `${s.name} ${s.lang}（${s.code}）${s.freq.toFixed(1)}Hz` : String(id);
}

function humanCycle(cycle) {
  return cycle.map((id) => {
    if (id === FLOOR) return `原声(${state.floor.freq.toFixed(0)}Hz)`;
    const s = seatById(id);
    return s ? `${s.code} ${s.lang}(${s.freq.toFixed(0)}Hz)` : id;
  }).join(' → ');
}

/* ============================ Toast / 消息 ============================ */

function toast(text, kind = '') {
  const t = $('#toast');
  t.textContent = text;
  t.className = `toast ${kind}`.trim();
  t.classList.remove('hidden');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => t.classList.add('hidden'), 3800);
}

function setDraftMsg(text, kind = '') {
  draftMessage = { kind, text };
  renderDraftMessage();
}

function renderDraftMessage() {
  const el = $('#draftMsg');
  el.textContent = draftMessage.text;
  el.className = 'draft-msg' + (draftMessage.kind ? ` ${draftMessage.kind}` : '');
}

/* ============================ 渲染：顶栏 / 图例 ============================ */

function setConn(ok) {
  const dot = $('#connDot');
  dot.className = `dot ${ok ? 'dot-ok' : 'dot-off'}`;
  $('#connText').textContent = ok ? '已连接服务端（每秒同步）' : '连接中断，正在重试…';
}

function renderHeader() {
  $('#revLabel').textContent = `r${state.revision}`;
  $('#seqLabel').textContent = `#${state.seq}`;
}

function renderLegend() {
  const items = [
    `<span class="legend-item"><span class="legend-swatch" style="background:#f5b544"></span>
      会场原声 <b style="font-family:var(--mono)">${state.floor.freq.toFixed(1)}Hz</b>
      <button type="button" data-preview-ch="${FLOOR}" title="试听原声">▶</button></span>`,
    ...state.seats.map((s) => `<span class="legend-item"><span class="legend-swatch" style="background:${freqColor(s.index)}"></span>
      ${s.code} ${s.lang} <b style="font-family:var(--mono)">${s.freq.toFixed(1)}Hz</b>
      <button type="button" data-preview-ch="${s.id}" title="试听 ${s.name} 频道">▶</button></span>`),
  ];
  $('#channelLegend').innerHTML = items.join('');
}

function freqColor(i) {
  return ['#4f8cff', '#22c55e', '#a78bfa', '#f5b544', '#f0556b', '#2dd4bf'][i % 6];
}

/* ============================ 渲染：席位卡片 ============================ */

function buildSeatGrid() {
  const grid = $('#seatGrid');
  grid.innerHTML = state.seats.map((s) => `
    <article class="seat-card" data-seat="${s.id}">
      <header class="seat-head">
        <span class="seat-code">${s.code}</span>
        <div class="seat-title">
          <b>${s.name} · ${s.lang}</b>
          <span>${s.freq.toFixed(2)} Hz 频道提示音</span>
        </div>
        <label class="online-switch" title="模拟该译员席位上/下线">
          <input type="checkbox" class="online-toggle" aria-label="${s.name}在线状态">在线
        </label>
      </header>
      <div class="seat-badges">
        <span class="badge badge-route" data-role="route"></span>
        <span class="badge" data-role="actual"></span>
      </div>
      <label class="field">输入源（该席耳机听什么）
        <select class="source-select" aria-label="${s.name}输入源">
          <option value="${FLOOR}">会场原声 · ${state.floor.freq.toFixed(1)} Hz</option>
          ${state.seats.map((o) => `<option value="${o.id}">${o.name} ${o.lang}（${o.code}）· ${o.freq.toFixed(1)} Hz</option>`).join('')}
        </select>
      </label>
      <div class="seat-actions">
        <button type="button" class="btn btn-sm" data-act="monitor">🎧 监听本席耳机</button>
        <button type="button" class="btn btn-sm btn-ghost" data-act="preview">试听本席频道</button>
        <button type="button" class="btn btn-sm btn-ghost" data-act="focus">查看通路</button>
      </div>
    </article>`).join('');

  grid.addEventListener('change', onSeatGridChange);
  grid.addEventListener('click', onSeatGridClick);
}

function updateSeatCards() {
  for (const s of state.seats) {
    const card = $(`.seat-card[data-seat="${s.id}"]`);
    if (!card) continue;
    card.classList.toggle('offline', !s.online);
    card.classList.toggle('draft-changed', Object.prototype.hasOwnProperty.call(draft.edits, s.id));

    const toggle = $('.online-toggle', card);
    if (document.activeElement !== toggle) toggle.checked = s.online;

    const sel = $('.source-select', card);
    const value = draft.edits[s.id] ?? state.routes[s.id] ?? FLOOR;
    // 用户正展开/操作下拉框时不要被轮询打断。
    if (document.activeElement !== sel) sel.value = value;

    $('[data-role="route"]', card).textContent = `配置输入：${sourceLabel(state.routes[s.id])}`;

    const r = state.resolved[s.id] || {};
    const actual = $('[data-role="actual"]', card);
    const { cls, text } = actualBadge(r);
    actual.className = `badge ${cls}`;
    actual.textContent = text;

    const monBtn = $('[data-act="monitor"]', card);
    const on = monitored.has(s.id);
    monBtn.classList.toggle('btn-monitor-on', on);
    monBtn.textContent = on ? '⏹ 停止监听' : '🎧 监听本席耳机';
  }
}

function actualBadge(r) {
  if (r.reason === 'seat-offline') {
    return { cls: 'badge-actual-off', text: '实际：席位离线 · 无信号' };
  }
  if (r.reason === 'host-override') {
    return { cls: 'badge-actual-host', text: `实际：主持人覆盖 → 原声 ${state.floor.freq.toFixed(0)}Hz` };
  }
  if (r.reason === 'offline-fallback') {
    return { cls: 'badge-actual-fallback', text: `实际：上游 ${r.blockedAt} 离线 → 退回原声` };
  }
  return { cls: 'badge-actual-ok', text: `实际听到：${r.heardLabel || sourceLabel(r.audibleSource)}` };
}

function onSeatGridChange(e) {
  const card = e.target.closest('.seat-card');
  if (!card) return;
  const id = card.dataset.seat;

  if (e.target.classList.contains('source-select')) {
    if (draft.baseRevision == null) draft.baseRevision = state.revision;
    draft.edits[id] = e.target.value;
    hideCycleBox();
    hideConflictBox();
    setDraftMsg('');
    renderDraftPanel();
    updateSeatCards();
    return;
  }

  if (e.target.classList.contains('online-toggle')) {
    const wanted = e.target.checked;
    setPresence(id, wanted, e.target);
  }
}

function onSeatGridClick(e) {
  const btn = e.target.closest('button[data-act]');
  if (!btn) return;
  const card = e.target.closest('.seat-card');
  const id = card.dataset.seat;
  if (btn.dataset.act === 'monitor') toggleMonitor(id);
  if (btn.dataset.act === 'preview') {
    const s = seatById(id);
    ensureAudio().then(() => audio.preview({ freq: s.freq, wave: s.wave, label: s.name })).catch((err) => toast(err.message, 'err'));
  }
  if (btn.dataset.act === 'focus') {
    graphFocus = id;
    $('#graphFocus').value = id;
    renderGraph();
    renderPathDetail();
    $('.graph-panel').scrollIntoView({ behavior: 'smooth', block: 'start' });
  }
}

async function setPresence(id, online, checkboxEl) {
  try {
    const s = await postJSON('/api/presence', { seat: id, online, operator: currentOperator() });
    state = s;
    renderAll();
    if (!online) {
      const rec = s.fallbacks?.[0];
      toast(`${id.toUpperCase()} 席位已下线${rec ? `：${rec.rewrites.length} 个直接/间接依赖者已退回原声` : ''}`, 'err');
    } else {
      toast(`${id.toUpperCase()} 席位已重新上线；旧接力不会自动恢复`, 'ok');
    }
  } catch (err) {
    toast(`上下线操作失败：${err.message}`, 'err');
    await refresh();
    if (checkboxEl) {
      const s = seatById(id);
      checkboxEl.checked = !!s?.online;
    }
  }
}

function toggleMonitor(id) {
  if (monitored.has(id)) monitored.delete(id);
  else {
    monitored.add(id);
    ensureAudio().catch((err) => toast(err.message, 'err'));
  }
  audio.sync(monitored, state.resolved, channelSpecForAudible);
  updateSeatCards();
  renderMonitorChips();
}

async function ensureAudio() {
  await audio.enable();
  audio.setVolume(Number($('#volume').value));
  $('#audioStatus').textContent = '声音已启用：监听点播放其实际通路提示音；换源为原子切换，无叠音';
  $('#audioStatus').classList.add('ready');
  $('#audioEnable').textContent = '🔊 声音已启用';
  audio.sync(monitored, state.resolved, channelSpecForAudible);
  renderMonitorChips();
}

/* ============================ 渲染：监听 chips ============================ */

function renderMonitorChips() {
  const box = $('#monitorChips');
  box.innerHTML = [...monitored].map((id) => {
    const target = seatById(id);
    const r = state.resolved[id] || {};
    let heard;
    if (r.audibleSource === 'offline') heard = '无信号（席位离线）';
    else heard = r.heardLabel || '—';
    const flashed = audio.flash.has(id) && performance.now() - audio.flash.get(id) < 800;
    return `<span class="mon-chip${flashed ? ' flash' : ''}" data-mon="${id}">
      <span class="mon-dot"></span>
      🎧 ${escapeHtml(target?.name || id)}耳机 → <b>${escapeHtml(heard)}</b>
      <button type="button" data-stop-mon="${id}" aria-label="停止监听">×</button>
    </span>`;
  }).join('');
}

/* ============================ 渲染：通路图 ============================ */

const NODE_POS = {
  floor: [705, 215],
  en: [108, 72], ja: [108, 205], fr: [108, 338],
  de: [420, 72], ru: [420, 205], es: [420, 338],
};
const NODE_W = 160;
const NODE_H = 58;

function borderPoint(cx, cy, tx, ty) {
  const dx = tx - cx;
  const dy = ty - cy;
  if (dx === 0 && dy === 0) return [cx, cy];
  const sx = dx === 0 ? Infinity : (NODE_W / 2) / Math.abs(dx);
  const sy = dy === 0 ? Infinity : (NODE_H / 2) / Math.abs(dy);
  const k = Math.min(sx, sy);
  return [cx + dx * k, cy + dy * k];
}

function buildGraphFocusOptions() {
  const sel = $('#graphFocus');
  sel.innerHTML = `<option value="all">全部实际通路</option>` +
    state.seats.map((s) => `<option value="${s.id}">${s.code} · ${s.name}（${s.lang}）</option>`).join('');
  sel.value = graphFocus;
}

function renderGraph() {
  const sig = JSON.stringify([
    state.routes, state.host.active, state.seats.map((s) => [s.id, s.online]), graphFocus,
  ]);
  if (sig === graphSig && $('#graphSvg').childElementCount > 0) return;
  graphSig = sig;

  const order = ['floor', ...state.seats.map((s) => s.id)];
  const focusChain = graphFocus !== 'all' ? flowChain(state.routes, graphFocus) : null;
  const activePairs = new Set();
  if (focusChain) {
    for (let i = 0; i < focusChain.length - 1; i++) activePairs.add(`${focusChain[i]}->${focusChain[i + 1]}`);
  }

  const markers = `
    <defs>
      <marker id="arrow-gray" markerWidth="10" markerHeight="10" refX="8.5" refY="4.5" orient="auto">
        <path d="M0,0 L9,4.5 L0,9 Z" fill="#3d527d"></path>
      </marker>
      <marker id="arrow-green" markerWidth="10" markerHeight="10" refX="8.5" refY="4.5" orient="auto">
        <path d="M0,0 L9,4.5 L0,9 Z" fill="#22c55e"></path>
      </marker>
      <marker id="arrow-amber" markerWidth="10" markerHeight="10" refX="8.5" refY="4.5" orient="auto">
        <path d="M0,0 L9,4.5 L0,9 Z" fill="#f5b544"></path>
      </marker>
    </defs>`;

  const edgeSvg = [];
  // 配置路由边（音频流向：源 -> 席位）。
  for (const s of state.seats) {
    const target = s.id;
    const source = state.routes[target] || FLOOR;
    const [sx, sy] = NODE_POS[source] || NODE_POS.floor;
    const [tx, ty] = NODE_POS[target];
    const [x1, y1] = borderPoint(sx, sy, tx, ty);
    const [x2, y2] = borderPoint(tx, ty, sx, sy);
    const key = `${source}->${target}`;
    let cls = 'edge';
    let marker = 'url(#arrow-gray)';
    if (state.host.active) { cls = 'edge-override'; marker = 'url(#arrow-amber)'; }
    if (activePairs?.has(key) && !state.host.active) { cls = 'edge-active'; marker = 'url(#arrow-green)'; }
    edgeSvg.push(`<path class="${cls}" d="M${x1.toFixed(1)},${y1.toFixed(1)} L${x2.toFixed(1)},${y2.toFixed(1)}" marker-end="${marker}"></path>`);
  }

  // 主持人插话时，为高亮席位额外画一条 floor -> focus 的临时覆盖边。
  if (state.host.active && graphFocus !== 'all') {
    const [sx, sy] = NODE_POS.floor;
    const [tx, ty] = NODE_POS[graphFocus];
    const [x1, y1] = borderPoint(sx, sy, tx, ty);
    const [x2, y2] = borderPoint(tx, ty, sx, sy);
    edgeSvg.push(`<path class="edge-override" style="stroke-width:4" d="M${x1.toFixed(1)},${y1.toFixed(1)} L${x2.toFixed(1)},${y2.toFixed(1)}" marker-end="url(#arrow-amber)"></path>`);
  }

  const nodeSvg = order.map((id) => {
    const [cx, cy] = NODE_POS[id];
    const isFloor = id === FLOOR;
    const seat = isFloor ? null : seatById(id);
    const offline = seat && !seat.online;
    const inFocus = focusChain?.includes(id);
    let cls = 'node-rect';
    if (isFloor) cls += ' node-floor';
    if (offline) cls += ' node-offline';
    if (inFocus && !state.host.active) cls += ' node-active';
    if (inFocus && state.host.active) cls += ' node-host-focus';
    const title = isFloor ? '会场原声' : `${seat.code} · ${seat.name}`;
    const sub = isFloor
      ? `Floor · ${state.floor.freq.toFixed(1)}Hz`
      : offline ? '席位离线' : `${seat.lang} · ${seat.freq.toFixed(1)}Hz`;
    return `
      <g class="graph-node" data-focus-node="${id}" style="cursor:pointer">
        <rect class="${cls}" x="${cx - NODE_W / 2}" y="${cy - NODE_H / 2}" width="${NODE_W}" height="${NODE_H}" rx="12"></rect>
        <text class="node-text" x="${cx}" y="${cy - (offline ? 2 : -6)}">${escapeHtml(title)}</text>
        <text class="node-sub" x="${cx}" y="${cy + (offline ? 16 : 13)}">${escapeHtml(sub)}</text>
      </g>`;
  }).join('');

  $('#graphSvg').innerHTML = markers + edgeSvg.join('') + nodeSvg;
}

function renderPathDetail() {
  const el = $('#pathDetail');
  if (graphFocus === 'all') {
    el.innerHTML = '选择某个席位（或点击图中节点）可高亮其完整音频流向链路；绿色流动边为该席位当前实际通路。';
    return;
  }
  const id = graphFocus;
  const s = seatById(id);
  const chain = flowChain(state.routes, id);
  const labels = chain.map((n) => {
    if (n === FLOOR) return `原声 ${state.floor.freq.toFixed(0)}Hz`;
    const o = seatById(n);
    return `${o.code} ${o.lang} ${o.freq.toFixed(0)}Hz`;
  });
  const r = state.resolved[id] || {};
  let html = `<div class="chain">链路（音频流向）：${escapeHtml(labels.join(' → '))}</div>`;
  if (r.reason === 'seat-offline') {
    html += `<div class="note-off">该席位已离线：本席监听无信号；其直接/间接依赖者已按规则退回原声。</div>`;
  } else if (r.reason === 'host-override') {
    html += `<div class="note-host">📢 主持人插话覆盖：此刻 ${escapeHtml(s?.name)} 耳机实际听到 <span class="heard">原声 ${state.floor.freq.toFixed(0)}Hz</span>；配置链路保留不动，插话结束后恢复当前配置通道。</div>`;
  } else if (r.reason === 'offline-fallback') {
    html += `<div class="note-off">上游席位 ${escapeHtml(r.blockedAt)} 离线，该席已退回原声。</div>`;
  } else {
    html += `<div>🎧 ${escapeHtml(s?.name)} 耳机实际听到：<span class="heard">${escapeHtml(r.heardLabel)}</span>（即时输入源频道）。换源时浏览器原子替换振荡器，新旧声音不重叠。</div>`;
  }
  const rec = state.fallbacks.find((f) => f.rewrites.some((rw) => rw.seat === id));
  if (rec) {
    const rw = rec.rewrites.find((x) => x.seat === id);
    const fromLabel = rw.from === FLOOR ? '原声' : (seatById(rw.from)?.code || rw.from);
    html += `<div class="note-host" style="margin-top:4px">↩ 回退记录 ${escapeHtml(rec.id)}：${rec.offlineSeats.map((x) => seatById(x)?.code || x).join(',')} 下线时，该席由 <b>${escapeHtml(fromLabel)}</b> 自动切回原声；重新上线不会自动恢复，需显式提交新方案。</div>`;
  }
  el.innerHTML = html;
}

/* ============================ 渲染：草稿面板 ============================ */

function renderDraftPanel() {
  const base = $('#draftBase');
  if (draft.baseRevision == null) {
    base.textContent = '未开始编辑';
    base.className = 'tag tag-muted';
  } else if (draft.baseRevision === state.revision) {
    base.textContent = `草稿基于 r${draft.baseRevision} · 与服务端同步`;
    base.className = 'tag tag-fresh';
  } else {
    base.textContent = `草稿基于 r${draft.baseRevision} · 服务端已到 r${state.revision}（提交将冲突）`;
    base.className = 'tag tag-stale';
  }

  const box = $('#draftChanges');
  const entries = Object.entries(draft.edits);
  if (entries.length === 0) {
    box.innerHTML = `<div class="draft-empty">草稿为空：在上方席位卡片的「输入源」下拉中选择新通道，即可把多条修改组成一个整单方案。</div>`;
  } else {
    box.innerHTML = entries.map(([seat, source]) => `
      <div class="draft-row">
        <span class="dr-seat">${escapeHtml(seatById(seat)?.code || seat)}</span>
        <span class="dr-arrow">改听 →</span>
        <span class="dr-val">${escapeHtml(sourceLabel(source))}</span>
        <button type="button" data-remove-edit="${seat}" title="撤销该条修改">✕</button>
      </div>`).join('');
  }
  renderDraftMessage();
}

function showCycleBox(cycles) {
  $('#cycleContent').innerHTML = cycles.map((c) =>
    `<div class="cycle-chip">🔁 ${escapeHtml(humanCycle(c))}　<span style="color:#f0a8b2">[${escapeHtml(c.join(' → '))}]</span></div>`).join('');
  $('#cycleBox').classList.remove('hidden');
}
function hideCycleBox() { $('#cycleBox').classList.add('hidden'); }
function showConflictBox(body) {
  $('#conflictText').innerHTML =
    `您的草稿基于 <b>r${body.baseRevision ?? '?'}</b>，服务端当前为 <b>r${body.currentRevision ?? state.revision}</b>。` +
    `服务器已明确拒绝该过时方案，且没有改动任何已生效通路；<b>您在卡片中的选择（草稿）原样保留</b>。`;
  $('#conflictBox').classList.remove('hidden');
}
function hideConflictBox() { $('#conflictBox').classList.add('hidden'); }
function hideAlerts() { hideCycleBox(); hideConflictBox(); }

function validateDraft() {
  const edits = draft.edits;
  if (Object.keys(edits).length === 0) {
    setDraftMsg('还没有草稿修改：先在席位卡片选择新的输入源。', 'err');
    return;
  }
  const candidate = candidateRoutes(state.routes, edits);
  const cycles = findCycles(candidate, state.seats.map((s) => s.id));
  if (cycles.length > 0) {
    showCycleBox(cycles);
    setDraftMsg(`校验发现 ${cycles.length} 个完整环路，方案不能提交。`, 'err');
  } else {
    hideCycleBox();
    setDraftMsg(`校验通过：候选方案无环路，可提交整个方案（基于 r${draft.baseRevision ?? state.revision}）。`, 'ok');
    toast('环路校验通过', 'ok');
  }
}

async function submitDraft() {
  if (submitDraft.busy) return;
  const changes = diffEdits(state.routes, draft.edits);
  if (changes.length === 0) {
    setDraftMsg('草稿修改与当前生效方案一致，无需提交。', 'err');
    return;
  }
  const candidate = candidateRoutes(state.routes, draft.edits);
  const cycles = findCycles(candidate, state.seats.map((s) => s.id));
  if (cycles.length > 0) {
    showCycleBox(cycles);
    setDraftMsg('提交前校验发现完整环路，整单未发送。', 'err');
    return;
  }
  const base = draft.baseRevision ?? state.revision;
  submitDraft.busy = true;
  $('#submitBtn').disabled = true;
  try {
    const s = await postJSON('/api/plans', {
      operator: currentOperator(), baseRevision: base, changes,
      note: '页面控制台提交',
    });
    state = s;
    draft.baseRevision = null;
    draft.edits = {};
    hideAlerts();
    setDraftMsg(`方案已整单生效并保存：revision r${s.revision}，共 ${changes.length} 条变更。`, 'ok');
    renderAll();
    toast(`方案已生效（r${s.revision}），服务端已持久化`, 'ok');
  } catch (err) {
    if (err.status === 422 && err.body?.cycles) {
      if (err.body.state) state = err.body.state;
      showCycleBox(err.body.cycles);
      setDraftMsg('服务端拒绝整单：候选方案存在环路；原通路继续工作，草稿保留。', 'err');
      renderAll();
    } else if (err.status === 409) {
      if (err.body?.state) state = err.body.state;
      showConflictBox(err.body);
      setDraftMsg('提交被明确拒绝：方案版本过时；草稿已保留，可合并后重提。', 'err');
      renderAll();
    } else {
      setDraftMsg(`提交失败：${err.message}`, 'err');
    }
  } finally {
    submitDraft.busy = false;
    $('#submitBtn').disabled = false;
  }
}

function clearDraft() {
  draft.baseRevision = null;
  draft.edits = {};
  hideAlerts();
  setDraftMsg('草稿已清空，各卡片恢复显示当前生效通路。', '');
  renderDraftPanel();
  updateSeatCards();
}

function rebaseConflict() {
  // 冲突响应已带回最新 state 并在 catch 中 adoption；这里只移动基线，保留 edits。
  draft.baseRevision = state.revision;
  hideConflictBox();
  setDraftMsg(`已基于最新 r${state.revision} 合并；您的草稿修改全部保留，确认后请再次提交。`, 'ok');
  renderDraftPanel();
  updateSeatCards();
  toast('草稿已保留并基于最新版本合并', 'ok');
}

/* ============================ 渲染：主持人 / 事件 ============================ */

function renderHost() {
  const active = state.host.active;
  $('#hostBanner').classList.toggle('hidden', !active);
  const btn = $('#hostToggle');
  btn.textContent = active ? '■ 主持人插话中（点击结束）' : '▶ 开始主持人插话';
  btn.classList.toggle('btn-amber', active);
  btn.classList.toggle('btn-amber-outline', !active);
}

const EVENT_LABELS = {
  'state.init': 'init',
  'state.reset': 'reset',
  'plan.committed': 'plan ✓',
  'plan.rejected_cycle': 'cycle ✗',
  'presence.online': 'online',
  'presence.offline': 'offline',
  'host.start': 'host ▶',
  'host.end': 'host ■',
};

function eventTypeClass(type) {
  if (type.startsWith('plan.rejected')) return 't-reject';
  if (type.startsWith('plan.')) return 't-plan';
  if (type.startsWith('host.')) return 't-host';
  if (type.startsWith('presence.')) return 't-presence';
  return '';
}

function eventDetailHtml(ev) {
  const d = ev.detail || {};
  const parts = [];
  if (ev.operator) parts.push(`<span class="ev-op">${escapeHtml(ev.operator)}</span>`);
  if (Array.isArray(d.changes)) {
    parts.push('变更 ' + d.changes.map((c) => `${c.seat}→${c.source}`).join('、'));
  }
  if (Array.isArray(d.cycles)) parts.push(`环路×${d.cycles.length}：${d.cycles.map(formatCycle).join(' ; ')}`);
  if (d.seat) parts.push(`席位 ${d.seat} ${d.online ? '上线' : '下线'}`);
  if (d.reason) parts.push(escapeHtml(d.reason));
  if (d.revision != null) parts.push(`方案 r${d.revision}`);
  if (d.affectedCount != null) parts.push(`影响 ${d.affectedCount} 席`);
  if (d.durationMs != null) parts.push(`持续 ${d.durationMs}ms`);
  if (d.fallbackId) parts.push(d.fallbackId);
  if (d.note) parts.push(escapeHtml(d.note));
  return parts.join(' · ') || escapeHtml(ev.type);
}

function renderEvents() {
  const sig = `${state.seq}:${state.events.length}:${state.events.at(-1)?.seq ?? 0}`;
  if (sig === eventSig) return;
  eventSig = sig;
  const list = $('#eventList');
  const evs = [...state.events].reverse();
  list.innerHTML = evs.map((ev) => `
    <li>
      <span class="event-seq">#${ev.seq}</span>
      <span class="event-type ${eventTypeClass(ev.type)}" title="${escapeHtml(ev.type)}">${EVENT_LABELS[ev.type] || ev.type}</span>
      <span class="event-detail">${eventDetailHtml(ev)}</span>
    </li>`).join('');
}

/* ============================ 服务端同步 ============================ */

async function refresh() {
  try {
    const s = await api('/api/state');
    state = s;
    setConn(true);
    renderAll();
  } catch {
    setConn(false);
  }
}

function renderAll() {
  if (!state) return;
  renderHeader();
  if (!gridBuilt) {
    buildSeatGrid();
    buildGraphFocusOptions();
    renderLegend();
    gridBuilt = true;
  }
  updateSeatCards();
  audio.sync(monitored, state.resolved, channelSpecForAudible);
  renderMonitorChips();
  renderGraph();
  renderPathDetail();
  renderDraftPanel();
  renderHost();
  renderEvents();
}

async function setHost(active) {
  try {
    const s = await postJSON('/api/host', { active, operator: currentOperator() });
    state = s;
    renderAll();
    toast(active ? '主持人插话开始：所有监听临时回到原声' : '插话结束：已恢复各席位当前通道', active ? 'err' : 'ok');
  } catch (err) {
    toast(`主持人操作失败：${err.message}`, 'err');
    refresh();
  }
}

async function topReset() {
  if (!window.confirm('确定重置环境？将清空已生效方案、上下线状态与主持人插话，恢复六席全部听原声。')) return;
  try {
    state = await postJSON('/api/reset', { operator: currentOperator() });
    draft.baseRevision = null;
    draft.edits = {};
    hideAlerts();
    renderAll();
    toast('环境已重置为初始状态', 'ok');
  } catch (err) {
    toast(`重置失败：${err.message}`, 'err');
  }
}

/* ============================ 完整演示剧本（可控消息顺序） ============================ */

const SCRIPT_STEPS = [
  {
    title: '重置环境、启用声音、监听 2 号 JA 席',
    cue: '听辨点 JA 耳机：预期听到会场原声 196.0Hz 低沉长音',
    async run() {
      logLine('info', '① POST /api/reset —— 恢复初始环境（r1，六席在线，全部 route=floor）');
      state = await postJSON('/api/reset', { operator: '完整演示剧本' });
      draft.baseRevision = null; draft.edits = {}; hideAlerts();
      monitored.clear(); monitored.add('ja');
      graphFocus = 'ja'; $('#graphFocus').value = 'ja';
      renderAll();
      await ensureAudio();
      logLine('ok', `服务端就绪：revision r${state.revision} / 消息 #${state.seq}；AudioContext 已启用`);
      logLine('cue', '🎧 现在应听到【会场原声 196.0Hz】。这是整条演示的基准音。');
    },
  },
  {
    title: 'P1：JA 改听 EN（建立一次合法接力）',
    cue: 'JA 耳机：196.0Hz → 329.63Hz（1号英语席），切换干净无叠音',
    async run() {
      const base = state.revision;
      logLine('info', `② POST /api/plans  baseRevision=${base}  changes=[ja→en]（整单 1 条）`);
      const s = await postJSON('/api/plans', { operator: '演示员·甲', baseRevision: base, changes: [{ seat: 'ja', source: 'en' }], note: 'JA 接力 EN' });
      state = s; renderAll();
      logLine('ok', `200 OK → revision r${s.revision}；已写入 data/state.json`);
      logLine('cue', '🎧 听到【EN 英语席 329.63Hz】——旧的原声振荡器已在同一时刻片被硬切，无新旧叠音。');
    },
  },
  {
    title: 'P2：相互接力成环 EN↔JA，整单被拒',
    cue: '页面红色环路告警 EN → JA → EN；声音仍是 329.63Hz，旧通路继续',
    async run() {
      const base = state.revision;
      logLine('info', `③ POST /api/plans  baseRevision=${base}  changes=[en→ja, ja→en]（两人操作拼成相互接力）`);
      try {
        await postJSON('/api/plans', { operator: '演示员·乙', baseRevision: base, changes: [{ seat: 'en', source: 'ja' }, { seat: 'ja', source: 'en' }] });
        logLine('err', '异常：环路方案竟被接受');
      } catch (err) {
        if (err.status === 422) {
          if (err.body.state) state = err.body.state;
          showCycleBox(err.body.cycles); renderAll();
          logLine('err', `422 cycle-detected —— 整单拒绝，完整环路：${err.body.cycles.map(formatCycle).join('；')}`);
          logLine('ok', `revision 仍为 r${state.revision}，routes.ja=${state.routes.ja} / routes.en=${state.routes.en}，原通路未动`);
        } else throw err;
      }
      logLine('cue', '⛔ 提交前已在草稿校验与服务端两处指出完整环路；JA 仍播 EN 的 329.63Hz。');
    },
  },
  {
    title: 'P3：三席连环 EN→DE→FR→EN（对齐 fixtures 参考值）',
    cue: '再次被拒，环路与 fixtures/sample.json 的 expectedCycle 完全一致',
    async run() {
      const base = state.revision;
      logLine('info', `④ POST /api/plans  baseRevision=${base}  changes=[en→de, de→fr, fr→en]`);
      try {
        await postJSON('/api/plans', { operator: '演示员·丙', baseRevision: base, changes: [{ seat: 'en', source: 'de' }, { seat: 'de', source: 'fr' }, { seat: 'fr', source: 'en' }] });
        logLine('err', '异常：三环方案竟被接受');
      } catch (err) {
        if (err.status === 422) {
          if (err.body.state) state = err.body.state;
          showCycleBox(err.body.cycles); renderAll();
          const expect = ['en', 'de', 'fr', 'en'];
          const got = err.body.cycles[0] || [];
          const match = JSON.stringify(got) === JSON.stringify(expect);
          logLine('err', `422 —— 完整环路：${err.body.cycles.map(formatCycle).join('；')}`);
          logLine(match ? 'ok' : 'err', `与 fixtures/sample.json expectedCycle [${expect.join(', ')}] ${match ? '完全一致 ✓' : '不一致 ✗ 实际 ' + JSON.stringify(got)}`);
        } else throw err;
      }
      logLine('cue', '🔁 环路枚举覆盖“完整环路”而非只报冲突边；整单不生效。');
    },
  },
  {
    title: '主持人开始插话：所有监听临时回到原声',
    cue: 'JA 耳机：329.63Hz → 196.0Hz（全局临时覆盖）',
    async run() {
      logLine('info', '⑤ POST /api/host  {active:true, operator:"主持人"}');
      const s = await postJSON('/api/host', { active: true, operator: '主持人' });
      state = s; renderAll();
      const allFloor = state.seats.every((x) => state.resolved[x.id].audibleSource === FLOOR);
      logLine('ok', `host.seq=${s.host.seq}；全部 6 个席位 resolved.audibleSource=floor：${allFloor ? '是 ✓' : '否 ✗'}`);
      logLine('cue', '📢 横幅出现；图中配置边变为琥珀虚线，JA 监听立刻回到原声 196.0Hz。');
    },
  },
  {
    title: '插话期间提交换源 P4：JA 改听 FR',
    cue: '配置已保存为 JA←FR(440Hz)，但插话覆盖中听到的仍是 196Hz',
    async run() {
      const base = state.revision;
      logLine('info', `⑥ 插话中 POST /api/plans  baseRevision=${base}  changes=[ja→fr]`);
      const s = await postJSON('/api/plans', { operator: '演示员·甲', baseRevision: base, changes: [{ seat: 'ja', source: 'fr' }], note: '插话期间调整接力' });
      state = s; renderAll();
      const r = state.resolved.ja;
      logLine('ok', `200 → r${s.revision}；routes.ja=${s.routes.ja}（新配置已保存）`);
      logLine('info', `插话覆盖仍在：resolved.ja.reason=${r.reason}，audible=${r.audibleSource}（耳机仍是原声）`);
      logLine('cue', '🎧 耳朵里还是 196.0Hz —— 换源被主持人优先级临时压住，但方案已生效保存。');
    },
  },
  {
    title: '主持人结束插话：恢复的是“当前”通道 FR',
    cue: 'JA 耳机：196.0Hz → 440.0Hz（FR 法语席），不是旧的 EN',
    async run() {
      logLine('info', '⑦ POST /api/host  {active:false}');
      const s = await postJSON('/api/host', { active: false, operator: '主持人' });
      state = s; renderAll();
      const r = state.resolved.ja;
      logLine('ok', `host 结束（durationMs=${s.host.durationMs ?? '(见事件日志)'}）；resolved.ja=${r.audibleSource} / ${r.heardFreq}Hz / ${r.reason}`);
      logLine('cue', '🎧 听到【FR 法语席 440.0Hz】——恢复的是插话期间刚提交的新通道，证明“结束后恢复各自原来的通道”以最新已生效方案为准。');
    },
  },
  {
    title: '重建接力链 原声→EN→JA→FR，监听切到 FR',
    cue: 'FR 耳机听到即时上游 JA 的 392.0Hz；链路可在图中高亮',
    async run() {
      const base = state.revision;
      logLine('info', `⑧ POST /api/plans  baseRevision=${base}  changes=[ja→en, fr→ja]（一次提交整链）`);
      const s = await postJSON('/api/plans', { operator: '演示员·甲', baseRevision: base, changes: [{ seat: 'ja', source: 'en' }, { seat: 'fr', source: 'ja' }] });
      state = s;
      monitored.clear(); monitored.add('fr');
      graphFocus = 'fr'; $('#graphFocus').value = 'fr';
      renderAll();
      const r = state.resolved.fr;
      logLine('ok', `200 → r${s.revision}；链路 ${flowChain(s.routes, 'fr').join(' → ')}`);
      logLine('cue', `🎧 监听点切到 3号 FR 席：其即时输入是 2号 JA 频道 →【392.0Hz】。`);
    },
  },
  {
    title: '模拟 EN 席位下线：直接+间接依赖者全部退回原声',
    cue: 'FR 耳机：392.0Hz → 196.0Hz；出现 fb 回退记录',
    async run() {
      logLine('info', '⑨ POST /api/presence  {seat:"en", online:false}');
      const s = await postJSON('/api/presence', { seat: 'en', online: false, operator: '培训讲师' });
      state = s; renderAll();
      const rec = s.fallbacks[0];
      logLine('ok', `EN online=${s.seats.find((x) => x.id === 'en').online}；revision 推进到 r${s.revision}`);
      logLine('info', `级联回退 ${rec?.id}：${(rec?.rewrites || []).map((rw) => `${rw.seat}:${rw.from}→${rw.to}`).join('，')}`);
      logLine('cue', '🎧 FR（间接依赖）也回到 196.0Hz；卡片/通路图显示离线与回退记录。');
    },
  },
  {
    title: 'EN 重新上线：旧接力不得偷偷恢复',
    cue: 'FR 耳机仍是 196.0Hz；routes.ja/fr 保持 floor',
    async run() {
      logLine('info', '⑩ POST /api/presence  {seat:"en", online:true}');
      const s = await postJSON('/api/presence', { seat: 'en', online: true, operator: '培训讲师' });
      state = s; renderAll();
      const kept = s.routes.ja === FLOOR && s.routes.fr === FLOOR && s.revision === 5;
      logLine('ok', `EN online=true；routes.ja=${s.routes.ja}，routes.fr=${s.routes.fr}，revision 仍为 r${s.revision}（${kept ? '旧接力未自动恢复 ✓' : '状态异常 ✗'}）`);
      logLine('cue', '🎧 声音没有回到 392Hz——下线回退是持久的已生效方案，恢复必须由人显式提交。');
    },
  },
  {
    title: '显式提交恢复方案，重建旧接力',
    cue: 'FR 耳机：196.0Hz → 392.0Hz（人工确认后的恢复）',
    async run() {
      const base = state.revision;
      logLine('info', `⑪ POST /api/plans  baseRevision=${base}  changes=[ja→en, fr→ja]（按回退记录显式恢复）`);
      const s = await postJSON('/api/plans', { operator: '培训讲师', baseRevision: base, changes: [{ seat: 'ja', source: 'en' }, { seat: 'fr', source: 'ja' }] });
      state = s; renderAll();
      logLine('ok', `200 → r${s.revision}；resolved.fr=${s.resolved.fr.audibleSource} ${s.resolved.fr.heardFreq}Hz`);
      logLine('cue', '🎧 392.0Hz 回来：这是显式方案的结果，而非上线动作的副作用。');
    },
  },
  {
    title: '冲突实验室：重置到共同基点 r1，两名译员同改 DE',
    cue: 'A 草稿 DE→EN(329.6)，B 草稿 DE→JA(392)，基点都是 r1',
    async run() {
      logLine('info', '⑫ 第五幕：POST /api/reset 取得共同基点；打开双操作员冲突实验室');
      state = await postJSON('/api/reset', { operator: '冲突演练' });
      draft.baseRevision = null; draft.edits = {}; hideAlerts();
      monitored.clear(); monitored.add('de');
      graphFocus = 'de'; $('#graphFocus').value = 'de';
      lab.visible = true;
      lab.a = { name: '译员 A（左席）', base: 1, seat: 'de', source: 'en', verdict: '', preserved: false };
      lab.b = { name: '译员 B（右席）', base: 1, seat: 'de', source: 'ja', verdict: '', preserved: false };
      renderConflictLab(); renderAll();
      await ensureAudio();
      logLine('ok', `重置完成 r${state.revision}；DE(4号) 监听启用，当前听到原声 196.0Hz`);
      logLine('cue', '🧪 下方冲突实验室中 A、B 各持一份基于 r1 的草稿，要改同一个席位 DE。');
    },
  },
  {
    title: '消息 A 先提交：base=r1，DE→EN 成功',
    cue: 'DE 耳机：196.0Hz → 329.63Hz（A 的方案生效，r2）',
    async run() {
      logLine('info', '⑬ 操作员 A：GET /api/state 得 revision=1 → POST /api/plans base=1 changes=[de→en]');
      const s = await postJSON('/api/plans', { operator: '译员 A', baseRevision: 1, changes: [{ seat: 'de', source: 'en' }] });
      state = s; renderAll();
      lab.a.base = s.revision; lab.a.verdict = `已接受 ✓ 生效 r${s.revision}（DE→EN 329.63Hz）`;
      renderConflictLab();
      logLine('ok', `A 的提交 200 → r${s.revision}；routes.de=${s.routes.de}`);
      logLine('cue', '🎧 DE 听到 EN 的 329.63Hz。');
    },
  },
  {
    title: '消息 B 后提交：同样 base=r1 → 409 过时被拒，草稿保留',
    cue: 'B 面板红色拒绝并保留 DE→JA 选择；DE 仍播 A 的 329.63Hz',
    async run() {
      logLine('info', '⑭ 操作员 B：仍持 baseRevision=1 提交 changes=[de→ja]（消息顺序上晚于 A）');
      try {
        await postJSON('/api/plans', { operator: '译员 B', baseRevision: 1, changes: [{ seat: 'de', source: 'ja' }] });
        logLine('err', '异常：B 的过时方案竟被接受');
      } catch (err) {
        if (err.status === 409) {
          if (err.body.state) state = err.body.state;
          lab.b.verdict = `已拒绝 ✗ ${err.code || 'revision-conflict'}：草稿基于 r1，当前 r${err.body.currentRevision}`;
          lab.b.preserved = true;
          renderConflictLab(); renderAll();
          logLine('err', `409 revision-conflict —— ${err.body.error}`);
          logLine('ok', `服务端未采用 B 的修改：routes.de=${state.routes.de}（仍是 A 的 en）；B 草稿面板中 DE→JA 原样保留`);
        } else throw err;
      }
      logLine('cue', '🧪 这就是“过时方案应被明确拒绝并保留其草稿”：拒绝响应带当前状态，前端不覆盖草稿。');
    },
  },
  {
    title: 'B 基于 r2 合并草稿后重新提交 → 成功',
    cue: 'DE 耳机：329.63Hz → 392.0Hz（B 的 JA 方案 r3 生效），演示闭环',
    async run() {
      const base = state.revision;
      logLine('info', `⑮ 操作员 B：以最新 r${base} 为基线保留自己的选择，重新 POST /api/plans base=${base} changes=[de→ja]`);
      const s = await postJSON('/api/plans', { operator: '译员 B', baseRevision: base, changes: [{ seat: 'de', source: 'ja' }] });
      state = s; renderAll();
      lab.b.base = s.revision;
      lab.b.verdict = `合并重提已接受 ✓ 生效 r${s.revision}（DE→JA 392.0Hz）`;
      lab.b.preserved = true;
      lab.a.verdict = lab.a.verdict + '（其修改随后被 B 的同席修改按新方案覆盖）';
      renderConflictLab();
      logLine('ok', `B 的重提 200 → r${s.revision}；routes.de=${s.routes.de}，resolved.de=${s.resolved.de.audibleSource} ${s.resolved.de.heardFreq}Hz`);
      logLine('cue', '🎧 全片演示路径完成：原声 196 → 接力 330 → 成环被拒保持旧路 → 插话压回 196 → 插话中换源 440 → 链上 392 → 下线级联 196 → 上线不恢复 → 显式恢复 392 → 冲突后 392。');
    },
  },
];

let scriptIndex = 0;
let stepStatus = SCRIPT_STEPS.map(() => 'pending');
let stepRunning = false;
let autoOn = false;
let scriptMsgNo = 0;

function buildScriptSteps() {
  $('#scriptSteps').innerHTML = SCRIPT_STEPS.map((st, i) => `
    <li class="script-step" data-i="${i}">
      <span class="step-no">${i + 1}</span>
      <span><span class="step-title">${escapeHtml(st.title)}</span>
        <span class="step-cue">${escapeHtml(st.cue)}</span></span>
    </li>`).join('');
}

function renderScriptSteps() {
  $$('.script-step', $('#scriptSteps')).forEach((li, i) => {
    li.classList.remove('done', 'active', 'failed');
    if (stepStatus[i] === 'done') li.classList.add('done');
    if (stepStatus[i] === 'active') li.classList.add('active');
    if (stepStatus[i] === 'failed') li.classList.add('failed');
    $('.step-no', li).textContent = stepStatus[i] === 'done' ? '✓' : stepStatus[i] === 'failed' ? '!' : String(i + 1);
  });
}

function logLine(kind, text) {
  scriptMsgNo += 1;
  const el = document.createElement('div');
  el.className = `log-line log-${kind}`;
  el.innerHTML = `<span class="log-order">#${String(scriptMsgNo).padStart(2, '0')}</span>${escapeHtml(text)}`;
  const log = $('#scriptLog');
  log.appendChild(el);
  log.scrollTop = log.scrollHeight;
}

async function executeNextStep() {
  if (stepRunning) return;
  if (scriptIndex >= SCRIPT_STEPS.length) {
    toast('剧本已全部执行完毕，点击「重置剧本」可重播', 'ok');
    return;
  }
  const i = scriptIndex;
  stepRunning = true;
  stepStatus[i] = 'active';
  renderScriptSteps();
  try {
    await SCRIPT_STEPS[i].run();
    stepStatus[i] = 'done';
  } catch (err) {
    stepStatus[i] = 'failed';
    logLine('err', `步骤 ${i + 1} 执行异常：${err.message}`);
  } finally {
    stepRunning = false;
    scriptIndex += 1;
    renderScriptSteps();
  }
}

async function toggleAuto() {
  if (autoOn) { autoOn = false; return; }
  autoOn = true;
  $('#scriptAuto').textContent = '⏸ 暂停自动连播（跑完当前步）';
  while (autoOn && scriptIndex < SCRIPT_STEPS.length) {
    await executeNextStep();
    if (stepStatus[scriptIndex - 1] === 'failed') { autoOn = false; break; }
    await sleep(2800); // 留出听辨每个音高变化的时间
  }
  autoOn = false;
  $('#scriptAuto').textContent = '自动连播';
}

async function resetScript() {
  autoOn = false;
  $('#scriptAuto').textContent = '自动连播';
  scriptIndex = 0;
  stepStatus = SCRIPT_STEPS.map(() => 'pending');
  scriptMsgNo = 0;
  $('#scriptLog').innerHTML = '';
  lab.visible = false;
  $('#conflictLab').classList.add('hidden');
  renderScriptSteps();
  try {
    state = await postJSON('/api/reset', { operator: '重置剧本' });
    draft.baseRevision = null; draft.edits = {}; hideAlerts();
    monitored.clear(); monitored.add('ja');
    graphFocus = 'ja';
    renderAll();
    logLine('info', '剧本与服务端环境已重置。点击「执行下一步」或「自动连播」开始完整演示。');
  } catch (err) {
    logLine('err', `重置失败：${err.message}`);
  }
}

/* ---------- 冲突实验室 ---------- */

function renderConflictLab() {
  const box = $('#conflictLab');
  if (!lab.visible) { box.classList.add('hidden'); return; }
  box.classList.remove('hidden');
  const opts = (selected) => [
    `<option value="${FLOOR}">会场原声 196.0Hz</option>`,
    ...state.seats.map((s) => `<option value="${s.id}"${s.id === selected ? ' selected' : ''}>${s.code} ${s.lang} ${s.freq.toFixed(1)}Hz</option>`),
  ].join('');
  const col = (op, key) => `
    <div class="conflict-op ${op.preserved ? 'draft-preserved' : ''}" data-op="${key}">
      <h4>${escapeHtml(op.name)} <span class="base">base r${op.base ?? '–'}</span></h4>
      <label>修改席位 <b>DE · 4号德语席</b>（523.25Hz 本席频道）
        <select class="lab-source" data-op="${key}" aria-label="${op.name}的草稿来源">${opts(op.source)}</select>
      </label>
      <div class="verdict ${op.verdict.includes('已接受') || op.verdict.includes('合并重提已接受') ? 'win' : op.verdict.includes('拒绝') ? 'lose' : ''}">
        ${escapeHtml(op.verdict || '草稿待提交…')}
      </div>
      <div class="draft-kept">📌 草稿选择已保留：DE → ${sourceLabel(op.source)}</div>
    </div>`;
  box.innerHTML = `<div class="conflict-lab-head">🧪 双译员同改同一席位 · 受控消息顺序（真实 HTTP 请求，顺序即剧本步骤）</div>
    <div class="conflict-cols">${col(lab.a, 'a')}${col(lab.b, 'b')}</div>`;
}

/* ============================ 事件绑定与启动 ============================ */

function bindEvents() {
  $('#operatorName').value = operator;
  $('#operatorName').addEventListener('input', (e) => {
    operator = e.target.value;
    localStorage.setItem('ric_operator', operator);
  });
  $('#audioEnable').addEventListener('click', () => ensureAudio().catch((err) => toast(err.message, 'err')));
  $('#volume').addEventListener('input', (e) => audio.setVolume(Number(e.target.value)));
  $('#resetBtn').addEventListener('click', topReset);
  $('#hostToggle').addEventListener('click', () => setHost(!state?.host?.active));
  $('#hostEndBtn').addEventListener('click', () => setHost(false));
  $('#validateBtn').addEventListener('click', validateDraft);
  $('#submitBtn').addEventListener('click', submitDraft);
  $('#discardBtn').addEventListener('click', clearDraft);
  $('#rebaseBtn').addEventListener('click', rebaseConflict);
  $('#conflictDiscardBtn').addEventListener('click', () => { hideConflictBox(); clearDraft(); });
  $('#scriptNext').addEventListener('click', executeNextStep);
  $('#scriptAuto').addEventListener('click', toggleAuto);
  $('#scriptReset').addEventListener('click', resetScript);
  $('#refreshEventsBtn').addEventListener('click', refresh);
  $('#graphFocus').addEventListener('change', (e) => {
    graphFocus = e.target.value;
    renderGraph();
    renderPathDetail();
  });
  $('#monitorChips').addEventListener('click', (e) => {
    const btn = e.target.closest('button[data-stop-mon]');
    if (!btn) return;
    const id = btn.dataset.stopMon;
    monitored.delete(id);
    audio.sync(monitored, state.resolved, channelSpecForAudible);
    updateSeatCards();
    renderMonitorChips();
  });
  $('#channelLegend').addEventListener('click', (e) => {
    const btn = e.target.closest('button[data-preview-ch]');
    if (!btn) return;
    const id = btn.dataset.previewCh;
    const ch = channelSpecForAudible(id);
    if (ch) ensureAudio().then(() => audio.preview(ch)).catch((err) => toast(err.message, 'err'));
  });
  $('#graphSvg').addEventListener('click', (e) => {
    const g = e.target.closest('[data-focus-node]');
    if (!g) return;
    graphFocus = g.dataset.focusNode;
    $('#graphFocus').value = graphFocus;
    renderGraph();
    renderPathDetail();
  });
  $('#conflictLab').addEventListener('change', (e) => {
    const sel = e.target.closest('.lab-source');
    if (!sel) return;
    const key = sel.dataset.op;
    lab[key].source = sel.value;
    renderConflictLab();
  });
  // 草稿变更行的“撤销”按钮（事件委托，容器在静态 HTML 中）。
  $('#draftChanges').addEventListener('click', (e) => {
    const btn = e.target.closest('button[data-remove-edit]');
    if (!btn) return;
    delete draft.edits[btn.dataset.removeEdit];
    if (Object.keys(draft.edits).length === 0) draft.baseRevision = null;
    renderDraftPanel();
    updateSeatCards();
  });
}

async function init() {
  buildScriptSteps();
  renderScriptSteps();
  bindEvents();
  logLine('info', '控制台已加载：点击「执行下一步」开始 15 步完整演示，或直接操作席位卡片。');
  await refresh();
  setInterval(refresh, 1000);
}

init();

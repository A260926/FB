/**
 * 双开关扫描输入 —— 浏览器客户端（原生 ESM，无构建、无依赖）。
 *
 * 架构约定：
 *   - 状态机只有一份，在服务端 src/core.mjs（本文件也通过 /core.mjs 导入 getView 做视图投影）；
 *   - 鼠标指针与键盘都只调用 sendEvent(event) 这一个事件入口，
 *     事件经 POST /api/events 交给同一个 dispatch；
 *   - 所有请求按调用顺序串行发送（同一会话事件顺序 = 输入顺序）；
 *   - 页面逻辑时钟锚定服务端返回的 state.clock，再用 performance.now() 外推，
 *     刷新后 GET /api/state 恢复同一组位置与历史，并从同一逻辑时钟继续。
 */

import { getView } from '/core.mjs';

const SID_KEY = 'two-switch-scanner-session-id';
const LOG_LIMIT = 80;

const $ = (id) => document.getElementById(id);

const els = {
  sessionMeta: $('session-meta'),
  breadcrumb: $('breadcrumb'),
  statusDot: $('status-dot'),
  statusText: $('status-text'),
  progressBar: $('progress-bar'),
  itemList: $('item-list'),
  waitingBanner: $('waiting-banner'),
  outputText: $('output-text'),
  undoBtn: $('undo-btn'),
  historyList: $('history-list'),
  selectBtn: $('switch-select'),
  backBtn: $('switch-back'),
  selectState: $('select-state'),
  backState: $('back-state'),
  debounceNote: $('debounce-note'),
  latestReason: $('latest-reason'),
  reasonLog: $('reason-log'),
  enableList: $('enable-list'),
  resetBtn: $('reset-btn'),
  clockNote: $('clock-note'),
};

let sessionId = localStorage.getItem(SID_KEY) || null;
let state = null;
let view = null;
let reasonEntries = [];
let tickTimer = null;

// 客户端逻辑时钟：logical 对应 perf 时刻 performance.now()
const clock = {
  logical: 0,
  perf: performance.now(),
  now() {
    return this.logical + (performance.now() - this.perf);
  },
  sync(value) {
    this.logical = value;
    this.perf = performance.now();
  },
};

function stamp() {
  // 永远不小于已确认的服务端时钟，避免因时钟外推抖动产生过期事件
  const floor = state ? state.clock : 0;
  return Math.max(floor, Math.round(clock.now()));
}

/* ------------------------------------------------------------------ */
/* 网络与唯一事件入口                                                  */
/* ------------------------------------------------------------------ */

async function api(path, options = {}) {
  const headers = { ...(options.headers || {}) };
  if (options.body) headers['Content-Type'] = 'application/json';
  if (sessionId) headers['X-Session-Id'] = sessionId;
  const res = await fetch(path, { ...options, headers });
  let data = null;
  try {
    data = await res.json();
  } catch {
    /* 非 JSON 响应 */
  }
  if (!res.ok) {
    const message = data?.error?.message || `HTTP ${res.status}`;
    const err = new Error(message);
    err.data = data;
    err.status = res.status;
    throw err;
  }
  return data;
}

// 串行队列：保证事件按本页面的发出顺序到达服务端
let chain = Promise.resolve();

/** 所有输入（鼠标开关、键盘开关、撤销、enable、自动 tick）的唯一入口。 */
function sendEvent(event) {
  const fullEvent = { at: stamp(), ...event };
  const run = chain.then(() => postEvent(fullEvent));
  chain = run.catch((err) => {
    recordClientError(fullEvent, err);
  });
  return run;
}

async function postEvent(event) {
  const data = await api('/api/events', {
    method: 'POST',
    body: JSON.stringify({ event }),
  });
  sessionId = data.sessionId;
  localStorage.setItem(SID_KEY, sessionId);
  state = data.state;
  clock.sync(state.clock);
  view = getView(state, clock.now());

  for (const announcement of data.announcements ?? []) {
    pushReason({
      at: announcement.at ?? state.clock,
      code: announcement.code ?? 'info',
      message: announcement.message ?? JSON.stringify(announcement),
    });
  }
  if ((data.committed ?? []).length > 0) flashOutput();
  render();
  return data;
}

function recordClientError(event, err) {
  pushReason({
    at: event.at ?? stamp(),
    code: 'error',
    message: `事件 ${event.type}${event.switch ? `/${event.switch}` : ''}@${event.at} 被拒绝且会话未改变：${err.message}`,
  });
  renderLatestReason();
}

/* ------------------------------------------------------------------ */
/* 启动 / 会话恢复                                                     */
/* ------------------------------------------------------------------ */

async function boot() {
  try {
    const data = await api('/api/state');
    sessionId = data.sessionId;
    localStorage.setItem(SID_KEY, sessionId);
    state = data.state;
    clock.sync(state.clock);
    view = getView(state, clock.now());
    render();

    pushReason({
      at: state.clock,
      code: 'session-restored',
      message: `会话已恢复（${shortSid()}）：当前位于「${view.currentGroupLabel}」，正在扫描「${view.cursor?.label ?? '无可用项'}」，历史 ${state.history.length} 条，逻辑时钟 ${state.clock}ms。`,
    });

    // 刷新可能发生在开关按住期间：补发 release 清理 held（不改变位置与历史）
    if (state.held.select || state.held.back) {
      for (const sw of ['select', 'back']) {
        if (state.held[sw]) {
          try { await sendEvent({ type: 'release', switch: sw }); } catch { /* 错误已记录 */ }
        }
      }
    }

    startTicker();
    requestAnimationFrame(progressLoop);
    bindInputs();
  } catch (err) {
    els.statusText.textContent = `无法连接 Node 服务：${err.message}。请在仓库目录运行 node server.mjs 后刷新本页。`;
    els.statusDot.classList.add('paused');
  }
}

function shortSid() {
  return sessionId ? sessionId.slice(0, 8) : '—';
}

function startTicker() {
  if (tickTimer) clearInterval(tickTimer);
  const ms = state?.scanMs > 0 ? state.scanMs : 400;
  tickTimer = setInterval(() => {
    sendEvent({ type: 'tick' }).catch(() => {});
  }, ms);
}

/* ------------------------------------------------------------------ */
/* 渲染                                                                */
/* ------------------------------------------------------------------ */

function h(tag, className, text) {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text !== undefined && text !== null) node.textContent = text;
  return node;
}

function render() {
  if (!state) return;
  view = getView(state, clock.now());
  renderMeta();
  renderBreadcrumb();
  renderStatus();
  renderItems();
  renderOutput();
  renderHistory();
  renderSwitches();
  renderEnablePanel();
}

function renderMeta() {
  els.sessionMeta.textContent =
    `会话 ${shortSid()} · 逻辑时钟 ${state.clock}ms · scan ${state.scanMs}ms · debounce ${state.debounceMs}ms`;
  els.clockNote.textContent = `clock=${state.clock}ms · 本次页面逻辑时间 ${Math.round(clock.now())}ms`;
  els.debounceNote.textContent = String(state.debounceMs);
}

function renderBreadcrumb() {
  els.breadcrumb.replaceChildren();
  const rootCrumb = h('span', 'crumb' + (view.path.length === 0 ? ' current' : ''), '根层级');
  els.breadcrumb.appendChild(rootCrumb);
  view.path.forEach((crumb, i) => {
    els.breadcrumb.appendChild(h('span', 'sep', '›'));
    const cls = 'crumb' + (i === view.path.length - 1 ? ' current' : '');
    els.breadcrumb.appendChild(h('span', cls, crumb.label));
  });
}

function renderStatus() {
  if (view.waiting || !view.cursor) {
    els.statusDot.className = 'status-dot paused';
    els.statusText.textContent = `「${view.currentGroupLabel}」整组无可用项：等待 enabled 恢复，扫描已停止`;
    els.waitingBanner.hidden = false;
    return;
  }
  els.waitingBanner.hidden = true;
  els.statusDot.className = 'status-dot';
  const kindText = view.cursor.kind === 'group' ? '分组（选择后进入子层级）' : '短语叶子（选择后提交）';
  els.statusText.textContent = `正在扫描：${view.cursor.label} · ${kindText} · id=${view.cursor.id}`;
}

function renderItems() {
  els.itemList.replaceChildren();
  for (const item of view.items) {
    const cardClass = [
      'item-card',
      item.highlighted ? 'highlight' : '',
      !item.effectiveEnabled ? 'disabled' : '',
      item.kind === 'group' && !item.available ? 'unavailable-group' : '',
    ].filter(Boolean).join(' ');
    const card = h('div', cardClass);
    card.appendChild(h('div', 'item-label', item.label));
    const meta = h('div', 'item-meta');
    meta.appendChild(h('span', `badge ${item.kind === 'group' ? 'group' : 'leaf'}`, item.kind === 'group' ? '分组' : '短语'));
    if (!item.effectiveEnabled) {
      meta.appendChild(h('span', 'badge off', '已禁用'));
    } else if (item.kind === 'group' && !item.available) {
      meta.appendChild(h('span', 'badge off', '无可用后代'));
    }
    meta.appendChild(h('span', '', `id: ${item.id}`));
    card.appendChild(meta);
    const li = h('li');
    li.appendChild(card);
    els.itemList.appendChild(li);
  }
}

function renderOutput() {
  if (view.output) {
    els.outputText.textContent = view.output;
    els.outputText.classList.remove('placeholder');
  } else {
    els.outputText.textContent = '（暂无已提交短语）';
    els.outputText.classList.add('placeholder');
  }
  els.undoBtn.disabled = !view.canUndo;
  els.undoBtn.textContent = view.canUndo
    ? `↶ 撤销最近一次（U）· 共 ${view.history.length} 条`
    : '↶ 撤销最近一次（U）';
}

function renderHistory() {
  els.historyList.replaceChildren();
  if (view.history.length === 0) {
    els.historyList.appendChild(h('li', 'empty-hint', '还没有提交。进入分组并选择叶子后，短语会出现在这里。'));
    return;
  }
  for (const entry of view.history) {
    const li = h('li', 'history-entry');
    li.appendChild(h('span', 'h-seq', `#${entry.seq}`));
    li.appendChild(h('span', 'h-text', entry.text));
    li.appendChild(h('span', 'h-id', `${entry.id} @${entry.at}ms`));
    els.historyList.appendChild(li);
  }
  els.historyList.scrollTop = els.historyList.scrollHeight;
}

function renderSwitches() {
  setSwitchVisual(els.selectBtn, els.selectState, view.held.select);
  setSwitchVisual(els.backBtn, els.backState, view.held.back);
}

function setSwitchVisual(btn, stateLabel, held) {
  btn.classList.toggle('is-held', held);
  btn.setAttribute('aria-pressed', held ? 'true' : 'false');
  stateLabel.textContent = held ? '按住中（不连发）' : '未按住';
}

function renderEnablePanel() {
  els.enableList.replaceChildren();
  for (const id of view.nodeOrder) {
    const node = view.nodes[id];
    const row = h('li', 'enable-row');
    row.style.paddingLeft = `${8 + node.depth * 18}px`;
    const labelWrap = h('div');
    labelWrap.appendChild(h('div', 'e-label', `${node.label}（${node.kind === 'group' ? '分组' : '叶子'}）`));
    labelWrap.appendChild(h('div', 'e-id', id));
    row.appendChild(labelWrap);

    const stateTag = h('span', `e-state ${node.ownEnabled ? 'on' : 'off'}`, node.ownEnabled ? '启用中' : '已禁用');
    row.appendChild(stateTag);

    const btn = h('button', 'btn', node.ownEnabled ? '禁用' : '启用');
    btn.type = 'button';
    btn.addEventListener('click', () => {
      sendEvent({ type: 'enable', id, enabled: !node.ownEnabled }).catch(() => {});
    });
    row.appendChild(btn);
    els.enableList.appendChild(row);
  }
}

function flashOutput() {
  els.outputText.classList.add('flash');
  setTimeout(() => els.outputText.classList.remove('flash'), 700);
}

function progressLoop() {
  if (state) {
    const v = getView(state, clock.now());
    els.progressBar.style.width = `${(v.scanProgress * 100).toFixed(1)}%`;
  }
  requestAnimationFrame(progressLoop);
}

/* ------------------------------------------------------------------ */
/* 原因日志                                                            */
/* ------------------------------------------------------------------ */

function pushReason(entry) {
  reasonEntries.unshift(entry);
  if (reasonEntries.length > LOG_LIMIT) reasonEntries.length = LOG_LIMIT;
  renderReasonLog();
  renderLatestReason();
}

function renderLatestReason() {
  const latest = reasonEntries[0];
  if (!latest) {
    els.latestReason.textContent = '等待事件…';
    els.latestReason.className = 'latest-reason';
    return;
  }
  els.latestReason.textContent = `[${latest.at}ms] ${latest.message}`;
  els.latestReason.className = 'latest-reason' + (latest.code === 'error' ? ' error' : latest.code === 'commit' ? ' ok' : '');
}

function renderReasonLog() {
  els.reasonLog.replaceChildren();
  for (const entry of reasonEntries) {
    const li = h('li', `reason-entry code-${entry.code || 'info'}`);
    li.appendChild(h('span', 'r-time', `${entry.at}ms`));
    li.appendChild(h('span', 'r-code', entry.code || 'info'));
    li.appendChild(h('span', 'r-msg', entry.message));
    els.reasonLog.appendChild(li);
  }
}

/* ------------------------------------------------------------------ */
/* 输入绑定：鼠标与键盘汇入同一入口                                    */
/* ------------------------------------------------------------------ */

const mouseHeld = { select: false, back: false };

function emitSwitchPhase(phase, sw) {
  sendEvent({ type: phase, switch: sw }).catch(() => {});
}

function switchPointerPress(sw) {
  if (mouseHeld[sw]) return;
  mouseHeld[sw] = true;
  emitSwitchPhase('press', sw);
}

function switchPointerRelease(sw) {
  if (!mouseHeld[sw]) return;
  mouseHeld[sw] = false;
  emitSwitchPhase('release', sw);
}

function bindSwitchPointer(btn, sw) {
  btn.addEventListener('pointerdown', (e) => {
    e.preventDefault();
    try { btn.setPointerCapture(e.pointerId); } catch { /* 某些环境不支持 */ }
    switchPointerPress(sw);
  });
  btn.addEventListener('pointerup', () => switchPointerRelease(sw));
  btn.addEventListener('pointercancel', () => switchPointerRelease(sw));
  btn.addEventListener('lostpointercapture', () => switchPointerRelease(sw));
  btn.addEventListener('contextmenu', (e) => e.preventDefault());
}

function bindInputs() {
  bindSwitchPointer(els.selectBtn, 'select');
  bindSwitchPointer(els.backBtn, 'back');

  // 指针在按钮外松开时的兜底释放
  window.addEventListener('pointerup', () => {
    switchPointerRelease('select');
    switchPointerRelease('back');
  });

  const KEY_TO_SWITCH = new Map([
    ['Space', 'select'],
    ['Enter', 'select'],
    ['ArrowRight', 'select'],
    ['KeyJ', 'select'],
    ['ArrowLeft', 'back'],
    ['Escape', 'back'],
    ['KeyK', 'back'],
    ['KeyB', 'back'],
  ]);
  const activeKeys = new Map();

  document.addEventListener('keydown', (e) => {
    if ((e.ctrlKey || e.metaKey) && e.code === 'KeyZ') {
      e.preventDefault();
      sendEvent({ type: 'undo' }).catch(() => {});
      return;
    }
    if (e.code === 'KeyU' && !e.ctrlKey && !e.metaKey && !e.altKey) {
      e.preventDefault();
      sendEvent({ type: 'undo' }).catch(() => {});
      return;
    }
    const sw = KEY_TO_SWITCH.get(e.code);
    if (!sw) return;
    // 焦点在其他原生按钮（撤销/启用/重置）上时，Space/Enter 交给按钮原生 click，
    // 避免一次按键同时触发开关与按钮
    const target = e.target;
    if (target instanceof HTMLElement && target.tagName === 'BUTTON' && !target.hasAttribute('data-switch')) {
      return;
    }
    e.preventDefault();
    if (e.repeat) return; // 键盘自动重复不作为新边沿（核心也有 held 门控）
    let set = activeKeys.get(sw);
    if (!set) {
      set = new Set();
      activeKeys.set(sw, set);
    }
    if (set.size === 0) emitSwitchPhase('press', sw);
    set.add(e.code);
  });

  document.addEventListener('keyup', (e) => {
    const sw = KEY_TO_SWITCH.get(e.code);
    if (!sw) return;
    const set = activeKeys.get(sw);
    if (!set) return;
    set.delete(e.code);
    if (set.size === 0) {
      activeKeys.delete(sw);
      emitSwitchPhase('release', sw);
    }
  });

  els.undoBtn.addEventListener('click', () => {
    sendEvent({ type: 'undo' }).catch(() => {});
  });

  els.resetBtn.addEventListener('click', async () => {
    if (!window.confirm('重置会话？将清空当前组位置与全部提交历史（动态 enabled 也会回到 fixture 默认）。')) return;
    try {
      const data = await api('/api/session/reset', { method: 'POST' });
      sessionId = data.sessionId;
      localStorage.setItem(SID_KEY, sessionId);
      state = data.state;
      clock.sync(state.clock);
      reasonEntries = [];
      render();
      startTicker();
      pushReason({
        at: state.clock,
        code: 'session-reset',
        message: `会话已重置：回到根层级首个可用项「${view.cursor?.label ?? '无'}」，历史已清空。`,
      });
    } catch (err) {
      pushReason({ code: 'error', message: `重置失败：${err.message}` });
      renderLatestReason();
    }
  });

  // 关闭/刷新页面时尽量补发 release，避免服务端 held 残留
  window.addEventListener('pagehide', () => {
    if (!state) return;
    for (const sw of ['select', 'back']) {
      if (state.held[sw]) {
        const blob = new Blob(
          [JSON.stringify({ event: { type: 'release', switch: sw, at: stamp() } })],
          { type: 'application/json' },
        );
        try {
          navigator.sendBeacon(`/api/events?sid=${encodeURIComponent(sessionId ?? '')}`, blob);
        } catch { /* 页面卸载中，忽略 */ }
      }
    }
  });
}

boot();

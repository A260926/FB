// 控制台主逻辑：调用 Go 状态服务、渲染状态卡/事件流，并为时间图记录历史。
'use strict';

const $ = (id) => document.getElementById(id);
const STATE_TEXT = {
  off: '关闭', ramping: '爬升中', observing: '观察中',
  ready: '就绪', failed: '失败', blocked: '阻塞',
};

const app = {
  snapshot: null,
  config: null,
  history: [],
  autoTimer: null,
  chart: null,
};

async function api(path, body) {
  const res = await fetch(path, {
    method: body ? 'POST' : 'GET',
    headers: body ? { 'Content-Type': 'application/json' } : undefined,
    body: body ? JSON.stringify(body) : undefined,
  });
  const data = await res.json().catch(() => ({}));
  if (!res.ok) throw new Error(data.error || `HTTP ${res.status}`);
  return data;
}

function recordHistory(snap, reset) {
  if (reset) app.history = [];
  const frame = { t: snap.atMs, rails: {} };
  for (const r of snap.rails) frame.rails[r.id] = { state: r.state, voltage: r.voltage };
  const last = app.history[app.history.length - 1];
  if (!last || last.t !== snap.atMs) app.history.push(frame);
  else app.history[app.history.length - 1] = frame;
  if (app.history.length > 400) app.history.splice(0, app.history.length - 400);
}

async function refresh(snap, { resetHistory = false } = {}) {
  app.snapshot = snap;
  recordHistory(snap, resetHistory);
  render();
}

function render() {
  const snap = app.snapshot;
  if (!snap) return;

  $('clockNow').textContent = `${snap.atMs} ms`;
  $('clockGen').textContent = snap.generation;

  // 依赖环横幅：给出具体环路
  const banner = $('cycleBanner');
  if (snap.cycle.hasCycle) {
    banner.textContent = '⚠ ' + snap.cycle.message;
    banner.classList.remove('hidden');
  } else {
    banner.classList.add('hidden');
  }

  renderRails(snap);
  renderEvents(snap);
  app.chart.render(snap, app.history);
  populateSelectors(snap);
}

function renderRails(snap) {
  const grid = $('railGrid');
  grid.innerHTML = '';
  for (const r of snap.rails) {
    const card = document.createElement('div');
    card.className = 'rail-card';
    card.style.borderLeftColor = (window.STATE_META_COLORS?.[r.state]) || '#6b7689';
    const dep = r.dependsOn.length ? '依赖：' + r.dependsOn.join('、') : '独立电源（无依赖）';
    const stablePct = Math.min(100, (r.stableForMs / r.stableWindowMs) * 100);
    card.innerHTML = `
      <h3><span>${r.name}</span><span class="badge ${r.state}">${STATE_TEXT[r.state] || r.state}</span></h3>
      <div class="rail-meta">${dep} · 第 ${r.attempt} 次尝试 · 代次 ${r.generation}</div>
      <div class="metric"><span class="k">合成电压</span><span>${r.voltage.toFixed(3)} V / 目标 ${r.targetVoltage.toFixed(2)} V</span></div>
      <div class="metric"><span class="k">合格区间</span><span>[${r.goodLow.toFixed(3)}, ${r.goodHigh.toFixed(3)}] V</span></div>
      ${r.state === 'ramping' ? `
        <div class="metric"><span class="k">爬升进度</span><span>${(r.progress * 100).toFixed(0)}%</span></div>
        <div class="bar ramp"><i style="width:${(r.progress * 100).toFixed(1)}%"></i></div>` : ''}
      ${r.state === 'observing' || r.state === 'ready' ? `
        <div class="metric"><span class="k">连续合格</span><span>${r.stableForMs} / ${r.stableWindowMs} ms</span></div>
        <div class="bar stable"><i style="width:${stablePct.toFixed(1)}%"></i></div>` : ''}
      <div class="metric"><span class="k">失败动作</span><span>${r.faultAction === 'shutdown' ? '关断保持（shutdown）' : '重新爬升（retry）'}</span></div>
      ${r.blockReason ? `<div class="block-reason">⛔ ${r.blockReason}</div>` : ''}
    `;
    grid.appendChild(card);
  }
}

function renderEvents(snap) {
  const log = $('eventLog');
  const filter = $('railFilter').value;
  const events = snap.events.filter((ev) => !filter || ev.railId === filter || (!ev.railId && filter === ''));
  log.innerHTML = '';
  for (const ev of events) {
    const li = document.createElement('li');
    if (ev.generation !== snap.generation) li.classList.add('gen-old');
    const meta = EVENT_META[ev.kind] || { text: ev.kind, color: '#93a0b8' };
    const railName = ev.railId ? (snap.rails.find((r) => r.id === ev.railId)?.name || ev.railId) : '系统';
    li.innerHTML = `
      <span class="ev-time">${ev.atMs} ms</span>
      <span class="ev-rail">${railName}</span>
      <span class="ev-kind" style="color:${meta.color}">${meta.text}</span>
      <span class="ev-msg"><b>${ev.message}</b><span class="ev-reason">原因：${ev.reason}</span></span>`;
    log.appendChild(li);
  }
  if ($('autoScroll').checked) log.scrollTop = log.scrollHeight;
}

function populateSelectors(snap) {
  const glitchSel = $('glitchRail');
  const filterSel = $('railFilter');
  const sig = snap.rails.map((r) => r.id).join('|');
  if (glitchSel.dataset.sig === sig) return; // 配置未换轨，无需重建
  glitchSel.dataset.sig = sig;
  glitchSel.innerHTML = '';
  filterSel.innerHTML = '<option value="">全部电源轨</option>';
  for (const r of snap.rails) {
    glitchSel.add(new Option(r.name, r.id));
    filterSel.add(new Option(r.name, r.id));
  }
}

function showError(msg) {
  const b = $('errorBanner');
  b.textContent = '✗ ' + msg;
  b.classList.remove('hidden');
  clearTimeout(showError._t);
  showError._t = setTimeout(() => b.classList.add('hidden'), 6000);
}

async function loadScenario(name) {
  const scenarios = await api('/api/scenarios');
  const cfg = scenarios[name];
  const snap = await api('/api/config', cfg);
  app.config = cfg;
  stopAuto();
  await refresh(snap, { resetHistory: true });
}

function stopAuto() {
  if (app.autoTimer) { clearInterval(app.autoTimer); app.autoTimer = null; $('btnAuto').textContent = '自动推进：关'; }
}

async function advance(ms) {
  try {
    const snap = await api('/api/advance', { ms });
    await refresh(snap);
    if (app.autoTimer && snap.rails.every((r) => ['ready', 'blocked', 'failed'].includes(r.state))) {
      stopAuto();
    }
  } catch (err) { showError(err.message); stopAuto(); }
}

async function boot() {
  app.chart = new TimelineChart($('timeline'), $('chartTooltip'));
  window.STATE_META_COLORS = Object.fromEntries(Object.entries(STATE_META).map(([k, v]) => [k, v.color]));

  $('btnStart').addEventListener('click', async () => {
    try { stopAuto(); const snap = await api('/api/start', {}); await refresh(snap, { resetHistory: true }); }
    catch (err) { showError(err.message); }
  });
  document.querySelectorAll('[data-step]').forEach((btn) =>
    btn.addEventListener('click', () => advance(Number(btn.dataset.step))));
  $('btnCustom').addEventListener('click', () => advance(Number($('customStep').value) || 0));
  $('btnAuto').addEventListener('click', () => {
    if (app.autoTimer) { stopAuto(); return; }
    $('btnAuto').textContent = '自动推进：开';
    app.autoTimer = setInterval(() => advance(50), 700);
  });

  $('btnGlitch').addEventListener('click', async () => {
    try {
      const snap = await api('/api/glitch', {
        railId: $('glitchRail').value,
        durationMs: Number($('glitchDuration').value),
        voltage: Number($('glitchVoltage').value),
      });
      await refresh(snap);
    } catch (err) { showError(err.message); }
  });

  document.querySelectorAll('[data-scenario]').forEach((btn) =>
    btn.addEventListener('click', () => loadScenario(btn.dataset.scenario).catch((e) => showError(e.message))));

  $('btnEditConfig').addEventListener('click', async () => {
    const cfg = await api('/api/config');
    $('configText').value = JSON.stringify(cfg.config, null, 2);
    $('configDialog').showModal();
  });
  $('btnApplyConfig').addEventListener('click', async (e) => {
    e.preventDefault();
    try {
      const cfg = JSON.parse($('configText').value);
      const snap = await api('/api/config', cfg);
      app.config = cfg;
      stopAuto();
      await refresh(snap, { resetHistory: true });
      $('configDialog').close();
    } catch (err) { showError(err.message); }
  });
  $('railFilter').addEventListener('change', () => renderEvents(app.snapshot));

  try {
    const snap = await api('/api/state');
    await refresh(snap, { resetHistory: true });
  } catch (err) { showError(err.message); }
}

boot();

/* 电梯群控课程演示 —— 原生 JavaScript，无构建、无依赖。
 * 所有状态来自 Go 服务端的确定性引擎；本文件负责渲染、交互与回放播放。
 * 回放中的检查断言在浏览器端有一份与 internal/elevator/replay.go 相同的求值实现。
 */
'use strict';

const ROW_H = parseInt(getComputedStyle(document.documentElement).getPropertyValue('--row-h')) || 52;

const DIR_LABEL = { up: '上行', down: '下行' };
const MODE_LABEL = { parked: '待机', moving: '逐层移动', stopped: '到站待开门', open: '门开服务中' };
const STATUS_LABEL = {
  waiting: '等待登乘', boarded: '已登乘', served: '已送达', cancelled: '已取消', rescued: '救援结束'
};
const PAX_STATUS_LABEL = {
  onboard: '在轿内', alighted: '已下客', rescue_pending: '待救援', rescued: '已疏散'
};
const RESCUE_STAGE_LABEL = {
  pending: '待启动救援', responding: '救援响应中', opening: '应急开门', evacuating: '疏散乘客', done: '救援完成'
};
const LOG_KIND_LABEL = {
  system: '系统', dispatch: '调度', commit: '承诺', move: '移动', door: '门',
  serve: '服务', cancel: '取消', fault: '故障', rescue: '救援', warn: '警告', wait: '选层', idle: '待机'
};

const SCENARIOS = {
  reverse_same_floor: '/replays/reverse_same_floor.json',
  near_stop_cancel: '/replays/near_stop_cancel.json',
  loaded_fault: '/replays/loaded_fault.json'
};

let state = null;
let liveTimer = null;
let liveAuto = false;
let player = null;       // 当前回放播放器
let playToken = 0;

const $ = (sel) => document.querySelector(sel);

function escapeHtml(s) {
  return String(s ?? '').replace(/[&<>"']/g, (c) => ({
    '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;'
  }[c]));
}

function toast(msg, info = false) {
  const el = $('#toast');
  el.textContent = msg;
  el.className = 'toast' + (info ? ' info' : '');
  el.hidden = false;
  clearTimeout(toast._t);
  toast._t = setTimeout(() => { el.hidden = true; }, 3600);
}

/* ---------------- API ---------------- */

async function sendAction(action) {
  const res = await fetch('/api/action', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(action)
  });
  const data = await res.json().catch(() => ({}));
  if (!res.ok) throw new Error(data.error || `HTTP ${res.status}`);
  state = data.state;
  renderAll();
  return data;
}

async function manualAction(action) {
  pauseReplay(); // 学生手动操作即接管，暂停脚本播放
  try {
    await sendAction(action);
  } catch (e) {
    toast(e.message);
  }
}

/* ---------------- 楼宇骨架（只建一次） ---------------- */

function buildBuilding(floors) {
  const rows = [];
  for (let f = floors; f >= 1; f--) {
    rows.push(`
      <div class="floor-row" data-floor="${f}">
        <div class="floor-tag">${f}F</div>
        <div class="hall-ctl">
          <button class="hall-btn up" data-act="hall" data-floor="${f}" data-dir="up" title="${f}层上行厅呼" aria-label="${f}层上行呼梯">▲</button>
          <button class="hall-btn down" data-act="hall" data-floor="${f}" data-dir="down" title="${f}层下行厅呼" aria-label="${f}层下行呼梯">▼</button>
          <div class="hall-chips" data-chips="${f}"></div>
        </div>
        <div></div><div></div>
      </div>`);
  }
  $('#building').innerHTML = `
    <div class="floor-rows">${rows.join('')}</div>
    <div class="shaft-overlay">
      ${['A', 'B'].map((id) => `
        <div class="shaft" data-shaft="${id}">
          <div class="car-marker ${id}" id="marker-${id}"></div>
          <div class="stop-dots" id="dots-${id}"></div>
        </div>`).join('')}
    </div>`;

  const sel = $('#callFloor');
  sel.innerHTML = Array.from({ length: floors }, (_, i) => {
    const f = i + 1;
    return `<option value="${f}">${f} 层</option>`;
  }).join('');
}

/* ---------------- 渲染 ---------------- */

function renderAll() {
  if (!state) return;
  renderBuildingState();
  renderCarCards();
  renderRequestTable();
  renderLog();
  renderChecks();
  updateControlButtons();
}

function carById(id) { return state.cars.find((c) => c.id === id); }
function requestsAtFloor(f) { return state.requests.filter((r) => r.floor === f && r.status === 'waiting'); }

function renderBuildingState() {
  const floors = state.floors;
  for (const c of state.cars) {
    const marker = $(`#marker-${c.id}`);
    if (!marker) continue;
    marker.style.bottom = ((c.floor - 1) * ROW_H + 4) + 'px';
    marker.classList.toggle('door-open', c.door === 'open');
    marker.classList.toggle('faulted', c.faulted);
    const dirArrow = c.dir === 'up' ? '▲' : c.dir === 'down' ? '▼' : '—';
    marker.innerHTML = `
      <span class="car-id">${c.id} 轿厢</span>
      <span class="car-pos">${c.floor}F ${dirArrow} ${c.faulted ? '故障' : ''}</span>
      <div class="car-doors"><span class="door-l"></span><span class="door-r"></span></div>
      ${c.door === 'open' ? '<span class="door-badge">门开</span>' : ''}`;

    const dots = $(`#dots-${c.id}`);
    dots.innerHTML = c.committed.map((s) => `
      <span class="stop-dot ${c.id}" title="${c.id} 承诺停站 ${s.floor}层${DIR_LABEL[s.dir] || ''}${s.locked ? '（临近锁定）' : ''}${s.retained ? '（取消保留）' : ''}"
        style="bottom:${(s.floor - 1) * ROW_H + ROW_H / 2 - 4}px"></span>`).join('');
  }
  for (let f = 1; f <= floors; f++) {
    const box = $(`[data-chips="${f}"]`);
    if (!box) continue;
    box.innerHTML = requestsAtFloor(f).map((r) => `
      <span class="hall-chip ${r.dir} owner-${r.owner_car || 'none'}">
        ${r.id} ${r.dir === 'up' ? '↑' : '↓'}${r.owner_car ? '→' + r.owner_car : '未分配'}
        <button class="cancel-x" data-act="cancel" data-id="${r.id}" title="撤销该厅呼（仅未登乘等待者）" aria-label="撤销 ${r.id}">×</button>
      </span>`).join('');
  }
}

function stopChips(c, prefix) {
  if (!c.committed || c.committed.length === 0) {
    return '<span class="muted">当前腿无承诺停站</span>';
  }
  return c.committed.map((s) => {
    const src = (s.sources || []).map((x) => `${x.kind === 'hall' ? '厅' : '轿'}:${x.ref}`).join('，');
    const cls = prefix === 'A' ? 'stop-A' : 'stop-B';
    const lock = s.locked ? '🔒' : '';
    const retained = s.retained ? '（取消保留）' : '';
    return `<span class="chip ${cls}" title="${escapeHtml(src)}">${s.floor}F ${DIR_LABEL[s.dir] || ''} ${lock}${retained}</span>`;
  }).join('');
}

function renderCarCards() {
  $('#carCards').innerHTML = state.cars.map((c) => {
    const paxs = state.passengers.filter((p) => p.car_id === c.id);
    const pending = paxs.filter((p) => p.status === 'onboard' && p.destination === 0);
    const lit = new Set(paxs.filter((p) => p.destination > 0 && (p.status === 'onboard' || p.status === 'rescue_pending')).map((p) => p.destination));
    const keypadDisabled = c.faulted || pending.length === 0;
    const litClass = c.faulted ? 'lit-rescue' : c.id === 'A' ? 'lit-A' : 'lit-B';

    const keys = Array.from({ length: state.floors }, (_, i) => {
      const f = i + 1;
      const isLit = lit.has(f);
      return `<button class="key-floor ${isLit ? litClass : ''}" data-act="dest" data-car="${c.id}" data-floor="${f}"
        ${keypadDisabled ? 'disabled' : ''} title="选择目的层 ${f}">${f}</button>`;
    }).join('');

    const paxLine = paxs.length === 0
      ? '<span class="muted">无乘客</span>'
      : paxs.map((p) => {
        let cls = 'chip pax';
        let text = `${p.id} ${p.from_floor}F→${p.destination > 0 ? p.destination + 'F' : '?'}`;
        if (p.status === 'onboard' && p.destination === 0) { cls = 'chip wait-pick'; text += ' · 待选层'; }
        else if (p.status === 'alighted') { cls = 'chip'; text += ' · 已下客'; }
        else if (p.status === 'rescue_pending') { cls = 'chip rescue-pending'; text += ' · 待救援'; }
        else if (p.status === 'rescued') { cls = 'chip rescued'; text += ' · 已疏散'; }
        return `<span class="${cls}">${escapeHtml(text)}</span>`;
      }).join('');

    let rescueBox = '';
    if (c.faulted && c.rescue) {
      if (c.rescue.stage === 'pending') {
        rescueBox = `<div class="rescue-box">🚨 轿厢 ${c.id} 故障：轿内乘客处于<b>待救援（rescue_pending）</b>状态，目的层保留，不会转移到另一台轿厢。
          <br><button class="btn tiny" data-act="rescue" data-car="${c.id}">启动独立救援流程</button></div>`;
      } else {
        rescueBox = `<div class="rescue-box">🚨 救援流程：<b>${RESCUE_STAGE_LABEL[c.rescue.stage] || c.rescue.stage}</b>
          （每按一次“下一步”推进一个救援逻辑步；救援与 ${c.id === 'A' ? 'B' : 'A'} 轿厢的群控服务互不转移乘客）</div>`;
      }
    }

    const frozen = c.frozen_committed && c.frozen_committed.length
      ? `<div class="plan-line"><span class="plan-label">故障前冻结承诺：</span>${c.frozen_committed.map((s) => `<span class="chip frozen">${s.floor}F ${DIR_LABEL[s.dir] || ''}</span>`).join('')}</div>`
      : '';

    return `
    <article class="car-card ${c.id} ${c.faulted ? 'faulted' : ''}">
      <div class="car-head">
        <span class="car-badge">${c.id}</span>
        <span class="car-status-line">
          ${c.floor}F · ${c.dir ? DIR_LABEL[c.dir] : '无方向'}
          <span class="tag mode-${c.mode}">${MODE_LABEL[c.mode] || c.mode}</span>
          <span class="tag ${c.door === 'open' ? 'door-open' : 'mode-parked'}">门${c.door === 'open' ? '开' : '关'}</span>
          ${c.faulted ? '<span class="tag fault">故障</span>' : ''}
        </span>
      </div>
      <div class="plan-line"><span class="plan-label">承诺停站：</span>${stopChips(c, c.id)}</div>
      ${frozen}
      <div class="plan-line"><span class="plan-label">轿内乘客：</span>${paxLine}</div>
      <div class="keypad" aria-label="轿厢 ${c.id} 选层盘">${keys}</div>
      <div class="keypad-hint">${pending.length > 0
        ? `有 ${pending.length} 名乘客等待选层：点击目标楼层（下一次“下一步”将执行关门前的登记）。`
        : '乘客登乘后，对应目的层按钮可点；已选目的层会点亮并进入承诺序列。'}</div>
      ${rescueBox}
    </article>`;
  }).join('');
}

function renderRequestTable() {
  const box = $('#requestTable');
  if (!state.requests.length) {
    box.innerHTML = `<table><tbody><tr class="empty-row"><td>还没有厅呼。在左侧楼层行点击 ↑ / ↓，或使用快捷呼梯。</td></tr></tbody></table>`;
    return;
  }
  const rows = state.requests.map((r) => {
    const owner = r.owner_car
      ? `<span class="owner-badge ${r.owner_car}">${r.owner_car}</span>`
      : '<span class="owner-badge none">—</span>';
    const cancel = r.status === 'waiting'
      ? `<button class="row-cancel" data-act="cancel" data-id="${r.id}">撤销</button>`
      : '<span class="muted">—</span>';
    const hist = (r.history || []).map((h) => `${h.car_id}:${h.action}`).join(' → ');
    return `<tr>
      <td><b>${escapeHtml(r.id)}</b></td>
      <td>${r.floor}F</td>
      <td>${r.dir === 'up' ? '▲ 上行' : '▼ 下行'}</td>
      <td>${owner}</td>
      <td><span class="status-pill status-${r.status}">${STATUS_LABEL[r.status] || r.status}</span></td>
      <td>${cancel}</td>
      <td class="muted" title="${escapeHtml(hist)}">${escapeHtml(hist || '—')}</td>
    </tr>`;
  }).join('');
  box.innerHTML = `<table>
    <thead><tr><th>厅呼</th><th>楼层</th><th>方向</th><th>归属</th><th>状态</th><th>取消</th><th>归属轨迹</th></tr></thead>
    <tbody>${rows}</tbody></table>`;
}

function renderLog() {
  const box = $('#log');
  const atBottom = box.scrollHeight - box.scrollTop - box.clientHeight < 40;
  box.innerHTML = state.log.map((l) => `
    <div class="log-line">
      <span class="log-seq">#${l.seq}-${l.idx}</span>
      <span class="log-kind kind-${l.kind}">${LOG_KIND_LABEL[l.kind] || l.kind}</span>
      ${l.car ? `<span class="log-car ${l.car}">${l.car}</span>` : '<span class="log-car"></span>'}
      <span class="log-text">${escapeHtml(l.text)}</span>
    </div>`).join('');
  if ($('#autoScroll').checked || atBottom) box.scrollTop = box.scrollHeight;
}

/* ---------------- 检查断言（与 Go EvaluateCheck 对齐） ---------------- */

function evalCheck(ch, s) {
  const findReq = (id) => s.requests.find((r) => r.id === id);
  const findPax = (id) => s.passengers.find((p) => p.id === id);
  const findCar = (id) => s.cars.find((c) => c.id === id);
  const eqArr = (a, b) => Array.isArray(a) && Array.isArray(b) && a.length === b.length && a.every((v, i) => v === b[i]);
  switch (ch.type) {
    case 'request_owner': {
      const r = findReq(ch.request);
      if (!r) return { pass: false, detail: `请求 ${ch.request} 不存在` };
      return { pass: r.owner_car === ch.owner, detail: `请求 ${ch.request} 归属=${r.owner_car || '—'}，期望 ${ch.owner || '—'}（状态=${r.status}）` };
    }
    case 'request_status': {
      const r = findReq(ch.request);
      if (!r) return { pass: false, detail: `请求 ${ch.request} 不存在` };
      return { pass: r.status === ch.status, detail: `请求 ${ch.request} 状态=${r.status}，期望 ${ch.status}` };
    }
    case 'passenger_status': {
      const p = findPax(ch.passenger);
      if (!p) return { pass: false, detail: `乘客 ${ch.passenger} 不存在` };
      return { pass: p.status === ch.status, detail: `乘客 ${ch.passenger} 状态=${p.status}，期望 ${ch.status}` };
    }
    case 'passenger_destination': {
      const p = findPax(ch.passenger);
      if (!p) return { pass: false, detail: `乘客 ${ch.passenger} 不存在` };
      const want = (ch.floors || [])[0];
      return { pass: p.destination === want, detail: `乘客 ${ch.passenger} 目的层=${p.destination}，期望 ${want}` };
    }
    case 'car_committed': {
      const c = findCar(ch.car);
      if (!c) return { pass: false, detail: `轿厢 ${ch.car} 不存在` };
      const got = (c.committed || []).map((x) => x.floor);
      return { pass: eqArr(got, ch.floors || []), detail: `轿厢 ${ch.car} 承诺停站=${JSON.stringify(got)}，期望 ${JSON.stringify(ch.floors)}` };
    }
    case 'car_committed_stops': {
      const c = findCar(ch.car);
      if (!c) return { pass: false, detail: `轿厢 ${ch.car} 不存在` };
      const want = ch.stops || [];
      const ok = (c.committed || []).length === want.length && want.every((w, i) =>
        c.committed[i].floor === w.floor && c.committed[i].dir === w.dir);
      const got = (c.committed || []).map((x) => `${x.floor}${x.dir}`).join(',');
      return { pass: ok, detail: `轿厢 ${ch.car} 承诺停站=[${got}]，期望 ${want.map((w) => `${w.floor}${w.dir}`).join(',')}` };
    }
    case 'car_mode': {
      const c = findCar(ch.car);
      return { pass: Boolean(c && c.mode === ch.mode), detail: `轿厢 ${ch.car} 模式=${c ? c.mode : '?'}，期望 ${ch.mode}` };
    }
    case 'car_floor': {
      const c = findCar(ch.car);
      return { pass: Boolean(c && c.floor === ch.floor), detail: `轿厢 ${ch.car} 楼层=${c ? c.floor : '?'}，期望 ${ch.floor}` };
    }
    case 'car_door': {
      const c = findCar(ch.car);
      return { pass: Boolean(c && c.door === ch.door), detail: `轿厢 ${ch.car} 门=${c ? c.door : '?'}，期望 ${ch.door}` };
    }
    case 'car_faulted': {
      const c = findCar(ch.car);
      const want = ch.faulted == null ? true : ch.faulted;
      return { pass: Boolean(c && c.faulted === want), detail: `轿厢 ${ch.car} faulted=${c ? c.faulted : '?'}，期望 ${want}` };
    }
    case 'car_rescue_stage': {
      const c = findCar(ch.car);
      const stage = c && c.rescue ? c.rescue.stage : null;
      return { pass: stage === ch.stage, detail: `轿厢 ${ch.car} 救援阶段=${stage}，期望 ${ch.stage}` };
    }
    case 'car_frozen_committed': {
      const c = findCar(ch.car);
      const got = (c && c.frozen_committed || []).map((x) => x.floor);
      return { pass: eqArr(got, ch.floors || []), detail: `轿厢 ${ch.car} 冻结承诺=${JSON.stringify(got)}，期望 ${JSON.stringify(ch.floors)}` };
    }
    case 'log_contains': {
      const hit = (s.log || []).some((l) => l.text.includes(ch.text));
      return { pass: hit, detail: hit ? `解释日志包含“${ch.text}”` : `解释日志未找到“${ch.text}”` };
    }
    case 'all_requests_owned': {
      const bad = s.requests.filter((r) => r.status === 'waiting' && !r.owner_car);
      return { pass: bad.length === 0, detail: bad.length ? `无归属请求：${bad.map((r) => r.id).join(',')}` : '所有等待请求均有归属' };
    }
    default:
      return { pass: false, detail: `未知检查类型 ${ch.type}` };
  }
}

function renderChecks() {
  const box = $('#checkList');
  if (!player) return;
  const checkFrames = player.frames
    .map((f, i) => ({ f, i }))
    .filter(({ f }) => f.check);
  if (!checkFrames.length) {
    box.innerHTML = '<p class="muted">该回放不含内联断言；可观察逐步解释与调度视图。</p>';
    return;
  }
  box.innerHTML = checkFrames.map(({ f, i }) => {
    const res = player.results[i];
    const cls = !res ? 'pending' : res.pass ? 'pass' : 'fail';
    const mark = !res ? '○' : res.pass ? '✓' : '✗';
    const detail = res ? escapeHtml(res.detail) : '等待播放到该验证点…';
    return `<div class="check-item ${cls}">
      <span class="check-mark">${mark}</span>
      <div class="check-body">
        <div class="check-note">${escapeHtml(f.note || f.check.type)}</div>
        <div class="check-detail">${detail}</div>
      </div></div>`;
  }).join('');
}

/* ---------------- 回放播放器 ---------------- */

function normalizeFrames(doc) {
  if (Array.isArray(doc.frames) && doc.frames.length) return doc.frames;
  return (doc.actions || []).map((a) => ({ action: a }));
}

async function loadReplayDoc(doc, autoplay) {
  setLiveAuto(false);
  player = { doc, frames: normalizeFrames(doc), index: 0, results: {}, playing: false };
  playToken++;
  $('#replayStatus').textContent = `回放：${doc.title || doc.id || '本地回放'}（${player.frames.length} 帧）`;
  $('#replayControls').hidden = false;
  document.querySelectorAll('.btn.scenario').forEach((b) => {
    b.classList.toggle('active', Boolean(doc.id) && b.dataset.scenario === doc.id);
  });
  renderChecks();
  updateProgress();
  try {
    await sendAction({ type: 'reset' });
  } catch (e) { toast(e.message); }
  player.index = 0;
  renderChecks();
  updateProgress();
  if (autoplay) playReplay();
}

async function runOneFrame() {
  const p = player;
  if (!p || p.index >= p.frames.length) return;
  const frame = p.frames[p.index];
  if (frame.check) {
    const r = evalCheck(frame.check, state);
    p.results[p.index] = { pass: r.pass, detail: r.detail };
    p.index++;
    renderChecks();
    updateProgress();
    return;
  }
  try {
    await sendAction(frame.action);
  } catch (e) {
    p.playing = false;
    toast(`回放帧执行失败：${e.message}`);
    return;
  }
  p.results[p.index] = { pass: true, detail: '动作已执行' };
  p.index++;
  updateProgress();
}

function updateProgress() {
  if (!player) { $('#replayProgress').textContent = ''; return; }
  $('#replayProgress').textContent = `${player.index}/${player.frames.length} 帧`;
}

function updatePlayButtons() {
  const btn = $('#btnReplayPlay');
  if (btn) btn.textContent = player && player.playing ? '⏸ 暂停' : '▶ 播放';
  updateControlButtons();
}

function playReplay() {
  if (!player || player.index >= player.frames.length) {
    if (player && player.index >= player.frames.length) loadReplayDoc(player.doc, true);
    return;
  }
  player.playing = true;
  const token = ++playToken;
  updatePlayButtons();
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  (async () => {
    while (player && player.playing && token === playToken) {
      if (player.index >= player.frames.length) break;
      await runOneFrame();
      await wait(680);
    }
    if (token === playToken && player) {
      player.playing = false;
      updatePlayButtons();
      if (player.index >= player.frames.length) finishReplay();
    }
  })();
}

function pauseReplay() {
  if (player) player.playing = false;
  playToken++;
  updatePlayButtons();
}

function finishReplay() {
  const checkFrames = player.frames.map((f, i) => ({ f, i })).filter(({ f }) => f.check);
  const done = checkFrames.filter(({ i }) => player.results[i]).length;
  const failed = checkFrames.filter(({ i }) => player.results[i] && !player.results[i].pass).length;
  $('#replayStatus').textContent = `回放完成：${done}/${checkFrames.length} 个验证点通过${failed ? `，${failed} 个失败` : ''}；步序已完整重现。`;
  toast(failed ? `回放完成，${failed} 条断言未通过（见验证点）` : '回放完成，所有验证点通过，步序可重现。', !failed);
}

function exitReplay() {
  pauseReplay();
  player = null;
  $('#replayControls').hidden = true;
  $('#replayStatus').textContent = '自由练习：直接在楼层旁提交厅呼';
  document.querySelectorAll('.btn.scenario').forEach((b) => b.classList.remove('active'));
  $('#checkList').innerHTML = '<p class="muted">加载教学场景或回放后，这里显示逐条断言结果。</p>';
  updateProgress();
  updateControlButtons();
}

/* ---------------- 自动运行 ---------------- */

function setLiveAuto(on) {
  liveAuto = on;
  if (liveTimer) { clearInterval(liveTimer); liveTimer = null; }
  if (on) {
    liveTimer = setInterval(() => {
      if (player && player.playing) return; // 回放播放时不并行推步
      sendAction({ type: 'step' }).catch((e) => toast(e.message));
    }, 950);
  }
  updateControlButtons();
}

function updateControlButtons() {
  const autoBtn = $('#btnAuto');
  if (!autoBtn) return;
  if (player && player.index < player.frames.length) {
    autoBtn.textContent = player.playing ? '⏸ 暂停场景' : '▶ 播放场景';
  } else {
    autoBtn.textContent = liveAuto ? '⏸ 停止自动' : '▶ 自动运行';
  }
  autoBtn.classList.toggle('primary', liveAuto || (player && player.playing));
}

/* ---------------- 保存 / 加载回放 ---------------- */

async function saveReplay() {
  try {
    const data = await fetch('/api/script').then((r) => r.json());
    const doc = {
      format: 'elevator-replay/v1',
      id: 'session_' + Date.now(),
      title: '课堂会话回放',
      exported_at: new Date().toISOString(),
      floors: state ? state.floors : 8,
      actions: data.actions || []
    };
    const blob = new Blob([JSON.stringify(doc, null, 2)], { type: 'application/json' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = `elevator-replay-${new Date().toISOString().replace(/[:.]/g, '-')}.json`;
    document.body.appendChild(a);
    a.click();
    a.remove();
    URL.revokeObjectURL(url);
    toast(`已保存 ${doc.actions.length} 个命令帧；用“加载回放”可重现相同步序。`, true);
  } catch (e) {
    toast('保存回放失败：' + e.message);
  }
}

function loadReplayFile(file) {
  const reader = new FileReader();
  reader.onload = () => {
    try {
      const doc = JSON.parse(String(reader.result));
      if (!doc || (!Array.isArray(doc.frames) && !Array.isArray(doc.actions))) {
        throw new Error('文件缺少 frames 或 actions 字段');
      }
      if (!doc.format) doc.format = 'elevator-replay/v1';
      doc.id = doc.id || 'local-file';
      loadReplayDoc(doc, true);
    } catch (e) {
      toast('回放文件无法解析：' + e.message);
    }
  };
  reader.readAsText(file);
}

/* ---------------- 事件绑定 ---------------- */

document.addEventListener('click', (ev) => {
  const el = ev.target.closest('[data-act]');
  if (!el) return;
  const act = el.dataset.act;
  if (act === 'hall') {
    manualAction({ type: 'hall_call', floor: Number(el.dataset.floor), dir: el.dataset.dir });
  } else if (act === 'cancel') {
    manualAction({ type: 'cancel_hall', request_id: el.dataset.id });
  } else if (act === 'dest') {
    manualAction({ type: 'select_destination', car_id: el.dataset.car, floor: Number(el.dataset.floor) });
  } else if (act === 'rescue') {
    manualAction({ type: 'rescue_begin', car_id: el.dataset.car });
  }
});

$('#btnStep').addEventListener('click', async () => {
  if (player && player.index < player.frames.length) {
    pauseReplay();
    await runOneFrame();
  } else {
    await manualAction({ type: 'step' });
  }
});

$('#btnAuto').addEventListener('click', () => {
  if (player && player.index < player.frames.length) {
    if (player.playing) pauseReplay();
    else playReplay();
  } else {
    setLiveAuto(!liveAuto);
  }
});

$('#btnReset').addEventListener('click', async () => {
  exitReplay();
  setLiveAuto(false);
  try { await sendAction({ type: 'reset' }); toast('已重置为初始状态：A 在 1F、B 在 8F。', true); }
  catch (e) { toast(e.message); }
});

$('#btnSaveReplay').addEventListener('click', saveReplay);
$('#fileReplay').addEventListener('change', (ev) => {
  const file = ev.target.files && ev.target.files[0];
  if (file) loadReplayFile(file);
  ev.target.value = '';
});

$('#btnReplayPlay').addEventListener('click', () => {
  if (player && player.playing) pauseReplay();
  else playReplay();
});
$('#btnReplayStep').addEventListener('click', async () => {
  pauseReplay();
  await runOneFrame();
});
$('#btnReplayStop').addEventListener('click', exitReplay);

document.querySelectorAll('.btn.scenario').forEach((btn) => {
  btn.addEventListener('click', async () => {
    const id = btn.dataset.scenario;
    try {
      const res = await fetch(SCENARIOS[id]);
      if (!res.ok) throw new Error('HTTP ' + res.status);
      const doc = await res.json();
      await loadReplayDoc(doc, true);
    } catch (e) {
      toast('场景加载失败：' + e.message);
    }
  });
});

$('#callUp').addEventListener('click', () => {
  manualAction({ type: 'hall_call', floor: Number($('#callFloor').value), dir: 'up' });
});
$('#callDown').addEventListener('click', () => {
  manualAction({ type: 'hall_call', floor: Number($('#callFloor').value), dir: 'down' });
});
$('#btnClearView').addEventListener('click', () => { $('#log').innerHTML = ''; });

/* ---------------- 启动 ---------------- */

(async function init() {
  try {
    const res = await fetch('/api/state');
    state = await res.json();
    buildBuilding(state.floors || 8);
    renderAll();
  } catch (e) {
    toast('无法连接 Go 服务端：请先运行 `go run .`（' + e.message + '）');
  }
})();

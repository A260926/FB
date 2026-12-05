/* 舞台排练安全口令台 —— 原生 JavaScript，无框架、无构建、无外部依赖。 */
'use strict';

const $ = (sel, root = document) => root.querySelector(sel);
const $$ = (sel, root = document) => Array.from(root.querySelectorAll(sel));

const MSG_LABEL = {
  confirm: '搭档确认就绪',
  confirm_zone: '场务确认区域清空',
  cue: '舞监发出开始口令',
  complete: '动作完成',
  stop: '停演',
  resume: '恢复排练',
  replace_partner: '替换搭档',
  prop_handoff: '道具交接',
  reset: '重置排练',
  session_seeded: '会话建立',
};

const BLOCKER_CLASS = {
  locked: 'b-locked',
  prop_conflict: 'b-prop_conflict',
  need_partner_a: 'b-need_partner_a',
  need_partner_b: 'b-need_partner_b',
  need_zone: 'b-need_zone',
};

let state = null;
let lastVersion = null;
let currentView = 'sm';
const actorUI = { cardId: 'c1', role: 'a' };
const editorUI = { cardId: null, slot: null };
let resetArmed = false;
let resetTimer = null;

const replayUI = {
  scenarios: [],
  scripts: [], // 扁平脚本列表（附带 scenario 信息）
  scriptId: null,
  upTo: 0,
  steps: [],
  report: null,
  results: new Map(), // scriptId -> ScriptReport
  autoTimer: null,
};

/* ---------------- 工具 ---------------- */

function esc(v) {
  return String(v == null ? '' : v)
    .replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;').replace(/'/g, '&#39;');
}

function toast(message, kind = 'info') {
  const box = $('#toastContainer');
  const el = document.createElement('div');
  el.className = `toast ${kind}`;
  el.textContent = message;
  box.appendChild(el);
  setTimeout(() => {
    el.style.opacity = '0';
    el.style.transition = 'opacity .3s';
    setTimeout(() => el.remove(), 320);
  }, kind === 'error' ? 6500 : 4200);
}

async function apiGet(path) {
  const r = await fetch(path, { cache: 'no-store' });
  if (!r.ok) throw new Error(`GET ${path} -> ${r.status}`);
  return r.json();
}

async function apiPost(path, body) {
  const r = await fetch(path, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(body || {}),
  });
  let data = null;
  try { data = await r.json(); } catch (_) { /* 非 JSON */ }
  if (!r.ok) throw new Error((data && data.error) || `POST ${path} -> ${r.status}`);
  return data;
}

async function sendMessage(msg, { toastSuccess = false } = {}) {
  try {
    const data = await apiPost('/api/events', msg);
    if (data && data.state) {
      state = data.state;
      lastVersion = state.version;
      renderLive();
    }
    const out = data && data.outcome;
    if (out && !out.accepted) {
      toast(out.reason || `操作被拒绝（${out.code || 'unknown'}）`, 'error');
    } else if (toastSuccess && out && out.event && out.event.message) {
      toast(out.event.message, 'success');
    }
    return out;
  } catch (err) {
    toast('与本地服务通信失败：' + err.message, 'error');
    return null;
  }
}

/* ---------------- 状态派生 ---------------- */

function cardById(id) { return state ? state.cards.find((c) => c.id === id) : null; }
function zoneName(c) {
  const z = state.zones.find((z) => z.id === c.zoneId);
  return z ? z.name : c.zoneId;
}
function propById(id) { return state.props.find((p) => p.id === id); }

function cardStatus(c) {
  if (state.locked) return { label: '停演锁定', cls: 's-locked', dot: 'red' };
  const conflict = (c.blockers || []).some((b) => b.code === 'prop_conflict');
  if (c.status === 'finished') return { label: '动作链已结束', cls: 's-done', dot: 'green' };
  if (conflict) return { label: '道具冲突 · 不能开始', cls: 's-conflict', dot: 'red' };
  if (c.round && c.round.status === 'cue') return { label: '口令已发 · 动作进行中', cls: 's-cue', dot: 'blue' };
  if (c.canCue) return { label: '三项确认齐备 · 可发口令', cls: 's-ready', dot: 'amber' };
  return { label: '确认收集中', cls: 's-await', dot: 'dim' };
}

function blockersHtml(c) {
  const bs = c.blockers || [];
  if (bs.length === 0) return '<div class="blockers-ok">门控全部满足：两名搭档与场务均已确认，且无道具冲突，可以发出口令。</div>';
  return '<div class="blockers">' + bs.map((b) => {
    const cls = BLOCKER_CLASS[b.code] || '';
    return `<div class="blocker ${cls}">${esc(b.text)}</div>`;
  }).join('') + '</div>';
}

function confirmPillHtml(c, role, label, confirm, clickable) {
  const on = confirm && confirm.done;
  const stateText = on
    ? `✓ ${esc(confirm.by || '已确认')}${confirm.time ? ' · ' + esc(confirm.time) : ''}`
    : '未确认';
  const inner = `
    <span class="dot"></span>
    <span class="cp-text">
      <span class="cp-name">${esc(label)}</span>
      <span class="cp-state">${stateText}</span>
    </span>`;
  if (clickable) {
    return `<button type="button" class="confirm-pill ${on ? 'is-on' : ''}" data-action="confirm" data-card="${esc(c.id)}" data-role="${role}" title="在舞监台代录确认；演员也可在“演员大按钮”视图本人确认">${inner}</button>`;
  }
  return `<div class="confirm-pill ${on ? 'is-on' : ''}">${inner}</div>`;
}

function chainHtml(c) {
  const currentIdx = c.step;
  return '<ol class="chain">' + c.chain.map((a, i) => {
    let cls = '';
    let mark = String(i + 1);
    if (i < c.step) { cls = 'is-done'; mark = '✓'; }
    else if (i === c.step) {
      const r = c.round;
      if (state.locked && r && r.status === 'stopped') { cls = 'is-stopped'; mark = '⛔'; }
      else if (r && r.status === 'cue') { cls = 'is-running'; mark = '▶'; }
      else { cls = 'is-current'; mark = '●'; }
    }
    return `<li class="chain-step ${cls}">
      <span class="step-mark">${mark}</span>
      <div><div class="step-title">${esc(a.title)}</div><div class="step-detail">${esc(a.detail || '')}</div></div>
    </li>`;
  }).join('') + '</ol>';
}

function historyHtml(c) {
  if (!c.done || c.done.length === 0) return '';
  return `<div class="card-history"><h4>已完成动作（记录不可被后续替换/停演改写）</h4>` +
    c.done.map((d) => `<div class="history-item"><span class="hi-check">✓</span><span><b>${esc(d.title)}</b>（第${d.generation}代轮 · ${esc(d.partnerA)} / ${esc(d.partnerB)} · 口令 ${esc(d.cueBy)}${d.completedTime ? ' · ' + esc(d.completedTime) : ''}）</span></div>`).join('') +
    '</div>';
}

function replaceEditorHtml(c, slot) {
  const current = slot === 'a' ? c.partnerA : c.partnerB;
  const label = slot === 'a' ? '搭档 A' : '搭档 B';
  return `<div class="replace-editor">
    <input id="replaceInput-${c.id}-${slot}" type="text" value="${esc(current)}" maxlength="20" aria-label="新${label}姓名" />
    <button type="button" class="ok" data-action="replace-save" data-card="${esc(c.id)}" data-slot="${slot}">确认替换</button>
    <button type="button" class="cancel" data-action="replace-cancel" data-card="${esc(c.id)}" data-slot="${slot}">取消</button>
  </div>`;
}

/* ---------------- 舞监台渲染 ---------------- */

function renderLockBanner() {
  const banner = $('#lockBanner');
  if (state.locked) {
    banner.hidden = false;
    const l = state.lock;
    $('#lockDetail').textContent = l
      ? `第 ${state.lockEpoch} 次锁定 · 按下人：${l.by || '未署名'}${l.note ? ' · 事由：' + l.note : ''} · 锁定后所有卡片的当前轮作废，恢复时逐卡开启新一代确认`
      : `第 ${state.lockEpoch} 次锁定中`;
  } else {
    banner.hidden = true;
  }
  const stopBtn = $('#smStopBtn');
  if (stopBtn) stopBtn.textContent = state.locked ? '⛔ 停演锁定中（再按记录一次）' : '⛔ 全员停演';
}

function renderCards() {
  const grid = $('#cardsGrid');
  grid.innerHTML = state.cards.map((c) => {
    const st = cardStatus(c);
    const conflict = (c.blockers || []).some((b) => b.code === 'prop_conflict');
    const cardCls = ['card'];
    if (state.locked) cardCls.push('is-locked');
    if (c.status === 'finished') cardCls.push('is-finished');
    if (conflict) cardCls.push('has-conflict');

    const r = c.round;
    const editorA = editorUI.cardId === c.id && editorUI.slot === 'a' ? replaceEditorHtml(c, 'a')
      : `<div class="person-row"><span class="meta-value">${esc(c.partnerA)}</span><button type="button" class="replace-btn" data-action="replace-edit" data-card="${esc(c.id)}" data-slot="a">替换</button></div>`;
    const editorB = editorUI.cardId === c.id && editorUI.slot === 'b' ? replaceEditorHtml(c, 'b')
      : `<div class="person-row"><span class="meta-value">${esc(c.partnerB)}</span><button type="button" class="replace-btn" data-action="replace-edit" data-card="${esc(c.id)}" data-slot="b">替换</button></div>`;

    const propChips = c.propIds.map((pid) => {
      const p = propById(pid);
      const busy = p && p.holderCard && p.holderCard !== c.id;
      return `<span class="prop-chip ${busy ? 'busy' : ''}" title="${busy ? '被其他组占用' : '本组所需'}">${esc(p ? p.name : pid)}${busy ? ' · 冲突' : ''}</span>`;
    }).join('');

    const cueDisabled = c.canCue ? '' : 'disabled';
    const completeDisabled = r && r.status === 'cue' ? '' : 'disabled';
    const completeLabel = r && r.status === 'cue' ? '✅ 动作完成 · 推进下一动作' : '✅ 动作完成（需先发口令）';

    return `
    <article class="${cardCls.join(' ')}" data-card="${esc(c.id)}">
      <header class="card-head">
        <div>
          <span class="card-tag">${esc(c.tag)}</span>
          <h3>${esc(c.title)}</h3>
          <p class="card-desc">${esc(c.description || '')}</p>
        </div>
        <span class="status-pill ${st.cls}">${esc(st.label)}</span>
      </header>
      <div class="card-body">
        <div class="meta-grid">
          <div class="meta-item"><span class="meta-label">搭档 A（接触动作）</span>${editorA}</div>
          <div class="meta-item"><span class="meta-label">搭档 B（接触动作）</span>${editorB}</div>
          <div class="meta-item"><span class="meta-label">场地安全区</span><span class="meta-value">📍 ${esc(zoneName(c))}</span></div>
          <div class="meta-item"><span class="meta-label">所需道具</span><div class="prop-chips">${propChips}</div></div>
        </div>
        ${chainHtml(c)}
        <div class="confirm-row">
          ${confirmPillHtml(c, 'a', `搭档A · ${c.partnerA}`, r ? r.a : { done: false }, true)}
          ${confirmPillHtml(c, 'b', `搭档B · ${c.partnerB}`, r ? r.b : { done: false }, true)}
          ${confirmPillHtml(c, 'zone', '场务 · 区域清空', r ? r.zone : { done: false }, true)}
        </div>
        ${blockersHtml(c)}
        <div class="card-actions">
          <button type="button" class="btn-cue" data-action="cue" data-card="${esc(c.id)}" ${cueDisabled}
            title="${c.canCue ? '发出开始口令' : '条件未满足，见上方原因'}">🎬 发出开始口令</button>
          <button type="button" class="btn-complete" data-action="complete" data-card="${esc(c.id)}" ${completeDisabled}>${completeLabel}</button>
        </div>
        ${historyHtml(c)}
      </div>
    </article>`;
  }).join('');

  // 替换编辑器打开时聚焦输入框
  if (editorUI.cardId && editorUI.slot) {
    const input = $(`#replaceInput-${editorUI.cardId}-${editorUI.slot}`);
    if (input) { input.focus(); input.select(); }
  }
}

function renderPropBoard() {
  const list = $('#propList');
  list.innerHTML = state.props.map((p) => {
    const holders = p.holderCard ? cardById(p.holderCard) : null;
    const contestedBy = state.cards.filter((c) => c.id !== p.holderCard && c.propIds.includes(p.id));
    const isConflict = !!p.holderCard && contestedBy.length > 0;
    let tagCls = 'free';
    let tagText = '空闲';
    if (p.holderCard) {
      tagCls = p.phase === 'active' ? 'active' : 'held';
      tagText = p.phase === 'active' ? '使用中' : '组内持有';
      if (isConflict) { tagCls = 'conflict'; tagText = '占用冲突'; }
    }
    let holderHtml = '<div class="prop-holder">当前无占用，任一卡片发口令时自动取得。</div>';
    if (holders) {
      holderHtml = `<div class="prop-holder">占用方：<b>${esc(holders.tag)}《${esc(holders.title)}》</b>（搭档 ${esc(holders.partnerA)} / ${esc(holders.partnerB)}）</div>`;
    }
    const conflictNote = isConflict
      ? `<div class="prop-conflict-note">⛔ ${contestedBy.map((c) => esc(c.tag + '《' + c.title + '》')).join('、')} 也需要该道具；这些卡片的开始口令会被拒绝，直到完成交接。</div>`
      : '';
    return `<div class="prop-row ${isConflict ? 'conflict' : (p.holderCard ? '' : 'free')}">
      <div class="prop-row-head">
        <span class="prop-name">🎒 ${esc(p.name)}</span>
        <span class="prop-state-tag ${tagCls}">${tagText}${p.handoffs ? ` · 交接${p.handoffs}次` : ''}</span>
      </div>
      ${holderHtml}${conflictNote}
    </div>`;
  }).join('');

  fillSelect($('#hoProp'), state.props.map((p) => ({ value: p.id, label: p.name })), $('#hoProp').value || state.props[0].id);
  fillSelect($('#hoFrom'), state.cards.map((c) => ({ value: c.id, label: `${c.tag}《${c.title}》` })), $('#hoFrom').value);
  fillSelect($('#hoTo'), state.cards.map((c) => ({ value: c.id, label: `${c.tag}《${c.title}》` })), $('#hoTo').value || 'c3');
}

function fillSelect(sel, options, selected) {
  if (!sel) return;
  const prev = selected || sel.value;
  sel.innerHTML = options.map((o) => `<option value="${esc(o.value)}">${esc(o.label)}</option>`).join('');
  if (prev && options.some((o) => o.value === prev)) sel.value = prev;
}

/* ---------------- 演员视图渲染 ---------------- */

function renderActor() {
  const c = cardById(actorUI.cardId) || state.cards[0];
  actorUI.cardId = c.id;

  $('#roleNameA').textContent = c.partnerA;
  $('#roleNameB').textContent = c.partnerB;
  $$('.role-btn').forEach((b) => b.classList.toggle('active', b.dataset.role === actorUI.role));

  $('#actorCardChips').innerHTML = state.cards.map((card) => {
    const st = cardStatus(card);
    return `<button type="button" class="actor-chip ${card.id === c.id ? 'active' : ''}" data-action="actor-select" data-card="${esc(card.id)}">
      <span class="ac-tag">${esc(card.tag)}</span>
      <span class="ac-title">${esc(card.title)}</span>
      <span class="ac-status"><span class="dot-i ${st.dot}"></span>${esc(st.label)}</span>
    </button>`;
  }).join('');

  const stage = $('#actorStage');
  const r = c.round;
  const a = c.step >= 0 && c.step < c.chain.length ? c.chain[c.step] : null;
  const meta = `${c.tag} · 安全区：${zoneName(c)} · 道具：${c.propIds.map((pid) => propById(pid)?.name || pid).join('、')}`;

  let body = `
    <div class="as-card-meta">${esc(meta)}</div>
    <h2>${esc(c.title)}</h2>
    <p class="as-action">${a ? `当前动作：<b>${esc(a.title)}</b> —— ${esc(a.detail || '')}` : '该卡片动作链已全部结束。'}</p>
    <div class="actor-confirm-grid">
      <div class="actor-confirm-cell ${r && r.a.done ? 'on' : 'off'}"><div class="acc-role">搭档 A · ${esc(c.partnerA)}</div><div class="acc-state">${r && r.a.done ? '✓ 已就绪' : '未确认'}</div></div>
      <div class="actor-confirm-cell ${r && r.b.done ? 'on' : 'off'}"><div class="acc-role">搭档 B · ${esc(c.partnerB)}</div><div class="acc-state">${r && r.b.done ? '✓ 已就绪' : '未确认'}</div></div>
      <div class="actor-confirm-cell ${r && r.zone.done ? 'on' : 'off'}"><div class="acc-role">场务 · 安全区</div><div class="acc-state">${r && r.zone.done ? '✓ 区域清空' : '未确认'}</div></div>
    </div>
    ${blockersHtml(c)}`;

  if (state.locked) {
    body += `<div class="actor-lock-panel">
      <div class="alp-icon">⛔</div>
      <h2>停演锁定中</h2>
      <p>整段动作链已锁住，排队动作不能继续。恢复排练后，本卡片当前动作需要<b>重新取得两人确认和场务区域确认</b>；旧轮次的迟到确认不会解除锁定。</p>
      <button type="button" class="btn-resume" data-action="resume"><span class="btn-resume-icon">▶</span><span>恢复排练<small>开启新一轮确认</small></span></button>
    </div>`;
  } else if (c.status === 'finished') {
    body += `<div class="actor-finished-panel">
      <div class="afp-icon">🎉</div>
      <h2>这张卡片的动作链已全部结束</h2>
      <p>共完成 ${c.done.length} 个动作，确认记录已存档。可切换到其他卡片继续排练。</p>
    </div>`;
  } else {
    const role = actorUI.role;
    if (role === 'a' || role === 'b') {
      const person = role === 'a' ? c.partnerA : c.partnerB;
      const conf = r ? r[role] : { done: false };
      body += `<button type="button" class="big-ready ${conf.done ? 'is-done' : ''}" data-action="confirm" data-card="${esc(c.id)}" data-role="${role}">
        ${conf.done ? `✓ ${esc(person)} 已确认就绪` : `我是 ${esc(person)}（搭档${role.toUpperCase()}）`}
        <small>${conf.done ? `已记录：${esc(conf.by || '')}${conf.time ? ' · ' + esc(conf.time) : ''}（可再次点击刷新记录）` : '点击大按钮：我已就绪'}</small>
      </button>`;
    } else {
      const conf = r ? r.zone : { done: false };
      body += `<button type="button" class="big-ready ${conf.done ? 'is-done' : ''}" data-action="confirm" data-card="${esc(c.id)}" data-role="zone">
        ${conf.done ? '✓ 场务已确认：安全区已清空' : '🧹 我是场务，安全区已清空'}
        <small>${conf.done ? `已记录：${esc(conf.by || '')}${conf.time ? ' · ' + esc(conf.time) : ''}` : `确认「${esc(zoneName(c))}」内无人员、道具与障碍`}</small>
      </button>`;
    }

    if (r && r.status === 'cue') {
      body += `<div class="cue-banner">
        <div class="cue-word">开 始 !</div>
        <div class="cue-meta">舞监已发出开始口令（${esc(r.cueBy || '舞监')}${r.cueTime ? ' · ' + esc(r.cueTime) : ''}）——按卡片动作安全完成，完成后请点下方按钮推进</div>
      </div>
      <button type="button" class="big-complete" data-action="complete" data-card="${esc(c.id)}">✅ 本动作完成 · 进入下一动作</button>`;
    }
  }

  stage.innerHTML = body;
}

function renderLive() {
  if (!state) return;
  renderLockBanner();
  renderCards();
  renderPropBoard();
  renderActor();
}

/* ---------------- 回放视图 ---------------- */

async function ensureScenarios() {
  if (replayUI.scenarios.length) return;
  try {
    const data = await apiGet('/api/scenarios');
    replayUI.scenarios = data.scenarios || [];
    replayUI.scripts = [];
    replayUI.scenarios.forEach((sc) => {
      sc.scripts.forEach((s) => replayUI.scripts.push({ ...s, scenarioId: sc.id, scenarioTitle: sc.title }));
    });
    renderReplayList();
  } catch (err) {
    toast('加载回放脚本失败：' + err.message, 'error');
  }
}

function renderReplayList() {
  const box = $('#replayList');
  if (!replayUI.scenarios.length) { box.innerHTML = '<p class="muted">脚本加载中…</p>'; return; }
  box.innerHTML = replayUI.scenarios.map((sc) => {
    const items = sc.scripts.map((s) => {
      const rep = replayUI.results.get(s.id);
      const badge = rep ? `<span class="rsi-badge ${rep.pass ? 'pass' : 'fail'}">${rep.pass ? 'PASS' : 'FAIL'}</span>` : '';
      return `<button type="button" class="replay-script-item ${replayUI.scriptId === s.id ? 'active' : ''}" data-action="replay-select" data-script="${esc(s.id)}">
        <span class="rsi-title">${esc(s.title)}${badge}</span>
        <span class="rsi-meta">${s.messages.length} 条消息 · ${s.checks.length} 条断言</span>
      </button>`;
    }).join('');
    return `<div class="replay-group-title">${esc(sc.title)}</div>${items}`;
  }).join('');
}

function selectedScriptDTO() {
  return replayUI.scripts.find((s) => s.id === replayUI.scriptId) || null;
}

function selectScript(id) {
  stopAutoplay();
  replayUI.scriptId = id;
  replayUI.upTo = 0;
  replayUI.steps = [];
  replayUI.report = replayUI.results.get(id) || null;
  renderReplayList();
  renderReplayPanel();
}

function messageDesc(m) {
  const parts = [MSG_LABEL[m.type] || m.type];
  if (m.card) { const c = cardById(m.card); parts.push(c ? c.tag : m.card); }
  if (m.role) parts.push(m.role === 'zone' ? '场务' : `搭档${m.role.toUpperCase()}`);
  if (m.slot) parts.push(`替换${m.slot === 'a' ? 'A' : 'B'}→${m.name}`);
  if (m.prop) parts.push(`${m.prop} ${m.from || ''}→${m.to || ''}`);
  if (m.generation) parts.push(`gen${m.generation}`);
  if (m.by) parts.push(`· ${m.by}`);
  return parts.join(' ');
}

function renderReplayPanel() {
  const s = selectedScriptDTO();
  const empty = $('#replayEmpty');
  const panel = $('#replayPanel');
  if (!s) { empty.classList.remove('hidden'); panel.classList.add('hidden'); return; }
  empty.classList.add('hidden');
  panel.classList.remove('hidden');

  $('#rpTitle').textContent = s.title;
  $('#rpDesc').textContent = s.description || '';
  $('#rpProgress').textContent = `已回放 ${replayUI.upTo} / ${s.messages.length} 条`;

  const reportBox = $('#rpReport');
  if (replayUI.report) {
    const r = replayUI.report;
    reportBox.innerHTML = `<div class="rp-overall ${r.pass ? 'pass' : 'fail'}">${r.pass ? '✅ 全部断言通过' : '❌ 存在失败断言'}（${r.checks.filter((c) => c.pass).length}/${r.checks.length}）</div>` +
      r.checks.map((c) => `<div class="rp-check ${c.pass ? 'pass' : 'fail'}">
        <span class="rpc-mark">${c.pass ? '✓' : '✗'}</span>
        <span><b>${esc(c.name)}</b>${c.desc ? `<span class="rpc-detail">${esc(c.desc)}</span>` : ''}${c.detail ? `<span class="rpc-detail">${esc(c.detail)}</span>` : ''}</span>
      </div>`).join('');
  } else {
    reportBox.innerHTML = `<p class="muted" style="font-size:13px">尚未运行断言。可点“运行并验证断言”整段回放，或用“单步下一条”受控观察每条消息的线性化结果。</p>`;
  }

  const trace = $('#rpTrace');
  trace.innerHTML = s.messages.map((m, i) => {
    const revealed = i < replayUI.upTo;
    const step = replayUI.steps[i];
    const verdict = revealed && step ? (step.outcome.accepted
      ? '<span class="rt-verdict ok">✓ 接受</span>'
      : `<span class="rt-verdict no">✗ 拒绝 · ${esc(step.outcome.code)}</span>`)
      : '<span class="rt-verdict" style="color:var(--text-muted)">待回放</span>';
    let detail = '';
    if (revealed && step) {
      if (step.outcome.accepted && step.outcome.event.message) detail = `<div class="rt-msg">${esc(step.outcome.event.message)}</div>`;
      if (!step.outcome.accepted) detail = `<div class="rt-reason">${esc(step.outcome.reason || step.outcome.code)}</div>`;
    }
    const batch = m.batch ? `<span class="rt-batch" title="同一逻辑时刻/同一到达批次">同批 ${esc(m.batch)}</span>` : '';
    return `<li class="rt-row ${revealed ? '' : 'pending'}">
      <span class="rt-index">#${i + 1}</span>
      <div class="rt-body">
        <div class="rt-line1">
          <span class="rt-type">${esc(MSG_LABEL[m.type] || m.type)}</span>
          <span class="rt-tag">t=${m.at}</span>
          ${m.generation ? `<span class="rt-tag">generation=${m.generation}</span>` : ''}
          ${batch}
          ${verdict}
        </div>
        <div class="rt-msg">${esc(messageDesc(m))}</div>
        ${detail}
      </div>
    </li>`;
  }).join('');
}

async function replayStep() {
  const s = selectedScriptDTO();
  if (!s) return;
  if (replayUI.upTo >= s.messages.length) { toast('已经是最后一条消息', 'info'); return; }
  try {
    const data = await apiPost('/api/replay/prefix', { scriptId: s.id, upTo: replayUI.upTo + 1 });
    replayUI.steps = data.steps || [];
    replayUI.upTo = replayUI.steps.length;
    replayUI.report = null; // 单步模式不显示整段断言报告
    renderReplayPanel();
    const lastRow = $('#rpTrace').lastElementChild;
    if (lastRow) lastRow.scrollIntoView({ block: 'nearest', behavior: 'smooth' });
  } catch (err) { toast('单步回放失败：' + err.message, 'error'); }
}

async function replayRun() {
  const s = selectedScriptDTO();
  if (!s) return;
  try {
    const rep = await apiPost('/api/replay/run', { scriptId: s.id });
    replayUI.report = rep;
    replayUI.results.set(s.id, rep);
    replayUI.steps = rep.steps || [];
    replayUI.upTo = (rep.steps || []).length;
    renderReplayList();
    renderReplayPanel();
    toast(rep.pass ? `脚本「${s.title}」全部断言通过` : `脚本「${s.title}」有断言失败`, rep.pass ? 'success' : 'error');
  } catch (err) { toast('回放运行失败：' + err.message, 'error'); }
}

async function replayRunAll() {
  try {
    const data = await apiPost('/api/replay/run-all', {});
    const reports = data.reports || [];
    let totalScripts = 0, passed = 0;
    reports.forEach((sc) => sc.scripts.forEach((sp) => {
      totalScripts++;
      if (sp.pass) passed++;
      replayUI.results.set(sp.id, sp);
    }));
    renderReplayList();
    const box = $('#replayAllReport');
    const allPass = passed === totalScripts;
    box.innerHTML = `<div class="ra-summary ${allPass ? 'pass' : 'fail'}">${allPass ? '✅' : '❌'} 全部 ${totalScripts} 个回放脚本：${passed}/${totalScripts} 通过</div>`;
    if (replayUI.scriptId) {
      const rep = replayUI.results.get(replayUI.scriptId);
      if (rep) { replayUI.report = rep; replayUI.steps = rep.steps; replayUI.upTo = rep.steps.length; renderReplayPanel(); }
    }
    toast(`回放验证完成：${passed}/${totalScripts} 脚本通过`, allPass ? 'success' : 'error');
  } catch (err) { toast('运行全部回放失败：' + err.message, 'error'); }
}

function stopAutoplay() {
  if (replayUI.autoTimer) { clearInterval(replayUI.autoTimer); replayUI.autoTimer = null; }
  const btn = $('#rpAutoplayBtn');
  if (btn) btn.textContent = '⏩ 自动单步';
}

function toggleAutoplay() {
  if (replayUI.autoTimer) { stopAutoplay(); return; }
  const s = selectedScriptDTO();
  if (!s) return;
  if (replayUI.upTo >= s.messages.length) { replayUI.upTo = 0; replayUI.steps = []; renderReplayPanel(); }
  $('#rpAutoplayBtn').textContent = '⏸ 暂停自动单步';
  replayUI.autoTimer = setInterval(async () => {
    const cur = selectedScriptDTO();
    if (!cur || replayUI.upTo >= cur.messages.length) { stopAutoplay(); return; }
    await replayStep();
  }, 750);
}

/* ---------------- 视图切换与轮询 ---------------- */

function switchView(v) {
  currentView = v;
  $$('.view-tab').forEach((t) => {
    const on = t.dataset.view === v;
    t.classList.toggle('active', on);
    t.setAttribute('aria-selected', on ? 'true' : 'false');
  });
  $('#view-sm').classList.toggle('hidden', v !== 'sm');
  $('#view-actor').classList.toggle('hidden', v !== 'actor');
  $('#view-replay').classList.toggle('hidden', v !== 'replay');
  if (v === 'replay') ensureScenarios();
  renderLive();
}

function setSync(ok) {
  const el = $('#syncState');
  el.classList.toggle('offline', !ok);
  el.classList.toggle('stale', false);
  $('#syncText').textContent = ok ? '已连接本地服务 · 每秒同步' : '连接中断，正在重试…';
}

async function pollState() {
  try {
    const s = await apiGet('/api/state');
    setSync(true);
    if (lastVersion !== s.version) {
      lastVersion = s.version;
      state = s;
      renderLive();
    }
  } catch (_) {
    setSync(false);
  }
}

/* ---------------- 全局事件委托 ---------------- */

document.addEventListener('click', async (e) => {
  const el = e.target.closest('[data-action]');
  if (!el) return;
  const action = el.dataset.action;

  switch (action) {
    case 'switch-view':
      switchView(el.dataset.view);
      break;

    case 'stop': {
      const where = currentView === 'actor' ? '演员大按钮视图' : '舞监台';
      await sendMessage({ type: 'stop', by: `现场人员（${where}红色停演按钮）`, note: '任何人按停演' }, { toastSuccess: true });
      break;
    }

    case 'resume':
      await sendMessage({ type: 'resume', by: '舞监（恢复排练）' }, { toastSuccess: true });
      break;

    case 'reset': {
      if (!resetArmed) {
        resetArmed = true;
        el.textContent = '再点一次确认重置（清空当前确认与占用）';
        el.classList.add('armed');
        resetTimer = setTimeout(() => {
          resetArmed = false;
          el.textContent = '↺ 重置为初始排练';
          el.classList.remove('armed');
        }, 3500);
      } else {
        clearTimeout(resetTimer);
        resetArmed = false;
        el.textContent = '↺ 重置为初始排练';
        el.classList.remove('armed');
        editorUI.cardId = null; editorUI.slot = null;
        await sendMessage({ type: 'reset', by: '舞监台重置' }, { toastSuccess: true });
      }
      break;
    }

    case 'role-select':
      actorUI.role = el.dataset.role;
      renderActor();
      break;

    case 'actor-select':
      actorUI.cardId = el.dataset.card;
      renderActor();
      break;

    case 'confirm': {
      const card = el.dataset.card;
      const role = el.dataset.role;
      const c = cardById(card);
      let by = '';
      if (c) {
        if (role === 'a') by = `搭档A·${c.partnerA}`;
        else if (role === 'b') by = `搭档B·${c.partnerB}`;
        else by = '场务·区域负责人';
      }
      await sendMessage({ type: role === 'zone' ? 'confirm_zone' : 'confirm', card, role, by });
      break;
    }

    case 'cue':
      await sendMessage({ type: 'cue', card: el.dataset.card, by: '舞监（发出开始口令）' }, { toastSuccess: true });
      break;

    case 'complete':
      await sendMessage({ type: 'complete', card: el.dataset.card, by: '排练组（动作完成上报）' }, { toastSuccess: true });
      break;

    case 'replace-edit':
      editorUI.cardId = el.dataset.card;
      editorUI.slot = el.dataset.slot;
      renderCards();
      break;

    case 'replace-cancel':
      editorUI.cardId = null; editorUI.slot = null;
      renderCards();
      break;

    case 'replace-save': {
      const card = el.dataset.card;
      const slot = el.dataset.slot;
      const input = $(`#replaceInput-${card}-${slot}`);
      const name = input ? input.value.trim() : '';
      if (!name) { toast('新搭档姓名不能为空', 'error'); if (input) input.focus(); return; }
      const out = await sendMessage({ type: 'replace_partner', card, slot, name, by: '舞监台（替换搭档）' }, { toastSuccess: true });
      if (out && out.accepted) { editorUI.cardId = null; editorUI.slot = null; renderCards(); }
      break;
    }

    case 'handoff': {
      const prop = $('#hoProp').value;
      const from = $('#hoFrom').value;
      const to = $('#hoTo').value;
      if (!prop || !from || !to) { toast('请选择道具与交接双方卡片', 'error'); break; }
      await sendMessage({ type: 'prop_handoff', prop, from, to, by: '场务（登记道具交接）' }, { toastSuccess: true });
      break;
    }

    case 'replay-select':
      selectScript(el.dataset.script);
      break;
    case 'replay-run':
      await replayRun();
      break;
    case 'replay-step':
      await replayStep();
      break;
    case 'replay-reset':
      stopAutoplay();
      replayUI.upTo = 0; replayUI.steps = []; replayUI.report = replayUI.results.get(replayUI.scriptId) || null;
      renderReplayPanel();
      break;
    case 'replay-autoplay':
      toggleAutoplay();
      break;
    case 'replay-run-all':
      await replayRunAll();
      break;

    default:
      break;
  }
});

// 道具选择变化时，把“交出卡片”默认设为当前持有方。
document.addEventListener('change', (e) => {
  const sel = e.target.closest('[data-ho="prop"]');
  if (!sel || !state) return;
  const p = propById(sel.value);
  const fromSel = $('#hoFrom');
  if (p && p.holderCard && fromSel) {
    fromSel.value = p.holderCard;
  }
});

// 替换搭档输入框：回车等同点击“确认替换”，Esc 取消。
document.addEventListener('keydown', (e) => {
  if (e.target && e.target.id && e.target.id.startsWith('replaceInput-')) {
    if (e.key === 'Enter') {
      const [, card, slot] = e.target.id.split('-');
      const saveBtn = $(`[data-action="replace-save"][data-card="${card}"][data-slot="${slot}"]`);
      if (saveBtn) saveBtn.click();
    } else if (e.key === 'Escape') {
      editorUI.cardId = null; editorUI.slot = null; renderCards();
    }
  }
});

// 快捷键：空格/回车在演员视图触发当前大按钮？避免与按钮原生行为重复，暂不绑定。

/* ---------------- 启动 ---------------- */

pollState();
setInterval(pollState, 1000);

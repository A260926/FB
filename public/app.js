// Rotation workbench UI.
//
// Native browser modules only: no build step, no framework, no data
// dependencies. Everything shown comes from the synthetic fixture and the
// local planner service; nothing here is real agronomic advice.

const state = {
  fixture: null,
  // The rotatable base table currently loaded (may be a historical version).
  baseInput: null,
  // User pins: Map<"plotId\u0000season", cropId>. Empty string = not pinned.
  pins: new Map(),
  // Last saved/applied plan shown in the grid.
  applied: null,
  appliedResult: null,
  // Candidate from the last preview (or an auto preview of the current input).
  candidate: null,
  candidateInput: null,
  history: [],
  viewingVersion: null,
  messages: [],
};

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

const $ = (id) => document.getElementById(id);

function escapeHtml(value) {
  return String(value)
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;')
    .replace(/'/g, '&#39;');
}

function codePointCompare(a, b) {
  const aa = Array.from(a);
  const bb = Array.from(b);
  const n = Math.min(aa.length, bb.length);
  for (let i = 0; i < n; i++) {
    const c = aa[i].codePointAt(0) - bb[i].codePointAt(0);
    if (c !== 0) return c;
  }
  return aa.length - bb.length;
}

// Pure helpers exposed for DOM-free tests in Node. Importing this module in
// Node must not touch document or fetch, so boot waits for a real browser.
export const __uiPure = { escapeHtml, codePointCompare, cellKey, statusText };

function cropOf(id) {
  return state.baseInput?.crops?.find((c) => c.id === id) ?? null;
}

function cellKey(plotId, season) {
  return `${plotId}\u0000${season}`;
}

function sortedPlots() {
  return (state.baseInput?.plots ?? []).slice().sort((a, b) => codePointCompare(a.id, b.id));
}

function sortedCrops() {
  return (state.baseInput?.crops ?? []).slice().sort((a, b) => codePointCompare(a.id, b.id));
}

function seasons() {
  return state.baseInput?.seasons ?? 0;
}

function deepCopy(value) {
  return JSON.parse(JSON.stringify(value));
}

function pushMessage(text, kind = '') {
  state.messages.unshift({ text, kind });
  state.messages = state.messages.slice(0, 30);
}

function clearMessages() {
  state.messages = [];
}

// Pins as the solver's fixed list.
function pinsAsFixed(pins = state.pins) {
  const out = [];
  for (const [key, cropId] of pins) {
    if (!cropId) continue;
    const [plotId, seasonText] = key.split('\u0000');
    out.push({ plotId, season: Number(seasonText), cropId });
  }
  // Stable order for reproducible requests.
  out.sort((a, b) => (a.season - b.season) || codePointCompare(a.plotId, b.plotId));
  return out;
}

// The input we send to the service: base table with fixed replaced by pins.
function workingInput() {
  return { ...deepCopy(state.baseInput), fixed: pinsAsFixed() };
}

// ---------------------------------------------------------------------------
// API
// ---------------------------------------------------------------------------

async function api(path, options = {}) {
  const init = { method: options.method ?? 'GET', headers: {} };
  if (options.body !== undefined) {
    init.headers['content-type'] = 'application/json';
    init.body = JSON.stringify(options.body);
  }
  const res = await fetch(path, init);
  let payload;
  try {
    payload = await res.json();
  } catch {
    payload = { error: 'bad response', messages: [`HTTP ${res.status}`] };
  }
  if (!res.ok) {
    const err = new Error(payload.error || `HTTP ${res.status}`);
    err.payload = payload;
    err.status = res.status;
    throw err;
  }
  return payload;
}

// ---------------------------------------------------------------------------
// Grid rendering
// ---------------------------------------------------------------------------

function planCellLookup(plan) {
  const map = new Map();
  if (plan) {
    for (const cell of plan) map.set(cellKey(cell.plotId, cell.season), cell);
  }
  return map;
}

function renderMeta() {
  if (!state.baseInput) return;
  const cap = state.baseInput.nitrogenCap;
  const rest = state.baseInput.familyRest ?? {};
  const restText = Object.entries(rest)
    .map(([family, r]) => `${escapeHtml(family)} 休 ${r} 季`)
    .join(' · ');
  const chips = [
    `季节数 ${seasons()}`,
    `地块 ${state.baseInput.plots.length}`,
    `作物 ${state.baseInput.crops.length}`,
    `氮容量上限 ${cap}`,
    `每季水预算 ${state.baseInput.waterBudget.join(' / ')}`,
    `休作：${restText || '无'}`,
  ];
  $('meta-grid').innerHTML = chips.map((c) => `<span class="chip">${c}</span>`).join('');
}

function renderGrid() {
  const table = $('grid');
  if (!state.baseInput) {
    table.innerHTML = '<tr><td>尚无作物表</td></tr>';
    return;
  }
  const plots = sortedPlots();
  const crops = sortedCrops();
  const candidateByCell = planCellLookup(state.candidate?.plan);
  const appliedByCell = planCellLookup(state.applied?.plan);

  const header = [`<th class="row-head">地块</th>`];
  for (let s = 0; s < seasons(); s++) {
    header.push(`<th class="season-head">第 ${s + 1} 季 <small>(season ${s})</small></th>`);
  }
  let html = `<thead><tr>${header.join('')}</tr></thead><tbody>`;

  for (const plot of plots) {
    html += `<tr><th class="row-head">${escapeHtml(plot.id)}<br><small>起始氮 ${plot.nitrogen}</small></th>`;
    for (let s = 0; s < seasons(); s++) {
      const key = cellKey(plot.id, s);
      const pinned = state.pins.get(key) ?? '';
      // The select reflects the user's pin only; a solver-chosen crop is shown
      // in the metrics below, not silently written back as a pin.
      const candidateCell = candidateByCell.get(key);
      const appliedCell = appliedByCell.get(key);

      const options = [
        `<option value="">（由求解器选择）</option>`,
        ...crops.map((c) => {
          const label = `${escapeHtml(c.id)}${c.family === null ? ' · 休耕/无家族' : ` · ${escapeHtml(c.family)}`}`;
          return `<option value="${escapeHtml(c.id)}" ${pinned === c.id ? 'selected' : ''}>${label}</option>`;
        }),
      ].join('');

      const metrics = [];
      if (pinned) {
        metrics.push(`<span class="tag">固定为 ${escapeHtml(pinned)}</span>`);
      } else if (candidateCell) {
        metrics.push(`<span>求解器选择 ${escapeHtml(candidateCell.cropId)}</span>`);
      }
      if (candidateCell) {
        metrics.push(`<span>氮 <b>${candidateCell.nitrogenBefore}→${candidateCell.nitrogenAfter}</b></span>`);
        const crop = cropOf(candidateCell.cropId);
        if (crop) {
          metrics.push(`<span>水 <b>${crop.water}</b> · 产出 <b>${crop.yield}</b></span>`);
        }
      }
      const mismatch =
        appliedCell && candidateCell && appliedCell.cropId !== candidateCell.cropId
          ? `<span class="tag" style="color:var(--warn)">已应用：${escapeHtml(appliedCell.cropId)}</span>`
          : '';

      html += `<td><div class="cell ${pinned ? 'pinned' : ''}">
        <select data-plot="${escapeHtml(plot.id)}" data-season="${s}" aria-label="地块 ${escapeHtml(plot.id)} 第 ${s + 1} 季作物">
          ${options}
        </select>
        <div class="cell-metrics">${metrics.join('')}${mismatch}</div>
      </div></td>`;
    }
    html += `</tr>`;
  }
  html += '</tbody>';
  table.innerHTML = html;

  for (const select of table.querySelectorAll('select')) {
    select.addEventListener('change', onCellChange);
  }

  renderSeasonFooters();
}

function renderSeasonFooters() {
  // Water use per season from the candidate plan (or applied plan as fallback).
  const plan = state.candidate?.plan ?? state.applied?.plan ?? [];
  const budgets = state.baseInput?.waterBudget ?? [];
  for (let s = 0; s < seasons(); s++) {
    const used = plan
      .filter((cell) => cell.season === s)
      .reduce((sum, cell) => sum + (cropOf(cell.cropId)?.water ?? 0), 0);
    const budget = budgets[s];
    // Show under the season header, if the table exists.
    const heads = $('grid').querySelectorAll('.season-head');
    if (heads[s]) {
      const over = used > budget;
      heads[s].innerHTML = `第 ${s + 1} 季 <small>(season ${s})</small>
        <div class="season-foot ${over ? 'over' : ''}">水 <b>${used}/${budget}</b></div>`;
    }
  }
}

// ---------------------------------------------------------------------------
// Detail rendering
// ---------------------------------------------------------------------------

function nextSeasonRestrictions(candidate, season) {
  // For each plot, explain what limits the next season's choices.
  const notes = [];
  for (const plot of sortedPlots()) {
    const cell = candidate?.plan?.find((c) => c.plotId === plot.id && c.season === season);
    if (!cell) continue;
    const crop = cropOf(cell.cropId);
    if (!crop) continue;
    const reasons = [];
    if (crop.family !== null) {
      const rest = (state.baseInput?.familyRest ?? {})[crop.family] ?? 0;
      if (rest > 0) reasons.push(`${crop.family} 家族需休 ${rest} 季`);
    }
    reasons.push(`氮状态 ${cell.nitrogenAfter}（下季起点）`);
    const cap = state.baseInput?.nitrogenCap;
    if (cell.nitrogenAfter >= cap) reasons.push('已达氮容量上限，增量会被截断');
    if (crop.water > 0) reasons.push(`下季仍共享水预算 ${state.baseInput?.waterBudget?.[season + 1] ?? '—'}`);
    notes.push({ plotId: plot.id, text: reasons.join('；') });
  }
  return notes;
}

function renderDetail() {
  const detail = $('detail');
  const plan = state.candidate?.plan ?? state.applied?.plan;
  if (!plan || plan.length === 0) {
    detail.innerHTML = '<p class="muted">还没有可展示的候选或已应用方案。点击“仅预览候选”。</p>';
    return;
  }
  const candidate = state.candidate ?? { plan: state.applied?.plan ?? [], status: 'ok', errors: [] };

  let html = '';
  for (let s = 0; s < seasons(); s++) {
    const seasonCells = plan.filter((c) => c.season === s).sort((a, b) => codePointCompare(a.plotId, b.plotId));
    const water = seasonCells.reduce((sum, c) => sum + (cropOf(c.cropId)?.water ?? 0), 0);
    const budget = state.baseInput?.waterBudget?.[s] ?? 0;
    const yieldSum = seasonCells.reduce((sum, c) => sum + (cropOf(c.cropId)?.yield ?? 0), 0);
    const totalN = seasonCells.reduce((sum, c) => sum + c.nitrogenAfter, 0);

    html += `<div class="detail-season">
      <h3>第 ${s + 1} 季 <small class="muted">(season ${s})</small></h3>
      <div class="season-line">开始合计氮 <b>${seasonCells.reduce((a, c) => a + c.nitrogenBefore, 0)}</b>
        · 结束合计氮 <b>${totalN}</b>
        · 用水 <b>${water}/${budget}</b>${water > budget ? ' <span class="limit">超预算</span>' : ''}
        · 产出 <b>${yieldSum}</b></div>
      <div class="plot-lines">
        ${seasonCells
          .map((cell) => {
            const crop = cropOf(cell.cropId);
            const family = crop?.family === null ? '无家族（不受休作限制）' : String(crop?.family ?? '—');
            return `<div class="plot-line">
              <span class="tag">地块 ${escapeHtml(cell.plotId)}</span>
              <span>${escapeHtml(cell.cropId)} · 家族 ${escapeHtml(family)}</span>
              <span>氮 <b>${cell.nitrogenBefore} → ${cell.nitrogenAfter}</b></span>
              <span>水 ${crop?.water ?? '—'} · 产出 ${crop?.yield ?? '—'}</span>
            </div>`;
          })
          .join('')}
      </div>
      <div class="limit none">下一季限制：</div>
      <ul class="limit">
        ${nextSeasonRestrictions(candidate, s)
          .map((n) => `<li>地块 ${escapeHtml(n.plotId)}：${escapeHtml(n.text)}</li>`)
          .join('')}
      </ul>
    </div>`;
  }
  detail.innerHTML = html;
}

// ---------------------------------------------------------------------------
// Compare rendering
// ---------------------------------------------------------------------------

function renderCompare() {
  const box = $('compare');
  const summary = $('compare-summary');
  const candidate = state.candidate;
  if (!state.applied) {
    summary.textContent = candidate ? `候选：${statusText(candidate)}` : '尚无已应用方案';
    box.innerHTML = candidate
      ? `<div class="compare-row"><div class="diff-title">还没有已应用方案</div>
         <div class="diff-body">候选 ${statusText(candidate)}。应用后会形成第一版。</div></div>`
      : '<p class="muted">保存或应用一个方案后即可比较。</p>';
    return;
  }
  if (!candidate) {
    summary.textContent = '还没有候选';
    box.innerHTML = '<p class="muted">点击“仅预览候选”生成候选并比较。</p>';
    return;
  }

  const diffText = describeDiff(candidate.diff, candidate);
  summary.textContent = `候选：${statusText(candidate)} · ${diffText}`;
  const rows = [];
  rows.push(`<div class="compare-row"><div class="diff-title">总览</div>
    <div class="diff-body">已应用 v${state.applied.version ?? '—'}：产出 ${state.applied.totalYield ?? '—'}，水 ${state.applied.totalWater ?? '—'}；
    候选：产出 ${candidate.totalYield ?? '—'}，水 ${candidate.totalWater ?? '—'}。</div></div>`);

  if (candidate.status !== 'ok') {
    rows.push(`<div class="compare-row"><div class="diff-title">候选不可行，未生成计划</div>
      <div class="diff-body">${(candidate.errors ?? [])
        .map((e) => escapeHtml(e))
        .join('<br>')}</div></div>`);
  } else if (candidate.diff) {
    const d = candidate.diff;
    rows.push(`<div class="compare-row"><div class="diff-title">变化 ${d.changed.length} · 新增 ${d.added.length} · 移除 ${d.removed.length}</div>
      <div class="diff-body">${
        d.changed.length === 0 && d.added.length === 0 && d.removed.length === 0
          ? '候选与已应用方案完全一致。'
          : escapeHtml(
              d.changed
                .map((c) => `第 ${c.season + 1} 季 ${c.plotId}：${c.from.cropId} → ${c.to.cropId}`)
                .concat(d.added.map((c) => `第 ${c.season + 1} 季 ${c.plotId} 新增 ${c.cropId}`))
                .concat(d.removed.map((c) => `第 ${c.season + 1} 季 ${c.plotId} 移除 ${c.cropId}`))
                .join('；'),
            )
      }</div></div>`);
  }
  box.innerHTML = rows.join('');
}

function describeDiff(diff, candidate) {
  if (!diff) return candidate ? statusText(candidate) : '';
  return `变化 ${diff.changed.length} · 新增 ${diff.added.length} · 移除 ${diff.removed.length}`;
}

function statusText(result) {
  if (!result) return '—';
  if (result.status === 'ok') return `可行，产出 ${result.totalYield}，水 ${result.totalWater}`;
  if (result.status === 'infeasible') return '无合法计划 (infeasible)';
  if (result.status === 'invalid') return '输入非法 (invalid)';
  return String(result.status);
}

// ---------------------------------------------------------------------------
// History rendering
// ---------------------------------------------------------------------------

function renderHistory() {
  const list = $('history');
  if (state.history.length === 0) {
    list.innerHTML = '<li class="muted">还没有已应用版本。</li>';
    return;
  }
  list.innerHTML = state.history
    .slice()
    .sort((a, b) => b.version - a.version)
    .map((v) => {
      const current = state.applied && state.applied.version === v.version;
      return `<li class="${current ? 'current' : ''}">
        <span class="v-badge">v${v.version}</span>
        <span>${escapeHtml(v.label ?? '')}</span>
        <span class="v-metrics">产出 ${v.totalYield} · 水 ${v.totalWater} · ${escapeHtml(v.appliedAt)}</span>
        <span>${v.source === 'apply' ? '应用' : '保存'}</span>
        <button data-view-version="${v.version}">回看</button>
      </li>`;
    })
    .join('');
  for (const button of list.querySelectorAll('button[data-view-version]')) {
    button.addEventListener('click', () => viewVersion(Number(button.dataset.viewVersion)));
  }
}

function renderVersionView() {
  const box = $('version-view');
  if (!state.viewingVersion) {
    box.innerHTML = '';
    return;
  }
  const v = state.viewingVersion;
  const replay = v.replay;
  const replayLine =
    replay.status === 'ok'
      ? `按当时作物表重算：产出 ${replay.totalYield}，水 ${replay.totalWater}`
      : `按当时作物表重算：${replay.status} — ${(replay.errors ?? []).join('；')}`;
  const cropsUsed = (v.input.crops ?? []).map((c) => `${c.id}(产${c.yield}/水${c.water})`).join('，');
  box.innerHTML = `<div class="version-view">
    <div class="replay-note">版本 v${v.version} 使用其当时的作物表：${escapeHtml(cropsUsed)}。</div>
    <div class="replay-note">${escapeHtml(replayLine)}（记录于 ${escapeHtml(v.appliedAt)}）</div>
    <table class="mini">
      <thead><tr><th>季</th><th>地块</th><th>作物</th><th>氮 开始→结束</th></tr></thead>
      <tbody>
        ${(replay.plan ?? v.recordedPlan ?? [])
          .map(
            (c) => `<tr><td>${c.season + 1}</td><td>${escapeHtml(c.plotId)}</td><td>${escapeHtml(c.cropId)}</td><td>${c.nitrogenBefore}→${c.nitrogenAfter}</td></tr>`,
          )
          .join('')}
      </tbody>
    </table>
  </div>`;
}

// ---------------------------------------------------------------------------
// Messages
// ---------------------------------------------------------------------------

function renderMessages() {
  const list = $('messages');
  if (state.messages.length === 0) {
    list.innerHTML = '<li class="empty">暂无消息。</li>';
    return;
  }
  list.innerHTML = state.messages
    .map((m) => `<li class="${m.kind}">${escapeHtml(m.text)}</li>`)
    .join('');
}

function renderStatus() {
  const status = $('plan-status');
  if (!state.applied) {
    status.textContent = state.candidate ? `候选：${statusText(state.candidate)}（尚未保存）` : '尚未保存方案';
    return;
  }
  status.textContent = `已应用 v${state.applied.version}：产出 ${state.applied.totalYield}，水 ${state.applied.totalWater}`;
}

function renderAll() {
  renderMeta();
  renderGrid();
  renderDetail();
  renderCompare();
  renderHistory();
  renderVersionView();
  renderMessages();
  renderStatus();
}

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------

async function onCellChange(event) {
  const select = event.currentTarget;
  const plotId = select.dataset.plot;
  const season = Number(select.dataset.season);
  const key = cellKey(plotId, season);
  if (select.value) {
    state.pins.set(key, select.value);
  } else {
    state.pins.delete(key);
  }
  // Re-preview the candidate without touching the applied plan.
  await previewCandidate({ quiet: true });
}

async function previewCandidate({ quiet = false } = {}) {
  try {
    const res = await api('/api/plans/preview', {
      method: 'POST',
      body: { input: workingInput(), fixed: pinsAsFixed() },
    });
    state.candidate = {
      status: res.candidate.status,
      plan: res.candidate.plan,
      totalYield: res.candidate.totalYield,
      totalWater: res.candidate.totalWater,
      errors: res.candidate.errors ?? [],
      diff: res.diff,
      fixed: res.candidate.fixed,
    };
    if (!quiet) {
      if (res.candidate.status === 'ok') {
        pushMessage(`候选可行：产出 ${res.candidate.totalYield}，用水 ${res.candidate.totalWater}（未改变已应用方案）。`, 'ok');
      } else {
        pushMessage(`候选 ${res.candidate.status}：${(res.candidate.errors ?? []).join('；')}`, 'error');
      }
    }
    renderAll();
    return true;
  } catch (err) {
    const messages = err.payload?.messages ?? [err.message];
    state.candidate = {
      status: err.payload?.reason ?? 'error',
      plan: null,
      totalYield: 0,
      totalWater: 0,
      errors: messages,
      diff: null,
    };
    if (!quiet) pushMessage(`预览失败：${messages.join('；')}`, 'error');
    renderAll();
    return false;
  }
}

async function applyPlan() {
  try {
    const res = await api('/api/plans/apply', {
      method: 'POST',
      body: { input: workingInput(), fixed: pinsAsFixed(), label: '应用候选' },
    });
    state.applied = res.current;
    state.appliedResult = res.current.result;
    state.history = res.history;
    state.candidate = res.current.plan
      ? {
          status: 'ok',
          plan: res.current.plan,
          totalYield: res.current.result.totalYield,
          totalWater: res.current.result.totalWater,
          errors: [],
          diff: null,
        }
      : null;
    pushMessage(`已应用 v${res.current.version}：产出 ${res.current.result.totalYield}，水 ${res.current.result.totalWater}。`, 'ok');
    renderAll();
  } catch (err) {
    const messages = err.payload?.messages ?? [err.message];
    pushMessage(`应用失败（${err.payload?.reason ?? err.status}）：${messages.join('；')}`, 'error');
    renderMessages();
  }
}

async function savePlan() {
  try {
    const res = await api('/api/plans', {
      method: 'POST',
      body: { input: workingInput(), fixed: pinsAsFixed(), label: '保存方案' },
    });
    state.applied = res.current;
    state.appliedResult = res.current.result;
    state.history = res.history;
    pushMessage(`已保存 v${res.current.version}：产出 ${res.current.result.totalYield}，水 ${res.current.result.totalWater}。`, 'ok');
    renderAll();
  } catch (err) {
    const messages = err.payload?.messages ?? [err.message];
    pushMessage(`保存失败（${err.payload?.reason ?? err.status}）：${messages.join('；')}`, 'error');
    renderMessages();
  }
}

async function undoLast() {
  try {
    const res = await api('/api/plans/undo', { method: 'POST', body: {} });
    state.applied = res.current;
    state.appliedResult = res.current?.result ?? null;
    state.history = res.history ?? [];
    state.viewingVersion = null;
    if (res.current) {
      pushMessage(`已撤销 v${res.removedVersion}，回到 v${res.current.version}。`, 'ok');
    } else {
      pushMessage(`已撤销 v${res.removedVersion}，工作区为空。`, 'warn');
    }
    renderAll();
  } catch (err) {
    const messages = err.payload?.messages ?? [err.message];
    pushMessage(`撤销失败：${messages.join('；')}`, 'error');
    renderMessages();
  }
}

async function viewVersion(version) {
  try {
    const res = await api(`/api/plans/versions/${version}`);
    state.viewingVersion = res;
    renderVersionView();
  } catch (err) {
    const messages = err.payload?.messages ?? [err.message];
    pushMessage(`回看版本失败：${messages.join('；')}`, 'error');
    renderMessages();
  }
}

async function resetWorkspace() {
  try {
    await api('/api/plans/reset', { method: 'POST', body: {} });
    state.applied = null;
    state.appliedResult = null;
    state.history = [];
    state.candidate = null;
    state.viewingVersion = null;
    state.pins.clear();
    pushMessage('工作区已重置。', 'warn');
    await loadFixtureIntoWorkspace();
  } catch (err) {
    const messages = err.payload?.messages ?? [err.message];
    pushMessage(`重置失败：${messages.join('；')}`, 'error');
    renderMessages();
  }
}

// ---------------------------------------------------------------------------
// Boot
// ---------------------------------------------------------------------------

async function loadFixtureIntoWorkspace() {
  const fixture = await api('/api/fixture');
  state.fixture = fixture;
  state.baseInput = deepCopy(fixture);
  state.pins = new Map();
  // Pre-populate pins from the fixture's fixed list so saved state is visible.
  for (const f of fixture.fixed ?? []) {
    state.pins.set(cellKey(f.plotId, f.season), f.cropId);
  }
  await refreshApplied();
  await previewCandidate({ quiet: true });
}

async function refreshApplied() {
  try {
    const res = await api('/api/plans/current');
    state.applied = res.current;
    state.appliedResult = res.current?.result ?? null;
    state.history = res.history ?? [];
  } catch {
    state.applied = null;
    state.history = [];
  }
}

async function boot() {
  $('btn-preview').addEventListener('click', () => previewCandidate());
  $('btn-apply').addEventListener('click', applyPlan);
  $('btn-save').addEventListener('click', savePlan);
  $('btn-undo').addEventListener('click', undoLast);
  $('btn-reset').addEventListener('click', resetWorkspace);

  clearMessages();
  try {
    await loadFixtureIntoWorkspace();
    renderAll();
  } catch (err) {
    pushMessage(`初始化失败：${err.message}`, 'error');
    renderMessages();
  }
}

// Boot only in a browser. Importing this module in Node (for DOM-free helper
// tests) must not touch document/fetch.
if (typeof document !== 'undefined') {
  boot();
}

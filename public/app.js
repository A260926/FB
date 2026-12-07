/*
 * public/app.js — 合成交通票价解释台前端（原生 JS，无第三方依赖）
 * 所有计价与版本解释均来自 server.mjs 的 HTTP API（核心算法在 src/core.mjs）。
 */
'use strict';

const $ = (sel, root = document) => root.querySelector(sel);
const $$ = (sel, root = document) => [...root.querySelectorAll(sel)];

function esc(v) {
  return String(v === null || v === undefined ? '' : v).replace(/[&<>"']/g, (c) => ({
    '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;',
  }[c]));
}
function fen(n) { return n === null || n === undefined ? '—' : `${n} 分`; }
function yuan(n) { return n === null || n === undefined ? '' : `¥${(Number(n) / 100).toFixed(2)}`; }
function clockOf(minute) {
  const m = ((Number(minute) % 1440) + 1440) % 1440;
  return `${String(Math.floor(m / 60)).padStart(2, '0')}:${String(m % 60).padStart(2, '0')}`;
}
const COLORS = ['#2f56d6', '#7c3aed', '#0f766e', '#b45309', '#be185d', '#1d4ed8', '#0e7490'];
function ticketColor(pid) {
  let h = 0;
  for (const ch of String(pid)) h = (h * 31 + ch.charCodeAt(0)) >>> 0;
  return COLORS[h % COLORS.length];
}

async function api(url, options = {}) {
  const res = await fetch(url, { headers: { 'content-type': 'application/json' }, ...options });
  let json = null;
  try { json = await res.json(); } catch { /* 非 JSON */ }
  if (!res.ok) throw new Error(json && json.error && json.error.message ? json.error.message : `请求失败 HTTP ${res.status}`);
  return json;
}

let toastTimer = null;
function toast(message, isError = false) {
  const el = $('#toast');
  el.textContent = message;
  el.className = `toast${isError ? ' error' : ''}`;
  el.hidden = false;
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => { el.hidden = true; }, 3400);
}

/* ---------------- 全局状态 ---------------- */
const S = {
  fare: null,
  records: [],
  record: null,
  mode: 'view',            // view | edit | compare
  viewVersion: 1,
  draft: null,
  preview: null,
  previewSeq: 0,
  compareA: 1,
  compareB: 1,
  compareData: null,
  checker: null,
  trapList: [],
};
let previewTimer = null;

function currentVersion() {
  if (!S.record) return null;
  return S.record.versions.find((v) => v.version === S.viewVersion) || S.record.versions[S.record.versions.length - 1];
}

/* ---------------- 初始化与记录切换 ---------------- */

async function init() {
  S.fare = await api('/api/fare');
  const { records } = await api('/api/records');
  S.records = records;
  const select = $('#recordSelect');
  select.innerHTML = records.length
    ? records.map((r) => `<option value="${esc(r.id)}">${esc(r.title)}（v${r.currentVersion}${r.total === null ? ' · 无法计价' : ` · ${r.total}分`}）</option>`).join('')
    : '<option value="">暂无记录</option>';
  if (records.length) await openRecord(records[0].id);
  else render();
}

async function openRecord(id) {
  const { record } = await api(`/api/records/${encodeURIComponent(id)}`);
  S.record = record;
  S.viewVersion = record.versions.length;
  S.mode = 'view';
  S.compareData = null;
  S.compareA = Math.max(1, record.versions.length - 1);
  S.compareB = record.versions.length;
  const products = record.config.products;
  const multi = products.find((p) => p.maxRides >= 2) || products[0];
  const latestRides = record.versions[record.versions.length - 1].rides;
  S.checker = { productId: multi ? multi.id : null, startId: latestRides[0] ? latestRides[0].id : null, endId: latestRides[latestRides.length - 1] ? latestRides[latestRides.length - 1].id : null, result: null };
  $('#recordSelect').value = id;
  render();
}

async function createFixtureRecord() {
  const btn = $('#newRecordBtn');
  btn.disabled = true;
  try {
    const res = await api('/api/records', {
      method: 'POST',
      body: JSON.stringify({ title: '页面新建：fixture 四次乘车', rides: S.fare.rides }),
    });
    const { records } = await api('/api/records');
    S.records = records;
    $('#recordSelect').innerHTML = records.map((r) => `<option value="${esc(r.id)}">${esc(r.title)}（v${r.currentVersion}）</option>`).join('');
    await openRecord(res.record.id);
    toast('已从 fixtures/fare.json 创建原始记录 v1');
  } catch (err) {
    toast(err.message, true);
  } finally {
    btn.disabled = false;
  }
}

async function reloadCurrent() {
  try {
    const { records } = await api('/api/records');
    S.records = records;
    if (S.record) await openRecord(S.record.id);
    else await init();
    toast('已刷新');
  } catch (err) { toast(err.message, true); }
}

function setMode(mode) {
  S.mode = mode;
  if (mode === 'edit') {
    S.draft = currentVersion().rides.map((r) => ({ ...r }));
    S.preview = null;
    render();
    schedulePreview();
  } else if (mode === 'compare') {
    if (S.compareData) render();
    else runCompare();
  } else {
    render();
  }
  syncModeButtons();
}

function syncModeButtons() {
  $$('.mode-btn').forEach((b) => b.classList.toggle('active', b.dataset.mode === S.mode));
}

/* ---------------- 渲染骨架 ---------------- */

function renderChrome() {
  const chips = $('#versionChips');
  if (S.record) {
    chips.innerHTML = S.record.versions.map((v) => `
      <button type="button" class="chip ${S.mode === 'view' && S.viewVersion === v.version ? 'active' : ''}" data-act="chip-version" data-v="${v.version}">
        <span class="chip-tag">v${v.version}</span>${v.version === 1 ? '原始记录' : `更正 ${v.version}`} · ${v.rides.length} 乘次
      </button>`).join('');
    $('#recordSelect').value = S.record.id;
  } else {
    chips.innerHTML = '';
  }
  syncModeButtons();
}

function render() {
  const main = $('#main');
  renderChrome();
  if (!S.record) {
    main.innerHTML = '<div class="empty">暂无核对记录。点击右上角“用 fixture 新建记录”开始。</div>';
    return;
  }
  S.trapList = (currentVersion() && currentVersion().analysis.traps) || [];
  if (S.mode === 'view') main.innerHTML = versionHtml(currentVersion());
  else if (S.mode === 'edit') main.innerHTML = editHtml();
  else main.innerHTML = compareHtml();
}

function errorBanner(errors) {
  return `<div class="error-banner"><b>无法计价：不存在覆盖全部乘次的合法票组合</b>
    <ul style="margin:6px 0 0;padding-left:20px">${(errors || []).map((e) => `<li>${esc(e.message || e.code)}</li>`).join('')}</ul></div>`;
}

function noteHtml(n) {
  return `<div class="note ${n.tone || 'info'}">
    <span class="note-code">${esc(n.code)}</span>
    <div><b>${esc(n.title)}</b><p>${esc(n.message)}</p>
    ${n.detail ? `<details><summary class="small faint">结构化细节</summary><pre class="small mono" style="white-space:pre-wrap;margin:6px 0 0">${esc(JSON.stringify(n.detail, null, 2))}</pre></details>` : ''}
    </div></div>`;
}

/* ---------------- 版本解释视图 ---------------- */

function versionHtml(v) {
  const a = v.analysis;
  const head = `<section class="card" style="margin-bottom:18px">
    <div class="card-head">
      <div>
        <h2>版本 v${v.version} · ${esc(v.note || '')}</h2>
        <div class="muted small">保存时间 ${esc(v.createdAt)} · ${v.rides.length} 个乘次 · ${a.days.length} 个服务日${a.total === null ? ' · 计价失败' : ''}</div>
      </div>
      <div style="display:flex;gap:8px;align-items:center;flex-wrap:wrap">
        <span class="badge ${v.version === 1 ? 'badge-info' : 'badge-purple'}">${v.version === 1 ? '原始记录（解释已冻结）' : `更正版本 v${v.version}`}</span>
        <button class="btn btn-small" type="button" data-act="goto-edit">在此版本上增删 / 更正</button>
      </div>
    </div>
    ${a.total === null ? errorBanner(a.errors) : `
    <dl class="kv" style="margin-top:12px">
      <dt>所有服务日合计应收</dt><dd><b style="font-size:18px;color:var(--brand-dark)">${fen(a.total)}</b> <span class="faint">${yuan(a.total)}</span></dd>
      <dt>封顶减免 capApplied</dt><dd>${fen(a.capApplied)}</dd>
      <dt>逐服务日穷举的合法组合数</dt><dd>${a.days.reduce((s, d) => s + (d.optimalMeta ? d.optimalMeta.planCount : 0), 0)} 组</dd>
    </dl>`}
  </section>`;
  return head + a.days.map((d) => dayHtml(d, a.dailyCap)).join('') + trapsHtml(a.traps);
}

function ticketCardHtml(t) {
  const color = ticketColor(t.productId);
  return `<div class="ticket-card ${t.capDiscount > 0 ? 'trigger' : ''} ${t.capEligible ? '' : 'noncap'}" style="border-left-color:${t.capEligible ? color : 'var(--purple)'}">
    <div class="ticket-top">
      <span class="ticket-pid" style="color:${t.capEligible ? color : 'var(--purple)'}">${esc(t.productId)}</span>
      <span class="badge ${t.capEligible ? 'badge-brand' : 'badge-purple'}">${t.capEligible ? '计入 dailyCap' : '不合资格 · 不占封顶额度'}</span>
      ${t.windowMinutes > 0 ? `<span class="badge badge-gray">换乘窗口 ${t.windowMinutes} 分 · 最多 ${t.maxRides} 乘</span>` : '<span class="badge badge-gray">单次票（windowMinutes=0）</span>'}
      ${t.capDiscount > 0 ? `<span class="badge badge-warn">封顶减免 −${t.capDiscount} 分</span>` : ''}
    </div>
    <div class="ticket-rides">${t.rideIds.map((id) => `<span class="ride-chip">${esc(id)}</span>`).join('')}</div>
    <div class="ticket-money">
      <span>原价 <b>${t.price}</b> 分</span>
      <span class="charged">实收 <b>${t.charged}</b> 分 <span class="faint">${yuan(t.charged)}</span></span>
      <span class="discount">封顶减免 <b>${t.capDiscount}</b> 分</span>
      <span class="faint">本票计价前封顶剩余 ${t.capRemainingBefore} 分</span>
    </div>
  </div>`;
}

function greedyHtml(d) {
  const g = d.greedy;
  if (!g || !g.feasible) return '';
  const worse = g.total > d.total;
  const seq = g.tickets.map((t) => `${t.productId}[${t.rideIds.join('+')}]`).join(' → ');
  return `<div class="note ${worse ? 'warn' : 'info'}">
    <span class="note-code">GREEDY</span>
    <div><b>逐乘次贪心基线（对照，不是所选方案）</b><p>
      决策链：${esc(seq)}<br>
      贪心 ${g.ticketCount} 张 · 原价 ${g.rawTotal} 分 · 封顶后实收 <b>${g.total}</b> 分；
      全局最优实收 <b>${d.total}</b> 分（[${(d.optimalMeta ? d.optimalMeta.productSeq : []).join(', ')}]，${d.optimalMeta ? d.optimalMeta.ticketCount : '?'} 张，原价 ${d.optimalMeta ? d.optimalMeta.rawTotal : '—'} 分）。
      ${worse ? `贪心最终多收 ${g.total - d.total} 分。` : `封顶把最终总额拉平，但贪心原价多 ${g.rawTotal - (d.optimalMeta ? d.optimalMeta.rawTotal : d.total)} 分、把可合并的换乘拆成更贵单票；提高封顶后差距会显现。`}
    </p></div></div>`;
}

function dayHtml(d, cap) {
  const attr = new Map();
  for (const t of d.tickets) for (const id of t.rideIds) attr.set(id, t);
  const eligCharged = d.tickets.filter((t) => t.capEligible).reduce((s, t) => s + t.charged, 0);
  const pct = cap > 0 ? Math.min(100, Math.round((eligCharged / cap) * 100)) : (eligCharged > 0 ? 100 : 0);
  const triggered = d.tickets.find((t) => t.capDiscount > 0);

  const rows = d.rides.map((r) => {
    const t = attr.get(r.id);
    const color = t ? ticketColor(t.productId) : 'var(--danger)';
    return `<li class="ride-row ${t ? 'covered' : ''}">
      <span class="ride-time">${clockOf(r.minute)}</span>
      <span class="ride-dot" style="border-color:${color};background:${color}22"></span>
      <div class="ride-main"><span class="ride-id">${esc(r.id)}</span>
        <span class="ride-meta">minute ${r.minute} · ${esc(r.system)}</span></div>
      <div class="ride-attr">${t
        ? `<div><span class="ticket-tag" style="color:${color}">${esc(t.productId)}</span> <span class="charged">实收 ${t.charged} 分</span>${t.capDiscount ? ` <span class="badge badge-warn">减${t.capDiscount}</span>` : ''}</div>`
        : '<span class="badge badge-danger">无票覆盖</span>'}</div>
    </li>`;
  }).join('');

  const tickets = d.tickets.length
    ? `<div class="ticket-list">${d.tickets.map(ticketCardHtml).join('')}</div>`
    : '<div class="error-banner" style="margin:0">该服务日没有合法票组合。</div>';

  return `<section class="card day-card">
    <div class="day-head">
      <div>
        <div class="day-title">服务日 #${d.serviceDay} <span class="badge badge-brand">${d.clockStart} 为 04:00 分界</span></div>
        <div class="day-range">绝对分钟区间 [${d.startMinute}, ${d.endMinute}) · 日内时钟 ${d.clockStart}–${d.clockEnd} · ${d.rides.length} 个乘次（按 minute, id 排序）</div>
      </div>
      <div class="day-total"><div class="amount">${d.total === null ? '无法计价' : fen(d.total)}</div><div class="yuan">${d.total === null ? '' : yuan(d.total)}</div></div>
    </div>
    <div class="cap-meter">
      <div class="cap-labels"><span>每日封顶 dailyCap = ${fen(cap)}（只累计 capEligible 票实收，按首乘次顺序归属）</span><span>合资格实收 ${fen(eligCharged)} / ${fen(cap)}</span></div>
      <div class="cap-track"><div class="cap-fill" style="width:${pct}%"></div></div>
      <div class="cap-note">${triggered
        ? `封顶触发票：「${esc(triggered.productId)}」覆盖 ${triggered.rideIds.join('、')}；原价 ${triggered.price} 分，触发前仅剩额度 ${triggered.capRemainingBefore} 分，故实收 ${triggered.charged} 分、减免 ${triggered.capDiscount} 分。`
        : '合资格票累计未超过 dailyCap，没有封顶减免。'}</div>
    </div>
    <div class="grid grid-2" style="margin-top:12px">
      <div>
        <h3>乘次时间轴</h3>
        <ul class="timeline">${rows}</ul>
      </div>
      <div>
        <h3>最终收费由哪些票覆盖</h3>
        ${tickets}
      </div>
    </div>
    ${(d.diagnostics || []).map(noteHtml).join('')}
    ${greedyHtml(d)}
  </section>`;
}

/* ---------------- 非法换乘显微镜 + 校验器 ---------------- */

function trapCardHtml(t, i) {
  return `<div class="trap-card">
    <div class="trap-head">
      <span class="ticket-pid" style="color:var(--danger)">${esc(t.productId)}</span>
      <span class="badge badge-danger">${esc(t.code)}</span>
      <span class="badge badge-gray">票面价 ${t.price} 分 · 拟覆盖 ${t.rideIds.join('、')}</span>
      <button class="btn btn-small" type="button" data-act="check-trap" data-i="${i}">放入校验器复核</button>
    </div>
    <div class="small muted" style="margin-top:6px">minute ${t.minutes.join(' / ')}（日内时钟 ${t.minutes.map(clockOf).join(' / ')}）· system ${t.systems.join(' / ')}</div>
    <ul class="trap-reasons">${t.reasons.map((r) => `<li><b>${esc(r.code)}</b>：${esc(r.message)}</li>`).join('')}</ul>
  </div>`;
}

function checkerResultHtml(ev) {
  if (ev.ok) {
    return `<div class="note good"><span class="note-code">OK</span><div><b>该票方案合法，按规则计价 ${fen(ev.total)}（封顶减免 ${fen(ev.capApplied)}）</b>
      ${ev.tickets.map((t) => `<div class="small mono" style="margin-top:4px">${esc(t.productId)} [${t.rideIds.join(',')}] 原价 ${t.price} → 实收 <b>${t.charged}</b>${t.capDiscount ? `（封顶减免 ${t.capDiscount}）` : ''}${t.serviceDay !== undefined && t.serviceDay !== null ? ` · 服务日 #${t.serviceDay}` : ''}</div>`).join('')}
      </div></div>`;
  }
  const reasons = ev.diagnostics && ev.diagnostics.length ? ev.diagnostics : (ev.ticketChecks || []).flatMap((c) => c.reasons || []);
  return `<div class="note danger"><span class="note-code">INVALID</span><div><b>方案不合法，不能这样计价：</b>
    <ul class="trap-reasons" style="margin-bottom:0">${reasons.map((r) => `<li><b>${esc(r.code)}</b>：${esc(r.message)}</li>`).join('')}</ul></div></div>`;
}

function checkerHtml() {
  const v = currentVersion();
  const c = S.checker || { productId: null, startId: null, endId: null, result: null };
  const products = S.record.config.products;
  const rides = v.rides;
  const prodOpts = products.map((p) => `<option value="${esc(p.id)}" ${c.productId === p.id ? 'selected' : ''}>${esc(p.id)}（${p.price}分 · maxRides=${p.maxRides} · 窗口=${p.windowMinutes}）</option>`).join('');
  const rideOpts = (selected) => rides.map((r) => `<option value="${esc(r.id)}" ${selected === r.id ? 'selected' : ''}>${esc(r.id)} · ${clockOf(r.minute)} · minute ${r.minute} · ${esc(r.system)}</option>`).join('');
  return `<section class="section-title">自定义方案校验（真实 HTTP /api/evaluate）</section>
  <div class="card checker">
    <p class="muted small" style="margin-top:0">选择一个产品和一段<b>连续</b>乘次作为“一张票”，立即校验系统匹配、maxRides、换乘窗口严格截止与跨服务日。</p>
    <div class="checker-row">
      <label>产品<select id="checkProduct">${prodOpts}</select></label>
      <label>起始乘次<select id="checkStart">${rideOpts(c.startId)}</select></label>
      <label>结束乘次<select id="checkEnd">${rideOpts(c.endId)}</select></label>
      <button class="btn btn-primary" type="button" data-act="check-run">校验该票方案</button>
    </div>
    <div class="check-result">${c.result ? checkerResultHtml(c.result) : '<div class="muted small">尚未校验。可先点击上方非法候选的“放入校验器复核”。</div>'}</div>
  </div>`;
}

function trapsHtml(traps) {
  return `<section class="section-title">非法换乘显微镜：看似便宜的方案为何不合法</section>
    ${traps.length
      ? traps.slice(0, 8).map((t, i) => trapCardHtml(t, i)).join('')
      : '<div class="card muted">当前版本没有检测到“系统匹配但窗口/跨日/张数不合法”的多乘次候选。</div>'}
    ${checkerHtml()}`;
}

/* ---------------- 编辑视图 ---------------- */

function editHtml() {
  const rows = S.draft.map((r, i) => `
    <tr>
      <td style="min-width:130px"><input data-ride-field="id" data-i="${i}" value="${esc(r.id)}" aria-label="乘次 id"></td>
      <td style="min-width:150px"><input data-ride-field="minute" data-i="${i}" type="number" step="1" value="${r.minute === null || r.minute === undefined ? '' : r.minute}" aria-label="minute">
        <div class="small faint">${Number.isInteger(Number(r.minute)) ? `日内 ${clockOf(Number(r.minute))}` : '需整数'}</div></td>
      <td style="min-width:130px"><input class="sys" data-ride-field="system" data-i="${i}" list="system-options" value="${esc(r.system)}" aria-label="system"></td>
      <td><button class="btn btn-small btn-danger-text" type="button" data-act="edit-remove" data-i="${i}">删除</button></td>
    </tr>`).join('');
  const systems = [...new Set(S.record.config.products.flatMap((p) => p.systems))];
  const nextVersion = S.record.versions.length + 1;
  return `<section class="card">
    <div class="card-head">
      <div>
        <h2>增删 / 更正乘次（草稿）</h2>
        <div class="muted small">编辑只驱动下方实时试算；点击保存才会在服务端追加 v${nextVersion} 并冻结该版解释，旧版本与其他服务日的解释不会被改写。</div>
      </div>
      <div class="editor-actions" style="margin:0">
        <button class="btn" type="button" data-act="edit-add">＋ 新增乘次</button>
        <button class="btn btn-primary" type="button" id="saveDraftBtn" data-act="edit-save">保存为更正版本 v${nextVersion}</button>
        <button class="btn" type="button" data-act="edit-cancel">取消</button>
      </div>
    </div>
    <datalist id="system-options">${systems.map((s) => `<option value="${esc(s)}"></option>`).join('')}</datalist>
    <div class="editor-table-wrap" style="margin-top:14px">
      <table class="data">
        <thead><tr><th>稳定 id</th><th>绝对 minute（04:00 分界取 serviceDayStartMinute=${S.record.config.serviceDayStartMinute}）</th><th>system</th><th></th></tr></thead>
        <tbody>${rows}</tbody>
      </table>
    </div>
    <div class="preview-box" id="previewPanel">${previewPanelHtml()}</div>
  </section>`;
}

function previewPanelHtml() {
  const p = S.preview;
  if (!p) return '<div class="muted small">修改任意字段后自动试算（防抖约 350ms，调用 POST /api/preview）…</div>';
  if (p.total === null) {
    return `<div class="error-banner"><b>当前草稿无法计价</b><ul style="margin:6px 0 0;padding-left:20px">${p.errors.map((e) => `<li>${esc(e.message || e.code)}</li>`).join('')}</ul></div>`;
  }
  return `<h3>草稿实时试算：合计 ${fen(p.total)} · 封顶减免 ${fen(p.capApplied)}</h3>
    ${p.days.map((d) => `<div class="preview-day">
      <div class="small" style="margin-bottom:6px"><b>服务日 #${d.serviceDay}</b> · ${d.rides.length} 乘次 · 应收 <b>${fen(d.total)}</b> · capApplied ${fen(d.capApplied)}</div>
      <div class="ticket-list">${d.tickets.map(ticketCardHtml).join('') || '<span class="badge badge-danger">无合法票</span>'}</div>
      ${(d.diagnostics || []).filter((n) => n.code === 'CAP_REACHED').map(noteHtml).join('')}
    </div>`).join('')}`;
}

function renderPreviewPanel() {
  const el = $('#previewPanel');
  if (el) el.innerHTML = previewPanelHtml();
}

function schedulePreview() {
  clearTimeout(previewTimer);
  const seq = ++S.previewSeq;
  previewTimer = setTimeout(() => runPreview(seq), 350);
}

async function runPreview(seq) {
  if (S.mode !== 'edit' || !S.draft) return;
  const panel = $('#previewPanel');
  if (panel) panel.innerHTML = '<div class="muted small">试算中…</div>';
  try {
    const rides = S.draft.map((r) => ({
      id: r.id,
      minute: r.minute === '' || r.minute === null || r.minute === undefined ? null : Number(r.minute),
      system: r.system,
    }));
    const res = await api('/api/preview', { method: 'POST', body: JSON.stringify({ config: S.record.config, rides }) });
    if (seq !== S.previewSeq) return;
    S.preview = res;
    renderPreviewPanel();
  } catch (err) {
    if (seq === S.previewSeq && panel) panel.innerHTML = `<div class="note danger"><span class="note-code">ERR</span><div>${esc(err.message)}</div></div>`;
  }
}

async function saveDraft() {
  const btn = $('#saveDraftBtn');
  if (btn) { btn.disabled = true; btn.textContent = '保存中…'; }
  try {
    const rides = S.draft.map((r) => ({ id: String(r.id).trim(), minute: Number(r.minute), system: String(r.system).trim() }));
    if (rides.some((r) => !r.id || !Number.isInteger(r.minute) || !r.system)) {
      throw new Error('每行都需要非空 id、整数 minute 与非空 system');
    }
    const res = await api(`/api/records/${encodeURIComponent(S.record.id)}/correct`, {
      method: 'POST',
      body: JSON.stringify({ rides, note: `页面更正（${new Date().toLocaleString('zh-CN')}）` }),
    });
    toast(`已保存为新版本 v${res.version.version}，解释已随版本冻结`);
    await openRecord(S.record.id);
  } catch (err) {
    toast(err.message, true);
    if (btn) { btn.disabled = false; btn.textContent = `保存为更正版本 v${S.record.versions.length + 1}`; }
  }
}

/* ---------------- 对比视图 ---------------- */

function compareHtml() {
  const vs = S.record.versions;
  const opts = (selected) => vs.map((v) => `<option value="${v.version}" ${selected === v.version ? 'selected' : ''}>v${v.version} · ${esc(v.note || '')}</option>`).join('');
  return `<section class="card">
    <div class="compare-controls">
      <label>旧版本 A<select id="cmpA">${opts(S.compareA)}</select></label>
      <label>新版本 B<select id="cmpB">${opts(S.compareB)}</select></label>
      <button class="btn btn-primary" type="button" data-act="compare-run">生成并排对比</button>
      <span class="small muted">${S.compareData ? `当前对比：v${S.compareData.oldVersion} → v${S.compareData.newVersion}` : '选择两版后点击生成'}</span>
    </div>
    ${S.compareData ? compareBodyHtml(S.compareData) : '<div class="empty">还没有对比结果。</div>'}
  </section>`;
}

function attrText(a) {
  if (!a) return '<span class="faint">—（乘次不存在）</span>';
  return `<span class="mono">${esc(a.productId)}</span> [${a.ticketRideIds.map(esc).join(',')}] · 实收 ${a.charged} 分${a.capDiscount ? ` · 封顶减 ${a.capDiscount}` : ''}`;
}

function versionColumnHtml(v, label) {
  return `<div class="version-col">
    <h3>${label} · v${v.version} <span class="muted small">${esc(v.note || '')}</span></h3>
    ${v.analysis.days.map((d) => `
      <div class="small" style="margin:10px 0 4px"><b>服务日 #${d.serviceDay}</b> · ${d.rides.length} 乘次 · 合计 <b>${d.total === null ? '无法计价' : fen(d.total)}</b> · 封顶减免 ${fen(d.capApplied)}</div>
      ${d.tickets.map((t) => `<div class="compact-ticket">
        <span><span class="ticket-pid" style="color:${ticketColor(t.productId)}">${esc(t.productId)}</span>
          <span class="ride-chip" style="background:#f1f4fb;color:var(--ink-soft)">${t.rideIds.map(esc).join(',')}</span></span>
        <span class="mono">${t.charged} 分${t.capDiscount ? ` <span class="badge badge-warn">减${t.capDiscount}</span>` : ''}</span>
      </div>`).join('') || '<div class="muted small">无合法票</div>'}`).join('')}
  </div>`;
}

function compareBodyHtml(c) {
  const va = S.record.versions.find((v) => v.version === c.oldVersion);
  const vb = S.record.versions.find((v) => v.version === c.newVersion);
  const statusLabel = { added: '新增', removed: '删除', corrected: '更正', unchanged: '未变' };
  return `
    <div class="note info"><span class="note-code">SUMMARY</span><div>
      新增 <b>${c.summary.added}</b> · 删除 <b>${c.summary.removed}</b> · 字段更正 <b>${c.summary.corrected}</b>；
      <b style="color:var(--warn)">覆盖归属变化 ${c.summary.coverageChanged}</b> 乘次 ·
      <b style="color:var(--brand)">封顶归属变化 ${c.summary.capChanged}</b> 乘次。
      受影响乘次：<span class="mono">${c.summary.affectedRideIds.map(esc).join('、') || '无'}</span>
    </div></div>
    <h3>服务日金额变化</h3>
    <div class="editor-table-wrap"><table class="data">
      <thead><tr><th>服务日</th><th>A 合计</th><th>B 合计</th><th>差额(B−A)</th><th>A 封顶减免</th><th>B 封顶减免</th></tr></thead>
      <tbody>${c.dayDiffs.map((d) => `<tr>
        <td class="mono">#${d.serviceDay}</td>
        <td class="mono">${d.before ? fen(d.before.total) : '—'}</td>
        <td class="mono">${d.after ? fen(d.after.total) : '—'}</td>
        <td class="mono">${d.totalDelta === null ? '—' : `${d.totalDelta > 0 ? '+' : ''}${d.totalDelta} 分`}</td>
        <td class="mono">${d.before ? d.before.capApplied : '—'}</td>
        <td class="mono">${d.after ? d.after.capApplied : '—'}</td></tr>`).join('')}
      </tbody></table></div>
    <h3>两版收费归属并排</h3>
    <div class="compare-grid">${versionColumnHtml(va, '旧版 A')}${versionColumnHtml(vb, '新版 B')}</div>
    <h3>乘次级影响（黄色行 = 覆盖或封顶归属变化，含更正引发的后续乘次级联）</h3>
    <div class="editor-table-wrap"><table class="data">
      <thead><tr><th>乘次</th><th>状态</th><th>字段变化</th><th>A 收费归属</th><th>B 收费归属</th><th>影响标记</th></tr></thead>
      <tbody>${c.rideChanges.map((r) => {
        const hit = r.coverageChanged || r.capChanged;
        const changeTxt = r.status === 'corrected' ? Object.entries(r.fields).map(([k, f]) => `${k}: ${f.from} → ${f.to}`).join('；') : '';
        return `<tr class="${hit ? 'row-hit' : ''}">
          <td class="mono"><b>${esc(r.rideId)}</b></td>
          <td class="status-${r.status}">${statusLabel[r.status]}</td>
          <td class="small">${esc(changeTxt)}</td>
          <td class="small">${attrText(r.before)}</td>
          <td class="small">${attrText(r.after)}</td>
          <td>${r.coverageChanged ? '<span class="badge badge-warn">覆盖变</span> ' : ''}${r.capChanged ? '<span class="badge badge-brand">封顶变</span>' : ''}${hit ? '' : '<span class="faint small">—</span>'}</td>
        </tr>`;
      }).join('')}</tbody></table></div>`;
}

async function runCompare() {
  const a = Number(($('#cmpA') && $('#cmpA').value) || S.compareA);
  const b = Number(($('#cmpB') && $('#cmpB').value) || S.compareB);
  S.compareA = a;
  S.compareB = b;
  try {
    const res = await api(`/api/records/${encodeURIComponent(S.record.id)}/compare?a=${a}&b=${b}`);
    S.compareData = res.compare;
    render();
  } catch (err) { toast(err.message, true); }
}

/* ---------------- 校验器动作 ---------------- */

async function executeChecker({ productId, startId, endId }) {
  const v = currentVersion();
  const rides = v.rides;
  const i0 = rides.findIndex((r) => r.id === startId);
  const i1 = rides.findIndex((r) => r.id === endId);
  if (i0 < 0 || i1 < 0) { toast('请选择有效的起止乘次', true); return; }
  const [lo, hi] = [Math.min(i0, i1), Math.max(i0, i1)];
  const sliceIds = rides.slice(lo, hi + 1).map((r) => r.id);
  S.checker = { productId, startId, endId, result: null };
  render();
  try {
    const ev = await api('/api/evaluate', {
      method: 'POST',
      body: JSON.stringify({ config: S.record.config, rides: v.rides, partial: true, plan: [{ productId, rideIds: sliceIds }] }),
    });
    S.checker.result = ev;
    render();
  } catch (err) {
    S.checker.result = { ok: false, diagnostics: [{ code: 'REQUEST_FAILED', message: err.message }] };
    render();
  }
}

function runCheckerFromForm() {
  const productId = $('#checkProduct').value;
  const startId = $('#checkStart').value;
  const endId = $('#checkEnd').value;
  executeChecker({ productId, startId, endId });
}

/* ---------------- 事件绑定 ---------------- */

$('#recordSelect').addEventListener('change', (e) => { if (e.target.value) openRecord(e.target.value); });
$('#newRecordBtn').addEventListener('click', createFixtureRecord);
$('#reloadBtn').addEventListener('click', reloadCurrent);
$$('.mode-btn').forEach((b) => b.addEventListener('click', () => setMode(b.dataset.mode)));

document.addEventListener('click', async (e) => {
  const btn = e.target.closest('[data-act]');
  if (!btn) return;
  const act = btn.dataset.act;
  try {
    if (act === 'chip-version') {
      S.viewVersion = Number(btn.dataset.v);
      S.mode = 'view';
      render();
    } else if (act === 'goto-edit') {
      setMode('edit');
    } else if (act === 'edit-add') {
      const sys = S.record.config.products[0].systems[0];
      S.draft.push({ id: `u-${Date.now().toString(36)}-${Math.random().toString(36).slice(2, 6)}`, minute: 480, system: sys });
      render();
      schedulePreview();
    } else if (act === 'edit-remove') {
      S.draft.splice(Number(btn.dataset.i), 1);
      render();
      schedulePreview();
    } else if (act === 'edit-save') {
      await saveDraft();
    } else if (act === 'edit-cancel') {
      setMode('view');
    } else if (act === 'compare-run') {
      await runCompare();
    } else if (act === 'check-run') {
      runCheckerFromForm();
    } else if (act === 'check-trap') {
      const t = S.trapList[Number(btn.dataset.i)];
      if (t) await executeChecker({ productId: t.productId, startId: t.rideIds[0], endId: t.rideIds[t.rideIds.length - 1] });
    }
  } catch (err) {
    toast(err.message || String(err), true);
  }
});

document.addEventListener('input', (e) => {
  const el = e.target.closest('[data-ride-field]');
  if (!el || !S.draft) return;
  const i = Number(el.dataset.i);
  const field = el.dataset.rideField;
  if (!S.draft[i]) return;
  if (field === 'minute') S.draft[i].minute = el.value === '' ? '' : Number(el.value);
  else S.draft[i][field] = el.value;
  schedulePreview();
});

init().catch((err) => {
  $('#main').innerHTML = `<div class="error-banner">应用初始化失败：${esc(err.message)}</div>`;
  console.error(err);
});

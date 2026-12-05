/* 论证推演练习台前端：原生 JavaScript + SVG，无外部依赖。
 * 论证结构的每一轮变更都通过 API 交给 Go 服务端保存；
 * 节点坐标只存在本浏览器 localStorage，不影响推演。 */
'use strict';

const SVG_NS = 'http://www.w3.org/2000/svg';
const NODE_W = 210;
const NODE_H = 64;
const TYPE_NAME = { evidence: '证据', claim: '主张', rule: '推理规则', exception: '例外' };
const STATUS_NAME = {
  established: '成立', refuted: '被驳倒', disputed: '有争议',
  undetermined: '未确定', withdrawn: '已撤回',
};
const BURDEN_NAME = { proponent: '提出方', opponent: '反对方', none: '暂无' };
const STATUS_STROKE = {
  established: '#2e7d32', refuted: '#c62828', disputed: '#ef6c00',
  undetermined: '#78909c', withdrawn: '#90a4ae',
};
const STATUS_FILL = {
  established: '#e8f5e9', refuted: '#ffebee', disputed: '#fff3e0',
  undetermined: '#eceff1', withdrawn: '#f5f7fa',
};

const state = {
  materials: null,
  session: null,
  viewRound: 0,
  connectMode: null,       // 'support' | 'attack' | null
  connectFrom: null,
  selectedNode: null,
  selectedEdge: null,
  scale: 1,
  layout: {},              // nodeId -> {x,y}，来自 localStorage
};

const $ = (id) => document.getElementById(id);
const banner = $('banner');

function showError(msg) {
  banner.textContent = msg;
  banner.classList.remove('hidden');
}
function clearBanner() { banner.classList.add('hidden'); }

async function api(path, options = {}) {
  const res = await fetch(path, {
    headers: { 'Content-Type': 'application/json' },
    ...options,
  });
  const body = await res.json().catch(() => ({}));
  if (!res.ok) throw new Error(body.error || `请求失败（${res.status}）`);
  return body;
}

function layoutKey() {
  return state.session ? `argmap.layout.${state.session.id}` : null;
}
function loadLayout() {
  state.layout = {};
  const key = layoutKey();
  if (!key) return;
  try { state.layout = JSON.parse(localStorage.getItem(key) || '{}'); } catch { state.layout = {}; }
}
function saveLayout() {
  const key = layoutKey();
  if (key) localStorage.setItem(key, JSON.stringify(state.layout));
}

function currentSnapshot() {
  if (!state.session) return null;
  return state.session.rounds[state.viewRound] || null;
}
function isLatestRound() {
  return state.session && state.viewRound === state.session.rounds.length - 1;
}
function nodeById(snap, id) { return snap.case.nodes.find((n) => n.id === id); }

/* ---------- 初始化 ---------- */
async function init() {
  state.materials = await api('/api/materials');
  renderRules();
  renderTemplateSelect();
  await refreshSessionList();
  bindUI();
}

function renderRules() {
  $('rules-list').innerHTML = state.materials.rules.map((r) => `<li>${escapeHTML(r)}</li>`).join('');
  $('disclaimer-text').textContent = state.materials.disclaimer;
  const sel = $('template-select');
  sel.innerHTML = state.materials.templates
    .map((t) => `<option value="${t.id}">${escapeHTML(t.title)}</option>`).join('');
}

function renderTemplateSelect() {
  const tpl = currentTemplate();
  $('guide-card').hidden = !tpl;
  if (!tpl) return;
  $('guide-list').innerHTML = tpl.guide.map((step, i) => `
    <li data-guide="${i}">
      <div>${escapeHTML(step.action.note || `第 ${step.round} 轮动作`)}</div>
      ${step.round === 0
        ? '<span class="hint">初始轮，新建练习时已保存。</span>'
        : '<button type="button" data-run-guide="' + i + '">执行该轮动作</button>'}
    </li>`).join('');
}

function currentTemplate() {
  const id = $('template-select').value;
  return state.materials.templates.find((t) => t.id === id) || null;
}

function bindUI() {
  $('template-select').addEventListener('change', renderTemplateSelect);
  $('btn-rules').addEventListener('click', () => $('rules-dialog').showModal());
  $('btn-new-session').addEventListener('click', createSession);

  $('mode-support').addEventListener('click', () => setConnectMode('support'));
  $('mode-attack').addEventListener('click', () => setConnectMode('attack'));
  $('mode-off').addEventListener('click', () => setConnectMode(null));

  $('add-node-form').addEventListener('submit', addNode);
  $('btn-zoom-in').addEventListener('click', () => setScale(state.scale + 0.15));
  $('btn-zoom-out').addEventListener('click', () => setScale(state.scale - 0.15));
  $('btn-zoom-reset').addEventListener('click', () => setScale(1));
  $('graph').addEventListener('wheel', onWheel, { passive: false });
  $('graph').addEventListener('click', onCanvasClick);

  $('guide-list').addEventListener('click', onGuideClick);
  $('timeline').addEventListener('click', onTimelineClick);
  $('detail-panel').addEventListener('click', onDetailClick);
  bindWindowPointer();
}

function setScale(s) {
  state.scale = Math.min(2, Math.max(0.5, Number(s.toFixed(2))));
  const snap = currentSnapshot();
  if (snap) renderGraph(snap);
}
function onWheel(e) {
  e.preventDefault();
  setScale(state.scale + (e.deltaY < 0 ? 0.08 : -0.08));
}

async function createSession() {
  clearBanner();
  const tpl = currentTemplate();
  try {
    state.session = await api('/api/sessions', {
      method: 'POST',
      body: JSON.stringify({ templateId: tpl.id, title: tpl.title }),
    });
    state.viewRound = state.session.rounds.length - 1;
    loadLayout();
    renderAll();
    await refreshSessionList();
  } catch (err) { showError(err.message); }
}

async function refreshSessionList() {
  const sessions = await api('/api/sessions');
  $('session-list').innerHTML = sessions.length
    ? sessions.map((s) => `
      <li><a data-session="${s.id}">${escapeHTML(s.title)}</a>
        <span class="hint">（${s.rounds} 轮 · ${STATUS_NAME[s.mainStatus] || '—'}）</span></li>`).join('')
    : '<li class="hint">还没有会话。</li>';
  $('session-list').querySelectorAll('a[data-session]').forEach((a) => {
    a.addEventListener('click', () => openSession(a.dataset.session));
  });
}

async function openSession(id) {
  clearBanner();
  try {
    state.session = await api(`/api/sessions/${id}`);
    state.viewRound = state.session.rounds.length - 1;
    state.selectedNode = null;
    state.selectedEdge = null;
    loadLayout();
    renderAll();
  } catch (err) { showError(err.message); }
}

/* ---------- 动作提交 ---------- */
async function submitAction(action, okMsg) {
  if (!state.session) { showError('请先新建练习会话。'); return; }
  try {
    await api(`/api/sessions/${state.session.id}/actions`, {
      method: 'POST', body: JSON.stringify(action),
    });
    state.session = await api(`/api/sessions/${state.session.id}`);
    state.viewRound = state.session.rounds.length - 1;
    state.selectedNode = null;
    state.selectedEdge = null;
    clearBanner();
    renderAll();
    await refreshSessionList();
  } catch (err) { showError(err.message); }
}

async function addNode(e) {
  e.preventDefault();
  const label = $('new-node-label').value.trim();
  if (!label) { showError('节点名称必填。'); return; }
  const id = `n_${Date.now().toString(36)}`;
  const node = {
    id,
    type: $('new-node-type').value,
    label,
    text: $('new-node-text').value.trim(),
    requireAll: $('new-node-require-all').checked,
    x: 120 + Math.random() * 260,
    y: 120 + Math.random() * 260,
  };
  await submitAction({ kind: 'add_node', node, note: `新增${TYPE_NAME[node.type]}节点「${label}」` });
  e.target.reset();
}

function setConnectMode(mode) {
  state.connectMode = mode;
  state.connectFrom = null;
  $('mode-support').classList.toggle('active', mode === 'support');
  $('mode-attack').classList.toggle('active', mode === 'attack');
  $('connect-hint').textContent = mode
    ? `连线模式（${mode === 'support' ? '支撑' : '反驳'}）：先点来源节点，再点目标节点。`
    : '';
  renderGraph(currentSnapshot());
}

async function onGuideClick(e) {
  const btn = e.target.closest('button[data-run-guide]');
  if (!btn) return;
  const tpl = currentTemplate();
  const step = tpl.guide[Number(btn.dataset.runGuide)];
  await submitAction({ ...step.action });
}

/* ---------- 时间线 ---------- */
function onTimelineClick(e) {
  const btn = e.target.closest('button[data-round]');
  if (!btn) return;
  state.viewRound = Number(btn.dataset.round);
  state.selectedNode = null;
  state.selectedEdge = null;
  renderAll();
}

/* ---------- 详情面板按钮 ---------- */
async function onDetailClick(e) {
  const btn = e.target.closest('button[data-act]');
  if (!btn) return;
  const snap = currentSnapshot();
  const act = btn.dataset.act;
  if (act === 'withdraw') {
    const n = nodeById(snap, state.selectedNode);
    await submitAction({ kind: 'withdraw_node', nodeId: n.id, note: `撤回${TYPE_NAME[n.type]}「${n.label}」` });
  } else if (act === 'restore') {
    const n = nodeById(snap, state.selectedNode);
    await submitAction({ kind: 'restore_node', nodeId: n.id, note: `恢复${TYPE_NAME[n.type]}「${n.label}」` });
  } else if (act === 'delete-node') {
    const n = nodeById(snap, state.selectedNode);
    if (!confirm(`删除节点「${n.label}」及其全部关系线？该操作会生成新一轮。`)) return;
    await submitAction({ kind: 'delete_node', nodeId: n.id, note: `删除节点「${n.label}」` });
  } else if (act === 'delete-edge') {
    await submitAction({ kind: 'delete_edge', edgeId: state.selectedEdge, note: '删除一条关系线' });
  } else if (act === 'save-node') {
    const n = nodeById(snap, state.selectedNode);
    await submitAction({
      kind: 'update_node',
      node: { ...n, label: $('edit-label').value.trim() || n.label, text: $('edit-text').value },
      note: '修改节点内容',
    });
  }
}

/* ---------- 总渲染 ---------- */
function renderAll() {
  const snap = currentSnapshot();
  if (!snap) return;
  renderTemplateSelect();
  renderGraph(snap);
  renderTimeline();
  renderRoundMeta(snap);
  renderNodeDetail(snap);
  renderEdgeDetail(snap);
  markGuideProgress();
}

function markGuideProgress() {
  const tpl = state.materials.templates.find((t) => t.id === state.session.templateId);
  if (!tpl) return;
  document.querySelectorAll('#guide-list li').forEach((li) => {
    li.classList.toggle('done', Number(li.dataset.guide) < state.session.rounds.length);
  });
}

function renderTimeline() {
  const rounds = state.session.rounds;
  $('timeline').innerHTML = rounds.map((r, i) => {
    const cls = ['round-btn'];
    if (i === state.viewRound) cls.push('current');
    if (i === rounds.length - 1) cls.push('latest');
    return `<button class="${cls.join(' ')}" data-round="${i}" title="${escapeHTML(r.note)}">第 ${i} 轮</button>`;
  }).join('');
}

function renderRoundMeta(snap) {
  $('session-title').textContent = state.session.title;
  const main = snap.mainClaim ? nodeById(snap, snap.mainClaim) : null;
  const mainRes = snap.results[snap.mainClaim];
  $('main-summary').innerHTML = main && mainRes
    ? `主主张「${escapeHTML(main.label)}」：${badge('status', mainRes.status)} ${badge('burden', mainRes.burden)}`
    : '本图未指定主主张。';
  const changes = (snap.changes || []).map((c) => `<li>${escapeHTML(c.text)}</li>`).join('');
  $('round-meta').innerHTML = `
    <div class="note">第 ${snap.round} 轮 · ${escapeHTML(snap.note)}</div>
    <div class="kv">${escapeHTML(snap.summary)}</div>
    <div class="kv"><b>本轮变更：</b>${changes ? `<ul>${changes}</ul>` : '无结构变更。'}</div>
    ${isLatestRound() ? '<p class="hint">当前为最新一轮，可以编辑图。</p>'
      : '<p class="hint">正在回看历史轮次（只读）；执行任意编辑会回到最新一轮并追加新轮。</p>'}`;
}

function badge(kind, value) {
  if (kind === 'status') return `<span class="badge ${value}">${STATUS_NAME[value]}</span>`;
  return `<span class="badge burden-${value}">举证责任：${BURDEN_NAME[value]}</span>`;
}

/* ---------- SVG 图 ---------- */
function posOf(n) {
  return state.layout[n.id] || { x: n.x, y: n.y };
}

function renderGraph(snap) {
  const vp = $('viewport');
  vp.replaceChildren();
  vp.setAttribute('transform', `scale(${state.scale})`);

  const edgeLayer = el('g');
  const nodeLayer = el('g');
  vp.append(edgeLayer, nodeLayer);

  snap.case.edges.forEach((ed) => edgeLayer.append(renderEdge(snap, ed)));
  snap.case.nodes.forEach((n) => nodeLayer.append(renderNode(snap, n)));
}

function el(name, attrs = {}) {
  const node = document.createElementNS(SVG_NS, name);
  for (const [k, v] of Object.entries(attrs)) node.setAttribute(k, v);
  return node;
}

function renderEdge(snap, ed) {
  const from = nodeById(snap, ed.from);
  const to = nodeById(snap, ed.to);
  if (!from || !to) return el('g');
  const p1 = posOf(from), p2 = posOf(to);
  const a = boundaryPoint(p1, p2), b = boundaryPoint(p2, p1);
  const res = snap.results[ed.to];
  const inert = res && (res.inertAttacks || []).some((x) => x.nodeId === ed.from);
  const bare = !inert && res && (res.bareExceptions || []).some((x) => x.nodeId === ed.from);
  const cls = ed.type === 'support' ? 'edge-support' : 'edge-attack';
  const g = el('g', { class: 'edge-group' + (state.selectedEdge === ed.id ? ' selected' : '') });
  const line = el('line', {
    x1: a.x, y1: a.y, x2: b.x, y2: b.y,
    class: `${cls}${inert || bare ? ' edge-inert' : ''}`,
    'marker-end': ed.type === 'support' ? 'url(#arrow-support)' : 'url(#arrow-attack)',
  });
  const hit = el('line', { x1: a.x, y1: a.y, x2: b.x, y2: b.y, class: 'edge-hit' });
  hit.addEventListener('click', (e) => {
    e.stopPropagation();
    state.selectedEdge = ed.id;
    state.selectedNode = null;
    renderAll();
  });
  const mid = { x: (a.x + b.x) / 2, y: (a.y + b.y) / 2 };
  const label = el('text', {
    x: mid.x, y: mid.y - 6, class: 'edge-label',
    fill: ed.type === 'support' ? '#2e7d32' : '#c62828',
    'text-anchor': 'middle',
  });
  label.textContent = ed.type === 'support'
    ? '支撑'
    : `反驳${inert ? '（无效）' : bare ? '（未证例外）' : ''}`;
  g.append(line, hit, label);
  return g;
}

function boundaryPoint(from, to) {
  // 求从 from 中心指向 to 的射线与 from 矩形边界的交点。
  const dx = to.x - from.x, dy = to.y - from.y;
  if (dx === 0 && dy === 0) return { x: from.x, y: from.y };
  const sx = dx === 0 ? Infinity : Math.abs((NODE_W / 2) / dx);
  const sy = dy === 0 ? Infinity : Math.abs((NODE_H / 2) / dy);
  const t = Math.min(sx, sy);
  return { x: from.x + dx * t, y: from.y + dy * t };
}

function renderNode(snap, n) {
  const pos = posOf(n);
  const res = snap.results[n.id];
  const status = n.withdrawn ? 'withdrawn' : res.status;
  const g = el('g', {
    class: 'node-group'
      + (state.selectedNode === n.id ? ' selected' : '')
      + (state.connectFrom === n.id ? ' connect-source' : ''),
    'data-node': n.id, transform: `translate(${pos.x},${pos.y})`,
  });
  const rect = el('rect', {
    x: -NODE_W / 2, y: -NODE_H / 2, width: NODE_W, height: NODE_H, rx: 10,
    class: 'node-rect' + (n.withdrawn ? ' withdrawn' : ''),
    fill: STATUS_FILL[status], stroke: STATUS_STROKE[status],
  });
  g.append(rect);

  const title = el('text', { x: -NODE_W / 2 + 10, y: -NODE_H / 2 + 20, class: 'node-label' });
  title.textContent = `【${TYPE_NAME[n.type]}】${truncate(n.label, 22)}`;
  g.append(title);

  const sub = el('text', { x: -NODE_W / 2 + 10, y: -NODE_H / 2 + 38, class: 'node-text' });
  sub.textContent = truncate(n.text || '（无说明）', 26);
  g.append(sub);

  const badges = el('text', { x: -NODE_W / 2 + 10, y: NODE_H / 2 - 8, class: 'node-badges', fill: STATUS_STROKE[status] });
  const flags = [STATUS_NAME[status]];
  if (res && res.inCycle) flags.push('循环');
  if (res && res.grounded && !n.withdrawn) flags.push('已接地');
  if (n.requireAll) flags.push('合取');
  badges.textContent = flags.join(' · ');
  g.append(badges);

  attachNodePointer(g, n);
  return g;
}

// 拖拽手势挂在 window 上：拖动会触发整图重渲染，节点上的监听会随之替换，
// 只有 window 级监听才能跨重渲染连续工作。
let drag = null;

function attachNodePointer(g, n) {
  g.addEventListener('pointerdown', (e) => {
    if (e.button !== 0) return;
    e.stopPropagation();
    const cur = posOf(n);
    drag = { id: n.id, startX: e.clientX, startY: e.clientY, ox: cur.x, oy: cur.y, moved: false };
  });
}

function bindWindowPointer() {
  window.addEventListener('pointermove', (e) => {
    if (!drag) return;
    const dx = (e.clientX - drag.startX) / state.scale;
    const dy = (e.clientY - drag.startY) / state.scale;
    if (Math.abs(e.clientX - drag.startX) + Math.abs(e.clientY - drag.startY) > 4) drag.moved = true;
    state.layout[drag.id] = { x: drag.ox + dx, y: drag.oy + dy };
    const snap = currentSnapshot();
    if (snap) renderGraph(snap);
  });
  window.addEventListener('pointerup', () => {
    if (!drag) return;
    const d = drag;
    drag = null;
    saveLayout();
    if (d.moved) return; // 拖拽结束不当作点击
    const snap = currentSnapshot();
    const n = snap && nodeById(snap, d.id);
    if (n) handleNodeClick(n);
  });
}

function onCanvasClick(e) {
  if (e.target.id === 'graph' || e.target.id === 'viewport') {
    state.selectedNode = null;
    state.selectedEdge = null;
    state.connectFrom = null;
    renderAll();
  }
}

function handleNodeClick(n) {
  if (state.connectMode) {
    if (!state.connectFrom) {
      state.connectFrom = n.id;
      $('connect-hint').textContent = `已选来源「${n.label}」，再点目标节点完成${state.connectMode === 'support' ? '支撑' : '反驳'}连线。`;
      renderGraph(currentSnapshot());
      return;
    }
    if (state.connectFrom === n.id) { showError('不能连接节点自身。'); return; }
    const snap = currentSnapshot();
    const from = nodeById(snap, state.connectFrom);
    submitAction({
      kind: 'add_edge',
      edge: { id: `edge_${Date.now().toString(36)}`, type: state.connectMode, from: from.id, to: n.id },
      note: `添加${state.connectMode === 'support' ? '支撑' : '反驳'}关系：${from.label} → ${n.label}`,
    });
    setConnectMode(null);
    return;
  }
  state.selectedNode = n.id;
  state.selectedEdge = null;
  renderAll();
}

/* ---------- 详情面板 ---------- */
function renderNodeDetail(snap) {
  const card = $('node-detail-card');
  if (!state.selectedNode) { card.hidden = true; return; }
  const n = nodeById(snap, state.selectedNode);
  const res = snap.results[n.id];
  card.hidden = false;
  const editable = isLatestRound() && !n.withdrawn;
  $('node-detail').innerHTML = `
    <div class="kv">${badge('status', res.status)} ${badge('burden', res.burden)}</div>
    <div class="kv"><b>类型：</b>${TYPE_NAME[n.type]}${n.requireAll ? '（合取节点：全部前提接地才成立）' : ''}</div>
    <div class="kv"><b>接地：</b>${res.grounded ? '是' : '否'}　<b>循环成员：</b>${res.inCycle ? '是' : '否'}　<b>撤回：</b>${n.withdrawn ? '是' : '否'}</div>
    <div class="kv"><b>推演说明</b><ul class="reasons">${res.reasons.map((x) => `<li>${escapeHTML(x)}</li>`).join('')}</ul></div>
    ${basisBlock('有效支撑', res.effectiveSupports)}
    ${basisBlock('有效反驳', res.effectiveAttacks)}
    ${basisBlock('未证例外（不转移责任）', res.bareExceptions)}
    ${basisBlock('无效反驳（来源未接地）', res.inertAttacks)}
    ${isLatestRound() ? `
      <hr>
      <label class="kv">名称 <input id="edit-label" value="${escapeAttr(n.label)}"></label>
      <label class="kv">说明 <textarea id="edit-text" rows="2">${escapeHTML(n.text)}</textarea></label>
      <div class="row">
        <button data-act="save-node" ${editable ? '' : 'disabled'}>保存内容（新一轮）</button>
        ${n.withdrawn
          ? `<button data-act="restore">恢复节点</button>`
          : `<button class="danger" data-act="withdraw">撤回节点</button>`}
        <button class="danger" data-act="delete-node">删除</button>
      </div>` : ''}`;
}

function basisBlock(title, list) {
  if (!list || list.length === 0) return '';
  return `<div class="kv"><b>${title}：</b><ul class="basis-list">${
    list.map((b) => {
      const path = (b.path || []).map((id) => {
        const snap = currentSnapshot();
        const nn = nodeById(snap, id);
        return nn ? nn.label : id;
      }).join(' → ');
      return `<li>【${TYPE_NAME[b.type] || b.type}】${escapeHTML(b.label)}${path ? ` <span class="path">证据链：${escapeHTML(path)}</span>` : ''}</li>`;
    }).join('')}</ul></div>`;
}

function renderEdgeDetail(snap) {
  const card = $('edge-detail-card');
  if (!state.selectedEdge) { card.hidden = true; return; }
  const ed = snap.case.edges.find((x) => x.id === state.selectedEdge);
  if (!ed) { card.hidden = true; return; }
  card.hidden = false;
  const from = nodeById(snap, ed.from), to = nodeById(snap, ed.to);
  $('edge-detail').innerHTML = `
    <div class="kv"><b>${ed.type === 'support' ? '支撑关系' : '反驳关系'}</b></div>
    <div class="kv">「${escapeHTML(from.label)}」 → 「${escapeHTML(to.label)}」</div>
    ${ed.note ? `<div class="kv">${escapeHTML(ed.note)}</div>` : ''}
    ${isLatestRound() ? '<button class="danger" data-act="delete-edge">删除该关系线（新一轮）</button>' : ''}`;
}

/* ---------- 工具 ---------- */
function escapeHTML(s) {
  return String(s ?? '').replace(/[&<>"']/g, (c) =>
    ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
}
function escapeAttr(s) { return escapeHTML(s); }
function truncate(s, n) { s = String(s || ''); return s.length > n ? s.slice(0, n) + '…' : s; }

init().catch((err) => showError(err.message));

/* 消防社团搜索演练台前端：纯 JavaScript + SVG，无外部依赖。
 * 所有领域判定（绳链可达性、搜索来源、交叉检测）都在 Go 后端完成，
 * 本文件负责渲染视图、收集教员/学生操作并播放交叉演练脚本。 */
'use strict';

let state = null;
let selectedTeamId = 'team-1';
let demoRunning = false;
let toastTimer = null;

const $ = (sel, root = document) => root.querySelector(sel);

const SVG_NS = 'http://www.w3.org/2000/svg';

function esc(s) {
  return String(s == null ? '' : s).replace(/[&<>"']/g, (c) => ({
    '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;',
  }[c]));
}

function sleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

async function postJSON(path, body) {
  const res = await fetch(path, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(body || {}),
  });
  let data = null;
  try { data = await res.json(); } catch (_) { /* 非 JSON 响应 */ }
  if (!res.ok) {
    const msg = (data && data.error && data.error.message) || `请求失败（HTTP ${res.status}）`;
    const err = new Error(msg);
    err.code = data && data.error && data.error.code;
    throw err;
  }
  return data;
}

async function refresh() {
  const res = await fetch('/api/state', { cache: 'no-store' });
  if (!res.ok) throw new Error(`无法读取演练状态（HTTP ${res.status}）`);
  state = await res.json();
  render();
}

/* 调用动作接口并用返回的新快照重绘；成功时可选提示。 */
async function callAction(path, body, okMessage) {
  const view = await postJSON(path, body);
  state = view;
  render();
  if (okMessage) toast(okMessage, 'ok');
  return view;
}

function toast(message, type = 'info', ms = 3400) {
  const el = $('#toast');
  el.textContent = message;
  el.className = `toast show ${type}`;
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => el.classList.remove('show'), ms);
}

/* ---------------- 数据索引 ---------------- */

function nodeById(id) {
  return state.scenario.nodes.find((n) => n.id === id);
}
function edgeById(id) {
  return state.scenario.edges.find((e) => e.id === id);
}
function teamById(id) {
  return state.teams.find((t) => t.id === id);
}
function escapeOf(teamId) {
  return state.escapes.find((e) => e.teamId === teamId) || null;
}
function doorLabel(e) {
  return (e && e.door && e.door.label) || (e && e.id) || '门';
}

/* ---------------- 总渲染 ---------------- */

function render() {
  if (!state) return;
  renderHeader();
  renderLegend();
  renderMap();
  renderEscapePanel();
  renderTeamPanel();
  renderDoorPanel();
  renderCrossPanel();
  renderLog();
  renderMapHint();
}

function renderHeader() {
  $('#round-badge').textContent = `第 ${state.round.number} 轮`;
  $('#notice').textContent = state.notice || '';
  $('#subtitle').textContent = `${state.scenario.title} ｜ Go 标准库 + JavaScript + SVG`;
  document.title = `第 ${state.round.number} 轮 · 消防搜索演练台`;
}

function renderLegend() {
  const items = state.teams.map((t, i) => {
    const style = i === 1 ? 'background:repeating-linear-gradient(90deg,' + t.color + ' 0 7px,transparent 7px 12px)'
      : i === 2 ? `background:radial-gradient(${t.color} 2.5px, transparent 3px);background-size:8px 4px`
        : `background:${t.color}`;
    return `<span class="legend-item"><i class="lg-line" style="${style}"></i>${esc(t.name.split('（')[0])}绳链</span>`;
  });
  items.push('<span class="legend-item"><i class="lg-door open"></i>门开启</span>');
  items.push('<span class="legend-item"><i class="lg-door closed"></i>门关闭</span>');
  items.push('<span class="legend-item"><i class="lg-dot" style="background:#2f9e44"></i>已搜来源点</span>');
  $('#legend').innerHTML = items.join('');
}

/* ---------------- SVG 地图 ---------------- */

function renderMap() {
  const svg = $('#map');
  svg.setAttribute('viewBox', state.scenario.viewBox || '0 0 1060 700');
  svg.innerHTML = [
    layerRoomShells(),
    layerPassages(),
    layerRopes(),
    layerCrossMarkers(),
    layerRoomOverlay(),
    layerDoors(),
    layerNodes(),
    layerHints(),
    layerTeams(),
  ].join('');
}

function marksByRoom() {
  const map = new Map();
  for (const m of state.marks) {
    if (m.round !== state.round.number) continue;
    if (!map.has(m.roomId)) map.set(m.roomId, []);
    map.get(m.roomId).push(m);
  }
  return map;
}

function layerRoomShells() {
  let out = '<g class="layer-rooms">';
  for (const n of state.scenario.nodes) {
    if (n.kind !== 'room' || !n.rect) continue;
    out += `<g class="room-group" data-node="${esc(n.id)}">`;
    out += `<rect class="room-rect" x="${n.rect.x}" y="${n.rect.y}" width="${n.rect.w}" height="${n.rect.h}" rx="14"/>`;
    out += `</g>`;
  }
  return out + '</g>';
}

function layerRoomOverlay() {
  const byRoom = marksByRoom();
  let out = '<g class="layer-room-overlay">';
  for (const n of state.scenario.nodes) {
    if (n.kind !== 'room' || !n.rect) continue;
    const name = (state.scenario.rooms.find((r) => r.id === n.id) || {}).name || n.label;
    const cx = n.rect.x + n.rect.w / 2;
    out += `<text class="room-name" x="${cx}" y="${n.rect.y + 28}" text-anchor="middle">${esc(name)}</text>`;
    const marks = byRoom.get(n.id) || [];
    if (marks.length > 0) {
      const pillW = 64;
      out += `<g transform="translate(${n.rect.x + n.rect.w - 10},${n.rect.y + 16})">`;
      out += `<rect class="searched-pill" x="${-pillW}" y="-13" width="${pillW}" height="24" rx="12"/>`;
      out += `<text class="searched-text" x="${-pillW / 2}" y="4" text-anchor="middle">已搜 ${marks.length}</text>`;
      out += `</g>`;
      marks.forEach((m, i) => {
        const t = teamById(m.teamId);
        const dx = n.rect.x + 16 + i * 20;
        const dy = n.rect.y + n.rect.h - 14;
        out += `<circle class="room-dot" cx="${dx}" cy="${dy}" r="7" fill="${t ? t.color : '#888'}">`;
        out += `<title>${esc(t ? t.name : m.teamId)} 在第 ${m.round} 轮标记「${esc(name)}」</title></circle>`;
      });
    }
  }
  return out + '</g>';
}

function layerPassages() {
  let out = '<g class="layer-passages">';
  for (const e of state.scenario.edges) {
    const a = nodeById(e.from);
    const b = nodeById(e.to);
    if (!a || !b) continue;
    out += `<line class="passage-band" x1="${a.x}" y1="${a.y}" x2="${b.x}" y2="${b.y}"/>`;
    if (e.kind === 'corridor') {
      out += `<line class="passage-axis" x1="${a.x}" y1="${a.y}" x2="${b.x}" y2="${b.y}"/>`;
    }
  }
  return out + '</g>';
}

function ropePoints(t) {
  if (!t.rope || t.rope.length === 0) return '';
  const first = nodeById(t.rope[0].from);
  const pts = [`${first.x},${first.y}`];
  for (const seg of t.rope) {
    const b = nodeById(seg.to);
    pts.push(`${b.x},${b.y}`);
  }
  return pts.join(' ');
}

function layerRopes() {
  let out = '<g class="layer-ropes">';
  state.teams.forEach((t, idx) => {
    if (!t.rope || t.rope.length === 0) return;
    const pts = ropePoints(t);
    const selected = t.id === selectedTeamId ? ' rope-selected' : '';
    const dash = idx === 1 ? ' stroke-dasharray="13 7"' : idx === 2 ? ' stroke-dasharray="2 7"' : '';
    out += `<polyline class="rope-halo${selected}" points="${pts}"/>`;
    out += `<polyline class="rope-line${selected}" style="stroke:${t.color}"${dash} points="${pts}"/>`;
  });
  return out + '</g>';
}

function layerCrossMarkers() {
  const edgeMap = new Map();
  for (const c of state.crossings) {
    for (const s of c.sharedEdges) edgeMap.set(s.edgeId, s);
  }
  let out = '<g class="layer-cross">';
  for (const s of edgeMap.values()) {
    const a = nodeById(s.fromId);
    const b = nodeById(s.toId);
    if (!a || !b) continue;
    const mx = (a.x + b.x) / 2;
    const my = (a.y + b.y) / 2;
    out += `<g class="cross-marker" transform="translate(${mx},${my})">`;
    out += `<title>绳链交叉/共用段：${esc(s.label)}（${esc(s.fromLabel)} ↔ ${esc(s.toLabel)}）</title>`;
    out += `<circle class="cross-circle" r="12"/>`;
    out += `<text class="cross-text" y="3.5" text-anchor="middle">交叉</text>`;
    out += `</g>`;
  }
  return out + '</g>';
}

function layerDoors() {
  let out = '<g class="layer-doors">';
  for (const e of state.scenario.edges) {
    if (e.kind !== 'door' || !e.door) continue;
    const closed = !!state.doors[e.id];
    const d = e.door;
    const a = nodeById(e.from);
    const b = nodeById(e.to);
    let nx = 0;
    let ny = 1;
    if (a && b) {
      const dx = b.x - a.x;
      const dy = b.y - a.y;
      const len = Math.hypot(dx, dy) || 1;
      nx = -dy / len;
      ny = dx / len;
    }
    const bar = 16;
    const w = Math.max(46, d.label.length * 13 + 14) + (closed ? 14 : 0);
    const text = `${d.label}${closed ? '·关' : ''}`;
    out += `<g class="door-group ${closed ? 'door-closed' : 'door-open'}" data-door="${esc(e.id)}" ` +
      `tabindex="0" role="button" aria-label="${esc(d.label)}：${closed ? '已关闭，点击开启' : '开启中，点击关闭'}">`;
    out += `<circle class="door-hit" cx="${d.x}" cy="${d.y}" r="22"/>`;
    out += `<line class="door-bar" x1="${d.x + nx * bar}" y1="${d.y + ny * bar}" x2="${d.x - nx * bar}" y2="${d.y - ny * bar}"/>`;
    out += `<circle class="door-pin" cx="${d.x}" cy="${d.y}" r="4.5" style="fill:${closed ? '#fff1f0' : '#f6ffed'}"/>`;
    out += `<g transform="translate(${d.x},${d.y})">`;
    out += `<rect class="door-chip-bg" x="${-w / 2}" y="-12" width="${w}" height="24" rx="12"/>`;
    out += `<text class="door-chip-text" y="4.5" text-anchor="middle">${esc(text)}</text>`;
    out += `</g></g>`;
  }
  return out + '</g>';
}

function layerNodes() {
  let out = '<g class="layer-nodes">';
  for (const n of state.scenario.nodes) {
    if (n.kind === 'corridor') {
      out += `<g class="junction-g" data-node="${esc(n.id)}">`;
      out += `<circle class="junction-hit" cx="${n.x}" cy="${n.y}" r="20"/>`;
      out += `<circle class="junction" cx="${n.x}" cy="${n.y}" r="5.5"/>`;
      out += `<title>${esc(n.label)}</title></g>`;
    } else if (n.kind === 'exit') {
      const labelDy = n.id === 'EX_A' ? -26 : 34;
      out += `<g class="exit-marker" data-node="${esc(n.id)}">`;
      out += `<circle class="junction-hit" cx="${n.x}" cy="${n.y}" r="22"/>`;
      out += `<circle class="exit-disc" cx="${n.x}" cy="${n.y}" r="16"/>`;
      out += `<text class="exit-glyph" x="${n.x}" y="${n.y + 5}" text-anchor="middle">出</text>`;
      out += `<text class="exit-label" x="${n.x}" y="${n.y + labelDy}" text-anchor="middle">${esc(n.label)}</text>`;
      out += `</g>`;
    }
  }
  return out + '</g>';
}

function layerHints() {
  const t = teamById(selectedTeamId);
  if (!t) return '';
  let out = '<g class="layer-hints">';
  for (const e of state.scenario.edges) {
    let target = null;
    if (e.from === t.current) target = e.to;
    else if (e.to === t.current) target = e.from;
    else continue;
    const n = nodeById(target);
    if (!n) continue;
    const closed = e.kind === 'door' && !!state.doors[e.id];
    out += `<circle class="hint-ring ${closed ? 'hint-blocked' : 'hint-open'}" cx="${n.x}" cy="${n.y}" r="17"/>`;
  }
  return out + '</g>';
}

function layerTeams() {
  const byNode = new Map();
  for (const t of state.teams) {
    if (!byNode.has(t.current)) byNode.set(t.current, []);
    byNode.get(t.current).push(t);
  }
  let out = '<g class="layer-teams">';
  for (const [nodeId, peers] of byNode) {
    const n = nodeById(nodeId);
    if (!n) continue;
    peers.forEach((t, i) => {
      const spread = (i - (peers.length - 1) / 2) * 30;
      const x = n.x + spread;
      const y = n.y;
      const escapeInfo = escapeOf(t.id);
      const blocked = !!(escapeInfo && escapeInfo.needRetreat);
      const selected = t.id === selectedTeamId;
      out += `<g class="team-marker" data-team-marker="${esc(t.id)}" transform="translate(${x},${y})">`;
      if (selected) out += `<circle class="team-pulse" cx="0" cy="0" r="16" style="stroke:${t.color}"/>`;
      out += `<circle class="team-disc" cx="0" cy="0" r="13" style="fill:${t.color}"/>`;
      out += `<text class="team-short" x="0" y="4.5" text-anchor="middle">${esc(t.short)}</text>`;
      if (blocked) {
        out += `<g class="warn-badge" transform="translate(11,-11)">`;
        out += `<circle class="warn-disc" r="8"/>`;
        out += `<text class="warn-text" y="3.5" text-anchor="middle">!</text></g>`;
      }
      out += `<title>${esc(t.name)}｜当前：${esc(t.currentLabel)}${blocked ? '｜绳链受阻，需退回' : ''}</title>`;
      out += `</g>`;
    });
  }
  return out + '</g>';
}

/* ---------------- 侧栏面板 ---------------- */

function renderEscapePanel() {
  $('#escape-list').innerHTML = state.teams.map((t) => {
    const e = escapeOf(t.id) || { status: '', statusText: '判定中', routes: [], blockedDoors: [], reasons: [] };
    const routes = (e.routes || []).map((r) =>
      `<div class="esc-route"><span class="route-tag">绳链路线 → ${esc(r.exitLabel)}</span>${esc(r.text)}</div>`).join('');
    const blocked = (e.blockedDoors || []).map((d) =>
      `<div class="esc-block">⛔ <b>${esc(d.label)}</b> 已关闭：${esc(d.fromLabel)} ↔ ${esc(d.toLabel)}</div>`).join('');
    const retreat = e.retreat
      ? `<div class="esc-retreat">↩ 退回集结点：${esc(e.retreat.label)}</div>` : '';
    const reasons = (e.reasons || []).map((r) => `<li>${esc(r)}</li>`).join('');
    return `<article class="esc-card ${esc(e.status)} ${t.id === selectedTeamId ? 'is-selected' : ''}"
        data-action="select-team" data-team="${esc(t.id)}" title="点击选中该小队">
      <header class="esc-head">
        <span class="team-chip" style="background:${t.color}">${esc(t.short)}</span>
        <b>${esc(t.name)}</b>
        <span class="status-pill ${esc(e.status)}">${esc(e.statusText)}</span>
      </header>
      <div class="esc-loc">当前位置：${esc(t.currentLabel)} ｜ 绳段 ${t.rope.length} ｜ 绳锚：${esc(t.anchorLabel)}</div>
      ${routes}${blocked}${retreat}
      <ul class="esc-reasons">${reasons}</ul>
      <div class="esc-foot"><button class="btn mini" type="button" data-action="select-team" data-team="${esc(t.id)}">在图上选中</button></div>
    </article>`;
  }).join('');
}

function renderTeamPanel() {
  $('#team-list').innerHTML = state.teams.map((t) => {
    const cur = nodeById(t.current);
    const isRoom = cur && cur.kind === 'room';
    const myMarks = state.marks.filter((m) => m.round === state.round.number && m.teamId === t.id);
    const hereMarked = myMarks.some((m) => m.roomId === t.current);
    const marksHtml = myMarks.length
      ? myMarks.map((m) => {
        const rn = (state.scenario.rooms.find((r) => r.id === m.roomId) || {}).name || m.roomId;
        return `<span class="mark-chip">✓ ${esc(rn)}
          <button class="mark-undo" type="button" data-action="undo-mark" data-team="${esc(t.id)}" data-room="${esc(m.roomId)}"
            title="撤回 ${esc(t.name)} 对「${esc(rn)}」的误标（只删该队来源）">×</button></span>`;
      }).join('')
      : '<span class="muted">本轮尚无搜索标记</span>';
    const markLabel = hereMarked && isRoom ? '本房间已由本队标记' : '标记当前房间已搜';
    return `<article class="team-card ${t.id === selectedTeamId ? 'selected' : ''}">
      <header class="team-card-head">
        <button class="team-title-btn" type="button" data-action="select-team" data-team="${esc(t.id)}">
          <span class="team-chip" style="background:${t.color}">${esc(t.short)}</span>${esc(t.name)}
        </button>
        <span class="loc-pill">@ ${esc(t.currentLabel)}</span>
      </header>
      <div class="team-stats">安全绳 ${t.rope.length} 段 · 本轮搜索标记 ${t.searchCount} 间</div>
      <div class="team-marks">${marksHtml}</div>
      <div class="team-actions">
        <button class="btn primary mini" type="button" data-action="mark" data-team="${esc(t.id)}"
          ${isRoom && !hereMarked ? '' : 'disabled'}>${markLabel}</button>
        <button class="btn mini" type="button" data-action="undo-current" data-team="${esc(t.id)}"
          ${hereMarked ? '' : 'disabled'}>撤回当前房间误标</button>
      </div>
    </article>`;
  }).join('');
}

function renderDoorPanel() {
  $('#door-list').innerHTML = state.scenario.edges
    .filter((e) => e.kind === 'door')
    .map((e) => {
      const closed = !!state.doors[e.id];
      const label = doorLabel(e);
      const a = nodeById(e.from);
      const b = nodeById(e.to);
      return `<div class="door-row ${closed ? 'closed' : ''}">
        <div class="door-info">
          <b>${esc(label)} ${closed ? '（已关闭）' : '（开启）'}</b>
          <span class="muted">${esc(a ? a.label : e.from)} ↔ ${esc(b ? b.label : e.to)}</span>
        </div>
        <button class="btn mini ${closed ? 'btn-open' : 'btn-close'}" type="button"
          data-action="door-toggle" data-edge="${esc(e.id)}">${closed ? '开启门' : '关闭门'}</button>
      </div>`;
    }).join('');
}

function renderCrossPanel() {
  const el = $('#cross-list');
  if (!state.crossings.length) {
    el.innerHTML = '<p class="muted" style="margin:4px 0">本轮还没有绳链交叉或共用段。让两支小队沿回路走廊同一段相向移动（可点击顶部“播放交叉演练脚本”自动上演）。</p>';
    return;
  }
  el.innerHTML = state.crossings.map((c) => {
    const a = teamById(c.teamA);
    const b = teamById(c.teamB);
    const segs = (c.sharedEdges || []).map((s) =>
      `<li>${esc(s.label)}：${esc(s.fromLabel)} ↔ ${esc(s.toLabel)}</li>`).join('');
    const nodes = (c.sharedNodes || []).map((id) => esc((nodeById(id) || {}).label || id)).join('、');
    return `<div class="cross-card">
      <div><span class="team-chip" style="background:${a ? a.color : '#888'}">${a ? a.short : '?'}</span>
        × <span class="team-chip" style="background:${b ? b.color : '#888'}">${b ? b.short : '?'}</span>
        <b> 绳链交叉</b></div>
      <ul>${segs || `<li>绳链交汇节点：${nodes}</li>`}</ul>
    </div>`;
  }).join('');
}

function renderLog() {
  $('#log-list').innerHTML = state.log.slice().reverse().map((l) => `
    <div class="log-entry kind-${esc(l.kind)}">
      <span class="log-round">R${l.round}</span>
      <span class="log-actor">${esc(l.actor)}</span>
      <span class="log-text">${esc(l.text)}</span>
    </div>`).join('');
}

function renderMapHint() {
  const t = teamById(selectedTeamId);
  if (!t) { $('#map-hint').textContent = '请选择一支小队。'; return; }
  const cur = nodeById(t.current);
  const adj = state.scenario.edges
    .filter((e) => e.from === t.current || e.to === t.current)
    .map((e) => {
      const other = e.from === t.current ? e.to : e.from;
      const n = nodeById(other);
      const blocked = e.kind === 'door' && state.doors[e.id];
      return `${n ? n.label : other}${blocked ? '（门已关）' : ''}`;
    }).join('、');
  $('#map-hint').innerHTML =
    `已选中 <b style="color:${t.color}">${esc(t.name)}</b>（位于「${esc(t.currentLabel)}」）。` +
    `可前往相邻节点：<b>${esc(adj || '无')}</b>。点击绿色脉冲圆环移动并自动铺设绳链；` +
    `点击门徽标可由教员开关门。快捷键 <b>1 / 2 / 3</b> 切换小队。` +
    (cur && cur.kind === 'room' ? ' 当前在房间内，可在右侧登记搜索完成。' : '');
}

/* ---------------- 交互 ---------------- */

function selectTeam(id) {
  if (!teamById(id)) return;
  selectedTeamId = id;
  render();
}

async function onNodeClick(nodeId) {
  const t = teamById(selectedTeamId);
  if (!t) { toast('请先在右侧或图上选择一支小队', 'warn'); return; }
  if (nodeId === t.current) { selectTeam(t.id); return; }
  const edge = state.scenario.edges.find(
    (e) => (e.from === t.current && e.to === nodeId) || (e.to === t.current && e.from === nodeId));
  if (!edge) {
    toast(`${t.name} 与「${(nodeById(nodeId) || {}).label || nodeId}」不相邻：只能逐节点移动`, 'warn');
    return;
  }
  if (edge.kind === 'door' && state.doors[edge.id]) {
    toast(`「${doorLabel(edge)}」已被教员关闭，小队不能通过；请点击门徽标或右侧开关`, 'error', 4200);
    return;
  }
  try {
    await callAction('/api/move', { teamId: t.id, nodeId });
  } catch (err) {
    toast(err.message, 'error', 4200);
  }
}

async function toggleDoor(edgeId) {
  const e = edgeById(edgeId);
  const closed = !state.doors[edgeId];
  try {
    await callAction('/api/door', { edgeId, closed },
      `教员${closed ? '关闭' : '开启'}「${doorLabel(e)}」，各队撤离判定已重新计算`);
  } catch (err) {
    toast(err.message, 'error');
  }
}

/* 地图点击委托：门 → 小队标 → 节点。 */
$('#map').addEventListener('click', (ev) => {
  const doorEl = ev.target.closest('[data-door]');
  if (doorEl) { toggleDoor(doorEl.dataset.door); return; }
  const teamEl = ev.target.closest('[data-team-marker]');
  if (teamEl) { selectTeam(teamEl.dataset.teamMarker); return; }
  const nodeEl = ev.target.closest('[data-node]');
  if (nodeEl) { onNodeClick(nodeEl.dataset.node); }
});

/* 门徽标键盘可达。 */
$('#map').addEventListener('keydown', (ev) => {
  if ((ev.key === 'Enter' || ev.key === ' ') && ev.target.closest('[data-door]')) {
    ev.preventDefault();
    toggleDoor(ev.target.closest('[data-door]').dataset.door);
  }
});

/* 面板动作委托。 */
document.addEventListener('click', async (ev) => {
  const btn = ev.target.closest('[data-action]');
  if (!btn || btn.disabled) return;
  const action = btn.dataset.action;
  try {
    if (action === 'select-team') {
      selectTeam(btn.dataset.team);
    } else if (action === 'reset') {
      if (demoRunning) { toast('演示脚本播放中，请稍候', 'warn'); return; }
      if (!window.confirm('确定开始新一轮演练吗？\n本轮门状态、小队位置、安全绳链与全部搜索标记都会清空，轮次 +1。')) return;
      await callAction('/api/reset', {}, '已进入新一轮：上一轮绳链与标记均未带入');
    } else if (action === 'demo') {
      runDemo();
    } else if (action === 'print') {
      window.print();
    } else if (action === 'mark') {
      const t = teamById(btn.dataset.team);
      await callAction('/api/mark', { teamId: t.id, roomId: t.current },
        `${t.name} 对「${t.currentLabel}」的搜索完成已登记（来源绑定本队与当前轮次）`);
    } else if (action === 'undo-current') {
      const t = teamById(btn.dataset.team);
      await callAction('/api/undo-mark', { teamId: t.id, roomId: t.current },
        `已撤回 ${t.name} 在「${t.currentLabel}」的误标，其他小队记录不受影响`);
    } else if (action === 'undo-mark') {
      const t = teamById(btn.dataset.team);
      const rn = (state.scenario.rooms.find((r) => r.id === btn.dataset.room) || {}).name || btn.dataset.room;
      await callAction('/api/undo-mark', { teamId: btn.dataset.team, roomId: btn.dataset.room },
        `已撤回 ${t.name} 对「${rn}」的标记：仅删除该队来源`);
    } else if (action === 'door-toggle') {
      await toggleDoor(btn.dataset.edge);
    }
  } catch (err) {
    toast(err.message, 'error', 4200);
  }
});

/* 数字键切换小队。 */
document.addEventListener('keydown', (ev) => {
  if (ev.target && /^(INPUT|TEXTAREA|SELECT)$/.test(ev.target.tagName)) return;
  const idx = ['1', '2', '3'].indexOf(ev.key);
  if (idx >= 0 && state && state.teams[idx]) selectTeam(state.teams[idx].id);
});

/* ---------------- 交叉演练脚本（与 Go 测试同一剧本） ---------------- */

async function demoStep(path, body, delay = 300) {
  const view = await postJSON(path, body);
  state = view;
  render();
  await sleep(delay);
}

async function runDemo() {
  if (demoRunning) return;
  demoRunning = true;
  const btn = $('#btn-demo');
  btn.disabled = true;
  btn.textContent = '演示进行中…';
  try {
    await demoStep('/api/reset', {}, 650);

    // 红队 T1：出口 A → 西廊 → 西南角 → 南廊西段 → 教室4，标记 R4。
    selectedTeamId = 'team-1';
    render();
    for (const n of ['C_W', 'C_L6', 'C_SW', 'C_B1', 'R4']) {
      await demoStep('/api/move', { teamId: 'team-1', nodeId: n }, 240);
    }
    await demoStep('/api/mark', { teamId: 'team-1', roomId: 'R4' }, 650);

    // 蓝队 T2：出口 B → 东廊 → 东南角 → 南廊东段 → 会议室 R5，标记 R5。
    selectedTeamId = 'team-2';
    render();
    for (const n of ['C_E', 'C_SE', 'C_B2', 'R5']) {
      await demoStep('/api/move', { teamId: 'team-2', nodeId: n }, 240);
    }
    await demoStep('/api/mark', { teamId: 'team-2', roomId: 'R5' }, 650);

    // 交叉换房：T2 经 E_B2 退到 C_B1；T1 经 D4 退回 C_B1，再沿 E_B2 到 C_B2（同段相向交叉）。
    await demoStep('/api/move', { teamId: 'team-2', nodeId: 'C_B2' }, 320);
    await demoStep('/api/move', { teamId: 'team-2', nodeId: 'C_B1' }, 420);
    selectedTeamId = 'team-1';
    render();
    await demoStep('/api/move', { teamId: 'team-1', nodeId: 'C_B1' }, 320);
    await demoStep('/api/move', { teamId: 'team-1', nodeId: 'C_B2' }, 420);
    await demoStep('/api/move', { teamId: 'team-1', nodeId: 'R5' }, 320);
    await demoStep('/api/mark', { teamId: 'team-1', roomId: 'R5' }, 650);
    await demoStep('/api/move', { teamId: 'team-2', nodeId: 'R4' }, 320);
    await demoStep('/api/mark', { teamId: 'team-2', roomId: 'R4' }, 700);

    // 教员先后关闭两个出口门：两队绳链分别被 DA / DB 切断，面板给出各自退回解释。
    await demoStep('/api/door', { edgeId: 'DA', closed: true }, 1100);
    selectedTeamId = 'team-1';
    render();
    await demoStep('/api/door', { edgeId: 'DB', closed: true }, 1500);

    toast('演示完成：红队被出口门 A 切断、蓝队被出口门 B 切断，右侧“撤离可达性判定”解释了各自为何退回；点击“重置轮次”可清空重来。', 'ok', 7000);
  } catch (err) {
    toast(`演示中断：${err.message}`, 'error', 5000);
  } finally {
    demoRunning = false;
    btn.disabled = false;
    btn.textContent = '▶ 播放交叉演练脚本';
  }
}

/* ---------------- 启动 ---------------- */

async function init() {
  try {
    await refresh();
  } catch (err) {
    $('#map-hint').textContent = `无法连接本地 Go 服务：${err.message}。请先运行 go run ./cmd/drill-server，再刷新本页。`;
    toast('后端未连接，请先启动 Go 服务', 'error', 6000);
  }
}

if (document.readyState === 'loading') {
  document.addEventListener('DOMContentLoaded', init);
} else {
  init();
}

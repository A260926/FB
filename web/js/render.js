// SVG and list rendering for the editor.
import { buildEdgeGeometry, routePath, segmentDirectionGlyphs, teamColor } from './geometry.js';
import { LIMITS } from './state.js';

const SVG_NS = 'http://www.w3.org/2000/svg';

export function el(tag, attrs = {}, text) {
  const node = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs)) {
    if (v === null || v === undefined) continue;
    if (k === 'class') node.className = v;
    else if (k === 'dataset') Object.assign(node.dataset, v);
    else node.setAttribute(k, v);
  }
  if (text !== undefined) node.textContent = text;
  return node;
}

function svg(tag, attrs = {}) {
  const node = document.createElementNS(SVG_NS, tag);
  for (const [k, v] of Object.entries(attrs)) {
    if (v === null || v === undefined) continue;
    node.setAttribute(k, v);
  }
  return node;
}

export function clear(node) {
  while (node.firstChild) node.removeChild(node.firstChild);
}

// drawCanvas renders checkpoints, edges, and per-team route overlays.
export function drawCanvas(state) {
  const { scenario, geoms, selection, routes, solveResult, preview, hoverRoute } = state;
  const layerRoutes = document.getElementById('layer-routes');
  const layerEdges = document.getElementById('layer-edges');
  const layerNodes = document.getElementById('layer-nodes');
  const layerOverlay = document.getElementById('layer-overlay');
  clear(layerRoutes); clear(layerEdges); clear(layerNodes); clear(layerOverlay);

  // Team route overlays: show the solved (or previewed) plan as coloured
  // curves.  They are drawn under the edge lines so segment identity stays
  // visible.
  const overlays = [];
  if (solveResult && solveResult.status === 'fair' && solveResult.teams) {
    overlays.push({ teams: solveResult.teams, label: '解' });
  }
  if (hoverRoute) overlays.push({ teams: hoverRoute.teams, label: '路线' });
  for (const plan of overlays) {
    for (const team of plan.teams) {
      for (const leg of team.legs || []) {
        const path = svg('path', {
          class: 'route-overlay',
          d: routePath(leg.steps, geoms),
          stroke: teamColor(team.team),
        });
        layerRoutes.appendChild(path);
      }
    }
  }

  for (const g of geoms.values()) {
    const edge = g.edge;
    const dirs = edge.directions || [];
    let cls = 'edge-line';
    if (dirs.length === 0) cls += ' nodecl';
    else if (dirs.length === 2) cls += ' both';
    else if (dirs[0] === 'reverse') cls += ' rev';
    else cls += ' fwd';
    if (selection.kind === 'edge' && selection.id === edge.id) cls += ' selected';
    if (isForbiddenEdge(scenario.course, edge.id)) cls += ' forbidden';

    layerEdges.appendChild(svg('path', { class: cls, d: g.path }));
    layerEdges.appendChild(svg('path', { class: 'edge-hit', d: g.path, 'data-edge': edge.id }));
    if (dirs.length > 0) {
      const t = 0.5;
      const p = g.pointAt(t);
      layerEdges.appendChild(svg('circle', { cx: p.x, cy: p.y, r: 2.6, fill: '#fff', stroke: '#7d8ba1', 'stroke-width': 1 }));
    }
    const tag = svg('text', {
      class: 'edge-label', x: g.labelAt.x, y: g.labelAt.y, 'text-anchor': 'middle',
    });
    tag.textContent = `${edge.id} · ${segmentDirectionGlyphs(edge)} · ${formatMetres(edge.length)}`;
    layerEdges.appendChild(tag);
  }

  for (const cp of scenario.course.checkpoints) {
    const g = svg('g', { class: 'cp-node', transform: `translate(${cp.x} ${cp.y})`, 'data-cp': cp.id });
    const selected = selection.kind === 'checkpoint' && selection.id === cp.id;
    g.appendChild(svg('circle', { r: 11, fill: selected ? '#165dff' : '#0f172a', stroke: '#fff', 'stroke-width': 2.4 }));
    g.appendChild(svg('circle', { r: 3.2, fill: selected ? '#fff' : '#cbd5e1' }));
    const label = svg('text', { class: 'cp-label', x: 15, y: 5 });
    label.textContent = `${cp.id} ${cp.name || ''}`.trim();
    g.appendChild(label);
    layerNodes.appendChild(g);
  }

  if (preview && preview.pathPoints) {
    drawPreviewToken(layerOverlay, preview);
  }
  drawForbiddenArcs(layerOverlay, state);
}

function drawForbiddenArcs(layer, state) {
  const { scenario, geoms } = state;
  const pairs = scenario.course.forbiddenPairs || [];
  pairs.forEach((pair) => {
    const a = geoms.get(pair.before);
    const b = geoms.get(pair.after);
    if (!a || !b) return;
    const p1 = a.pointAt(0.5);
    const p2 = b.pointAt(0.5);
    layer.appendChild(svg('line', {
      x1: p1.x, y1: p1.y, x2: p2.x, y2: p2.y,
      stroke: '#b91c1c', 'stroke-width': 1.6, 'stroke-dasharray': '5 4', opacity: 0.55,
    }));
  });
}

function drawPreviewToken(layer, preview) {
  const token = svg('g', {});
  token.appendChild(svg('circle', {
    class: 'preview-token', cx: preview.pathPoints.x, cy: preview.pathPoints.y, r: 9,
  }));
  const label = svg('text', {
    class: 'preview-label', x: preview.pathPoints.x, y: preview.pathPoints.y - 14, 'text-anchor': 'middle',
  });
  label.textContent = preview.label || '';
  token.appendChild(label);
  layer.appendChild(token);
}

function isForbiddenEdge(course, edgeId) {
  return (course.forbiddenPairs || []).some((p) => p.before === edgeId || p.after === edgeId);
}

export function formatMetres(v) {
  if (typeof v !== 'number' || Number.isNaN(v)) return '—';
  return `${Number(v.toFixed(1))} m`;
}

// drawSidePanels renders the static editable lists.
export function drawPanels(state) {
  drawCheckpointList(state);
  drawEdgeList(state);
  drawForbiddenList(state);
  drawLegList(state);
  drawLimits(state);
  drawLocksTab(state);
  drawPreviewSelectors(state);
}

function drawLimits(state) {
  const c = state.scenario.course;
  const live = document.getElementById('limits-live');
  live.textContent = `${c.teams} 队 / ${c.legs.length} 棒 / ${c.edges.length} 段`;
  live.style.color = c.teams > LIMITS.teams || c.legs.length > LIMITS.legs || c.edges.length > LIMITS.edges ? 'var(--bad)' : '';
}

function drawCheckpointList(state) {
  const host = document.getElementById('cp-list');
  clear(host);
  document.getElementById('cp-count').textContent = `(${state.scenario.course.checkpoints.length})`;
  state.scenario.course.checkpoints.forEach((cp) => {
    const row = el('div', { class: 'row' + (state.selection.kind === 'checkpoint' && state.selection.id === cp.id ? ' selected' : '') });
    row.appendChild(el('span', { class: 'id' }, cp.id));
    const name = el('input', { type: 'text', value: cp.name || '' });
    name.addEventListener('input', () => { cp.name = name.value; state.onEdit(); });
    row.appendChild(name);
    const x = el('input', { type: 'number', value: Math.round(cp.x), title: 'x' });
    const y = el('input', { type: 'number', value: Math.round(cp.y), title: 'y' });
    x.addEventListener('input', () => { cp.x = Number(x.value); state.onEdit(); });
    y.addEventListener('input', () => { cp.y = Number(y.value); state.onEdit(); });
    row.appendChild(x); row.appendChild(y);
    row.appendChild(deleteButton(() => state.onDeleteCheckpoint(cp.id)));
    host.appendChild(row);
  });
  if (!state.scenario.course.checkpoints.length) host.appendChild(el('div', { class: 'empty' }, '尚无检查点'));
}

function drawEdgeList(state) {
  const host = document.getElementById('edge-list');
  clear(host);
  const course = state.scenario.course;
  document.getElementById('edge-count').textContent = `(${course.edges.length}/${LIMITS.edges})`;
  course.edges.forEach((edge) => {
    const row = el('div', { class: 'row' + (state.selection.kind === 'edge' && state.selection.id === edge.id ? ' selected' : '') });
    row.appendChild(el('span', { class: 'id' }, edge.id));
    const ends = el('span', { class: 'grow', title: '起点 → 终点' }, `${edge.from} → ${edge.to}`);
    row.appendChild(ends);
    const length = el('input', { type: 'number', value: Number(edge.length.toFixed(1)), min: '0', step: '0.5', title: '长度（米）' });
    length.addEventListener('input', () => { edge.length = Number(length.value) || 0; state.onEdit(); });
    row.appendChild(length);
    const dirs = el('select', { title: '可用方向（必须显式声明）' });
    [['forward', '仅顺向'], ['reverse', '仅反向'], ['both', '双向'], ['none', '未声明']].forEach(([v, label]) => {
      const opt = el('option', { value: v }, label);
      const current = edge.directions.length === 2 ? 'both' : edge.directions[0] || 'none';
      if (current === v) opt.selected = true;
      dirs.appendChild(opt);
    });
    dirs.addEventListener('change', () => state.onSetDirections(edge.id, dirs.value));
    row.appendChild(dirs);
    row.appendChild(deleteButton(() => state.onDeleteEdge(edge.id)));
    host.appendChild(row);
  });
  if (!course.edges.length) host.appendChild(el('div', { class: 'empty' }, '尚无训练段'));
}

function drawForbiddenList(state) {
  const host = document.getElementById('forbid-list');
  clear(host);
  const pairs = state.scenario.course.forbiddenPairs || [];
  document.getElementById('forbid-count').textContent = `(${pairs.length})`;
  pairs.forEach((pair, index) => {
    const row = el('div', { class: 'row' });
    row.appendChild(el('span', { class: 'id' }, `${pair.before} → ${pair.after}`));
    row.appendChild(el('span', { class: 'grow' }, '禁止连续通过（有向）'));
    row.appendChild(deleteButton(() => state.onRemoveForbidden(index)));
    host.appendChild(row);
  });
  if (!pairs.length) host.appendChild(el('div', { class: 'empty' }, '尚未设置禁连'));
}

function drawLegList(state) {
  const host = document.getElementById('leg-list');
  clear(host);
  const course = state.scenario.course;
  course.legs.forEach((leg) => {
    const row = el('div', { class: 'row' });
    row.appendChild(el('span', { class: 'id' }, `第${leg.number}棒`));
    const startSel = el('select', { title: '起点' });
    const finishSel = el('select', { title: '终点' });
    for (const cp of course.checkpoints) {
      const o1 = el('option', { value: cp.id }, cp.id); if (cp.id === leg.start) o1.selected = true; startSel.appendChild(o1);
      const o2 = el('option', { value: cp.id }, cp.id); if (cp.id === leg.finish) o2.selected = true; finishSel.appendChild(o2);
    }
    startSel.addEventListener('change', () => { leg.start = startSel.value; state.onEdit(); });
    finishSel.addEventListener('change', () => { leg.finish = finishSel.value; state.onEdit(); });
    row.appendChild(startSel);
    row.appendChild(el('span', { class: 'muted' }, '→'));
    row.appendChild(finishSel);
    host.appendChild(row);
  });
}

function drawLocksTab(state) {
  const course = state.scenario.course;
  const host = document.getElementById('route-browser');
  clear(host);
  host.appendChild(el('h4', {}, '合法路线（按棒次）'));
  if (state.routesStatus === 'working') host.appendChild(el('div', { class: 'muted' }, '枚举中…'));
  else if (state.routesStatus === 'invalid') host.appendChild(el('div', { class: 'muted' }, '输入无效，先修正课程。'));
  else if (state.routes && state.routes.legs) {
    for (const legInfo of state.routes.legs) {
      const leg = legInfo.leg;
      host.appendChild(el('div', { class: 'route-line muted' }, `第${leg.number}棒 ${leg.start}→${leg.finish}：${legInfo.routes.length} 条`));
      legInfo.routes.forEach((r) => {
        const line = el('div', { class: 'route-line', title: r.steps.map((s) => `${s.edgeId} ${s.direction}`).join(' → ') },
          `${r.id}   ${formatMetres(r.length)}`);
        line.style.cursor = 'pointer';
        line.addEventListener('mouseenter', () => state.onHoverRoute(r));
        line.addEventListener('mouseleave', () => state.onHoverRoute(null));
        line.addEventListener('click', () => state.onSelectRouteForLock(leg.number, r.id));
        host.appendChild(line);
      });
    }
  }

  const teamPick = document.getElementById('lock-team');
  if (teamPick) {
    const prev = teamPick.value;
    clear(teamPick);
    for (let t = 1; t <= course.teams; t++) {
      const o = el('option', { value: String(t) }, `队 ${t}`);
      if (prev === String(t) || (!prev && t === 1)) o.selected = true;
      teamPick.appendChild(o);
    }
    teamPick.onchange = () => { state.lockTeam = Number(teamPick.value); };
    state.lockTeam = Number(teamPick.value || 1);
  }

  const grid = document.getElementById('lock-grid');
  clear(grid);
  if (!state.routes || !state.routes.legs) {
    grid.appendChild(el('div', { class: 'empty' }, '先完成课程，再显示锁定网格'));
    return;
  }
  for (let team = 1; team <= course.teams; team++) {
    const card = el('div', { class: 'lock-card' });
    const head = el('h5', {});
    const dot = el('span', { class: 'tcolor' });
    dot.style.background = teamColor(team);
    head.appendChild(dot);
    head.appendChild(el('span', {}, `队 ${team}`));
    const lockCount = (state.scenario.locks || []).filter((l) => l.team === team).length;
    if (lockCount > 0) head.appendChild(el('span', { class: 'tag warn' }, `锁定 ${lockCount}`));
    card.appendChild(head);
    for (const leg of course.legs) {
      const legRoutes = state.routes.legs.find((x) => x.leg.number === leg.number)?.routes || [];
      const current = (state.scenario.locks || []).find((l) => l.team === team && l.leg === leg.number);
      const select = el('select', { title: `队${team} 第${leg.number}棒路线` });
      select.appendChild(el('option', { value: '' }, '自动（不锁定）'));
      for (const r of legRoutes) {
        const opt = el('option', { value: r.id }, `${r.id}`);
        if (current && current.routeId === r.id) opt.selected = true;
        select.appendChild(opt);
      }
      const toggle = el('input', { type: 'checkbox' });
      if (current) toggle.checked = true;
      const toggleLabel = el('label', { class: 'lock-toggle' });
      toggleLabel.appendChild(toggle);
      toggleLabel.appendChild(el('span', {}, '锁定本棒'));
      if (current) card.classList.add('locked');
      select.addEventListener('change', () => {
        toggle.checked = Boolean(select.value);
        state.onLockChange(team, leg.number, select.value, Boolean(select.value));
      });
      toggle.addEventListener('change', () => {
        state.onLockChange(team, leg.number, toggle.checked ? select.value : '', toggle.checked);
      });
      select.style.marginBottom = '.25rem';
      card.appendChild(select);
      card.appendChild(toggleLabel);
    }
    grid.appendChild(card);
  }
}

function drawPreviewSelectors(state) {
  const teamSel = document.getElementById('preview-team');
  const legSel = document.getElementById('preview-leg');
  const course = state.scenario.course;
  const prevTeam = teamSel.value;
  const prevLeg = legSel.value;
  clear(teamSel); clear(legSel);
  for (let t = 1; t <= course.teams; t++) {
    const o = el('option', { value: String(t) }, `队 ${t}`);
    if (prevTeam === String(t)) o.selected = true;
    teamSel.appendChild(o);
  }
  for (const leg of course.legs) {
    const o = el('option', { value: String(leg.number) }, `第${leg.number}棒`);
    if (prevLeg === String(leg.number)) o.selected = true;
    legSel.appendChild(o);
  }
  teamSel.onchange = () => state.onPreviewSelectionChange();
  legSel.onchange = () => state.onPreviewSelectionChange();
}

function deleteButton(fn) {
  const b = el('button', { class: 'x-btn', title: '删除' }, '✕');
  b.addEventListener('click', fn);
  return b;
}

export function drawLegend(state) {
  const legend = document.getElementById('legend');
  clear(legend);
  const teams = state.solveResult && state.solveResult.teams ? state.solveResult.teams.length : state.scenario.course.teams;
  for (let t = 1; t <= teams; t++) {
    const item = el('span', {});
    const sw = el('span', { class: 'swatch' });
    sw.style.background = teamColor(t);
    item.appendChild(sw);
    item.appendChild(el('span', {}, `队${t}`));
    legend.appendChild(item);
  }
  const note = el('span', {}, `段 ${state.scenario.course.edges.length}/${LIMITS.edges}`);
  legend.appendChild(note);
}

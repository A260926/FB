// Offline fork-relay editor.  Everything runs in the browser plus the local
// Go solver on 127.0.0.1; no network access is required or attempted.
import {
  emptyScenario, cloneScenario, addCheckpoint, removeCheckpoint, addEdge,
  removeEdge, setDirections, addForbiddenPair, removeForbiddenPair, setTeams,
  clearLock, addLeg, removeLeg, LIMITS,
} from './state.js';
import { buildEdgeGeometry } from './geometry.js';
import { drawCanvas, drawPanels, drawLegend, clear, el } from './render.js';
import { drawSolveResult } from './report.js';
import { createPreviewController, renderTeamOverview } from './preview.js';
import * as api from './api.js';

const state = {
  scenario: emptyScenario(),
  geoms: new Map(),
  selection: { kind: null, id: null },
  tool: 'select',
  routes: null,
  routesStatus: 'idle',
  solveResult: null,
  solveMessage: '',
  preview: null,
  hoverRoute: null,
  edgeFirstPick: null,   // for "连段" tool
  forbidFirstPick: null, // for "禁连" tool
  dragging: null,
  dragged: false,
  dirty: true,
};

let previewController = null;

function boot() {
  // Restore a draft only after the editor exists, so its DOM is present.
  previewController = createPreviewController(state);
  const restored = loadDraft();
  bindToolbar();
  bindTabs();
  bindCourseInputs();
  bindCanvas();
  bindPreviewControls();
  bindSolve();
  bindImportExport();
  syncCourseInputs();
  refreshAll({ rerenderSide: true });
  loadFixtureList();
  toast(restored ? '已恢复上次编辑的草稿' : '离线编辑器就绪。画布可添加检查点与训练段。', 'good');
}

state.renderCanvas = () => {
  state.geoms = buildEdgeGeometry(state.scenario.course);
  drawCanvas(state);
  drawLegend(state);
};
state.onEdit = () => {
  state.solveResult = null;
  state.solveMessage = '';
  drawSolveResult(state);
  scheduleRefresh();
};
state.notify = toast;
state.onHoverRoute = (route) => {
  if (!route) { state.hoverRoute = null; state.renderCanvas(); return; }
  const teams = [];
  for (let t = 1; t <= state.scenario.course.teams; t++) {
    teams.push({ team: t, legs: [{ leg: route.leg, steps: route.steps }] });
  }
  state.hoverRoute = { teams };
  state.renderCanvas();
};
state.onDeleteCheckpoint = (id) => { removeCheckpoint(state.scenario.course, id); state.selection = { kind: null, id: null }; state.onEdit(); };
state.onDeleteEdge = (id) => { removeEdge(state.scenario.course, id); state.selection = { kind: null, id: null }; state.onEdit(); };
state.onSetDirections = (id, mode) => { setDirections(state.scenario.course, id, mode); state.onEdit(); };
state.onRemoveForbidden = (index) => { removeForbiddenPair(state.scenario.course, index); state.onEdit(); };
state.onLockChange = (team, leg, routeId, locked) => {
  let locks = state.scenario.locks || [];
  locks = clearLock(locks, team, leg);
  if (locked && routeId) locks.push({ team, leg, routeId });
  state.scenario.locks = locks;
  state.solveResult = null;
  drawPanels(state);
  saveDraftSoon();
};
state.onSelectRouteForLock = (leg, routeId) => {
  const team = state.lockTeam || Number(document.getElementById('lock-team').value || 1);
  state.onLockChange(team, leg, routeId, true);
  toast(`已为 队${team} 第${leg}棒 锁定 ${routeId}（求解器不会自动改动）`, 'good');
};
state.onPreviewSelectionChange = () => { renderTeamOverview(state); state.renderCanvas(); };

function scheduleRefresh() {
  clearTimeout(scheduleRefresh.timer);
  scheduleRefresh.timer = setTimeout(() => refreshAll({ rerenderSide: true }), 120);
}

function refreshAll(opts = {}) {
  state.renderCanvas();
  drawPanels(state);
  if (opts.rerenderSide) {
    drawSolveResult(state);
    renderTeamOverview(state);
  }
  enumerateRoutesIfNeeded();
  saveDraftSoon();
}

// Render only the panel side.  Used after solving so the canvas keeps its
// current zoom/selection state.
function refreshPanels() {
  drawPanels(state);
  renderTeamOverview(state);
}

let routesTimer = 0;
function enumerateRoutesIfNeeded() {
  clearTimeout(routesTimer);
  routesTimer = setTimeout(async () => {
    state.routesStatus = 'working';
    try {
      const payload = { scenario: state.scenario };
      const resp = await api.enumerateRoutes(payload);
      if (!resp.ok) {
        state.routesStatus = 'invalid';
        state.routes = null;
        state.lastValidate = resp.issues || [];
      } else {
        state.routesStatus = 'ok';
        state.routes = resp;
        state.lastValidate = [];
      }
    } catch (err) {
      state.routesStatus = 'error';
      state.routes = null;
    }
    drawPanels(state);
  }, 260);
}

function bindTabs() {
  for (const tab of document.querySelectorAll('.tab')) {
    tab.addEventListener('click', () => {
      document.querySelectorAll('.tab').forEach((t) => t.classList.remove('active'));
      document.querySelectorAll('.tab-panel').forEach((p) => p.classList.remove('active'));
      tab.classList.add('active');
      document.querySelector(`.tab-panel[data-panel="${tab.dataset.tab}"]`).classList.add('active');
      if (tab.dataset.tab === 'preview') {
        renderTeamOverview(state);
      }
    });
  }
}

function bindToolbar() {
  for (const btn of document.querySelectorAll('.tool')) {
    btn.addEventListener('click', () => {
      document.querySelectorAll('.tool').forEach((b) => b.classList.remove('active'));
      btn.classList.add('active');
      state.tool = btn.dataset.tool;
      state.edgeFirstPick = null;
      state.forbidFirstPick = null;
      const hints = {
        select: '选择检查点可拖动；选择训练段可编辑方向与长度。',
        checkpoint: '点击画布空白处放置新的检查点。',
        edge: '依次点击两个检查点，建立一条训练段（默认仅顺向）。',
        forbid: '依次点击两条训练段，禁止它们按该顺序连续通过。',
      };
      document.getElementById('tool-hint').textContent = hints[state.tool] || '';
      state.renderCanvas();
    });
  }
  document.getElementById('btn-fit').addEventListener('click', () => {
    document.getElementById('canvas').setAttribute('viewBox', '0 0 1000 640');
  });
  document.getElementById('btn-del').addEventListener('click', () => {
    if (state.selection.kind === 'checkpoint') state.onDeleteCheckpoint(state.selection.id);
    else if (state.selection.kind === 'edge') state.onDeleteEdge(state.selection.id);
    else toast('没有选中的对象', 'bad');
  });
  document.getElementById('btn-new').addEventListener('click', () => {
    if (!confirm('新建课程会覆盖当前编辑内容，确定？')) return;
    state.scenario = emptyScenario();
    state.selection = { kind: null, id: null };
    refreshAll({ rerenderSide: true });
    syncCourseInputs();
    toast('已新建空白课程');
  });
  document.getElementById('btn-import').addEventListener('click', () => document.getElementById('file-input').click());
  document.getElementById('btn-export').addEventListener('click', exportScenario);
}

function bindCourseInputs() {
  const nameInput = document.getElementById('course-name');
  const teamInput = document.getElementById('team-count');
  const legInput = document.getElementById('leg-count');
  const descInput = document.getElementById('course-desc');
  nameInput.addEventListener('input', () => { state.scenario.course.name = nameInput.value; state.scenario.name = nameInput.value; saveDraftSoon(); });
  descInput.addEventListener('input', () => { state.scenario.description = descInput.value; saveDraftSoon(); });
  teamInput.addEventListener('change', () => {
    setTeams(state.scenario.course, Number(teamInput.value) || 1);
    refreshAll({ rerenderSide: true });
  });
  legInput.addEventListener('change', () => {
    const want = Math.max(1, Math.min(LIMITS.legs, Number(legInput.value) || 1));
    while (state.scenario.course.legs.length < want) addLeg(state.scenario.course);
    while (state.scenario.course.legs.length > want) removeLeg(state.scenario.course);
    legInput.value = state.scenario.course.legs.length;
    refreshAll({ rerenderSide: true });
  });
  document.getElementById('btn-reset-legs').addEventListener('click', () => {
    const cps = state.scenario.course.checkpoints;
    if (!cps.length) return;
    for (const leg of state.scenario.course.legs) {
      leg.start = cps[0].id;
      leg.finish = cps[cps.length - 1].id;
    }
    state.onEdit();
  });
  syncCourseInputs();
}

function syncCourseInputs() {
  const c = state.scenario.course;
  document.getElementById('course-name').value = c.name;
  document.getElementById('team-count').value = c.teams;
  document.getElementById('leg-count').value = c.legs.length;
  document.getElementById('course-desc').value = state.scenario.description || '';
}

function bindCanvas() {
  const canvas = document.getElementById('canvas');
  const toUser = (evt) => {
    const pt = canvas.createSVGPoint();
    pt.x = evt.clientX; pt.y = evt.clientY;
    const inv = canvas.getScreenCTM().inverse();
    const p = pt.matrixTransform(inv);
    return { x: p.x, y: p.y };
  };

  canvas.addEventListener('click', (evt) => {
    if (state.dragged) { state.dragged = false; return; }
    const target = evt.target;
    const cpId = closestAttr(target, 'data-cp');
    const edgeId = closestAttr(target, 'data-edge');

    if (state.tool === 'checkpoint') {
      const p = toUser(evt);
      const id = addCheckpoint(state.scenario.course, clamp(p.x, 20, 980), clamp(p.y, 20, 620));
      state.selection = { kind: 'checkpoint', id };
      state.onEdit();
      toast(`已添加检查点 ${id}`);
      return;
    }
    if (state.tool === 'edge') {
      if (!cpId) return;
      if (!state.edgeFirstPick) {
        state.edgeFirstPick = cpId;
        toast(`已选起点 ${cpId}，请点击终点检查点`);
        highlightPicked(state.edgeFirstPick);
        return;
      }
      if (state.edgeFirstPick !== cpId) {
        const id = addEdge(state.scenario.course, state.edgeFirstPick, cpId);
        state.edgeFirstPick = null;
        if (id) toast(`已连接训练段 ${id}`, 'good');
        state.onEdit();
      } else {
        toast('起点与终点不能相同', 'bad');
      }
      return;
    }
    if (state.tool === 'forbid') {
      if (!edgeId) return;
      if (!state.forbidFirstPick) {
        state.forbidFirstPick = edgeId;
        toast(`已选前段 ${edgeId}，请点击后段`);
        return;
      }
      if (state.forbidFirstPick === edgeId) {
        toast('禁连二元组必须由两段不同的边组成', 'bad');
        state.forbidFirstPick = null;
        return;
      }
      const ok = addForbiddenPair(state.scenario.course, state.forbidFirstPick, edgeId);
      toast(ok ? `已禁止 ${state.forbidFirstPick} 之后连续通过 ${edgeId}` : '该禁连已存在', ok ? 'good' : 'bad');
      state.forbidFirstPick = null;
      state.onEdit();
      return;
    }

    // select tool
    if (cpId) state.selection = { kind: 'checkpoint', id: cpId };
    else if (edgeId) state.selection = { kind: 'edge', id: edgeId };
    else state.selection = { kind: null, id: null };
    refreshAll({ rerenderSide: true });
  });

  canvas.addEventListener('pointerdown', (evt) => {
    if (state.tool !== 'select') return;
    const cpId = closestAttr(evt.target, 'data-cp');
    if (!cpId) return;
    const p = toUser(evt);
    const cp = state.scenario.course.checkpoints.find((c) => c.id === cpId);
    if (!cp) return;
    state.dragging = { id: cpId, dx: cp.x - p.x, dy: cp.y - p.y, moved: false };
    canvas.setPointerCapture(evt.pointerId);
  });
  canvas.addEventListener('pointermove', (evt) => {
    if (!state.dragging) return;
    const p = toUser(evt);
    const cp = state.scenario.course.checkpoints.find((c) => c.id === state.dragging.id);
    if (!cp) return;
    cp.x = clamp(p.x + state.dragging.dx, 20, 980);
    cp.y = clamp(p.y + state.dragging.dy, 20, 620);
    state.dragging.moved = true;
    state.dragged = true;
    state.renderCanvas();
  });
  canvas.addEventListener('pointerup', (evt) => {
    if (!state.dragging) return;
    const moved = state.dragging.moved;
    state.dragging = null;
    canvas.releasePointerCapture(evt.pointerId);
    if (moved) state.onEdit();
  });
  canvas.addEventListener('pointerleave', () => { /* keep drag */ });
}

function highlightPicked(id) {
  // The pick itself is enough for the next click; a toast already tells the
  // coach what to do.
  void id;
}

function closestAttr(node, attr) {
  let cur = node;
  while (cur && cur !== document.getElementById('canvas')) {
    if (cur.getAttribute && cur.getAttribute(attr)) return cur.getAttribute(attr);
    cur = cur.parentNode;
  }
  return null;
}

function clamp(v, min, max) { return Math.min(max, Math.max(min, v)); }

function bindSolve() {
  document.getElementById('btn-solve').addEventListener('click', async () => {
    const pill = document.getElementById('solve-state');
    pill.className = 'state-pill working';
    pill.textContent = '求解中…';
    try {
      const resp = await api.solveScenario({ scenario: state.scenario });
      if (!resp.ok) {
        state.solveResult = null;
        state.solveMessage = '输入无效';
        showValidation(resp.issues);
        drawSolveResult(state);
        pill.className = 'state-pill invalid';
        pill.textContent = '输入无效';
        return;
      }
      state.solveResult = resp.result;
      state.solveMessage = '';
      refreshPanels();
      drawSolveResult(state);
      state.renderCanvas();
      if (resp.result.status === 'fair') toast('找到公平分叉组合', 'good');
      else toast('锁定不变时无公平组合，已列出冲突与失衡段', 'bad');
    } catch (err) {
      pill.className = 'state-pill invalid';
      pill.textContent = '请求失败';
      toast(String(err), 'bad');
    }
  });
  document.getElementById('btn-clear-locks').addEventListener('click', () => {
    state.scenario.locks = [];
    state.solveResult = null;
    drawSolveResult(state);
    drawPanels(state);
  });
}

function showValidation(issues) {
  const summary = document.getElementById('solve-summary');
  clear(summary);
  const box = el('div', { class: 'reason bad' }, '输入无效，无法求解：');
  for (const issue of issues || []) {
    const line = el('div', { class: 'micro' }, `[${issue.code}] ${issue.message}`);
    box.appendChild(line);
  }
  summary.appendChild(box);
}

function bindPreviewControls() {
  document.getElementById('btn-play-leg').addEventListener('click', () => {
    const team = Number(document.getElementById('preview-team').value || 1);
    const leg = Number(document.getElementById('preview-leg').value || 1);
    previewController.playLeg(team, leg);
  });
  document.getElementById('btn-play-team').addEventListener('click', () => {
    const team = Number(document.getElementById('preview-team').value || 1);
    previewController.playTeam(team);
  });
  document.getElementById('btn-stop').addEventListener('click', () => previewController.stop());
}

function bindImportExport() {
  const fileInput = document.getElementById('file-input');
  fileInput.addEventListener('change', async () => {
    const file = fileInput.files[0];
    if (!file) return;
    try {
      const text = await file.text();
      const parsed = JSON.parse(text);
      loadScenario(parsed);
      toast(`已导入 ${file.name}`, 'good');
    } catch (err) {
      toast('导入失败：不是有效场景 JSON', 'bad');
    } finally {
      fileInput.value = '';
    }
  });
  document.getElementById('fixture-select').addEventListener('change', async (evt) => {
    const path = evt.target.value;
    if (!path) return;
    try {
      const fixture = await api.fetchFixture(path);
      loadScenario(fixture);
      toast('已加载示例', 'good');
    } catch (err) {
      toast('加载示例失败', 'bad');
    }
    evt.target.value = '';
  });
}

async function loadFixtureList() {
  try {
    const resp = await api.fetchFixtures();
    const sel = document.getElementById('fixture-select');
    for (const item of resp.fixtures || []) {
      const opt = el('option', { value: item.path }, item.name);
      sel.appendChild(opt);
    }
  } catch (err) {
    /* no fixtures is fine */
  }
}

function loadScenario(raw) {
  let scenario;
  if (raw.course) scenario = raw;
  else scenario = emptyScenario();
  scenario = normalizeScenario(scenario);
  state.scenario = scenario;
  state.selection = { kind: null, id: null };
  state.solveResult = null;
  state.preview = null;
  if (previewController) previewController.stop();
  syncCourseInputs();
  refreshAll({ rerenderSide: true });
}

// Starter example: two teams, two legs, four shared segments.  The course
// itself has a fair all-swap solution, so the coach can press "求解" before
// drawing anything and see a complete fair result.


function normalizeScenario(s) {
  const copied = cloneScenario(s);
  copied.course.teams = Math.max(1, Math.min(LIMITS.teams, copied.course.teams || 1));
  copied.course.legs = (copied.course.legs || []).slice(0, LIMITS.legs);
  copied.course.edges = (copied.course.edges || []).slice(0, LIMITS.edges);
  copied.course.forbiddenPairs = copied.course.forbiddenPairs || [];
  copied.locks = copied.locks || [];
  for (const edge of copied.course.edges) {
    if (!edge.directions) edge.directions = ['forward'];
  }
  return copied;
}

function exportScenario() {
  const blob = new Blob([JSON.stringify(state.scenario, null, 2)], { type: 'application/json' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = `${(state.scenario.course.name || 'course').replace(/[^\w一-龥-]+/g, '_')}.json`;
  document.body.appendChild(a);
  a.click();
  a.remove();
  URL.revokeObjectURL(url);
  toast('场景已导出', 'good');
}

let draftTimer = 0;
function saveDraftSoon() {
  clearTimeout(draftTimer);
  draftTimer = setTimeout(() => {
    try { localStorage.setItem('forkrelay.draft', JSON.stringify(state.scenario)); } catch { /* quota */ }
  }, 400);
}
function loadDraft() {
  try {
    const raw = localStorage.getItem('forkrelay.draft');
    if (!raw) return false;
    loadScenario(JSON.parse(raw));
    return true;
  } catch { return false; }
}

let toastTimer = 0;
function toast(msg, kind = '') {
  const node = document.getElementById('toast');
  node.textContent = msg;
  node.className = 'toast show ' + (kind || '');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => { node.className = 'toast ' + (kind || ''); }, 2600);
}

state.toast = toast;

window.addEventListener('DOMContentLoaded', boot);

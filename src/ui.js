/* 口腔动作教学板 — 离线应用编排（无框架，ES 模块）
 * 使用 localStorage 做会话保存；也可导出/导入 JSON 文件。
 */

import {
  CONTROL_IDS,
  CONTROL_META,
  statusText,
  segmentAt,
  projectPoint,
  orientationLabels,
  validatePose,
} from './model.js';
import {
  createSession,
  selectPose,
  selectedEntry,
  pauseAtIds,
  clearPause,
  pausedSnapshot,
  dragControl,
  saveExercise,
  openExercise,
  buildPlaybackSequence,
  analyzePlayback,
  findPoseById,
  editPoseById,
  updatePoseText,
  movePose,
  addBlankPose,
} from './practice.js';
import { buildSampleExercise } from './samples.js';
import {
  renderSideScene,
  renderFrontalScene,
  fromSideSvg,
  fromFrontSvg,
} from './render.js';

const STORAGE_KEY = 'oral-motor-board.v1';

const ui = {
  svgHost: null,
  status: null,
  poseList: null,
  branchList: null,
  segmentList: null,
  player: null,
  playhead: null,
  stepInfo: null,
  detail: null,
  viewToggle: null,
  mirrorToggle: null,
  controlTabs: null,
  toast: null,
  blocked: null,
  diagnostics: null,
};

let state = null;
let view = 'side';
let mirror = true;
let selectedControl = 'tongueTip';
let playbackTimer = null;
/* 一次拖动手势的记录：暂停中第一次拖动创建分支，后续 move 只编辑该分支。 */
let dragSession = { branchPoseId: null };

function $(id) { return document.getElementById(id); }

export function boot() {
  ui.svgHost = $('stage');
  ui.status = $('save-status');
  ui.poseList = $('pose-list');
  ui.branchList = $('branch-list');
  ui.segmentList = $('segment-list');
  ui.playhead = $('playhead');
  ui.stepInfo = $('step-info');
  ui.detail = $('pose-detail');
  ui.toast = $('toast');
  ui.blocked = $('blocked-note');
  ui.diagnostics = $('diagnostics');
  ui.controlTabs = $('control-tabs');

  bindToolbar();
  loadInitial();
  renderAll();
}

function loadInitial() {
  const saved = safeRead(STORAGE_KEY);
  if (saved) {
    try {
      const { state: restored } = openExercise(saved);
      state = restored;
      view = state.exercise.view;
      mirror = state.exercise.mirror;
      toast('已从本地存储恢复练习');
      return;
    } catch {
      // 存储内容损坏时回退到示例，并保留原数据供人工导出排查。
      toast('本地保存的练习无法读取，已载入示例');
    }
  }
  state = createSession(buildSampleExercise());
  view = state.exercise.view;
  mirror = state.exercise.mirror;
}

function safeRead(key) {
  try { return localStorage.getItem(key); } catch { return null; }
}

function safeWrite(key, value) {
  try { localStorage.setItem(key, value); return true; } catch { return false; }
}

/* ---------- 工具栏 ---------- */

function bindToolbar() {
  $('btn-view-side').addEventListener('click', () => setView('side'));
  $('btn-view-front').addEventListener('click', () => setView('frontal'));
  $('btn-mirror').addEventListener('click', toggleMirror);
  $('btn-play').addEventListener('click', startPlayback);
  $('btn-pause').addEventListener('click', pausePlayback);
  $('btn-step-prev').addEventListener('click', () => stepBy(-1));
  $('btn-step-next').addEventListener('click', () => stepBy(1));
  $('btn-save').addEventListener('click', saveToStorage);
  $('btn-export').addEventListener('click', exportFile);
  $('btn-import').addEventListener('click', () => $('file-import').click());
  $('file-import').addEventListener('change', handleImport);
  $('btn-reset').addEventListener('click', resetSample);
  $('btn-add-pose').addEventListener('click', addPoseFromCurrent);
  $('btn-add-empty').addEventListener('click', addEmptyPose);
  $('btn-delete-branch').addEventListener('click', deleteSelectedBranch);
  $('speed').addEventListener('input', () => {
    state.playback.speed = Number($('speed').value);
    $('speed-val').textContent = state.playback.speed.toFixed(1) + '×';
  });
  $('include-branches').addEventListener('change', (e) => {
    state.playback.includeBranches = e.target.checked;
    renderAll();
  });
  $('playhead').addEventListener('input', () => seekPlayhead(Number($('playhead').value)));
  $('btn-pause-mid').addEventListener('click', pauseAtCurrentPosition);
  $('btn-clear-pause').addEventListener('click', () => { clearPause(state); renderAll(); });
  bindControlTabs();
}

function bindControlTabs() {
  if (!ui.controlTabs) return;
  ui.controlTabs.querySelectorAll('button[data-control]').forEach((btn) => {
    btn.addEventListener('click', () => {
      selectedControl = btn.getAttribute('data-control');
      renderControlTabs();
      renderStage();
    });
  });
}

function renderControlTabs() {
  if (!ui.controlTabs) return;
  ui.controlTabs.querySelectorAll('button[data-control]').forEach((btn) => {
    const id = btn.getAttribute('data-control');
    btn.classList.toggle('is-active', id === selectedControl);
    btn.style.borderColor = controlColor(id);
  });
}

function controlColor(id) {
  return CONTROL_META[id].color;
}

function setView(next) {
  view = next;
  state.exercise.view = next;
  renderAll();
}

function toggleMirror() {
  mirror = !mirror;
  state.exercise.mirror = mirror;
  renderAll();
}

function toast(msg) {
  if (!ui.toast) return;
  ui.toast.textContent = msg;
  ui.toast.classList.add('is-visible');
  clearTimeout(toast._timer);
  toast._timer = setTimeout(() => ui.toast.classList.remove('is-visible'), 2600);
  // 在 Node 测试环境里不阻止进程退出；浏览器无 unref。
  if (typeof toast._timer.unref === 'function') toast._timer.unref();
}

function saveToStorage() {
  const ok = safeWrite(STORAGE_KEY, saveExercise(state));
  if (ok) {
    ui.status.textContent = '已保存 ' + new Date().toLocaleTimeString();
    ui.status.className = 'save-status save-status--ok';
    toast('练习已保存在本机浏览器');
  } else {
    ui.status.textContent = '浏览器存储不可用，请导出 JSON';
    ui.status.className = 'save-status save-status--error';
  }
  renderAll();
}

function exportFile() {
  const text = saveExercise(state);
  const blob = new Blob([text], { type: 'application/json' });
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob);
  a.download = (state.exercise.title || 'oral-practice').replace(/\s+/g, '_') + '.json';
  document.body.appendChild(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(a.href), 3000);
  toast('已导出练习 JSON');
}

function handleImport(ev) {
  const file = ev.target.files && ev.target.files[0];
  if (!file) return;
  const reader = new FileReader();
  reader.onload = () => {
    try {
      const { state: next, report } = openExercise(String(reader.result));
      state = next;
      view = state.exercise.view;
      mirror = state.exercise.mirror;
      const bad = report.filter((r) => !r.ok);
      toast(bad.length
        ? `已打开练习；${bad.length} 个姿态存在坐标问题，已在右侧报告`
        : '已打开练习');
      renderAll();
    } catch (err) {
      toast('无法读取该文件：' + err.message);
    }
  };
  reader.readAsText(file);
  ev.target.value = '';
}

function resetSample() {
  if (!confirm('重置为三个辅音示例？当前未保存的修改会丢失。')) return;
  state = createSession(buildSampleExercise());
  view = 'side';
  mirror = true;
  safeWrite(STORAGE_KEY, saveExercise(state));
  toast('已重置为示例练习');
  renderAll();
}

function addPoseFromCurrent() {
  addBlankPose(state, selectedEntry(state)?.pose || null);
  afterAddPose('已基于当前姿态新建一个姿态');
}

function addEmptyPose() {
  const src = state.exercise.poses[0] || null;
  addBlankPose(state, src);
  afterAddPose('已新建姿态');
}

function afterAddPose(msg) {
  stopTimer();
  renderAll();
  toast(msg + '；可在右侧修改坐标与说明');
  const input = $('edit-label');
  if (input) input.focus();
}

function deleteSelectedBranch() {
  const entry = selectedEntry(state);
  if (!entry || entry.kind !== 'branch') { toast('请先在分支列表选中一个分支'); return; }
  const before = state.exercise.branches.length;
  state.exercise.branches = state.exercise.branches.filter((b) => b.id !== entry.branch.id);
  if (state.exercise.branches.length !== before) {
    state.selection = null;
    state.selectedPoseId = null;
    toast('已删除分支；原始姿态未受影响');
    renderAll();
  }
}

/* ---------- 播放 ---------- */

function playbackItems() {
  return buildPlaybackSequence(state.exercise, state.playback.includeBranches);
}

function stopTimer() {
  if (playbackTimer) {
    clearInterval(playbackTimer);
    playbackTimer = null;
  }
  state.playback.playing = false;
  const btn = $('btn-play');
  if (btn) btn.textContent = '▶ 播放';
}

function startPlayback() {
  if (playbackTimer) return;
  if (state.paused) {
    toast('当前处于暂停：拖动控制点可建分支，或先点“退出暂停”再播放');
    return;
  }
  const items = playbackItems();
  if (!items.length) return;
  if (state.playback.position >= items.length - 1) state.playback.position = 0;
  state.playback.playing = true;
  $('btn-play').textContent = '⏸ 播放中';
  const tick = () => {
    const pos = nextPosition();
    if (pos === null) {
      stopTimer();
      renderAll();
      return;
    }
    state.playback.position = pos;
    renderPlaybackFrame();
    if (pos >= items.length - 1) {
      stopTimer();
      renderAll();
    }
  };
  const interval = Math.max(120, 900 / state.playback.speed);
  playbackTimer = setInterval(tick, interval);
  if (typeof playbackTimer.unref === 'function') playbackTimer.unref();
  tick();
}

function pausePlayback() {
  stopTimer();
  renderAll();
}

function nextPosition() {
  const items = playbackItems();
  const segCount = items.length - 1;
  if (segCount <= 0) return null;
  let p = state.playback.position + 0.02 * state.playback.speed;
  if (p >= segCount) return segCount; // 到达末姿态
  return p;
}

/* 位置 p 的语义：整数 i 表示第 i 个姿态；i + f 表示第 i→i+1 段的 f 比例。 */
function renderPlaybackFrame() {
  const items = playbackItems();
  const p = Math.min(state.playback.position, items.length - 1);
  const i = Math.floor(p);
  const f = p - i;
  if (i >= items.length - 1) {
    state.playback.position = items.length - 1;
    renderStageForPose(items[items.length - 1].pose, { playing: true });
    updatePlayhead(items.length - 1, items);
    return;
  }
  const from = items[i].pose;
  const to = items[i + 1].pose;
  const inter = segmentAt(items.map((x) => x.pose), i, f);
  const pose = { ...from, points: inter ? inter.points : from.points, label: `${from.label} → ${to.label}` };
  renderStageForPose(pose, { playing: true, inter, from, to, index: i, frac: f });
  updateStageFrameChrome(inter);
  updatePlayhead(p, items);
}

function seekPlayhead(value) {
  state.playback.position = value;
  renderPlaybackFrame();
}

function updatePlayhead(p, items) {
  const segCount = Math.max(1, items.length - 1);
  const i = Math.floor(p);
  const f = p - i;
  if (ui.playhead) {
    ui.playhead.max = String(Math.max(0, items.length - 1));
    ui.playhead.value = String(Math.min(items.length - 1, p));
  }
  if (ui.stepInfo) {
    const seg = items[Math.min(i, items.length - 1)];
    const next = items[Math.min(i + 1, items.length - 1)];
    const label = p >= items.length - 1
      ? `到达：${seg.pose.label}`
      : `第 ${i + 1} 段：${seg.pose.label} → ${next.pose.label} · ${(f * 100).toFixed(0)}%`;
    ui.stepInfo.textContent = label;
  }
}

function stepBy(dir) {
  stopTimer();
  const items = playbackItems();
  const p = state.playback.position;
  if (dir < 0) {
    // 从分段中间先退回段首，再退到上一姿态。
    const atNode = Math.abs(p - Math.round(p)) < 1e-6;
    const target = atNode ? Math.round(p) - 1 : Math.floor(p);
    state.playback.position = Math.max(0, target);
  } else {
    const atNode = Math.abs(p - Math.round(p)) < 1e-6;
    const target = atNode ? Math.round(p) + 1 : Math.ceil(p);
    state.playback.position = Math.min(items.length - 1, target);
  }
  renderPlaybackFrame();
}

/* ---------- 渲染 ---------- */

function renderAll() {
  renderModeChrome();
  renderControlTabs();
  renderPoseList();
  renderBranchList();
  renderSegmentList();
  renderDetail();
  renderDiagnostics();
  renderStage();
  renderPlaybackBar();
}

function renderModeChrome() {
  const sideBtn = $('btn-view-side');
  const frontBtn = $('btn-view-front');
  const mirrorBtn = $('btn-mirror');
  if (sideBtn) sideBtn.classList.toggle('is-active', view === 'side');
  if (frontBtn) frontBtn.classList.toggle('is-active', view === 'frontal');
  if (mirrorBtn) {
    mirrorBtn.classList.toggle('is-active', view === 'frontal' && mirror);
    mirrorBtn.textContent = mirror ? '镜像：开' : '镜像：关';
    mirrorBtn.disabled = view === 'side';
  }
  const banner = $('view-banner');
  if (banner) {
    const L = orientationLabels(view, mirror);
    banner.textContent = view === 'frontal'
      ? `正面镜像视图 · 屏幕左 = ${L.screenLeft} · 保存舌位不变`
      : '侧面解剖视图 · 左侧为唇侧、右侧为咽侧';
  }
}

function renderStage() {
  if (!ui.svgHost) return;
  let pose;
  let inter = null;
  if (state.paused) {
    const snap = pausedSnapshot(state);
    const from = findPoseById(state, state.paused.fromPoseId);
    // 暂停中已创建分支时，继续显示该分支（跟随拖动更新）。
    const branchPose = dragSession.branchPoseId
      ? findPoseById(state, dragSession.branchPoseId)
      : null;
    pose = branchPose || { ...from, points: snap.points, label: '暂停中：插值姿态' };
    inter = snap;
  } else if (state.playback.playing) {
    return; // 由 renderPlaybackFrame 驱动
  } else {
    const entry = selectedEntry(state);
    pose = entry ? entry.pose : state.exercise.poses[0];
  }

  const svg = view === 'side'
    ? renderSideScene({ pose, selectedControl })
    : renderFrontalScene({ pose, selectedControl, mirror });
  ui.svgHost.innerHTML = svg;

  attachHandles();
  renderStageNotes(pose, inter);
}

function renderStageForPose(pose, opts) {
  const svg = view === 'side'
    ? renderSideScene({ pose, selectedControl })
    : renderFrontalScene({ pose, selectedControl, mirror });
  ui.svgHost.innerHTML = svg;
  attachHandles();
  renderStageNotes(pose, opts.inter || null);
}

/* 播放/插值帧更新时，同步画面提示、插值段状态与进度文字。 */
function updateStageFrameChrome(inter) {
  const badge = $('stage-badge');
  if (badge) {
    badge.innerHTML = state.playback.playing
      ? '<span class="badge badge--playing">播放中</span>'
      : '<span class="badge">逐步查看 · 插值帧</span>';
  }
  if (ui.blocked) {
    if (inter && inter.problems.length) {
      ui.blocked.classList.add('is-blocked');
      ui.blocked.textContent = '这一段被标记为' + statusText(inter.status) + '：'
        + inter.problems.map((p) => p.message).join('；')
        + '。播放不会强行把舌尖拉进硬腭。';
    } else {
      ui.blocked.classList.remove('is-blocked');
      ui.blocked.textContent = '平滑过渡中：插值点均在各自的局部活动范围内。';
    }
  }
}

function renderStageNotes(pose, inter) {
  const badge = $('stage-badge');
  if (!badge) return;
  if (state.paused) {
    badge.innerHTML = '<span class="badge badge--paused">暂停 · 拖动控制点会创建新分支</span>';
    if (ui.blocked) {
      ui.blocked.classList.remove('is-blocked');
      ui.blocked.textContent = dragSession.branchPoseId
        ? '分支已创建：原始姿态未改变，继续拖动只会更新这个分支。'
        : '暂停中：原始姿态不会被改动；拖动任意控制点将生成新分支。';
    }
    return;
  }
  if (state.playback.playing) {
    badge.innerHTML = '<span class="badge badge--playing">播放中</span>';
    if (ui.blocked) {
      if (inter && inter.problems.length) {
        ui.blocked.classList.add('is-blocked');
        ui.blocked.textContent = '这一段被标记为' + statusText(inter.status) + '：'
          + inter.problems.map((p) => p.message).join('；');
      } else {
        ui.blocked.classList.remove('is-blocked');
        ui.blocked.textContent = '平滑过渡中：插值点均在各自的局部活动范围内。';
      }
    }
    return;
  }
  const entry = selectedEntry(state);
  const v = entry ? validatePose(entry.pose) : null;
  badge.innerHTML = entry
    ? `<span class="badge">${entry.kind === 'branch' ? '分支姿态' : '原始姿态'} · ${escapeHtml(entry.pose.label)}</span>`
    : '';
  if (!ui.blocked) return;
  ui.blocked.classList.remove('is-blocked');
  if (v && !v.ok) {
    ui.blocked.textContent = '坐标检查：' + v.issues.map((i) => i.message).join('；');
  } else {
    ui.blocked.textContent = '拖动画面中的彩色控制点来调整姿态；用下方“播放 / 逐步进度”查看姿态之间的过渡。';
  }
}

function attachHandles() {
  const svg = ui.svgHost.querySelector('svg');
  if (!svg) return;
  svg.querySelectorAll('circle.handle').forEach((circle) => {
    const id = circle.getAttribute('data-control');
    circle.addEventListener('pointerdown', (ev) => beginDrag(ev, id, svg));
  });
}

function beginDrag(ev, controlId, svg) {
  ev.preventDefault();
  if (ev.target && ev.target.setPointerCapture) {
    try { ev.target.setPointerCapture(ev.pointerId); } catch { /* ignore */ }
  }
  selectedControl = controlId;
  renderControlTabs();
  // 每次新手势从"未创建分支"开始；暂停中第一次移动才分叉。
  dragSession = { branchPoseId: null };
  const move = (moveEv) => {
    // 拖动过程中会重绘舞台，旧 SVG 节点会被替换；每次都取当前舞台里的 SVG，
    // 避免 getScreenCTM() 在脱离文档的旧节点上返回 null 而丢失坐标。
    const liveSvg = ui.svgHost.querySelector('svg') || svg;
    const svgPoint = clientToSvg(liveSvg, moveEv.clientX, moveEv.clientY);
    if (!svgPoint) return;
    const displayPoint = view === 'side'
      ? fromSideSvg(svgPoint[0], svgPoint[1])
      : fromFrontSvg(svgPoint[0], svgPoint[1]);
    const clampedDisplay = clampDisplay(displayPoint);
    applyDrag(controlId, clampedDisplay);
  };
  const up = () => {
    window.removeEventListener('pointermove', move);
    window.removeEventListener('pointerup', up);
    window.removeEventListener('pointercancel', up);
    dragSession = { branchPoseId: null };
    renderAll();
  };
  window.addEventListener('pointermove', move);
  window.addEventListener('pointerup', up);
  window.addEventListener('pointercancel', up);
}

function applyDrag(controlId, displayPoint) {
  let res;
  if (dragSession.branchPoseId) {
    // 同一次手势内：只更新刚才创建的分支，不再新增分支。
    res = editPoseById(state, dragSession.branchPoseId, controlId, displayPoint, view, mirror);
  } else {
    res = dragControl(state, controlId, displayPoint, view, mirror);
    if (res.kind === 'branch') {
      dragSession.branchPoseId = res.poseId;
      toast('已创建新分支；原始练习未修改');
    }
  }
  if (res.kind === 'none') {
    toast(res.reason || '没有可编辑姿态');
    return;
  }
  renderStage();
  renderPoseList();
  renderBranchList();
  renderSegmentList();
  renderDetail();
  renderDiagnostics();
  renderStageNotesAfterDrag();
}

function renderStageNotesAfterDrag() {
  if (!ui.blocked || !state.paused) return;
  ui.blocked.classList.remove('is-blocked');
  ui.blocked.textContent = dragSession.branchPoseId
    ? '分支已创建：本次拖动会持续更新这个分支；松开后可在分支列表选中它。'
    : '暂停仍在继续：每次拖动控制点都会产生一个新分支。';
}

/* 屏幕坐标 → 显示归一化坐标，限制在实际可拖动的边界。 */
function clampDisplay(p) {
  return [Math.min(1, Math.max(0, p[0])), Math.min(1, Math.max(0, p[1]))];
}

function clientToSvg(svg, clientX, clientY) {
  const pt = svg.createSVGPoint();
  pt.x = clientX;
  pt.y = clientY;
  const ctm = svg.getScreenCTM();
  if (!ctm) return null;
  const local = pt.matrixTransform(ctm.inverse());
  return [local.x, local.y];
}

/* ---------- 侧栏 ---------- */

function renderPoseList() {
  if (!ui.poseList) return;
  const ex = state.exercise;
  const segs = analyzePlayback(ex, false);
  const rows = ex.poses.map((p, i) => {
    const active = state.selection && state.selection.kind === 'pose' && state.selection.id === p.id;
    const issue = validatePose(p);
    const seg = segs[i];
    const statusCls = seg ? ('seg--' + seg.status) : '';
    const segNote = seg
      ? `<div class="seg-note ${statusCls}">${seg.status === 'ok'
        ? '下一段可平滑过渡'
        : '下一段：' + escapeHtml(seg.problems.map((x) => x.label + ' · ' + x.message).join('；'))}</div>`
      : '';
    return `<li class="pose-row${active ? ' is-active' : ''}" data-pose-row="${p.id}">
      <button class="pose-select" data-pose-id="${p.id}">
        <span class="pose-index">${i + 1}</span>
        <span class="pose-main">
          <span class="pose-label">${escapeHtml(p.label)}</span>
          <span class="pose-coords">舌尖 ${fmtPoint(p.points.tongueTip)} · 舌背 ${fmtPoint(p.points.tongueDorsum)}</span>
        </span>
        <span class="pose-flags">
          ${issue.ok ? '' : '<span class="flag flag--error" title="坐标需修正">!</span>'}
          ${seg ? `<span class="seg-dot ${statusCls}" title="${escapeHtml(statusText(seg.status))}"></span>` : ''}
        </span>
      </button>
      ${segNote}
    </li>`;
  }).join('');
  ui.poseList.innerHTML = rows;
  for (const el of ui.poseList.querySelectorAll('.pose-select')) {
    el.addEventListener('click', () => {
      clearPause(state);
      dragSession = { branchPoseId: null };
      selectPose(state, el.getAttribute('data-pose-id'));
      state.playback.position = 0;
      stopTimer();
      renderAll();
    });
  }
}

function renderBranchList() {
  if (!ui.branchList) return;
  const branches = state.exercise.branches;
  if (!branches.length) {
    ui.branchList.innerHTML = '<p class="empty">还没有分支。播放中暂停在任意两姿态之间，再拖动控制点即可生成。</p>';
    return;
  }
  ui.branchList.innerHTML = branches.map((b, i) => {
    const active = state.selection && state.selection.kind === 'branch' && state.selection.id === b.id;
    const from = findPoseById(state, b.fork ? b.fork.fromPoseId : '');
    const to = findPoseById(state, b.fork ? b.fork.toPoseId : '');
    const v = validatePose(b.pose);
    return `<li class="branch-row${active ? ' is-active' : ''}" data-branch-id="${b.id}">
      <button class="branch-select" data-branch-id="${b.id}">
        <span class="branch-index">B${i + 1}</span>
        <span class="branch-main">
          <span class="branch-label">${escapeHtml(b.pose.label)}</span>
          <span class="branch-meta">来自「${escapeHtml(from ? from.label : '?')}」→「${escapeHtml(to ? to.label : '?')}」 · ${(b.t * 100).toFixed(0)}%</span>
        </span>
        <span class="pose-flags">${v.ok ? '' : '<span class="flag flag--error">!</span>'}</span>
      </button>
    </li>`;
  }).join('');
  ui.branchList.querySelectorAll('.branch-select').forEach((el) => {
    el.addEventListener('click', () => {
      const id = el.getAttribute('data-branch-id');
      const b = state.exercise.branches.find((x) => x.id === id);
      if (!b) return;
      clearPause(state);
      dragSession = { branchPoseId: null };
      selectPose(state, b.pose.id);
      stopTimer();
      renderAll();
    });
  });}

function renderSegmentList() {
  if (!ui.segmentList) return;
  const segs = analyzePlayback(state.exercise, state.playback.includeBranches);
  const items = buildPlaybackSequence(state.exercise, state.playback.includeBranches);
  ui.segmentList.innerHTML = segs.map((seg) => {
    const cls = 'segment segment--' + seg.status;
    const branchNote = items[seg.index + 1] && items[seg.index + 1].viaBranch
      ? '<span class="seg-tag">经分支</span>' : '';
    return `<li class="${cls}" data-seg-index="${seg.index}">
      <div class="segment-head">
        <span class="seg-index">${seg.index + 1}</span>
        <span class="seg-title">${escapeHtml(seg.fromLabel)} <span class="arrow">→</span> ${escapeHtml(seg.toLabel)}</span>
        ${branchNote}
        <span class="seg-status">${escapeHtml(statusText(seg.status))}</span>
      </div>
      ${seg.problems.length ? `<ul class="seg-problems">${seg.problems.map((p) => `<li>${escapeHtml(p.message)}${p.at ? ` · t≈${Math.round(p.at.t * 100)}%` : ''}</li>`).join('')}</ul>` : ''}
    </li>`;
  }).join('') || '<p class="empty">至少需要两个姿态才能形成过渡段。</p>';

  ui.segmentList.querySelectorAll('[data-seg-index]').forEach((el) => {
    el.addEventListener('click', () => {
      const i = Number(el.getAttribute('data-seg-index'));
      if (state.paused) clearPause(state);
      // 停在段中点：既能看到插值帧，也便于接着“在当前位置暂停”建分支。
      state.playback.position = Math.min(i + 0.5, Math.max(0, items.length - 1));
      stopTimer();
      renderPlaybackFrame();
    });
  });

  const blocked = segs.filter((s) => s.status !== 'ok');
  const banner = $('seg-alert');
  if (banner) {
    if (blocked.length) {
      banner.style.display = 'block';
      banner.innerHTML = `⚠ ${blocked.length} 段无法平滑过渡：`
        + blocked.map((s) => `第 ${s.index + 1} 段`).join('、')
        + '。到达这些边界时不会强行插值，也不会让舌尖穿过硬腭。';
    } else {
      banner.style.display = 'none';
    }
  }
}

function renderDetail() {
  if (!ui.detail) return;
  const entry = selectedEntry(state);
  if (!entry) {
    if (state.paused) {
      const snap = pausedSnapshot(state);
      const from = findPoseById(state, state.paused.fromPoseId);
      const to = findPoseById(state, state.paused.toPoseId);
      ui.detail.innerHTML = `<h3>暂停中 · ${(state.paused.t * 100).toFixed(0)}%</h3>
        <p class="muted">${escapeHtml(from.label)} → ${escapeHtml(to.label)}</p>
        <p class="hint">拖动任意控制点会在这一点创建新分支；原始姿态保持不变。</p>
        ${snap ? `<pre class="coords">${escapeHtml(coordText(snap.points))}</pre>` : ''}`;
      return;
    }
    ui.detail.innerHTML = '<p class="empty">选择一个姿态查看坐标与学生说明。</p>';
    return;
  }
  const p = entry.pose;
  const L = orientationLabels(view, mirror);
  const leftText = p[L.leftTextFrom] || p.studentLeft;
  const rightText = p[L.rightTextFrom] || p.studentRight;
  const editable = entry.kind === 'pose';
  ui.detail.innerHTML = `<h3>${escapeHtml(p.label)}${entry.kind === 'branch' ? ' <span class="tag">分支</span>' : ''}</h3>
    ${editable ? `<div class="pose-editor">
      <label>姿态名称<input id="edit-label" data-edit="label" value="${escapeAttr(p.label)}"></label>
      <label>${escapeHtml(L.textLeft)} 的说明<input id="edit-left" data-edit="studentLeft" value="${escapeAttr(leftText)}"></label>
      <label>${escapeHtml(L.textRight)} 的说明<input id="edit-right" data-edit="studentRight" value="${escapeAttr(rightText)}"></label>
    </div>` : ''}
    <div class="student-notes">
      <div><span class="note-side">${escapeHtml(L.textLeft)}</span><p>${escapeHtml(leftText)}</p></div>
      <div><span class="note-side">${escapeHtml(L.textRight)}</span><p>${escapeHtml(rightText)}</p></div>
    </div>
    <p class="view-note-line">${escapeHtml(L.note)}</p>
    <h4>解剖坐标（保存值）</h4>
    <table class="coord-table">
      <thead><tr><th>控制点</th><th>局部范围</th><th>保存坐标</th><th>显示坐标</th></tr></thead>
      <tbody>
        ${CONTROL_IDS.map((id) => {
    const r = CONTROL_META[id].range;
    const disp = projectPoint(p.points[id], view, mirror);
    const isSel = id === selectedControl;
    return `<tr${isSel ? ' class="is-selected"' : ''}>
            <td><span class="dot" style="background:${CONTROL_META[id].color}"></span>${CONTROL_META[id].label}</td>
            <td class="mono">x ${r.min[0]}–${r.max[0]}<br>y ${r.min[1]}–${r.max[1]}</td>
            <td class="mono">${fmtPoint(p.points[id])}</td>
            <td class="mono">${fmtPoint(disp)}</td>
          </tr>`;
  }).join('')}
      </tbody>
    </table>
    <div class="detail-actions">
      ${editable ? `<button id="detail-move-up" class="btn btn--sm">↑ 上移</button>
        <button id="detail-move-down" class="btn btn--sm">↓ 下移</button>` : ''}
      <button id="detail-delete-branch" class="danger-ghost"${entry.kind === 'branch' ? '' : ' disabled'}>删除此分支</button>
    </div>`;

  // 文字编辑：输入即更新模型，但重绘详情会丢焦点；用 input 事件只改模型，
  // 在 change/blur 时再刷新列表。
  ui.detail.querySelectorAll('input[data-edit]').forEach((input) => {
    const field = input.getAttribute('data-edit');
    input.addEventListener('input', () => {
      updatePoseText(state, p.id, field, input.value);
    });
    input.addEventListener('change', () => {
      renderPoseList();
      renderSegmentList();
      renderStageNotes(p, null);
    });
  });

  const up = $('detail-move-up');
  if (up) up.addEventListener('click', () => { movePose(state, p.id, -1); renderAll(); });
  const down = $('detail-move-down');
  if (down) down.addEventListener('click', () => { movePose(state, p.id, 1); renderAll(); });
  const del = $('detail-delete-branch');
  if (del) del.addEventListener('click', deleteSelectedBranch);
}

function escapeAttr(s) {
  return escapeHtml(s).replace(/`/g, '&#96;');
}

function renderDiagnostics() {
  if (!ui.diagnostics) return;
  const problems = [];
  state.exercise.poses.forEach((p) => {
    const v = validatePose(p);
    if (!v.ok) problems.push(`${p.label}：${v.issues.map((i) => i.message).join('；')}`);
  });
  state.exercise.branches.forEach((b) => {
    const v = validatePose(b.pose);
    if (!v.ok) problems.push(`${b.pose.label}：${v.issues.map((i) => i.message).join('；')}`);
  });
  if (!problems.length) {
    ui.diagnostics.innerHTML = '<p class="ok-line">✓ 所有保存姿态的坐标都在各自局部活动范围内，且没有进入硬腭保护区。</p>';
  } else {
    ui.diagnostics.innerHTML = problems.map((p) => `<p class="err-line">⚠ ${escapeHtml(p)}</p>`).join('');
  }
}

function renderPlaybackBar() {
  const items = playbackItems();
  const p = state.playback.position;
  if (ui.playhead) {
    ui.playhead.max = String(Math.max(0, items.length - 1));
    ui.playhead.value = String(Math.max(0, Math.min(items.length - 1, p)));
  }
  if (ui.stepInfo && !state.playback.playing) {
    if (items.length < 2) {
      ui.stepInfo.textContent = '至少需要两个姿态才能播放过渡。';
    } else {
      const i = Math.min(items.length - 1, Math.floor(p));
      const f = p - i;
      if (p >= items.length - 1) {
        ui.stepInfo.textContent = `到达：${items[items.length - 1].pose.label}`;
      } else {
        ui.stepInfo.textContent = `第 ${i + 1} 段：${items[i].pose.label} → ${items[i + 1].pose.label}`
          + (f > 0 ? ` · ${(f * 100).toFixed(0)}%` : '');
      }
    }
  }
  const pauseMidBtn = $('btn-pause-mid');
  if (pauseMidBtn) {
    const i = Math.floor(p);
    const f = p - i;
    pauseMidBtn.disabled = Boolean(state.paused) || items.length < 2 || !(f > 0.02 && f < 0.98);
    pauseMidBtn.textContent = state.paused ? '已暂停（可拖动控制点）' : '在当前位置暂停';
  }
}

function pauseAtCurrentPosition() {
  const items = playbackItems();
  const p = state.playback.position;
  const i = Math.floor(p);
  const f = p - i;
  if (items.length < 2 || !(f > 0.02 && f < 0.98)) {
    toast('请先把播放头拖到两姿态之间（进度条中间）再暂停');
    return;
  }
  const from = items[i].pose;
  const to = items[i + 1].pose;
  pauseAtIds(state, from.id, to.id, f, i);
  stopTimer();
  toast('已暂停在中间；现在拖动控制点会创建新分支');
  renderAll();
}

/* ---------- 工具 ---------- */

function fmtPoint(p) {
  return `(${p[0].toFixed(2)}, ${p[1].toFixed(2)})`;
}

function coordText(points) {
  return CONTROL_IDS.map((id) => `${CONTROL_META[id].label}: ${fmtPoint(points[id])}`).join('\n');
}

function escapeHtml(s) {
  return String(s)
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;')
    .replace(/'/g, '&#39;');
}

/* ---------- 调试 / 测试入口 ---------- */

export function getAppState() {
  return state;
}

/* 供 UI 冒烟测试模拟一次控制点拖动（与 pointermove 路径相同）。 */
export function __test_dragForUi(controlId, displayPoint) {
  dragSession = { branchPoseId: null };
  applyDrag(controlId, displayPoint);
  const res = state.lastAction;
  dragSession = { branchPoseId: null };
  return res;
}

/* 测试入口：模拟 pointermove 的连续拖动，返回本次手势最终结果。 */
export function __test_dragSequenceForUi(controlId, points) {
  dragSession = { branchPoseId: null };
  for (const p of points) applyDrag(controlId, p);
  const res = state.lastAction;
  dragSession = { branchPoseId: null };
  return res;
}

export function __test_selectBranch(branchId) {
  const b = state.exercise.branches.find((x) => x.id === branchId);
  if (!b) return false;
  selectPose(state, b.pose.id);
  renderAll();
  return true;
}

export function setAppState(next) {
  state = next;
  renderAll();
}

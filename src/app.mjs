// 笔锋课堂练习页入口：把核心模块接到 DOM / Pointer Events / localStorage。
// 纯原生 ES Module，无第三方依赖。所有领域逻辑都在 src/core 下且可被 Node 测试。

import { renderScene } from './core/render.mjs';
import { StrokeStore } from './core/strokes.mjs';
import { GestureTracker } from './core/gesture.mjs';
import { normalizePointerEvent, observationsFromRecord } from './core/sampling.mjs';
import { toPaperObservation } from './core/ingest.mjs';
import { loadPersisted, persistState } from './core/storage.mjs';
import { compileReplay, strokesAtCursor, ReplayPlayer } from './core/replay.mjs';
import { PAPER_W, PAPER_H, normalizeDeg, brushAnglePaper } from './core/transform.mjs';

const $ = (id) => document.getElementById(id);

const canvas = $('paper-canvas');
const ctx = canvas.getContext('2d');
const replayCanvas = $('replay-canvas');
const rctx = replayCanvas.getContext('2d');

const view = {
  paperW: PAPER_W,
  paperH: PAPER_H,
  vw: 0,
  vh: 0,
  rotation: 0,
  zoom: 1,
  panX: 0,
  panY: 0,
};

const options = {
  showSmooth: true,
  showPoints: false,
  showTilt: false,
  grid: 'mi',
  color: '#1c1917',
  brushSize: 18,
  pressureMode: 'device', // 'device' | 'fixed'（鼠标用户可选固定压力）
  fixedPressure: 0.55,
};

let store = new StrokeStore();
const gestures = new GestureTracker();
let selectedStrokeId = null;
let renderQueued = false;
let toastTimer = null;
let gestureViewStart = null;

// 回放状态
let replay = null; // { script, compiled, player }
let replayTableRows = [];

/* ---------------- 持久化与控件同步 ---------------- */

function persistNow() {
  const ok = persistState({
    strokes: store.strokes,
    settings: options,
    view: { rotation: view.rotation, zoom: view.zoom },
  });
  $('stat-storage').textContent = ok ? '本地存储已保存' : '本地存储写入失败（配额/隐私模式）';
  return ok;
}

function applySavedState() {
  const saved = loadPersisted();
  if (!saved) return;
  if (Array.isArray(saved.strokes)) store = StrokeStore.fromJSON({ strokes: saved.strokes });
  if (saved.settings && typeof saved.settings === 'object') Object.assign(options, saved.settings);
  if (saved.view && typeof saved.view === 'object') {
    if (Number.isFinite(saved.view.rotation)) view.rotation = normalizeDeg(saved.view.rotation);
    if (Number.isFinite(saved.view.zoom) && saved.view.zoom > 0) view.zoom = saved.view.zoom;
  }
}

function syncControlsFromOptions() {
  $('toggle-smooth').checked = !!options.showSmooth;
  $('toggle-points').checked = !!options.showPoints;
  $('toggle-tilt').checked = !!options.showTilt;
  $('grid-mode').value = options.grid || 'mi';
  $('brush-size').value = options.brushSize;
  $('brush-size-val').textContent = String(options.brushSize);
  $('fixed-pressure').value = options.fixedPressure;
  $('fixed-pressure-val').textContent = Number(options.fixedPressure).toFixed(2);
  const mode = options.pressureMode === 'fixed' ? 'fixed' : 'device';
  const radio = document.querySelector(`input[name="pressure-mode"][value="${mode}"]`);
  if (radio) radio.checked = true;
  $('fixed-pressure').disabled = mode !== 'fixed';
  $('fixed-pressure-wrap').classList.toggle('is-disabled', mode !== 'fixed');
  document.querySelectorAll('.swatch').forEach((b) => {
    b.classList.toggle('is-active', b.dataset.color === options.color);
  });
  updateViewLabels();
}

/* ---------------- 画布尺寸与渲染调度 ---------------- */

function fitCanvas(c) {
  const rect = c.getBoundingClientRect();
  const dpr = Math.min(window.devicePixelRatio || 1, 2.5);
  const w = Math.max(1, Math.round(rect.width));
  const h = Math.max(1, Math.round(rect.height));
  const bw = Math.round(w * dpr);
  const bh = Math.round(h * dpr);
  if (c.width !== bw || c.height !== bh) {
    c.width = bw;
    c.height = bh;
  }
  const context = c.getContext('2d');
  context.setTransform(dpr, 0, 0, dpr, 0, 0);
  return { w, h, context };
}

function mainStrokesForRender() {
  return store.active ? [...store.strokes, store.active.toRenderStroke()] : store.strokes;
}

function renderMain() {
  const { w, h } = fitCanvas(canvas);
  view.vw = w;
  view.vh = h;
  renderScene(ctx, {
    vw: w,
    vh: h,
    paperW: view.paperW,
    paperH: view.paperH,
    rotation: view.rotation,
    zoom: view.zoom,
    panX: view.panX,
    panY: view.panY,
    strokes: mainStrokesForRender(),
    options,
    selectedStrokeId,
  });
  updateStatus();
}

function scheduleRender() {
  if (renderQueued) return;
  renderQueued = true;
  requestAnimationFrame(() => {
    renderQueued = false;
    renderMain();
  });
}

function renderReplayFrame() {
  if (!replay) return;
  const { compiled, player } = replay;
  const { w, h, context } = fitCanvas(replayCanvas);
  if (w < 10 || h < 10) return;
  const cursor = player.cursor;
  const strokes = strokesAtCursor(compiled, cursor);
  const entry = cursor >= 0 ? compiled.flat[cursor] : null;
  renderScene(context, {
    vw: w,
    vh: h,
    paperW: compiled.view.paperW,
    paperH: compiled.view.paperH,
    rotation: compiled.view.rotation,
    zoom: 1,
    panX: 0,
    panY: 0,
    strokes,
    options,
    highlight: entry ? { strokeIndex: entry.strokeIndex, sampleIndex: entry.sampleIndex } : null,
  });
}

function scheduleReplayRender() {
  requestAnimationFrame(renderReplayFrame);
}

/* ---------------- 提示与状态条 ---------------- */

function toast(message, ms = 2200) {
  const el = $('toast');
  el.textContent = message;
  el.hidden = false;
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => {
    el.hidden = true;
  }, ms);
}

function updateStatus() {
  $('stat-strokes').textContent = `${store.strokes.length} 笔${store.active ? '（书写中…）' : ''}`;
  $('stat-samples').textContent = `${store.totalSamples()} 样本`;
}

function updateViewLabels() {
  $('rotation-val').textContent = `${Math.round(normalizeDeg(view.rotation))}°`;
  $('zoom-val').textContent = `${Math.round(view.zoom * 100)}%`;
}

function updateLiveReadout() {
  const el = $('live-readout');
  const builder = store.active;
  if (!builder || builder.samples.length === 0) {
    el.textContent = '就绪：落笔后显示最新样本的时间 / 坐标 / 压力 / 倾角';
    return;
  }
  const s = builder.samples[builder.samples.length - 1];
  const pTag = s.pKind === 'interpolated' ? '（压力插值）' : s.pSource === 'fixed' || builder.meta.pressureMode === 'fixed' ? '（固定压力）' : '';
  el.textContent =
    `t ${s.t.toFixed(1)}ms · 纸面 x ${s.x.toFixed(1)} y ${s.y.toFixed(1)} · ` +
    `压力 ${s.p.toFixed(3)}${pTag} · 倾角 ${s.tx.toFixed(0)}°/${s.ty.toFixed(0)}°`;
}

/* ---------------- 笔段列表 ---------------- */

function badgeFor(status) {
  const b = document.createElement('span');
  if (status === 'interrupted') {
    b.className = 'badge badge-interrupted';
    b.textContent = '中断';
  } else if (status === 'active') {
    b.className = 'badge badge-active';
    b.textContent = '书写中';
  } else {
    b.className = 'badge badge-complete';
    b.textContent = '完整';
  }
  return b;
}

function renderStrokeList() {
  const list = $('stroke-list');
  $('stroke-count-badge').textContent = String(store.strokes.length);
  list.innerHTML = '';

  if (store.strokes.length === 0 && !store.active) {
    const p = document.createElement('p');
    p.className = 'empty-note';
    p.textContent = '还没有笔画。在左侧画布落笔即可，每一笔的原始样本都会保存在本机。';
    list.appendChild(p);
    return;
  }

  store.strokes.forEach((stroke, i) => {
    const row = document.createElement('div');
    row.className = 'stroke-row' + (selectedStrokeId === stroke.id ? ' is-selected' : '');
    row.dataset.id = stroke.id;
    row.tabIndex = 0;
    row.setAttribute('role', 'button');
    row.setAttribute('aria-label', `第 ${i + 1} 笔，${stroke.samples.length} 个样本，${stroke.status === 'interrupted' ? '已中断' : '完整'}`);

    row.appendChild(badgeFor(stroke.status));

    const name = document.createElement('span');
    name.className = 'stroke-name';
    name.textContent = `第 ${i + 1} 笔`;
    row.appendChild(name);

    const meta = document.createElement('span');
    meta.className = 'stroke-meta';
    const dur = Math.max(0, Math.round((stroke.endedAt ?? stroke.createdAt ?? 0) - (stroke.createdAt ?? 0)));
    meta.textContent = `${stroke.samples.length} 样本 · ${dur}ms${stroke.rotation ? ` · 旋转${Math.round(normalizeDeg(stroke.rotation))}°` : ''}`;
    row.appendChild(meta);

    const del = document.createElement('button');
    del.className = 'stroke-del';
    del.type = 'button';
    del.textContent = '✕';
    del.title = '删除这一笔';
    del.dataset.action = 'delete';
    del.setAttribute('aria-label', `删除第 ${i + 1} 笔`);
    row.appendChild(del);

    list.appendChild(row);
  });

  if (store.active) {
    const row = document.createElement('div');
    row.className = 'stroke-row';
    row.appendChild(badgeFor('active'));
    const name = document.createElement('span');
    name.className = 'stroke-name';
    name.textContent = `第 ${store.strokes.length + 1} 笔`;
    row.appendChild(name);
    const meta = document.createElement('span');
    meta.className = 'stroke-meta';
    meta.textContent = `${store.active.samples.length} 样本…`;
    row.appendChild(meta);
    const spacer = document.createElement('span');
    row.appendChild(spacer);
    list.appendChild(row);
  }
}

$('stroke-list').addEventListener('click', (e) => {
  const delBtn = e.target.closest('[data-action="delete"]');
  const row = e.target.closest('.stroke-row');
  if (!row) return;
  const id = row.dataset.id;
  if (delBtn && id) {
    const removed = store.remove(id);
    if (removed) {
      if (selectedStrokeId === id) selectedStrokeId = null;
      persistNow();
      renderStrokeList();
      scheduleRender();
      toast(`已删除该笔（${removed.samples.length} 样本）`);
    }
    return;
  }
  if (id) {
    selectedStrokeId = selectedStrokeId === id ? null : id;
    renderStrokeList();
    scheduleRender();
  }
});

$('stroke-list').addEventListener('keydown', (e) => {
  if (e.key === 'Enter' || e.key === ' ') {
    const row = e.target.closest('.stroke-row');
    if (row && row.dataset.id) {
      e.preventDefault();
      selectedStrokeId = selectedStrokeId === row.dataset.id ? null : row.dataset.id;
      renderStrokeList();
      scheduleRender();
    }
  }
});

/* ---------------- 指针书写管线 ---------------- */

function canvasRect() {
  return canvas.getBoundingClientRect();
}

function feedRecordToActive(rec) {
  const builder = store.active;
  if (!builder) return;
  const snapshot = builder.meta.viewSnapshot ?? view;
  for (const o of observationsFromRecord(rec)) {
    store.add(toPaperObservation(o, snapshot, options.pressureMode, options.fixedPressure));
  }
}

function onPointerDown(e) {
  // 鼠标只响应主键；触控笔/触摸的按下 button 均为 0。
  if (e.pointerType === 'mouse' && e.button !== 0) return;
  e.preventDefault();

  const rec = normalizePointerEvent(e, canvasRect());
  try {
    canvas.setPointerCapture(e.pointerId);
  } catch {
    /* 某些环境在指针已释放时调用会抛错，忽略 */
  }

  const action = gestures.down(rec);

  if (action.action === 'begin-draw') {
    const snapshot = {
      paperW: view.paperW,
      paperH: view.paperH,
      vw: view.vw,
      vh: view.vh,
      rotation: view.rotation,
      zoom: view.zoom,
      panX: view.panX,
      panY: view.panY,
    };
    store.begin({
      pointerId: e.pointerId,
      pointerType: e.pointerType,
      createdAt: Date.now(),
      rotation: view.rotation,
      pressureMode: options.pressureMode,
      fixedPressure: options.fixedPressure,
      brushSize: options.brushSize,
      color: options.color,
      viewSnapshot: snapshot,
    });
    feedRecordToActive(rec);
    renderStrokeList();
    updateLiveReadout();
    scheduleRender();
  } else if (action.action === 'begin-gesture') {
    // 第二指落下 = 触摸缩放/扭转手势：先把缩放前已画的段定稿，
    // 之后手势期间的所有移动都不会进入笔画。
    if (store.active) {
      store.finish('complete', 'pinch-start');
      persistNow();
      renderStrokeList();
    }
    gestureViewStart = {
      zoom: view.zoom,
      rotation: view.rotation,
      panX: view.panX,
      panY: view.panY,
    };
    scheduleRender();
  }
}

function onPointerMove(e) {
  const rec = normalizePointerEvent(e, canvasRect());
  const action = gestures.move(rec);

  if (action.action === 'sample' && store.active && store.active.meta.pointerId === e.pointerId) {
    feedRecordToActive(rec);
    updateLiveReadout();
    // 列表里的进行中样本数低频刷新即可（每帧最多一次渲染列表开销可控）。
    if (!onPointerMove._lastList || performance.now() - onPointerMove._lastList > 120) {
      onPointerMove._lastList = performance.now();
      renderStrokeList();
    }
    scheduleRender();
  } else if (action.action === 'gesture' && gestureViewStart) {
    view.zoom = Math.min(6, Math.max(0.4, gestureViewStart.zoom * action.zoom));
    view.rotation = gestureViewStart.rotation + action.rotationDelta;
    view.panX = gestureViewStart.panX + action.panDx;
    view.panY = gestureViewStart.panY + action.panDy;
    updateViewLabels();
    scheduleRender();
  }
}

function onPointerUp(e) {
  const rec = normalizePointerEvent(e, canvasRect());

  // 抬起事件本身可能携带最后一个样本，先入库再定稿。
  if (store.active && store.active.meta.pointerId === e.pointerId) {
    feedRecordToActive(rec);
    store.finish('complete', 'pointerup');
    persistNow();
    renderStrokeList();
    updateLiveReadout();
    scheduleRender();
  }

  const action = gestures.up(rec);
  if (action.action === 'end-all') {
    gestureViewStart = null;
    persistNow(); // 保存捏合后的视图
    updateViewLabels();
  }
  try {
    canvas.releasePointerCapture(e.pointerId);
  } catch {
    /* ignore */
  }
}

function onPointerCancel(e) {
  const rec = normalizePointerEvent(e, canvasRect());
  if (store.active && store.active.meta.pointerId === e.pointerId) {
    store.interrupt('pointercancel');
    persistNow();
    renderStrokeList();
    scheduleRender();
    toast('指针被系统取消：未完成笔画已标记为中断');
  }
  gestures.up(rec, true);
}

function onLostPointerCapture(e) {
  // 正常抬笔流程已先定稿，这里 active 为 null，直接忽略；
  // 只有“意外丢失捕获”才会走到中断分支。
  if (store.active && store.active.meta.pointerId === e.pointerId) {
    store.interrupt('capture-lost');
    persistNow();
    renderStrokeList();
    scheduleRender();
    toast('指针捕获丢失：未完成笔画已关闭并标记中断，后续移动不会补线');
  }
  gestures.up({ pointerId: e.pointerId }, true);
}

canvas.addEventListener('pointerdown', onPointerDown, { passive: false });
canvas.addEventListener('pointermove', onPointerMove, { passive: false });
canvas.addEventListener('pointerup', onPointerUp, { passive: false });
canvas.addEventListener('pointercancel', onPointerCancel, { passive: false });
canvas.addEventListener('lostpointercapture', onLostPointerCapture);
canvas.addEventListener('contextmenu', (e) => e.preventDefault());
canvas.addEventListener('wheel', (e) => {
  if (!e.ctrlKey && !e.metaKey) return; // 触控板捏合会发 ctrl+wheel
  e.preventDefault();
  view.zoom = Math.min(6, Math.max(0.4, view.zoom * (e.deltaY < 0 ? 1.12 : 0.89)));
  updateViewLabels();
  scheduleRender();
}, { passive: false });

/* ---------------- 工具栏控件 ---------------- */

document.querySelectorAll('.swatch').forEach((btn) => {
  btn.addEventListener('click', () => {
    options.color = btn.dataset.color;
    document.querySelectorAll('.swatch').forEach((b) => b.classList.toggle('is-active', b === btn));
    persistNow();
    scheduleRender();
  });
});

$('brush-size').addEventListener('input', (e) => {
  options.brushSize = Number(e.target.value);
  $('brush-size-val').textContent = String(options.brushSize);
  scheduleRender();
});
$('brush-size').addEventListener('change', persistNow);

document.querySelectorAll('input[name="pressure-mode"]').forEach((radio) => {
  radio.addEventListener('change', () => {
    options.pressureMode = document.querySelector('input[name="pressure-mode"]:checked').value;
    $('fixed-pressure').disabled = options.pressureMode !== 'fixed';
    $('fixed-pressure-wrap').classList.toggle('is-disabled', options.pressureMode !== 'fixed');
    persistNow();
    toast(options.pressureMode === 'fixed' ? `固定压力模式：${options.fixedPressure.toFixed(2)}（鼠标适用）` : '已切换为设备压感');
  });
});

$('fixed-pressure').addEventListener('input', (e) => {
  options.fixedPressure = Number(e.target.value);
  $('fixed-pressure-val').textContent = options.fixedPressure.toFixed(2);
});
$('fixed-pressure').addEventListener('change', persistNow);

$('toggle-smooth').addEventListener('change', (e) => {
  options.showSmooth = e.target.checked;
  persistNow();
  scheduleRender();
  scheduleReplayRender();
});
$('toggle-points').addEventListener('change', (e) => {
  options.showPoints = e.target.checked;
  persistNow();
  scheduleRender();
  scheduleReplayRender();
});
$('toggle-tilt').addEventListener('change', (e) => {
  options.showTilt = e.target.checked;
  persistNow();
  scheduleRender();
  scheduleReplayRender();
});
$('grid-mode').addEventListener('change', (e) => {
  options.grid = e.target.value;
  persistNow();
  scheduleRender();
  scheduleReplayRender();
});

function rotateView(delta) {
  view.rotation = normalizeDeg(view.rotation + delta);
  updateViewLabels();
  persistNow();
  scheduleRender();
}
$('btn-rotate-left').addEventListener('click', () => rotateView(-90));
$('btn-rotate-right').addEventListener('click', () => rotateView(90));
$('btn-zoom-in').addEventListener('click', () => {
  view.zoom = Math.min(6, view.zoom * 1.25);
  updateViewLabels();
  persistNow();
  scheduleRender();
});
$('btn-zoom-out').addEventListener('click', () => {
  view.zoom = Math.max(0.4, view.zoom / 1.25);
  updateViewLabels();
  persistNow();
  scheduleRender();
});
$('btn-reset-view').addEventListener('click', () => {
  view.rotation = 0;
  view.zoom = 1;
  view.panX = 0;
  view.panY = 0;
  updateViewLabels();
  persistNow();
  scheduleRender();
  toast('视图已复位（保存的笔迹始终在纸面坐标）');
});

$('btn-undo').addEventListener('click', undoLastStroke);

function undoLastStroke() {
  const removed = store.undoLast();
  if (!removed) {
    toast('没有可撤销的完整笔段');
    return;
  }
  if (selectedStrokeId === removed.id) selectedStrokeId = null;
  persistNow();
  renderStrokeList();
  scheduleRender();
  toast(`已撤销最后一笔（${removed.samples.length} 个样本，${removed.status === 'interrupted' ? '中断段' : '完整段'}）`);
}

$('btn-clear').addEventListener('click', () => {
  if (store.strokes.length === 0 && !store.active) {
    toast('画布已经是空的');
    return;
  }
  const ok = window.confirm(`确定清空全部 ${store.strokes.length} 个笔段？建议先“导出 JSON”备份。`);
  if (!ok) return;
  store.clear();
  selectedStrokeId = null;
  persistNow();
  renderStrokeList();
  scheduleRender();
  toast('已清空画布与本地记录');
});

$('btn-export').addEventListener('click', () => {
  const data = {
    app: 'bifeng-handwriting-practice',
    version: 1,
    exportedAt: new Date().toISOString(),
    paper: { width: PAPER_W, height: PAPER_H },
    view: { rotation: view.rotation, zoom: view.zoom },
    settings: { ...options },
    strokes: store.strokes,
  };
  const blob = new Blob([JSON.stringify(data, null, 2)], { type: 'application/json;charset=utf-8' });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  const stamp = new Date().toISOString().slice(0, 19).replace(/[:T]/g, '-');
  a.href = url;
  a.download = `bifeng-strokes-${stamp}.json`;
  document.body.appendChild(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 2000);
  toast(`已导出 ${store.strokes.length} 笔（含原始样本/压力/倾角/时间）`);
});

$('btn-import').addEventListener('click', () => $('import-file').click());
$('import-file').addEventListener('change', async (e) => {
  const file = e.target.files?.[0];
  e.target.value = '';
  if (!file) return;
  try {
    const data = JSON.parse(await file.text());
    const list = Array.isArray(data) ? data : data.strokes;
    if (!Array.isArray(list)) throw new Error('文件中没有 strokes 数组');
    store = StrokeStore.fromJSON({ strokes: list });
    selectedStrokeId = null;
    persistNow();
    renderStrokeList();
    scheduleRender();
    toast(`已导入 ${store.strokes.length} 笔`);
  } catch (err) {
    toast(`导入失败：${err.message}`);
  }
});

window.addEventListener('keydown', (e) => {
  const target = e.target;
  if (target && (target.tagName === 'INPUT' || target.tagName === 'SELECT' || target.tagName === 'TEXTAREA' || target.isContentEditable)) {
    return;
  }
  if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'z') {
    e.preventDefault();
    undoLastStroke();
  } else if (e.key === 'r' || e.key === 'R') {
    rotateView(90);
  }
});

/* ---------------- 回放面板 ---------------- */

function buildSampleTable(compiled) {
  const table = $('sample-table');
  table.innerHTML = '';
  replayTableRows = [];
  compiled.flat.forEach((entry, k) => {
    const s = entry.sample;
    const row = document.createElement('button');
    row.type = 'button';
    row.className = 'sample-row';
    row.dataset.index = String(k);
    const interp = s.pKind === 'interpolated'
      ? `<span class="interp-dot" title="压力由相邻时间戳插值">◈</span>`
      : '';
    row.innerHTML =
      `<span class="sr-idx">#${k + 1}</span>` +
      `<span>笔${entry.strokeIndex + 1}·样${entry.sampleIndex + 1} t=${s.t.toFixed(0)} (${s.x.toFixed(0)},${s.y.toFixed(0)}) ${interp}</span>` +
      `<span class="sr-p">p=${s.p.toFixed(2)}</span>`;
    row.addEventListener('click', () => {
      replay?.player.pause();
      replay?.player.seek(k);
    });
    table.appendChild(row);
    replayTableRows.push(row);
  });
}

function renderReplayReadout(snap) {
  const el = $('replay-readout');
  if (!snap.entry) {
    el.textContent = '—';
    return;
  }
  const { entry } = snap;
  const s = entry.sample;
  const stroke = replay.compiled.strokes[entry.strokeIndex];
  const angle = (brushAnglePaper(s.tx ?? 0, s.ty ?? 0, replay.compiled.view.rotation) * 180) / Math.PI;
  const pTag = s.pKind === 'interpolated'
    ? `<span class="tag-interp">压力插值(${s.pKind})</span>`
    : `<span>压力来源 ${s.pKind}</span>`;
  el.innerHTML =
    `全局样本 <b>${snap.cursor + 1}/${snap.length}</b> · 第 ${entry.strokeIndex + 1} 笔第 ${entry.sampleIndex + 1}/${stroke.samples.length} 样` +
    `（${stroke.status === 'interrupted' ? '中断段' : '完整段'}）<br>` +
    `t=<b>${s.t.toFixed(1)}ms</b> · 纸面 x=<b>${s.x.toFixed(1)}</b> y=<b>${s.y.toFixed(1)}</b><br>` +
    `p=<b>${s.p.toFixed(3)}</b> ${pTag} · tiltX=${s.tx.toFixed(1)}° tiltY=${s.ty.toFixed(1)}°<br>` +
    `纸面笔刷朝向角 <b>${angle.toFixed(1)}°</b>（视图旋转 ${Math.round(normalizeDeg(replay.compiled.view.rotation))}°）`;
}

function onReplayChange(snap) {
  const scrub = $('rp-scrub');
  scrub.max = String(Math.max(0, snap.length - 1));
  scrub.value = String(snap.cursor);
  scrub.disabled = snap.length === 0;
  $('rp-play').textContent = snap.playing ? '⏸ 暂停' : '▶ 播放';
  renderReplayReadout(snap);
  replayTableRows.forEach((row, i) => row.classList.toggle('is-active', i === snap.cursor));
  const activeRow = replayTableRows[snap.cursor];
  if (activeRow && snap.playing) activeRow.scrollIntoView({ block: 'nearest' });
  renderReplayFrame();
}

async function loadReplayScript({ autoplay = true, rotation } = {}) {
  let script;
  try {
    const res = await fetch('fixtures/replay-events.json', { cache: 'no-store' });
    if (!res.ok) throw new Error(`HTTP ${res.status}`);
    script = await res.json();
  } catch (err) {
    toast(`回放脚本加载失败：${err.message}（请用 npm run serve 打开页面）`, 4000);
    return;
  }
  const rot = rotation ?? (Number($('rp-rotation').value) || 0);
  const compiled = compileReplay(script, { rotation: rot });
  if (replay?.player) replay.player.destroy();
  const player = new ReplayPlayer(compiled, { onChange: onReplayChange });
  // 先挂到模块级 replay：setSpeed 会同步触发 onChange，回调里要读 replay.compiled。
  replay = { script, compiled, player };
  player.setSpeed(Number($('rp-speed').value) || 1);

  $('replay-transport').hidden = false;
  $('rp-scrub').disabled = false;
  document.querySelector('.replay-stage').classList.add('is-loaded');
  buildSampleTable(compiled);
  onReplayChange(player.snapshot());
  if (autoplay) player.play();
  toast(`已载入脚本：${compiled.strokes.length} 笔 / ${compiled.flat.length} 样本，可逐样本回看`);
}

$('replay-load').addEventListener('click', () => loadReplayScript({ autoplay: true }));
$('rp-play').addEventListener('click', () => replay?.player.toggle());
$('rp-first').addEventListener('click', () => replay?.player.first());
$('rp-last').addEventListener('click', () => replay?.player.last());
$('rp-prev').addEventListener('click', () => replay?.player.step(-1));
$('rp-next').addEventListener('click', () => replay?.player.step(1));
$('rp-speed').addEventListener('change', (e) => replay?.player.setSpeed(Number(e.target.value)));
$('rp-scrub').addEventListener('input', (e) => {
  if (!replay) return;
  replay.player.pause();
  replay.player.seek(Number(e.target.value));
});
$('rp-rotation').addEventListener('change', async (e) => {
  // 旋转对照：用同一脚本、同一批屏幕事件按新旋转重新编译。
  await loadReplayScript({ autoplay: false, rotation: Number(e.target.value) });
});

/* ---------------- 尺寸观察与启动 ---------------- */

const resizeObserver = new ResizeObserver(() => {
  scheduleRender();
  scheduleReplayRender();
});
resizeObserver.observe(canvas);
resizeObserver.observe(replayCanvas);
window.addEventListener('orientationchange', () => setTimeout(() => {
  scheduleRender();
  scheduleReplayRender();
}, 200));

applySavedState();
syncControlsFromOptions();
renderStrokeList();
updateStatus();
renderMain();
// 自动载入内置脚本，打开页面即可看到逐样本回放（失败时保留手动按钮与提示）。
loadReplayScript({ autoplay: true });

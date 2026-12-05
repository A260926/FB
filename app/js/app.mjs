// app.mjs — 界面控制器：SVG 交互、检查器、步骤历史面板、播放与讲解存取。
import {
  applyAction, createModel, getRope, crossingWord, traversalMembers,
  PENDING,
} from './model.mjs';
import {
  createStore, dispatch, undo, redo, canUndo, canRedo,
  seek, modelAt, stepCount, serializeLesson, replayLesson,
} from './history.mjs';
import { render, labelOf } from './render.mjs';

const $ = (sel) => document.querySelector(sel);
const svg = $('#board');

const state = {
  store: createStore(createModel()),
  selectedCrossingId: null,
  highlightCrossingId: null,
  originPickMode: false,
  playing: false,
  cursor: 0,
  autoplayTimer: null,
  drag: null, // { ropeId, pointId, startX, startY, moved, previewModel }
  fileHandle: null,
};

// ---------- 模型访问（播放时看历史帧，编辑只作用于最新状态） ----------

function liveModel() {
  return state.store.present;
}

function viewModel() {
  if (state.playing) return modelAt(state.store, state.cursor);
  if (state.drag && state.drag.previewModel) return state.drag.previewModel;
  return liveModel();
}

function atLatest() {
  return !state.playing || state.cursor === stepCount(state.store);
}

function draw() {
  render(svg, viewModel(), {
    selectedCrossingId: state.selectedCrossingId,
    highlightCrossingId: state.highlightCrossingId,
    tempPos: state.drag && state.drag.moved
      ? { ropeId: state.drag.ropeId, pointId: state.drag.pointId, x: state.drag.x, y: state.drag.y }
      : null,
  });
  renderPanels();
}

// ---------- 动作派发（统一入口：播放中禁止编辑） ----------

function act(action, label) {
  if (state.playing && !atLatest()) {
    flash('播放中不能编辑，请先回到最新步骤');
    return;
  }
  try {
    dispatch(state.store, action, label);
    state.playing = false; // 编辑作用于最新状态，自动退出播放态
    state.cursor = stepCount(state.store);
    draw();
  } catch (err) {
    flash(err.message);
  }
}

let flashTimer = null;
function flash(message) {
  const bar = $('#flash');
  bar.textContent = message;
  bar.classList.add('show');
  clearTimeout(flashTimer);
  flashTimer = setTimeout(() => bar.classList.remove('show'), 2600);
}

function svgPoint(evt) {
  const pt = svg.createSVGPoint();
  pt.x = evt.clientX;
  pt.y = evt.clientY;
  return pt.matrixTransform(svg.getScreenCTM().inverse());
}

// ---------- 指针交互：拖动节点 / 选择交叉 / 选起点 / 双击插点 ----------

svg.addEventListener('pointerdown', (evt) => {
  const pointNode = evt.target.closest('[data-point-id]');
  if (pointNode) {
    const ropeId = pointNode.dataset.ropeId;
    const pointId = pointNode.dataset.pointId;
    if (state.originPickMode) {
      const rope = getRope(liveModel(), ropeId);
      if (rope && rope.closed) {
        act({ type: 'setOrigin', ropeId, pointId });
        setOriginPickMode(false);
      } else {
        flash('只有封闭绳环可以更换阅读起点');
      }
      return;
    }
    if (state.playing && !atLatest()) {
      flash('播放中不能编辑，请先回到最新步骤');
      return;
    }
    const p = svgPoint(evt);
    state.drag = { ropeId, pointId, startX: p.x, startY: p.y, x: p.x, y: p.y, moved: false, previewModel: null };
    svg.setPointerCapture(evt.pointerId);
    return;
  }
  const crossNode = evt.target.closest('[data-crossing-id]');
  if (crossNode) {
    state.selectedCrossingId = crossNode.dataset.crossingId;
    draw();
  }
});

svg.addEventListener('pointermove', (evt) => {
  if (!state.drag) return;
  const p = svgPoint(evt);
  state.drag.x = p.x;
  state.drag.y = p.y;
  if (Math.hypot(p.x - state.drag.startX, p.y - state.drag.startY) > 3) state.drag.moved = true;
  if (state.drag.moved) {
    // 预览模型：实时显示新交点/待确认点，但不写入历史
    state.drag.previewModel = applyAction(liveModel(), {
      type: 'movePoint', ropeId: state.drag.ropeId, pointId: state.drag.pointId, x: p.x, y: p.y,
    });
  }
  draw();
});

function endDrag(evt) {
  if (!state.drag) return;
  const drag = state.drag;
  state.drag = null;
  try { svg.releasePointerCapture(evt.pointerId); } catch { /* 已释放 */ }
  if (drag.moved) {
    // 整个拖动只产生一条历史记录；几何重算在松手时进行一次
    act({
      type: 'movePoint', ropeId: drag.ropeId, pointId: drag.pointId,
      x: drag.x, y: drag.y,
    });
    const model = liveModel();
    const fresh = model.crossings.filter((c) => c.status === PENDING);
    if (fresh.length) flash(`拖动产生 ${fresh.length} 个待确认交叉点，请在右侧显式裁决上穿/下穿`);
  } else {
    draw();
  }
}
svg.addEventListener('pointerup', endDrag);
svg.addEventListener('pointercancel', endDrag);

// 双击绳段：在最近边上插入节点（绳段分裂，交叉身份与次序由模型保持）
svg.addEventListener('dblclick', (evt) => {
  if (state.playing && !atLatest()) return;
  const p = svgPoint(evt);
  let best = null;
  for (const rope of liveModel().ropes) {
    const n = rope.points.length;
    const limit = rope.closed ? n : n - 1;
    for (let i = 0; i < limit; i += 1) {
      const a = rope.points[i];
      const b = rope.points[(i + 1) % n];
      const d = distanceToSegment(p, a, b);
      if (!best || d.dist < best.dist) best = { dist: d.dist, ropeId: rope.id, index: i + 1, x: d.x, y: d.y };
    }
  }
  if (best && best.dist < 16) {
    act({ type: 'addPoint', ropeId: best.ropeId, index: best.index, x: best.x, y: best.y });
  }
});

function distanceToSegment(p, a, b) {
  const dx = b.x - a.x;
  const dy = b.y - a.y;
  const len2 = dx * dx + dy * dy || 1;
  let t = ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2;
  t = Math.max(0, Math.min(1, t));
  const x = a.x + t * dx;
  const y = a.y + t * dy;
  return { dist: Math.hypot(p.x - x, p.y - y), x, y };
}

// ---------- 右侧检查器与穿越词面板 ----------

function renderPanels() {
  const model = viewModel();
  renderInspector(model);
  renderWords(model);
  renderHistory();
  updateToolbar();
}

function strandLabel(model, member) {
  const rope = getRope(model, member.ropeId);
  const a = rope && rope.points.find((p) => p.id === member.beforePointId);
  const b = rope && rope.points.find((p) => p.id === member.afterPointId);
  if (!rope || !a || !b) return `${member.ropeId} 的绳股（原绳段已随编辑变更）`;
  const angle = Math.round((Math.atan2(b.y - a.y, b.x - a.x) * 180) / Math.PI);
  return `${rope.name} 的绳股（方向 ${angle}°）`;
}

function renderInspector(model) {
  const box = $('#inspector');
  const crossing = model.crossings.find((c) => c.id === state.selectedCrossingId);
  if (!crossing) {
    box.innerHTML = '<p class="muted">点击图中的交叉标记查看详情。橙色菱形是<b>待确认点</b>，红色三角是几何消失后的悬空记录。</p>';
    return;
  }
  const rows = crossing.members.map((m, i) => {
    const role = crossing.dangling ? '—' : crossing.status === PENDING ? '待裁决' : m.over ? '上穿' : '下穿';
    return `<tr><td>绳股 ${i + 1}</td><td>${strandLabel(model, m)}</td><td class="role ${m.over ? 'over' : 'under'}">${role}</td></tr>`;
  }).join('');

  let actions = '';
  if (crossing.status === PENDING) {
    actions = crossing.members.map((m, i) =>
      `<button data-confirm="${i}" class="primary">裁决：绳股 ${i + 1} 上穿</button>`).join('');
    actions += `<button data-delete-pending class="danger">移除待确认点</button>`;
  } else if (crossing.dangling) {
    actions = `<button data-delete-dangling class="danger">移除悬空记录</button>
      <p class="muted">该交叉的几何已不存在，但上穿决定曾被讲解引用，移除请显式确认。</p>`;
  } else {
    actions = `<button data-flip class="primary">翻转：上穿 ⇄ 下穿（记入历史）</button>`;
  }

  box.innerHTML = `
    <h3>${labelOf(model, crossing)}</h3>
    <p class="muted">稳定身份：<code>${crossing.id}</code>；状态：${crossing.dangling ? '悬空' : crossing.status === PENDING ? '待确认' : '已确认'}</p>
    <table><thead><tr><th></th><th>归属绳段</th><th>角色</th></tr></thead><tbody>${rows}</tbody></table>
    <div class="btn-stack">${actions}</div>`;

  box.querySelectorAll('[data-confirm]').forEach((btn) => {
    btn.addEventListener('click', () => {
      const m = crossing.members[Number(btn.dataset.confirm)];
      act({
        type: 'confirmCrossing', crossingId: crossing.id,
        overMember: { ropeId: m.ropeId, beforePointId: m.beforePointId, afterPointId: m.afterPointId },
      });
    });
  });
  const flipBtn = box.querySelector('[data-flip]');
  if (flipBtn) flipBtn.addEventListener('click', () => act({ type: 'flipCrossing', crossingId: crossing.id }));
  const delPending = box.querySelector('[data-delete-pending]');
  if (delPending) delPending.addEventListener('click', () => act({ type: 'deleteCrossing', crossingId: crossing.id }));
  const delDangling = box.querySelector('[data-delete-dangling]');
  if (delDangling) delDangling.addEventListener('click', () => {
    state.selectedCrossingId = null;
    act({ type: 'deleteCrossing', crossingId: crossing.id });
  });
}

function renderWords(model) {
  const box = $('#words');
  if (!model.ropes.length) {
    box.innerHTML = '<p class="muted">还没有绳子。从上方工具栏添加开口绳或绳环。</p>';
    return;
  }
  box.innerHTML = model.ropes.map((rope) => {
    const word = crossingWord(model, rope.id);
    const entries = traversalMembers(model, rope.id);
    const chips = word.map((w, i) =>
      `<button class="chip ${w.status}" data-cross="${w.crossingId}" title="${entries[i] ? entries[i].crossing.id : ''}">${w.symbol}</button>`).join('');
    const ep = rope.closed
      ? `封闭绳环 · 阅读起点 <code>${rope.originPointId}</code>（词可旋转、循环等价）`
      : `开口绳 · 真实端点 <code>${rope.points[0].id}</code> → <code>${rope.points[rope.points.length - 1].id}</code>`;
    return `<div class="word-card" style="border-left-color:${rope.color}">
      <h4>${rope.name}</h4>
      <p class="muted small">${ep}</p>
      <div class="chips">${chips || '<span class="muted">无交叉</span>'}</div>
      <p class="muted small">O=该股上穿，U=该股下穿，?=待确认，⚠=悬空</p>
    </div>`;
  }).join('');
  box.querySelectorAll('[data-cross]').forEach((btn) => {
    btn.addEventListener('click', () => {
      state.highlightCrossingId = btn.dataset.cross;
      state.selectedCrossingId = btn.dataset.cross;
      draw();
    });
  });
}

function renderHistory() {
  const box = $('#history');
  const store = state.store;
  const total = stepCount(store);
  const rows = [];
  rows.push(historyRow(0, '初始结形', !state.playing && total === 0));
  store.past.forEach((step, i) => {
    const isCursor = state.playing && state.cursor === i + 1;
    const isLatest = !state.playing && i === total - 1;
    rows.push(historyRow(i + 1, `${i + 1}. ${step.label}`, isCursor || isLatest, step.action));
  });
  box.innerHTML = rows.join('');
  box.querySelectorAll('[data-seek]').forEach((btn) => {
    btn.addEventListener('click', () => seekTo(Number(btn.dataset.seek)));
  });
  $('#stepLabel').textContent = state.playing ? `播放 ${state.cursor}/${total}` : `最新 ${total}/${total}`;
}

function historyRow(index, text, active, action = null) {
  const kind = action ? action.type : 'base';
  return `<button data-seek="${index}" class="history-row ${active ? 'active' : ''} ${kind}"><span class="step-no">${index}</span>${text}</button>`;
}

function updateToolbar() {
  $('#btnUndo').disabled = !canUndo(state.store) || (state.playing && !atLatest());
  $('#btnRedo').disabled = !canRedo(state.store) || (state.playing && !atLatest());
  $('#btnOrigin').classList.toggle('toggled', state.originPickMode);
  $('#btnPlay').textContent = state.playing ? '退出播放' : '逐步播放';
}

// ---------- 播放 ----------

function seekTo(index) {
  stopAutoplay();
  state.playing = index !== stepCount(state.store);
  state.cursor = seek(state.store, index);
  draw();
}

function stopAutoplay() {
  if (state.autoplayTimer) {
    clearInterval(state.autoplayTimer);
    state.autoplayTimer = null;
  }
}

function setOriginPickMode(on) {
  if (on && state.playing && !atLatest()) {
    flash('播放中不能编辑，请先回到最新步骤');
    return;
  }
  state.originPickMode = on;
  svg.classList.toggle('origin-mode', on);
  draw();
}

// ---------- 工具栏 ----------

function defaultOpenRope() {
  const y = 200 + Math.round(Math.random() * 200);
  return {
    name: `开口绳 ${liveModel().ropes.length + 1}`,
    color: ['#d83931', '#1f7a4d', '#7a4fd8'][liveModel().ropes.length % 3],
    closed: false,
    points: [{ x: 120, y }, { x: 400, y: y - 60 }, { x: 680, y: y + 40 }],
  };
}

function defaultLoop() {
  const cx = 300 + Math.round(Math.random() * 150);
  const cy = 260 + Math.round(Math.random() * 100);
  const pts = [];
  for (let k = 0; k < 8; k += 1) {
    const t = (2 * Math.PI * k) / 8;
    pts.push({ x: Math.round(cx + 130 * Math.cos(t)), y: Math.round(cy + 100 * Math.sin(t)) });
  }
  return { name: `绳环 ${liveModel().ropes.length + 1}`, color: '#2f6fed', closed: true, points: pts };
}

function doUndo() {
  if (undo(state.store)) {
    state.playing = false;
    state.cursor = stepCount(state.store);
    draw();
  }
}

function doRedo() {
  if (redo(state.store)) {
    state.playing = false;
    state.cursor = stepCount(state.store);
    draw();
  }
}

$('#btnAddOpen').addEventListener('click', () => act({ type: 'addRope', rope: defaultOpenRope() }));
$('#btnAddLoop').addEventListener('click', () => act({ type: 'addRope', rope: defaultLoop() }));
$('#btnUndo').addEventListener('click', doUndo);
$('#btnRedo').addEventListener('click', doRedo);
$('#btnOrigin').addEventListener('click', () => setOriginPickMode(!state.originPickMode));

$('#btnFirst').addEventListener('click', () => seekTo(0));
$('#btnPrev').addEventListener('click', () => seekTo(Math.max(0, state.cursor - 1)));
$('#btnNext').addEventListener('click', () => seekTo(Math.min(stepCount(state.store), state.cursor + 1)));
$('#btnLast').addEventListener('click', () => seekTo(stepCount(state.store)));
$('#btnPlay').addEventListener('click', () => {
  if (state.playing) {
    stopAutoplay();
    seekTo(stepCount(state.store));
    return;
  }
  stopAutoplay();
  state.playing = true;
  state.cursor = 0;
  draw();
  state.autoplayTimer = setInterval(() => {
    if (state.cursor >= stepCount(state.store)) {
      stopAutoplay();
      state.playing = false; // 播完停在最新步骤，恢复可编辑
      draw();
      return;
    }
    state.cursor = seek(state.store, state.cursor + 1);
    draw();
  }, 1300);
});

// ---------- 讲解存取 ----------

$('#btnSave').addEventListener('click', () => {
  const json = serializeLesson(state.store, { title: $('#lessonTitle').value || '未命名讲解' });
  const blob = new Blob([json], { type: 'application/json' });
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob);
  a.download = 'knot-lesson.json';
  a.click();
  URL.revokeObjectURL(a.href);
});

$('#fileLoad').addEventListener('change', async (evt) => {
  const file = evt.target.files[0];
  if (!file) return;
  try {
    const store = replayLesson(await file.text());
    replaceStore(store);
    flash('讲解已载入，可在历史面板逐步播放每次上穿决定');
  } catch (err) {
    flash(`载入失败：${err.message}`);
  } finally {
    evt.target.value = '';
  }
});

async function loadExample(name) {
  const res = await fetch(`examples/${name}`);
  if (!res.ok) { flash(`示例 ${name} 读取失败`); return; }
  replaceStore(replayLesson(await res.text()));
  $('#lessonTitle').value = name === 'single-loop.json' ? '单绳环（三叶形投影）' : '双绳连接（两根开口绳）';
}
$('#btnExampleLoop').addEventListener('click', () => loadExample('single-loop.json'));
$('#btnExampleTwo').addEventListener('click', () => loadExample('two-rope.json'));

function replaceStore(store) {
  stopAutoplay();
  state.store = store;
  state.playing = false;
  state.cursor = stepCount(store);
  state.selectedCrossingId = null;
  state.highlightCrossingId = null;
  draw();
}

// ---------- 键盘快捷键 ----------

document.addEventListener('keydown', (evt) => {
  const editingKey = (evt.ctrlKey || evt.metaKey) && ['z', 'y'].includes(evt.key.toLowerCase());
  if (editingKey && state.playing && !atLatest()) {
    evt.preventDefault();
    flash('播放中不能编辑，请先回到最新步骤');
    return;
  }
  if ((evt.ctrlKey || evt.metaKey) && evt.key.toLowerCase() === 'z') {
    evt.preventDefault();
    if (evt.shiftKey) doRedo();
    else doUndo();
  } else if ((evt.ctrlKey || evt.metaKey) && evt.key.toLowerCase() === 'y') {
    evt.preventDefault();
    doRedo();
  } else if (evt.key === 'Escape') {
    setOriginPickMode(false);
    state.selectedCrossingId = null;
    draw();
  }
});

// ---------- 启动：载入单绳环示例 ----------

await loadExample('single-loop.json');
$('#lessonTitle').value = '单绳环（三叶形投影）';

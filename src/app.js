import {
  DEFAULT_PARAMS,
  equilibriumY,
  minimumReflux,
  solve,
  validateParams,
} from './core.js';
import {
  createSession,
  currentStageSummary,
  hasNext,
  resetSweep,
  showAll,
  start,
  stepBack,
  stepForward,
  updateDraft,
  visiblePoints,
} from './session.js';
import { createRenderer } from './renderer.js';
import {
  createView,
  focusView,
  isFullView,
  panView,
  screenToData,
  zoomAtData,
} from './view.js';
const $ = (id) => document.getElementById(id);
const canvas = $('chart');
const canvasWrap = $('canvasWrap');
const renderer = createRenderer(canvas);

const PARAM_KEYS = ['alpha', 'xD', 'xF', 'xB', 'R'];
const PARAM_META = {
  alpha: { min: 1.05, max: 5, step: 0.01 },
  xD: { min: 0.05, max: 0.99, step: 0.01 },
  xF: { min: 0.02, max: 0.98, step: 0.01 },
  xB: { min: 0.01, max: 0.95, step: 0.01 },
  R: { min: 0.2, max: 8, step: 0.02 },
};

const ui = {
  firstBtn: $('firstBtn'),
  backBtn: $('backBtn'),
  nextBtn: $('nextBtn'),
  allBtn: $('allBtn'),
  zoomInBtn: $('zoomInBtn'),
  zoomOutBtn: $('zoomOutBtn'),
  zoomFocusBtn: $('zoomFocusBtn'),
  zoomResetBtn: $('zoomResetBtn'),
  applyBtn: $('applyBtn'),
  defaultsBtn: $('defaultsBtn'),
  stageProgress: $('stageProgress'),
  refluxBadge: $('refluxBadge'),
  rminHint: $('rminHint'),
  validationTag: $('validationTag'),
  validation: $('validation'),
  orderNote: $('orderNote'),
  orderChips: [...document.querySelectorAll('.order-chip')],
  statusTag: $('statusTag'),
  stageNote: $('stageNote'),
  currentCard: $('currentCard'),
  terminationCard: $('terminationCard'),
  compareCard: $('compareCard'),
  compareBody: $('compareBody'),
  stageCountTag: $('stageCountTag'),
  stageRows: $('stageRows'),
  tableHint: $('tableHint'),
  ghostLegend: $('ghostLegend'),
  hoverReadout: $('hoverReadout'),
};

let session = createSession(DEFAULT_PARAMS);
let view = createView();
let hover = null;
let drag = null;

const dirty = { canvas: true, sidebar: true };
let frameQueued = false;

function scheduleCanvas() {
  dirty.canvas = true;
  queueFrame();
}

function scheduleSidebar() {
  dirty.sidebar = true;
  queueFrame();
}

function scheduleAll() {
  dirty.canvas = true;
  dirty.sidebar = true;
  queueFrame();
}

function queueFrame() {
  if (frameQueued) return;
  frameQueued = true;
  requestAnimationFrame(() => {
    frameQueued = false;
    if (dirty.canvas) {
      dirty.canvas = false;
      renderCanvas();
    }
    if (dirty.sidebar) {
      dirty.sidebar = false;
      syncSidebar();
    }
  });
}

/* ------------------------------- 参数输入 ------------------------------ */

function readInputs() {
  const values = {};
  for (const key of PARAM_KEYS) {
    values[key] = Number($(`${key}Num`).value.trim());
  }
  return values;
}

function setInputs(params) {
  for (const key of PARAM_KEYS) {
    const value = Number(params[key].toFixed(2));
    $(`${key}Num`).value = String(value);
    const range = $(`${key}Range`);
    const { min, max } = PARAM_META[key];
    if (value >= min && value <= max) range.value = String(value);
  }
}

function onDraftChange(patch, { commit = false } = {}) {
  session = updateDraft(session, patch);
  markInputInvalid();
  if (commit && session.validation.valid) {
    const previousPlan = session.plan;
    session = start(session);
    if (session.plan !== previousPlan) view = createView();
  }
  scheduleAll();
}

function markInputInvalid() {
  const params = session.draft;
  for (const key of PARAM_KEYS) {
    const el = $(`${key}Num`);
    let bad = !Number.isFinite(params[key]);
    if (key === 'alpha') bad ||= params.alpha <= 1;
    else if (key === 'R') bad ||= params.R <= 0;
    else bad ||= params[key] <= 0 || params[key] >= 1;
    if (key === 'xB') bad ||= params.xB >= params.xF;
    if (key === 'xF') bad ||= params.xF <= params.xB || params.xF >= params.xD;
    if (key === 'xD') bad ||= params.xD <= params.xF;
    el.classList.toggle('invalid', bad);
  }
}

for (const key of PARAM_KEYS) {
  const range = $(`${key}Range`);
  const num = $(`${key}Num`);

  range.addEventListener('input', () => {
    const value = Number(range.value);
    num.value = String(value);
    onDraftChange({ [key]: value });
  });

  range.addEventListener('change', () => {
    onDraftChange({ [key]: Number(range.value) }, { commit: true });
  });

  num.addEventListener('input', () => {
    const raw = num.value.trim();
    if (raw === '') return;
    const value = Number(raw);
    if (!Number.isFinite(value)) return;
    const min = Number(range.min);
    const max = Number(range.max);
    if (value >= min && value <= max) range.value = String(value);
    onDraftChange({ [key]: value });
  });

  num.addEventListener('change', () => {
    const value = Number(num.value.trim());
    if (!Number.isFinite(value) || value === 0) {
      num.value = String(session.draft[key]);
      onDraftChange({ [key]: session.draft[key] }, { commit: true });
      return;
    }
    onDraftChange({ [key]: value }, { commit: true });
  });

  num.addEventListener('keydown', (event) => {
    if (event.key === 'Enter') {
      event.preventDefault();
      num.dispatchEvent(new Event('change'));
    }
  });
}

/* ------------------------------- 逐级控制 ------------------------------ */

ui.firstBtn.addEventListener('click', () => {
  session = resetSweep(session);
  scheduleAll();
});

ui.backBtn.addEventListener('click', () => {
  session = stepBack(session);
  scheduleAll();
});

ui.nextBtn.addEventListener('click', () => {
  session = stepForward(session);
  scheduleAll();
});

ui.allBtn.addEventListener('click', () => {
  session = showAll(session);
  scheduleAll();
});

ui.applyBtn.addEventListener('click', () => {
  const previousPlan = session.plan;
  session = updateDraft(session, readInputs());
  session = start(session);
  if (session.plan !== previousPlan) view = createView();
  markInputInvalid();
  scheduleAll();
});

ui.defaultsBtn.addEventListener('click', () => {
  const previousPlan = session.plan;
  setInputs(DEFAULT_PARAMS);
  session = updateDraft(session, DEFAULT_PARAMS);
  session = start(session);
  if (session.plan !== previousPlan) view = createView();
  markInputInvalid();
  scheduleAll();
});

document.addEventListener('keydown', (event) => {
  if (event.target && /^(INPUT|TEXTAREA|SELECT)$/.test(event.target.tagName)) return;
  if (event.key === 'ArrowRight') {
    event.preventDefault();
    session = stepForward(session);
    scheduleAll();
  } else if (event.key === 'ArrowLeft') {
    event.preventDefault();
    session = stepBack(session);
    scheduleAll();
  }
});

/* -------------------------------- 视图操作 ---------------------------- */

function viewTargetForCurrent() {
  const plan = session.plan;
  if (!session.running || !plan || session.stage <= 0) return null;
  if (plan.status === 'pinch' && plan.pinchPoint && session.stage >= plan.points.length) {
    return { x: plan.pinchPoint.x, y: plan.pinchPoint.y, width: 0.1 };
  }
  const point = plan.points[session.stage - 1];
  if (!point) return null;
  return {
    x: point.x,
    y: (point.y + (point.yNext ?? point.y)) / 2,
    width: 0.16,
  };
}

function focusCurrent() {
  const target = viewTargetForCurrent();
  if (!target) return;
  view = focusView(target.x, target.y, target.width);
  scheduleAll();
}

ui.zoomInBtn.addEventListener('click', () => {
  view = zoomAtData(view, view.x0 + view.width / 2, view.y0 + view.width / 2, 1.5);
  scheduleAll();
});

ui.zoomOutBtn.addEventListener('click', () => {
  view = zoomAtData(view, view.x0 + view.width / 2, view.y0 + view.width / 2, 1 / 1.5);
  scheduleAll();
});

ui.zoomFocusBtn.addEventListener('click', focusCurrent);

ui.zoomResetBtn.addEventListener('click', () => {
  view = createView();
  scheduleAll();
});

canvas.addEventListener('wheel', (event) => {
  event.preventDefault();
  const plot = renderer.getPlot();
  const rect = canvas.getBoundingClientRect();
  const data = screenToData(view, plot, event.clientX - rect.left, event.clientY - rect.top);
  view = zoomAtData(view, data.x, data.y, Math.exp(-event.deltaY * 0.0016));
  scheduleAll();
}, { passive: false });

canvas.addEventListener('dblclick', (event) => {
  const plot = renderer.getPlot();
  const rect = canvas.getBoundingClientRect();
  const data = screenToData(view, plot, event.clientX - rect.left, event.clientY - rect.top);
  view = zoomAtData(view, data.x, data.y, 2);
  scheduleAll();
});

canvas.addEventListener('pointerdown', (event) => {
  if (event.button !== 0) return;
  if (typeof canvas.setPointerCapture === 'function') {
    try { canvas.setPointerCapture(event.pointerId); } catch { /* 某些环境不支持指针捕获 */ }
  }
  drag = { x: event.clientX, y: event.clientY, view, moved: false };
  canvasWrap.classList.add('dragging');
});

canvas.addEventListener('pointermove', (event) => {
  const plot = renderer.getPlot();
  const rect = canvas.getBoundingClientRect();
  const sx = event.clientX - rect.left;
  const sy = event.clientY - rect.top;
  const inside =
    sx >= plot.left && sx <= plot.left + plot.width &&
    sy >= plot.top && sy <= plot.top + plot.height;

  if (drag) {
    const dx = event.clientX - drag.x;
    const dy = event.clientY - drag.y;
    if (Math.abs(dx) + Math.abs(dy) > 2) drag.moved = true;
    if (drag.moved) {
      view = panView(drag.view, dx, dy, plot);
      scheduleAll();
    }
  }

  if (inside) {
    const data = screenToData(view, plot, sx, sy);
    hover = { x: data.x, y: data.y };
    updateHoverReadout(data);
    scheduleCanvas();
  } else if (hover) {
    hover = null;
    ui.hoverReadout.hidden = true;
    scheduleCanvas();
  }
});

canvas.addEventListener('pointerup', () => {
  drag = null;
  canvasWrap.classList.remove('dragging');
});

canvas.addEventListener('pointerleave', () => {
  if (drag) return;
  hover = null;
  ui.hoverReadout.hidden = true;
  scheduleCanvas();
});

function updateHoverReadout(data) {
  const plan = session.plan;
  if (!plan) {
    ui.hoverReadout.hidden = true;
    return;
  }
  const parts = [`x = ${fmt(data.x, 4)}`, `y = ${fmt(data.y, 4)}`];
  if (data.x >= 0 && data.x <= 1) {
    parts.push(`平衡 y* = ${fmt(equilibriumY(plan.alpha, data.x), 4)}`);
    parts.push(`操作线 y = ${fmt(operatingY(plan, data.x), 4)}`);
  }
  ui.hoverReadout.hidden = false;
  ui.hoverReadout.textContent = parts.join('   ');
}

function operatingY(plan, x) {
  return x >= plan.xF ? plan.rectifying.at(x) : plan.stripping.at(x);
}

/* -------------------------------- 画布渲染 ---------------------------- */

function currentPreview() {
  const params = { ...session.draft };
  if (!validateParams(params).valid) return null;
  const plan = session.plan;
  if (plan && PARAM_KEYS.every((key) => Math.abs(plan.params[key] - params[key]) < 1e-12)) {
    return null;
  }
  const candidate = solve(params);
  if (!candidate.valid) return null;
  return {
    alpha: params.alpha,
    xF: params.xF,
    xD: params.xD,
    xB: params.xB,
    feedPoint: candidate.feedPoint,
  };
}

function renderCanvas() {
  renderer.render({
    view,
    plan: session.running ? session.plan : null,
    previous: session.running ? session.previous : null,
    preview: currentPreview(),
    stage: session.stage,
    hover,
    draftAlpha: session.draft.alpha,
    draftXF: session.draft.xF,
  });
}

/* ------------------------------- 侧栏同步 ----------------------------- */

function syncSidebar() {
  const plan = session.running ? session.plan : null;
  const valid = session.validation.valid;
  const params = session.draft;

  ui.validationTag.textContent = valid ? '参数有效' : '组成顺序无效';
  ui.validationTag.className = `badge ${valid ? 'ok' : 'danger'}`;

  const orderOk = {
    xB: Number.isFinite(params.xB) && Number.isFinite(params.xF) && params.xB < params.xF,
    xF:
      Number.isFinite(params.xF) && Number.isFinite(params.xD) && params.xF < params.xD &&
      params.xF > params.xB,
    xD: Number.isFinite(params.xD) && params.xD < 1 && params.xD > params.xF,
  };
  for (const chip of ui.orderChips) {
    const key = chip.dataset.order;
    chip.classList.toggle('ok', valid && orderOk[key]);
    chip.classList.toggle('bad', !valid && !orderOk[key]);
  }
  ui.orderNote.textContent = valid ? '组成顺序有效，可启动' : '顺序不满足 xB < xF < xD';
  ui.orderNote.classList.toggle('bad', !valid);

  ui.validation.hidden = valid;
  ui.validation.innerHTML = valid
    ? ''
    : '<strong>已阻止启动：</strong><ul>' +
      session.validation.errors.map((error) => `<li>${escapeHtml(error)}</li>`).join('') +
      '</ul>';

  const rmin = safeRmin(params) ?? (plan ? plan.rMin : null);
  if (Number.isFinite(rmin) && rmin > 0) {
    const deficient = params.R <= rmin;
    ui.rminHint.textContent = `R_min ≈ ${fmt(rmin, 3)}${deficient ? ' · 当前不足' : ''}`;
    ui.rminHint.classList.toggle('min-hint', deficient);
  } else {
    ui.rminHint.textContent = 'R_min 不适用';
    ui.rminHint.classList.remove('min-hint');
  }
  updateRefluxRange(rmin);

  ui.refluxBadge.hidden = !plan;
  if (plan) {
    if (plan.pinchByReflux) {
      ui.refluxBadge.className = 'badge danger';
      ui.refluxBadge.textContent = 'R ≤ R_min · 夹点';
    } else if (Number.isFinite(plan.rMin) && plan.rMin > 0) {
      ui.refluxBadge.className = 'badge neutral';
      ui.refluxBadge.textContent = `R / R_min = ${(plan.R / plan.rMin).toFixed(2)}`;
    } else {
      ui.refluxBadge.className = 'badge neutral';
      ui.refluxBadge.textContent = 'R_min 不适用';
    }
  }

  const total = plan ? plan.points.length : 0;
  const shown = plan ? session.stage : 0;
  if (!plan) ui.stageProgress.textContent = '未启动';
  else if (plan.status === 'pinch') ui.stageProgress.textContent = `第 ${shown} / ${total} 级 · 夹点`;
  else ui.stageProgress.textContent = `第 ${shown} / ${total} 级`;

  ui.backBtn.disabled = !plan || shown <= 1;
  ui.nextBtn.disabled = !hasNext(session);
  ui.allBtn.disabled = !plan || shown >= total;
  ui.firstBtn.disabled = !plan || shown <= 1;
  ui.zoomFocusBtn.disabled = !plan;
  ui.zoomResetBtn.disabled = isFullView(view);

  ui.statusTag.className = 'badge neutral';
  if (!plan) {
    ui.statusTag.textContent = '未启动';
    ui.stageNote.textContent = session.message || '参数未通过校验，尚未生成方案。';
  } else if (session.message) {
    // 启动被拒绝时，保留方案状态但不隐藏提示。
    ui.statusTag.textContent = '待修正参数';
    ui.statusTag.className = 'badge danger';
    ui.stageNote.textContent = session.message;
  } else if (plan.status === 'pinch') {
    ui.statusTag.textContent = session.stage >= total ? '夹点终止' : '夹点方案';
    ui.statusTag.className = 'badge danger';
    ui.stageNote.textContent =
      '操作线与平衡线相交，台阶只能无限逼近夹点；有限级内无法达到 xB。';
  } else if (session.stage >= total) {
    ui.statusTag.textContent = '推演完成';
    ui.statusTag.className = 'badge ok';
    ui.stageNote.textContent = `共 ${plan.stageCount} 个理论级（全凝器不计级）。`;
  } else {
    ui.statusTag.textContent = '逐级推演中';
    ui.statusTag.className = 'badge warn';
    ui.stageNote.textContent = `正在展示第 ${shown} 级；点击“下一级”继续。`;
  }
  if (session.message && plan) ui.stageNote.textContent = session.message;

  syncCurrent(plan);
  syncTermination();
  syncCompare(plan);
  syncTable(plan);

  ui.ghostLegend.hidden = !session.previous;
  canvasWrap.classList.toggle('zoomed', !isFullView(view));
}

function syncCurrent(plan) {
  if (!plan || session.stage <= 0) {
    ui.currentCard.innerHTML =
      '<div class="empty">尚无展示的级。开始推演后，这里显示当前级组成。</div>';
    return;
  }
  const point = plan.points[session.stage - 1];
  if (!point) {
    ui.currentCard.innerHTML = '<div class="empty">尚无展示的级。</div>';
    return;
  }
  const sectionName = point.section === 'rectifying' ? '精馏段' : '提馏段';
  const switchNote = point.switched ? '<small>（跨过 xF，切换）</small>' : '';
  ui.currentCard.innerHTML = `
    <div class="metric"><span class="k">级</span><span class="v">${point.stage}<small> / ${plan.points.length}</small></span></div>
    <div class="metric"><span class="k">液相 x</span><span class="v">${fmt(point.x, 4)}</span></div>
    <div class="metric"><span class="k">平衡气相 y</span><span class="v">${fmt(point.y, 4)}</span></div>
    <div class="metric"><span class="k">操作线 y</span><span class="v">${point.yNext === null ? '—' : fmt(point.yNext, 4)}</span></div>
    <div class="metric" style="grid-column: span 2"><span class="k">当前段</span><span class="v" style="font-size:13px">${sectionName}${switchNote}</span></div>
    ${plan.status === 'pinch' ? pinchMetric(plan) : ''}
  `;
}

function pinchMetric(plan) {
  const pinch = plan.pinchPoint;
  if (!pinch) return '';
  return `
    <div class="metric"><span class="k">夹点 x</span><span class="v" style="color:#b45309">${fmt(pinch.x, 4)}</span></div>
    <div class="metric"><span class="k">夹点 y</span><span class="v" style="color:#b45309">${fmt(pinch.y, 4)}</span></div>
  `;
}

function syncTermination() {
  const summary = currentStageSummary(session);
  if (!summary || !summary.termination) {
    ui.terminationCard.hidden = true;
    ui.terminationCard.innerHTML = '';
    return;
  }
  const term = summary.termination;
  ui.terminationCard.hidden = false;
  ui.terminationCard.className = `termination ${term.code}`;
  ui.terminationCard.innerHTML =
    `<h3>${escapeHtml(term.title)}</h3><p>${escapeHtml(term.detail)}</p>`;
}

function syncCompare(plan) {
  const previous = session.previous;
  if (!previous) {
    ui.compareCard.hidden = true;
    return;
  }
  ui.compareCard.hidden = false;
  const currentText = plan
    ? plan.status === 'completed'
      ? `${plan.stageCount} 级`
      : '夹点/未完成'
    : '—';
  const prevText = previous.status === 'completed' ? `${previous.stageCount} 级` : '夹点/未完成';
  const delta = plan && previous.stageCount && plan.stageCount
    ? plan.stageCount - previous.stageCount
    : null;
  ui.compareBody.innerHTML = `
    <div class="compare-row"><span class="k">上一方案 R</span><span class="v">${fmt(previous.R, 3)}</span></div>
    <div class="compare-row"><span class="k">上一方案 xD / xF / xB</span><span class="v">${fmt(previous.xD, 2)} / ${fmt(previous.xF, 2)} / ${fmt(previous.xB, 2)}</span></div>
    <div class="compare-row"><span class="k">上一方案 α</span><span class="v">${fmt(previous.alpha, 2)}</span></div>
    <div class="compare-row"><span class="k">上一方案 R_min</span><span class="v">${previous.rMin === null ? '不适用' : fmt(previous.rMin, 3)}</span></div>
    <div class="compare-row"><span class="k">上一方案结果</span><span class="v">${prevText}</span></div>
    <div class="compare-row"><span class="k">当前结果</span><span class="v">${currentText}${delta !== null ? ` <span class="compare-delta">(${delta > 0 ? '+' : ''}${delta})</span>` : ''}</span></div>
  `;
}

function syncTable(plan) {
  if (!plan) {
    ui.stageRows.innerHTML = '<tr><td colspan="4" class="empty-row">尚无方案。</td></tr>';
    ui.stageCountTag.textContent = '—';
    ui.stageCountTag.className = 'badge neutral';
    ui.tableHint.textContent = '前进一级，就展开一级的组成。';
    return;
  }

  const points = visiblePoints(session);
  ui.stageRows.innerHTML = points
    .map((point) => {
      const section = point.section === 'rectifying' ? '精馏' : '提馏';
      const current = point.stage === session.stage;
      const switchRow = point.switched ? ' switch-row' : '';
      const switchBadge = point.switched ? '·切换' : '';
      return `<tr class="${current ? 'current' : ''}${switchRow}">
        <td>${point.stage}${switchBadge}</td>
        <td>${fmt(point.x, 4)}</td>
        <td>${fmt(point.y, 4)}</td>
        <td><span class="section-pill ${point.section}">${section}</span></td>
      </tr>`;
    })
    .join('');

  ui.stageCountTag.textContent = plan.status === 'completed'
    ? `${plan.stageCount} 级`
    : `已展示 ${points.length} 级`;
  ui.stageCountTag.className = `badge ${plan.status === 'completed' ? 'ok' : 'neutral'}`;

  if (plan.status === 'completed') {
    ui.tableHint.textContent =
      `全塔共 ${plan.stageCount} 个理论级；第 ${plan.switchStage} 级起改用提馏操作线。`;
  } else if (plan.status === 'pinch') {
    ui.tableHint.textContent =
      `已展示 ${points.length} 级；夹点附近组成不再前进，因此没有有限板数。`;
  } else {
    ui.tableHint.textContent = `已展示 ${points.length} 级，仍在推演。`;
  }
}

/* --------------------------------- 工具 ------------------------------- */

function updateRefluxRange(rmin) {
  const range = $('RRange');
  const number = $('RNum');
  if (!Number.isFinite(rmin) || rmin <= 0) {
    range.max = '8';
    number.max = '8';
    return;
  }
  const desiredMax = Math.max(8, Math.ceil(rmin * 4 * 10) / 10);
  const clipped = Math.min(80, desiredMax);
  range.max = String(clipped);
  number.max = String(clipped);
}

function safeRmin(params) {
  try {
    return minimumReflux(params);
  } catch {
    return null;
  }
}

function fmt(value, digits = 3) {
  if (!Number.isFinite(value)) return '—';
  const fixed = Number(value).toFixed(digits);
  return fixed.replace(/0+$/, '').replace(/\.$/, '');
}

function escapeHtml(text) {
  return String(text)
    .replaceAll('&', '&amp;')
    .replaceAll('<', '&lt;')
    .replaceAll('>', '&gt;')
    .replaceAll('"', '&quot;');
}

/* ------------------------------- 响应式尺寸 --------------------------- */

const resizeObserver = new ResizeObserver(() => {
  renderer.resize();
  scheduleCanvas();
});
resizeObserver.observe(canvasWrap);
window.addEventListener('resize', () => {
  renderer.resize();
  scheduleCanvas();
});

/* -------------------------------- 启动 -------------------------------- */

setInputs(DEFAULT_PARAMS);
renderer.resize();
markInputInvalid();
scheduleAll();

/** 应用入口：状态 → 物理计算 → Canvas/WebGL 绘制 + 检查面板。 */

import {
  PRESETS,
  SOURCE_PRESETS,
  ELEMENT_TYPES,
  ELEMENT_TYPE_ORDER,
  analyzeJones,
  elementMatrix,
  composeElementMatrices,
  getElementMeta,
  getPreset,
  getSourcePreset,
  intensityOf,
  isExtinct,
} from './jones.js';
import {
  createAppState,
  addStage,
  removeStage,
  moveStage,
  setStageAngle,
  setStageType,
  setActiveStage,
  setSourcePreset,
  setGlobalPhase,
  loadPreset,
  clearStages,
  computeScene,
  attachPaletteDragSource,
  attachDropTarget,
} from './controls.js';
import { buildEllipseView, screenBrightness } from './ellipse-view.js';
import { createEllipseRenderer } from './ellipse-renderer.js';
import { drawScreen } from './screen-renderer.js';
import {
  formatAngle,
  formatComplex,
  formatJones,
  formatNumber,
  formatPercent,
  subscript,
} from './format.js';

const $ = (selector) => document.querySelector(selector);

const dom = {
  palette: $('#paletteElements'),
  beam: $('#beamRail'),
  sourceSelect: $('#sourceSelect'),
  sourceVector: $('#sourceVector'),
  sourceIntensity: $('#sourceIntensity'),
  phaseSlider: $('#phaseSlider'),
  phaseValue: $('#phaseValue'),
  presetButtons: $('#presetButtons'),
  reorderVariants: $('#reorderVariants'),
  stageInspector: $('#stageInspector'),
  stageEmpty: $('#stageEmpty'),
  amplitudeBody: $('#amplitudeTableBody'),
  finalMatrix: $('#finalMatrix'),
  screenCanvas: $('#screenCanvas'),
  screenReadout: $('#screenReadout'),
  ellipseCanvas: $('#ellipseCanvas'),
  ellipseOverlay: $('#ellipseOverlay'),
  ellipseReadout: $('#ellipseReadout'),
  ellipseState: $('#ellipseState'),
  summary: $('#summaryReadout'),
  clearButton: $('#clearBeam'),
  liveBadge: $('#liveBadge'),
  phaseNote: $('#phaseNote'),
};

/* ------------------------------------------------------------------ */

let state = createAppState();
let activePresetId = null;
let activePresetVariant = 'primary';
let scene = null;
let renderer = null;
let animationStart = 0;
let animated = true;
let lastTime = 0;

/* ------------------------------------------------------------------ */

function init() {
  buildPalette();
  buildSourceOptions();
  buildPresetButtons();
  bindEvents();
  renderer = createEllipseRenderer(dom.ellipseCanvas);

  const requestedPreset = new URLSearchParams(window.location.search).get('preset');
  const initial = PRESETS.some((preset) => preset.id === requestedPreset) ? requestedPreset : 'crossed';
  applyPreset(initial, 'primary');

  if (window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches) {
    animated = false;
  }
  animationStart = 0;
  refresh();
  requestAnimationFrame(frame);
}

function buildPalette() {
  dom.palette.innerHTML = '';
  for (const type of ELEMENT_TYPE_ORDER) {
    const meta = ELEMENT_TYPES[type];
    const card = document.createElement('div');
    card.className = `palette-card palette-card--${type}`;
    card.tabIndex = 0;
    card.setAttribute('role', 'button');
    card.setAttribute('aria-label', `添加${meta.label}到光路`);
    card.innerHTML = `
      <span class="palette-glyph" aria-hidden="true">${glyphFor(type)}</span>
      <span class="palette-text">
        <strong>${meta.label}</strong>
        <small>${meta.localDescription}</small>
        <em>${meta.axisLabel}</em>
      </span>
      <span class="palette-add" aria-hidden="true">+</span>
    `;
    attachPaletteDragSource(card, type);
    card.addEventListener('click', () => {
      state = addStage(state, type);
      activePresetId = null;
      refresh();
    });
    card.addEventListener('keydown', (event) => {
      if (event.key === 'Enter' || event.key === ' ') {
        event.preventDefault();
        card.click();
      }
    });
    dom.palette.append(card);
  }
}

function glyphFor(type) {
  if (type === 'linear-polarizer') {
    return '<svg viewBox="0 0 32 32"><circle cx="16" cy="16" r="13"/><line x1="16" y1="4" x2="16" y2="28"/></svg>';
  }
  if (type === 'half-wave-plate') {
    return '<svg viewBox="0 0 32 32"><rect x="4" y="5" width="24" height="22" rx="2"/><line x1="7" y1="25" x2="25" y2="7"/></svg>';
  }
  return '<svg viewBox="0 0 32 32"><rect x="4" y="5" width="24" height="22" rx="2"/><line x1="9" y1="22" x2="23" y2="10"/><line x1="16" y1="5" x2="16" y2="27" class="thin"/></svg>';
}

function buildSourceOptions() {
  dom.sourceSelect.innerHTML = '';
  for (const preset of SOURCE_PRESETS) {
    const option = document.createElement('option');
    option.value = preset.id;
    option.textContent = `${preset.symbol} · ${preset.label}`;
    dom.sourceSelect.append(option);
  }
}

function buildPresetButtons() {
  dom.presetButtons.innerHTML = '';
  for (const preset of PRESETS) {
    const button = document.createElement('button');
    button.type = 'button';
    button.className = 'preset-button';
    button.dataset.preset = preset.id;
    button.innerHTML = `<strong>${preset.title}</strong><small>${preset.expectation}</small>`;
    button.addEventListener('click', () => {
      applyPreset(preset.id, 'primary');
      refresh();
    });
    dom.presetButtons.append(button);
  }

  dom.reorderVariants.innerHTML = '';
  for (const [variant, label] of [
    ['primary', '次序 A · HWP → 偏振片'],
    ['alternate', '次序 B · 偏振片 → HWP'],
  ]) {
    const button = document.createElement('button');
    button.type = 'button';
    button.className = 'variant-button';
    button.dataset.variant = variant;
    button.textContent = label;
    button.addEventListener('click', () => {
      applyPreset('reorder', variant);
      refresh();
    });
    dom.reorderVariants.append(button);
  }
}

function applyPreset(id, variant) {
  state = loadPreset(state, id, variant);
  activePresetId = id;
  activePresetVariant = variant;
}

/* ------------------------------------------------------------------ */
/* 事件                                                                */
/* ------------------------------------------------------------------ */

function bindEvents() {
  attachDropTarget(dom.beam, {
    onDrop: (type, event) => {
      const position = dropInsertionIndex(event);
      state = addStage(state, type, null, position);
      activePresetId = null;
      refresh();
    },
    onDragStateChange: ({ active }) => {
      dom.beam.classList.toggle('is-incoming', active);
    },
  });

  dom.sourceSelect.addEventListener('change', () => {
    state = setSourcePreset(state, dom.sourceSelect.value);
    refresh();
  });

  dom.phaseSlider.addEventListener('input', () => {
    state = setGlobalPhase(state, Number(dom.phaseSlider.value));
    refresh();
  });

  dom.clearButton.addEventListener('click', () => {
    state = clearStages(state);
    activePresetId = null;
    refresh();
  });

  window.addEventListener('resize', draw);
}

/* ------------------------------------------------------------------ */
/* 刷新 UI                                                             */
/* ------------------------------------------------------------------ */

/**
 * 根据落点坐标决定新元件插入到第几级：
 * 放在某张元件卡片左半边之前，右半边之后。落在空白处追加到末尾。
 */
function dropInsertionIndex(event) {
  const cards = [...dom.beam.querySelectorAll('.stage-card')];
  if (!cards.length) return 0;
  const dropX = event.clientX;
  if (!Number.isFinite(dropX)) return state.stages.length;

  for (let i = 0; i < cards.length; i += 1) {
    const rect = cards[i].getBoundingClientRect();
    if (dropX < rect.left + rect.width / 2) {
      // 卡片可能属于当前光路顺序，分界落在卡片中心左侧就插在它前面
      const uid = cards[i].dataset.uid;
      const index = state.stages.findIndex((stage) => stage.uid === uid);
      return index >= 0 ? index : i;
    }
  }
  return state.stages.length;
}

function refresh() {
  scene = computeScene(state);
  dom.sourceSelect.value = state.sourcePresetId;
  dom.phaseSlider.value = String(state.globalPhaseDeg);
  dom.phaseValue.textContent = `${Math.round(state.globalPhaseDeg)}°`;
  dom.sourceVector.textContent = formatJones(scene.jones, 3);
  dom.sourceIntensity.textContent = `I₀ = ${formatNumber(intensityOf(scene.jones), 3)}`;

  renderBeam();
  renderStageInspector();
  renderAmplitudeTable();
  renderPresetSelection();
  updateReadouts();
  draw();
}

function renderPresetSelection() {
  for (const button of dom.presetButtons.querySelectorAll('.preset-button')) {
    button.classList.toggle('is-active', button.dataset.preset === activePresetId);
  }
  dom.reorderVariants.hidden = activePresetId !== 'reorder';
  for (const button of dom.reorderVariants.querySelectorAll('.variant-button')) {
    button.classList.toggle('is-active', button.dataset.variant === activePresetVariant);
  }
  if (activePresetId === 'reorder') {
    const preset = getPreset('reorder');
    dom.phaseNote.textContent = activePresetVariant === 'alternate'
      ? '次序 B：光先经过偏振片，再由半波片旋转偏振方向。'
      : preset.expectation;
  } else {
    dom.phaseNote.textContent = '全局相位只旋转复振幅，不改变强度与偏振椭圆。';
  }
}

function renderBeam() {
  dom.beam.querySelectorAll('.stage-card, .beam-empty, .source-chip, .screen-chip').forEach((node) => node.remove());

  if (!state.stages.length) {
    const empty = document.createElement('div');
    empty.className = 'beam-empty';
    empty.innerHTML = '<span>把元件拖到这里</span><small>或点击左侧元件卡片添加</small>';
    dom.beam.append(empty);
    return;
  }

  const sourceChip = document.createElement('div');
  sourceChip.className = 'source-chip';
  sourceChip.innerHTML = `<small>光源</small><strong>${getSourcePreset(state.sourcePresetId).symbol}</strong>`;
  dom.beam.append(sourceChip);

  state.stages.forEach((stage, index) => {
    dom.beam.append(renderStageCard(stage, index));
  });

  const screenChip = document.createElement('div');
  screenChip.className = 'screen-chip';
  screenChip.innerHTML = '<small>屏</small>';
  dom.beam.append(screenChip);
}

function renderStageCard(stage, index) {
  const meta = getElementMeta(stage.type);
  const isActive = stage.uid === state.activeStageUid;
  const card = document.createElement('div');
  card.className = `stage-card stage-card--${stage.type}${isActive ? ' is-active' : ''}`;
  card.dataset.uid = stage.uid;
  card.tabIndex = 0;
  card.setAttribute('role', 'button');
  card.setAttribute('aria-pressed', isActive ? 'true' : 'false');
  card.setAttribute('aria-label', `第 ${index + 1} 级：${meta.label}，${meta.axisLabel} ${formatAngle(stage.angleDeg)}`);
  card.innerHTML = `
    <span class="stage-index">${index + 1}</span>
    <span class="stage-visual ${stage.type}">
      <span class="axis-line" style="transform: rotate(${-stage.angleDeg}deg)"></span>
      <span class="stage-type-text">${meta.shortLabel}</span>
    </span>
    <span class="stage-meta">
      <strong>${meta.label}</strong>
      <small>${meta.axisLabel} ${formatAngle(stage.angleDeg)}</small>
    </span>
  `;

  const stageResult = scene.result.stages[index + 1];
  const chip = document.createElement('span');
  chip.className = 'stage-intensity';
  chip.textContent = `I ${formatPercent(stageResult.intensity / intensityOf(scene.jones), 1)}`;
  if (isExtinct(stageResult.intensity, intensityOf(scene.jones))) chip.classList.add('is-extinct');
  card.append(chip);

  card.addEventListener('click', () => {
    state = setActiveStage(state, stage.uid);
    refresh();
  });
  card.addEventListener('keydown', (event) => {
    if (event.key === 'Enter' || event.key === ' ') {
      event.preventDefault();
      card.click();
    }
  });
  return card;
}

/* ------------------------------------------------------------------ */
/* 检查器                                                              */
/* ------------------------------------------------------------------ */

function renderStageInspector() {
  const active = state.stages.find((stage) => stage.uid === state.activeStageUid);
  dom.stageEmpty.hidden = Boolean(active);
  dom.stageInspector.hidden = !active;
  if (!active) return;

  const index = state.stages.indexOf(active);
  const stageResult = scene.result.stages[index + 1];
  const meta = getElementMeta(active.type);
  const angle = active.angleDeg;
  const matrix = elementMatrix(active);
  const reference = intensityOf(scene.jones);
  const roundAngle = Math.round(angle * 10) / 10;

  dom.stageInspector.innerHTML = `
    <div class="inspector-header">
      <span class="inspector-index">第 ${index + 1} 级</span>
      <strong>${meta.label}</strong>
      <span class="inspector-axis">${meta.axisLabel}</span>
    </div>

    <label class="control-row">
      <span>轴角 <em>${meta.axisLabel}</em></span>
      <input id="angleRange" type="range" min="0" max="180" step="0.5" value="${roundAngle}" />
      <input id="angleNumber" class="angle-number" type="number" min="0" max="180" step="0.5" value="${roundAngle}" />
      <span class="unit">°</span>
    </label>

    <div class="angle-quick">
      ${[0, 22.5, 45, 67.5, 90, 135].map((value) => `<button type="button" data-angle="${value}">${value}°</button>`).join('')}
    </div>

    <div class="inspector-section">
      <h4>局部矩阵 D <span class="local-tag">（${meta.shortLabel} 轴系）</span></h4>
      <code class="matrix-code">${meta.localDescription}</code>
      <h4>全局矩阵 J(θ) = R(θ) D Rᵀ(θ)</h4>
      ${renderMatrix(matrix)}
      <p class="hint">θ = ${formatAngle(angle, 1)}（${meta.axisLabel}相对全局 +x）。先在本轴系作用，再转回全局。</p>
    </div>

    <div class="inspector-section">
      <h4>本级复振幅</h4>
      <dl class="kv">
        <dt>输入 E<sub>${subscript(index)}</sub></dt><dd>${formatJones(stageResult.input, 3)}</dd>
        <dt>输出 E<sub>${subscript(index + 1)}</sub></dt><dd>${formatJones(stageResult.output, 3)}</dd>
        <dt>强度 I</dt><dd>${formatNumber(stageResult.intensity, 4)} · ${formatPercent(stageResult.intensity / reference, 2)}</dd>
        <dt>相对相位</dt><dd>${describeRelativePhase(stageResult.output)}</dd>
      </dl>
    </div>

    <div class="inspector-actions">
      <button type="button" data-action="left" ${index === 0 ? 'disabled' : ''}>← 前移</button>
      <button type="button" data-action="right" ${index === state.stages.length - 1 ? 'disabled' : ''}>后移 →</button>
      <button type="button" class="danger" data-action="remove">移除</button>
    </div>
    <select id="stageTypeSelect" class="stage-type-select" aria-label="更换元件类型">
      ${ELEMENT_TYPE_ORDER.map((type) => `<option value="${type}" ${type === active.type ? 'selected' : ''}>${ELEMENT_TYPES[type].label}</option>`).join('')}
    </select>
  `;

  const range = dom.stageInspector.querySelector('#angleRange');
  const number = dom.stageInspector.querySelector('#angleNumber');
  range.addEventListener('input', () => {
    number.value = String(range.value);
    updateActiveAngle(Number(range.value));
  });
  number.addEventListener('change', () => {
    const value = Number(number.value);
    if (Number.isFinite(value)) {
      range.value = String(value);
      updateActiveAngle(value);
    }
  });
  dom.stageInspector.querySelector('#stageTypeSelect').addEventListener('change', (event) => {
    state = setStageType(state, active.uid, event.target.value);
    activePresetId = null;
    refresh();
  });

  for (const button of dom.stageInspector.querySelectorAll('[data-angle]')) {
    button.addEventListener('click', () => updateActiveAngle(Number(button.dataset.angle)));
  }
  for (const button of dom.stageInspector.querySelectorAll('[data-action]')) {
    button.addEventListener('click', () => {
      if (button.dataset.action === 'remove') state = removeStage(state, active.uid);
      else if (button.dataset.action === 'left') state = moveStage(state, active.uid, -1);
      else state = moveStage(state, active.uid, 1);
      activePresetId = null;
      refresh();
    });
  }
}

function describeRelativePhase(jones) {
  const [ex, ey] = jones;
  const intensity = intensityOf(jones);
  if (intensity <= 1e-12) return '—（无光）';
  const magnitudeProduct = Math.hypot(ex.re, ex.im) * Math.hypot(ey.re, ey.im);
  if (magnitudeProduct <= 1e-12) return '单轴分量';
  const cross = ex.re * ey.im - ex.im * ey.re;
  const dot = ex.re * ey.re + ex.im * ey.im;
  const deg = Math.atan2(cross, dot) / Math.PI * 180;
  const rounded = Math.abs(deg) < 0.05 ? 0 : deg;
  return `δ<sub>y−x</sub> = ${formatNumber(rounded, 1)}°`;
}

function updateActiveAngle(value) {
  if (!Number.isFinite(value)) return;
  state = setStageAngle(state, state.activeStageUid, value);
  activePresetId = null;
  refresh();
}

function renderMatrix(matrix) {
  return `
    <table class="matrix-table">
      <tbody>
        <tr><td>${formatComplex(matrix[0][0], 3)}</td><td>${formatComplex(matrix[0][1], 3)}</td></tr>
        <tr><td>${formatComplex(matrix[1][0], 3)}</td><td>${formatComplex(matrix[1][1], 3)}</td></tr>
      </tbody>
    </table>
  `;
}

function renderAmplitudeTable() {
  const reference = intensityOf(scene.jones);
  dom.amplitudeBody.innerHTML = '';

  scene.result.stages.forEach((stage, index) => {
    const isSource = index === 0;
    const element = stage.element;
    const uid = element?.uid;
    const meta = element ? getElementMeta(element.type) : null;
    const row = document.createElement('tr');
    if (isSource || uid === state.activeStageUid) row.classList.add('is-highlight');

    const relative = stage.intensity / reference;
    const extinct = stage.intensity <= reference * 1e-6;
    row.innerHTML = `
      <td class="level-cell">E${subscript(index)}</td>
      <td>${isSource ? '光源' : `${meta.label}<small>${meta.axisLabel} ${formatAngle(element.angleDeg)}</small>`}</td>
      <td class="complex-cell">${formatComplex(stage.output[0], 3)}</td>
      <td class="complex-cell">${formatComplex(stage.output[1], 3)}</td>
      <td class="num-cell ${extinct ? 'is-extinct' : ''}">${formatNumber(stage.intensity, 4)}</td>
      <td class="num-cell ${extinct ? 'is-extinct' : ''}">${formatPercent(relative, 2)}</td>
    `;
    if (uid) {
      row.tabIndex = 0;
      const select = () => {
        state = setActiveStage(state, uid);
        refresh();
      };
      row.addEventListener('click', select);
      row.addEventListener('keydown', (event) => {
        if (event.key === 'Enter' || event.key === ' ') {
          event.preventDefault();
          select();
        }
      });
    }
    dom.amplitudeBody.append(row);
  });

  dom.finalMatrix.innerHTML = renderMatrix(composeElementMatrices(state.stages));

  const finalAnalysis = analyzeJones(scene.result.output);
  const finalExtinct = isExtinct(finalAnalysis.intensity, reference);
  dom.summary.innerHTML = [
    `<span class="summary-intensity ${finalExtinct ? 'is-extinct' : ''}">I/I₀ = ${formatPercent(finalAnalysis.intensity / reference, 2)}</span>`,
    finalExtinct
      ? '<span class="badge badge--extinct">消光</span>'
      : `<span class="badge">${describeEllipse(finalAnalysis)}</span>`,
  ].join('');
}

function describeEllipse(analysis) {
  if (analysis.intensity <= 0) return '无光';
  if (analysis.ellipse.isCircular) {
    return analysis.ellipse.handedness === 'x-to-y' ? '圆偏振 · x→y' : '圆偏振 · x→−y';
  }
  if (analysis.ellipse.isLinear) {
    return `线偏振 ${formatAngle(analysis.ellipse.orientationDeg ?? 0)}`;
  }
  return '椭圆偏振';
}

/* ------------------------------------------------------------------ */
/* 视图                                                                */
/* ------------------------------------------------------------------ */

const ELLIPSE_MARGIN_RATIO = 0.36;

function ellipseGeometry() {
  const rect = dom.ellipseCanvas.getBoundingClientRect();
  const width = Math.max(1, rect.width || 320);
  const height = Math.max(1, rect.height || 240);
  return {
    width,
    height,
    cx: width / 2,
    cy: height / 2,
    radiusPx: Math.max(48, Math.min(width, height) * ELLIPSE_MARGIN_RATIO),
  };
}

function ellipseOptions() {
  const { radiusPx } = ellipseGeometry();
  return { radiusPx, minDrawablePx: 1.5 };
}

function currentView() {
  const reference = intensityOf(scene.jones);
  const analysis = analyzeJones(scene.result.output);
  return {
    reference,
    analysis,
    brightness: screenBrightness(analysis, reference),
    ellipseView: buildEllipseView(analysis, reference, ellipseOptions()),
  };
}

function updateReadouts() {
  const { reference, analysis, brightness, ellipseView } = currentView();

  dom.screenReadout.innerHTML = `
    <div class="readout-main ${brightness.extinct ? 'is-extinct' : ''}">
      <small>屏幕强度 I/I₀</small>
      <strong>${brightness.extinct ? 'I ≈ 0' : formatPercent(brightness.relativeIntensity, 2)}</strong>
    </div>
    <dl class="mini-kv">
      <dt>I</dt><dd>${formatNumber(analysis.intensity, 4)}</dd>
      <dt>I₀</dt><dd>${formatNumber(reference, 4)}</dd>
    </dl>
  `;
  dom.screenReadout.dataset.extinct = String(brightness.extinct);

  const handedLabel = {
    linear: '线偏振',
    'x-to-y': 'x→y',
    'x-to-minus-y': 'x→−y',
    none: '无',
  }[analysis.ellipse.handedness];

  dom.ellipseReadout.innerHTML = `
    <div class="readout-main ${ellipseView.extinct ? 'is-extinct' : ''}">
      <small>电场端点椭圆</small>
      <strong>${ellipseView.extinct ? '消光' : describeEllipse(analysis)}</strong>
    </div>
    <dl class="mini-kv">
      <dt>半长轴 a</dt><dd>${ellipseView.extinct ? '—' : formatNumber(analysis.ellipse.semiMajor, 3)}</dd>
      <dt>半短轴 b</dt><dd>${ellipseView.extinct ? '—' : formatNumber(analysis.ellipse.semiMinor, 3)}</dd>
      <dt>倾角 ψ</dt><dd>${ellipseView.extinct || analysis.ellipse.orientationDeg === null ? '—' : formatAngle(analysis.ellipse.orientationDeg)}</dd>
      <dt>轴比 b/a</dt><dd>${ellipseView.extinct ? '—' : formatNumber(analysis.ellipse.axisRatio, 3)}</dd>
      <dt>手性</dt><dd>${ellipseView.extinct ? '—' : handedLabel}</dd>
    </dl>
  `;

  dom.ellipseState.textContent = ellipseView.extinct
    ? '消光：不绘制归一化噪声轨迹'
    : ellipseView.state === 'below-display'
      ? '近消光：强度低于可绘阈值，保持空白'
      : '椭圆按 I₀ 标定，不随当前强度自动放大';

  dom.liveBadge.dataset.state = ellipseView.extinct ? 'extinct' : 'normal';
  dom.liveBadge.textContent = ellipseView.extinct
    ? '消光'
    : `I/I₀ ${formatPercent(brightness.relativeIntensity, 1)}`;
}

function draw() {
  if (!scene) return;
  const { analysis, brightness, ellipseView } = currentView();

  drawScreen(dom.screenCanvas, brightness, { dpr: Math.min(window.devicePixelRatio || 1, 2) });

  if (renderer) {
    renderer.resize();
    renderer.render({
      empty: !ellipseView.visible,
      semiMajorPx: ellipseView.semiMajorPx,
      semiMinorPx: ellipseView.semiMinorPx,
      angleRad: analysis.ellipse.orientationRad ?? 0,
      centerX: 0.5,
      centerY: 0.5,
      color: [0.38, 0.86, 1.0],
    });
  }

  drawEllipseOverlay(ellipseView, analysis);
}

function frame(timestamp) {
  requestAnimationFrame(frame);
  if (!scene) return;
  draw();
  if (animated) drawEllipseMarker(timestamp / 1000);
}

/* ------------------------------------------------------------------ */
/* 椭圆叠加层                                                          */
/* ------------------------------------------------------------------ */

function overlayGeometry() {
  const rect = dom.ellipseCanvas.getBoundingClientRect();
  const width = Math.max(1, rect.width || 320);
  const height = Math.max(1, rect.height || 240);
  return { width, height, cx: width / 2, cy: height / 2 };
}

function prepareOverlay() {
  const overlay = dom.ellipseOverlay;
  const ctx = overlay.getContext('2d');
  if (!ctx) return null;
  const dpr = Math.min(window.devicePixelRatio || 1, 2);
  const { width, height, cx, cy } = overlayGeometry();
  const pixelWidth = Math.round(width * dpr);
  const pixelHeight = Math.round(height * dpr);
  if (overlay.width !== pixelWidth || overlay.height !== pixelHeight) {
    overlay.width = pixelWidth;
    overlay.height = pixelHeight;
  }
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, width, height);
  return { ctx, width, height, cx, cy };
}

function drawEllipseOverlay(view, analysis) {
  const prepared = prepareOverlay();
  if (!prepared) return;
  const { ctx, width, height, cx, cy } = prepared;

  // 网格
  ctx.strokeStyle = 'rgba(110, 150, 190, 0.13)';
  ctx.lineWidth = 1;
  const step = 24;
  for (let x = cx % step; x < width; x += step) {
    ctx.beginPath();
    ctx.moveTo(x, 0);
    ctx.lineTo(x, height);
    ctx.stroke();
  }
  for (let y = cy % step; y < height; y += step) {
    ctx.beginPath();
    ctx.moveTo(0, y);
    ctx.lineTo(width, y);
    ctx.stroke();
  }

  // 坐标轴
  ctx.strokeStyle = 'rgba(150, 190, 225, 0.32)';
  ctx.beginPath();
  ctx.moveTo(0, cy);
  ctx.lineTo(width, cy);
  ctx.moveTo(cx, 0);
  ctx.lineTo(cx, height);
  ctx.stroke();

  // 坐标标签
  ctx.font = '600 11px "SF Mono", ui-monospace, Menlo, monospace';
  ctx.fillStyle = 'rgba(150, 190, 225, 0.7)';
  ctx.textAlign = 'left';
  ctx.fillText('x', width - 16, cy - 8);
  ctx.fillText('y', cx + 6, 14);

  // I₀ 参考圆（振幅标尺）：半径就是 I₀ 对应的振幅像素长度
  ctx.setLineDash([3, 5]);
  ctx.strokeStyle = 'rgba(120, 165, 205, 0.22)';
  ctx.beginPath();
  ctx.arc(cx, cy, view.pxPerFieldUnit, 0, Math.PI * 2);
  ctx.stroke();
  ctx.setLineDash([]);

  if (!view.visible) {
    // 消光 / 近消光：明确画出空场，绝不用归一化后的噪声补成亮轨迹
    ctx.textAlign = 'center';
    ctx.fillStyle = view.extinct ? 'rgba(255, 143, 122, 0.92)' : 'rgba(255, 182, 116, 0.9)';
    ctx.font = '600 16px system-ui, sans-serif';
    ctx.fillText(view.extinct ? '消光 · 无电场轨迹' : '近消光 · 低于显示阈值', cx, cy - 10);
    ctx.font = '400 12px system-ui, sans-serif';
    ctx.fillStyle = 'rgba(200, 210, 225, 0.68)';
    ctx.fillText(
      view.extinct
        ? `I / I₀ = ${formatPercent(view.relativeIntensity, 4)}`
        : '振幅小于 1.5px：保持空白（不归一化）',
      cx,
      cy + 14,
    );
    return;
  }

  ctx.textAlign = 'center';
  ctx.fillStyle = 'rgba(200, 225, 245, 0.82)';
  ctx.font = '500 12px "SF Mono", ui-monospace, Menlo, monospace';
  const orientation = analysis.ellipse.orientationDeg;
  const label = analysis.ellipse.isCircular
    ? 'CIRCLE · 圆偏振'
    : analysis.ellipse.isLinear
      ? `LINE · ${formatAngle(orientation ?? 0)}`
      : `ELLIPSE · ψ ${formatAngle(orientation ?? 0)} · b/a ${formatNumber(analysis.ellipse.axisRatio, 2)}`;
  ctx.fillText(label, cx, height - 12);

  ctx.fillStyle = 'rgba(220, 240, 255, 0.5)';
  ctx.beginPath();
  ctx.arc(cx, cy, 2, 0, Math.PI * 2);
  ctx.fill();
}

function drawEllipseMarker(timeSeconds) {
  if (!scene) return;
  const { analysis, ellipseView } = currentView();
  if (!ellipseView.visible) return;

  const prepared = prepareOverlay();
  if (!prepared) return;
  const { ctx, width, height, cx, cy } = prepared;
  drawEllipseOverlay(ellipseView, analysis);

  const scale = ellipseView.pxPerFieldUnit;
  const [ex, ey] = scene.result.output;
  const omega = 2 * Math.PI * 0.8;
  const phase = omega * timeSeconds;
  const pointX = (ex.re * Math.cos(phase) + ex.im * Math.sin(phase)) * scale;
  const pointY = (ey.re * Math.cos(phase) + ey.im * Math.sin(phase)) * scale;
  const px = cx + pointX;
  const py = cy - pointY;
  if (px < -4 || px > width + 4 || py < -4 || py > height + 4) return;

  ctx.beginPath();
  ctx.strokeStyle = 'rgba(255, 246, 214, 0.22)';
  ctx.lineWidth = 1;
  ctx.moveTo(cx, cy);
  ctx.lineTo(px, py);
  ctx.stroke();

  ctx.beginPath();
  ctx.fillStyle = 'rgba(255, 246, 214, 0.95)';
  ctx.arc(px, py, 3.2, 0, Math.PI * 2);
  ctx.fill();
  ctx.beginPath();
  ctx.strokeStyle = 'rgba(255, 246, 214, 0.5)';
  ctx.arc(px, py, 6.2, 0, Math.PI * 2);
  ctx.stroke();
}

/* ------------------------------------------------------------------ */

init();

// 调试/测试接口：只读状态与预设列表。
window.__polarizationDemo = {
  getState: () => state,
  getScene: () => scene,
  getAnalysis: () => analyzeJones(scene.result.output),
  setState: (next) => {
    state = next;
    refresh();
  },
  presets: PRESETS.map((preset) => preset.id),
};

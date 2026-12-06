// 页面主控：串联合成场、锁定噪声、LIC、流线与 Canvas 渲染，
// 提供噪声种子锁定、积分长度调整、选点查看与张量拖动前后对比。
// 纯原生 ES Module + Canvas 2D，不使用任何可视化库。

import { ANISO_THRESHOLD, eigSym2x2, tensorFromAngle } from './src/tensor.js';
import { NoiseField } from './src/noise.js';
import { computeLIC } from './src/lic.js';
import { FIELD_PRESETS, buildPreset } from './src/synthetic.js';
import { generateSeeds, computeStreamlines, pickSeed } from './src/streamline.js';
import {
  makeTransform,
  licToImageData,
  diffImageData,
  drawStreamlines,
  drawTensorHandles,
  pickGridPoint,
} from './src/renderer.js';

// LIC 输出边长（像素），网格域为正方形；测试可通过全局覆盖口降低分辨率。
const RESOLUTION = globalThis.__TENSOR_LIC_RESOLUTION__ ?? 320;
// 拖动张量时用低分辨率快速预览，松手后恢复全分辨率，保证交互跟手。
// 测试把全分辨率覆盖得更低时，预览分辨率同步取小。
const PREVIEW_RESOLUTION = Math.min(160, globalThis.__TENSOR_LIC_RESOLUTION__ ?? 160);
const GRID_N = 12;

const $ = (id) => document.getElementById(id);

const state = {
  presetId: 'rotating',
  field: null,
  beforeField: null, // 拖动开始时的快照，用于编辑前后纹理对比
  noise: null,
  noiseSeed: 20261207,
  kernelPixels: 18,
  contrast: 1.25,
  streamlineRows: 3,
  streamlineCols: 3,
  showStreamlines: true,
  showHandles: true,
  compareMode: 'current', // current | before | diff
  preview: false, // 拖动中为 true，使用低分辨率 LIC 快速预览
  licCurrent: null,
  licBefore: null,
  licCurrentPreview: null,
  licBeforePreview: null,
  noisePreview: null,
  traces: [],
  seeds: [],
  selectedSeed: -1,
  dragIndex: -1,
  renderQueued: false,
};

const canvas = $('canvas');
const ctx = canvas.getContext('2d');
const offscreen = document.createElement('canvas');
offscreen.width = RESOLUTION;
offscreen.height = RESOLUTION;
const offCtx = offscreen.getContext('2d');

function integrateOptions() {
  // 与 computeLIC 内部一致的场单位换算，保证流线与卷积使用同一步长/核长。
  const scaleX = (RESOLUTION - 1) / (state.field.nx - 1);
  const scaleY = (RESOLUTION - 1) / (state.field.ny - 1);
  return {
    step: (1 / scaleX + 1 / scaleY) / 2,
    maxLength: (state.kernelPixels / scaleX + state.kernelPixels / scaleY) / 2,
    maxSteps: 20000,
  };
}

function rebuildSeedsAndTraces() {
  state.seeds = generateSeeds(
    state.field.nx,
    state.field.ny,
    state.streamlineRows,
    state.streamlineCols,
  );
  state.traces = computeStreamlines(state.field, state.seeds, integrateOptions());
  state.selectedSeed = -1;
}

function rebuildField() {
  state.field = buildPreset(state.presetId, GRID_N, GRID_N);
  state.beforeField = null;
  state.licBefore = null;
  state.licBeforePreview = null;
  state.preview = false;
  state.compareMode = 'current';
  syncCompareControls();
  rebuildSeedsAndTraces();
  scheduleRender();
}

function rebuildNoise() {
  state.noise = new NoiseField(state.noiseSeed, RESOLUTION, RESOLUTION);
  // 预览噪声与全分辨率噪声同源（同种子），两种分辨率视觉一致。
  state.noisePreview = new NoiseField(state.noiseSeed, PREVIEW_RESOLUTION, PREVIEW_RESOLUTION);
  // 噪声输入变了，缓存的编辑前纹理必须失效，下次渲染按新噪声重算。
  state.licBefore = null;
  state.licBeforePreview = null;
  scheduleRender();
}

/** LIC 计算量较大，通过 rAF 合并连续拖动产生的重绘请求。 */
function scheduleRender() {
  if (state.renderQueued) return;
  state.renderQueued = true;
  requestAnimationFrame(() => {
    state.renderQueued = false;
    render();
  });
}

function render() {
  if (!state.field || !state.noise) return;
  $('compute-status').textContent = '计算中…';
  // 让“计算中”提示先绘制出来。
  requestAnimationFrame(() => {
    const t0 = performance.now();
    const preview = state.preview;
    const res = preview ? PREVIEW_RESOLUTION : RESOLUTION;
    const noise = preview ? state.noisePreview : state.noise;
    const params = { width: res, height: res, kernelPixels: state.kernelPixels };

    if (preview) {
      state.licCurrentPreview = computeLIC(state.field, noise, params);
      if (state.beforeField && !state.licBeforePreview) {
        state.licBeforePreview = computeLIC(state.beforeField, noise, params);
      }
    } else {
      state.licCurrent = computeLIC(state.field, noise, params);
      if (state.beforeField && !state.licBefore) {
        state.licBefore = computeLIC(state.beforeField, noise, params);
      }
    }
    blitLic();
    drawOverlays();
    $('compute-status').textContent =
      `LIC ${res}×${res}${preview ? '（拖动预览）' : ''}，耗时 ${(performance.now() - t0).toFixed(0)} ms`;
  });
}

function blitLic() {
  const preview = state.preview;
  const res = preview ? PREVIEW_RESOLUTION : RESOLUTION;
  const current = preview ? state.licCurrentPreview : state.licCurrent;
  const before = preview ? state.licBeforePreview : state.licBefore;
  let image;
  if (state.compareMode === 'before' && before) {
    image = licToImageData(before, state.contrast);
  } else if (state.compareMode === 'diff' && before) {
    image = diffImageData(current, before);
  } else {
    image = licToImageData(current, state.contrast);
  }
  offscreen.width = res;
  offscreen.height = res;
  offCtx.putImageData(image, 0, 0);
  ctx.imageSmoothingEnabled = false;
  ctx.clearRect(0, 0, canvas.width, canvas.height);
  ctx.drawImage(offscreen, 0, 0, canvas.width, canvas.height);
}

function drawOverlays() {
  const scale = canvas.width / RESOLUTION;
  ctx.save();
  ctx.scale(scale, scale);
  const viewTransform = makeTransform(RESOLUTION, RESOLUTION, state.field);
  if (state.showStreamlines && state.compareMode !== 'diff') {
    drawStreamlines(ctx, state.traces, viewTransform, state.selectedSeed);
  }
  if (state.showHandles && state.compareMode !== 'diff') {
    drawTensorHandles(ctx, state.field, viewTransform, state.dragIndex);
  }
  ctx.restore();
}

function canvasPoint(event) {
  const rect = canvas.getBoundingClientRect();
  return {
    px: ((event.clientX - rect.left) / rect.width) * RESOLUTION,
    py: ((event.clientY - rect.top) / rect.height) * RESOLUTION,
  };
}

// ---- 选点查看与张量拖动 -------------------------------------------------

canvas.addEventListener('pointerdown', (event) => {
  const { px, py } = canvasPoint(event);
  const viewTransform = makeTransform(RESOLUTION, RESOLUTION, state.field);

  if (state.showHandles) {
    const gridIdx = pickGridPoint(px, py, state.field, viewTransform);
    if (gridIdx >= 0) {
      beginDrag(gridIdx, event);
      return;
    }
  }
  inspectPoint(px, py, viewTransform);
});

function inspectPoint(px, py, viewTransform) {
  const fp = viewTransform.toField(px, py);
  const sample = state.field.sample(fp.x, fp.y);
  // 优先选中附近的流线布种。
  state.selectedSeed = pickSeed(px, py, state.seeds, viewTransform, 18);
  blitLic();
  drawOverlays();
  showInspection(sample, fp, state.selectedSeed);
}

function showInspection(sample, fp, seedIdx) {
  const panel = $('inspect-panel');
  if (!sample) {
    panel.innerHTML = '<b>选点查看</b><p>该点位于场域之外。</p>';
    return;
  }
  const angle = (Math.atan2(sample.axis.y, sample.axis.x) * 180) / Math.PI;
  let html = '<b>选点查看</b>';
  html += `<table>
    <tr><td>场坐标</td><td>(${fp.x.toFixed(3)}, ${fp.y.toFixed(3)})</td></tr>
    <tr><td>张量 a, b, c</td><td>${sample.tensor.a.toFixed(3)}, ${sample.tensor.b.toFixed(3)}, ${sample.tensor.c.toFixed(3)}</td></tr>
    <tr><td>主特征值 λ₁</td><td>${sample.lambda1.toFixed(4)}</td></tr>
    <tr><td>次特征值 λ₂</td><td>${sample.lambda2.toFixed(4)}</td></tr>
    <tr><td>各向异性</td><td>${sample.anisotropy.toFixed(4)}（阈值 ${ANISO_THRESHOLD}）</td></tr>
    <tr><td>主轴角度</td><td>${angle.toFixed(1)}°（轴向，无正反）</td></tr>
    <tr><td>退化区</td><td>${sample.degenerate ? '是，积分在此终止' : '否'}</td></tr>
  </table>`;
  if (seedIdx >= 0) {
    const t = state.traces[seedIdx];
    html += '<p class="sub">选中流线：</p>';
    if (t.startDegenerate) {
      html += '<p>布种落在退化区内，未生成流线。</p>';
    } else {
      html += `<table>
        <tr><td>前向有效长度</td><td>${t.forward.length.toFixed(3)}（${stopLabel(t.forward.stop)}）</td></tr>
        <tr><td>后向有效长度</td><td>${t.backward.length.toFixed(3)}（${stopLabel(t.backward.stop)}）</td></tr>
      </table>`;
    }
  }
  panel.innerHTML = html;
}

function stopLabel(stop) {
  return {
    'max-length': '达到核长',
    degenerate: '进入退化区终止',
    boundary: '到达场边界终止',
    'start-degenerate': '起点退化',
    'max-steps': '达到步数上限',
  }[stop] || stop;
}

function beginDrag(gridIdx, event) {
  state.dragIndex = gridIdx;
  // 只在本次编辑的第一次按下时留存“编辑前”快照与纹理。
  if (!state.beforeField) state.beforeField = state.field.clone();
  state.licBefore = null;
  state.licBeforePreview = null;
  state.compareMode = 'current';
  // 进入低分辨率预览模式，让拖动过程跟手。
  state.preview = true;
  syncCompareControls();
  canvas.setPointerCapture(event.pointerId);
  canvas.addEventListener('pointermove', onDragMove);
  canvas.addEventListener('pointerup', endDrag, { once: true });
  scheduleRender();
}

function onDragMove(event) {
  if (state.dragIndex < 0) return;
  const { px, py } = canvasPoint(event);
  const viewTransform = makeTransform(RESOLUTION, RESOLUTION, state.field);
  const iy = Math.floor(state.dragIndex / state.field.nx);
  const ix = state.dragIndex - iy * state.field.nx;
  const center = viewTransform.toPixel(ix, iy);
  const dx = px - center.x;
  const dy = py - center.y;
  if (Math.hypot(dx, dy) < 4) return;
  // 拖动只旋转主轴方向，保留该格点原有的特征值（各向异性强度不变）。
  const old = state.field.get(ix, iy);
  const e = eigSym2x2(old.a, old.b, old.c);
  const g = (e.lambda1 - e.lambda2) / 2;
  const s = (e.lambda1 + e.lambda2) / 2;
  const theta = Math.atan2(dy, dx);
  state.field.set(ix, iy, tensorFromAngle(theta, g, s));
  rebuildSeedsAndTraces();
  scheduleRender();
}

function endDrag() {
  state.dragIndex = -1;
  canvas.removeEventListener('pointermove', onDragMove);
  // 退出预览，恢复全分辨率纹理。
  state.preview = false;
  syncCompareControls();
  scheduleRender();
}

function syncCompareControls() {
  const enabled = !!state.beforeField;
  document.querySelectorAll('input[name="compare"]').forEach((radio) => {
    radio.disabled = !enabled;
  });
  $('undo-edit').disabled = !enabled;
  $('compare-hint').hidden = !enabled;
}

// ---- 控件绑定 -----------------------------------------------------------

function initControls() {
  const presetSelect = $('field-preset');
  FIELD_PRESETS.forEach((p) => {
    const opt = document.createElement('option');
    opt.value = p.id;
    opt.textContent = p.label;
    presetSelect.appendChild(opt);
  });
  presetSelect.addEventListener('change', () => {
    state.presetId = presetSelect.value;
    rebuildField();
  });

  $('noise-seed').value = state.noiseSeed;
  $('apply-seed').addEventListener('click', () => {
    const v = Number($('noise-seed').value);
    state.noiseSeed = Number.isFinite(v) ? Math.abs(Math.trunc(v)) : 0;
    $('noise-seed').value = state.noiseSeed;
    rebuildNoise();
  });

  const kernel = $('kernel-length');
  kernel.min = 4;
  kernel.max = 48;
  kernel.value = state.kernelPixels;
  $('kernel-value').textContent = `${state.kernelPixels} px`;
  kernel.addEventListener('input', () => {
    state.kernelPixels = Number(kernel.value);
    $('kernel-value').textContent = `${state.kernelPixels} px`;
    // 核长改变后旧的编辑前纹理参数已过时，需要重算。
    state.licBefore = null;
    rebuildSeedsAndTraces();
    scheduleRender();
  });

  const density = $('streamline-density');
  density.min = 0;
  density.max = 5;
  density.value = state.streamlineRows;
  density.addEventListener('input', () => {
    state.streamlineRows = Number(density.value);
    state.streamlineCols = Number(density.value);
    rebuildSeedsAndTraces();
    scheduleRender();
  });

  $('show-streamlines').addEventListener('change', (e) => {
    state.showStreamlines = e.target.checked;
    blitLic();
    drawOverlays();
  });
  $('show-handles').addEventListener('change', (e) => {
    state.showHandles = e.target.checked;
    blitLic();
    drawOverlays();
  });

  document.querySelectorAll('input[name="compare"]').forEach((radio) => {
    radio.addEventListener('change', () => {
      state.compareMode = document.querySelector('input[name="compare"]:checked').value;
      blitLic();
      drawOverlays();
    });
  });

  $('undo-edit').addEventListener('click', () => {
    if (!state.beforeField) return;
    state.field = state.beforeField;
    state.beforeField = null;
    state.licBefore = null;
    state.compareMode = 'current';
    document.querySelector('input[name="compare"][value="current"]').checked = true;
    syncCompareControls();
    rebuildSeedsAndTraces();
    scheduleRender();
  });

  $('reset-field').addEventListener('click', rebuildField);
}

initControls();
rebuildField();
rebuildNoise();

// 测试钩子：不改变页面行为，仅暴露内部状态与动作，供 Node 下的 DOM 桩冒烟测试使用。
export const app = {
  state,
  render,
  rebuildField,
  rebuildNoise,
  scheduleRender,
  integrateOptions,
  beginDrag,
  onDragMove,
  endDrag,
  inspectPoint,
};

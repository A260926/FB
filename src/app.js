// 交互主程序：把领域模块、WebGL 渲染器与页面控件连起来。
// 三类配置在 UI 与状态中始终分开：
//   A. quilt 布局（行列、视点顺序）  B. 透镜/子像素（节距、斜率、相位、RGB 次序）
//   C. 显示方向（旋转，先换算物理面板坐标再选视点）
import { LenticularRenderer } from './gl/renderer.js';
import {
  buildCameraArray, buildQuiltLayout, toPanelCoords,
  subpixelChannel, resolveDisplayPixel,
} from './domain/lenticular.js';
import { buildScene } from './domain/scene.js';
import { CALIBRATION_PRESETS, DEFAULT_CONFIG, VIEW_ORDER_LABELS, SUBPIXEL_ORDERS } from './domain/presets.js';

const $ = (sel) => document.querySelector(sel);

const state = {
  presetKey: 'six',
  views: 6,
  columns: 4,
  rows: 2,
  viewOrder: 'row-major',
  camera: { eyeSpacing: 0.14, convergenceDepth: 4 },
  config: { ...DEFAULT_CONFIG },
  mode: 'lens',
  scale: 2,
};

let renderer, scene, cameraArray, layout, tileSize;

function currentPreset() { return CALIBRATION_PRESETS[state.presetKey]; }

function applyPreset(key) {
  const p = CALIBRATION_PRESETS[key];
  state.presetKey = key;
  state.views = p.views;
  state.columns = p.columns;
  state.rows = p.rows;
  state.viewOrder = p.viewOrder;
  state.camera = {
    eyeSpacing: p.camera.eyeSpacing,
    convergenceDepth: p.camera.convergenceDepth,
  };
  state.config = {
    mode: 'lens',
    rotation: 0,
    pitch: p.lens.pitch,
    slope: p.lens.slope,
    centerPhase: p.lens.centerPhase,
    subpixelOrder: p.lens.subpixelOrder,
    singleView: 0,
  };
  tileSize = { ...p.tile };
  syncControls();
  rebuild(true);
}

function rebuild(rebuildDiagnostic = false) {
  try {
    if (state.views > state.columns * state.rows) {
      throw new Error(`视点数 ${state.views} 超过图块数 ${state.columns}×${state.rows}，请增大行列或减少视点`);
    }
    if (state.config.singleView >= state.views) {
      state.config.singleView = state.views - 1;
      $('#singleView').value = state.config.singleView;
    }
    $('#errorBanner').style.display = 'none';
    const p = currentPreset();
    cameraArray = buildCameraArray({
      views: state.views,
      eyeSpacing: state.camera.eyeSpacing,
      convergenceDepth: state.camera.convergenceDepth,
      fovY: (p.camera.fovYDeg * Math.PI) / 180,
      aspect: p.camera.aspect,
      zNear: p.camera.zNear,
      zFar: p.camera.zFar,
    });
    layout = buildQuiltLayout({
      views: state.views, columns: state.columns, rows: state.rows, viewOrder: state.viewOrder,
    });
    const canvas = $('#glcanvas');
    canvas.width = p.display.width * state.scale;
    canvas.height = p.display.height * state.scale;

    if (state.mode === 'diagnostic') {
      if (rebuildDiagnostic || !renderer.diagTexture) {
        renderer.uploadDiagnostic(layout, tileSize.width, tileSize.height);
      }
    } else {
      renderer.renderQuilt(cameraArray, layout, tileSize.width, tileSize.height);
    }
    draw();
    updateReadout();
  } catch (err) {
    const banner = $('#errorBanner');
    banner.textContent = '配置错误：' + err.message;
    banner.style.display = '';
  }
}

function draw() {
  renderer.drawOutput({
    layout,
    config: state.config,
    // 诊断模式下以编号纹理为源，仍走透镜/单视点/quilt 同一套采样与坐标换算。
    mode: state.mode === 'diagnostic' ? 'lens' : state.mode,
    diag: state.mode === 'diagnostic',
    singleView: state.config.singleView,
  });
}

// 中央像素的完整解析链：显示坐标 -> 物理面板 -> 子像素 -> 视点 -> 图块。
function updateReadout() {
  const p = currentPreset();
  const W = p.display.width, H = p.display.height;
  const dx = Math.floor(W / 2), dy = Math.floor(H / 2);
  const panel = toPanelCoords(dx, dy, W, H, state.config.rotation);
  const rows = [];
  const subCount = state.config.subpixelOrder.length;
  for (let k = 0; k < subCount; k++) {
    const r = resolveDisplayPixel({
      displayX: dx, displayY: dy, displayW: W, displayH: H,
      rotation: state.config.rotation,
      pitch: state.config.pitch, slope: state.config.slope,
      centerPhase: state.config.centerPhase, layout,
      subpixelOrder: state.config.subpixelOrder, subpixelIndex: k,
    });
    const { channel } = subpixelChannel(state.config.subpixelOrder, k);
    rows.push(`子像素${k}(${channel.toUpperCase()}) → 视点 ${r.view} / 图块 ${r.tile}${r.valid ? '' : ' ⚠️空格'}`);
  }
  $('#readout').innerHTML = `
    <b>中心显示像素 (${dx}, ${dy})</b><br>
    物理面板坐标：(${panel.x}, ${panel.y})，面板尺寸 ${panel.w}×${panel.h}<br>
    透镜节距 p=${state.config.pitch} 子像素，斜率 ${state.config.slope}，中心相位 ${state.config.centerPhase}<br>
    ${rows.join('<br>')}
    <br>有效图块 ${layout.validTiles.size}/${layout.tiles}，空格：[${layout.unusedTiles.join(', ') || '无'}]
  `;
}

function setMode(mode) {
  state.mode = mode;
  document.querySelectorAll('.mode-btn').forEach((b) => {
    b.classList.toggle('active', b.dataset.mode === mode);
  });
  $('#singleViewCtl').style.display = mode === 'single' ? '' : 'none';
  rebuild(mode === 'diagnostic');
}

function syncControls() {
  $('#views').value = state.views;
  $('#columns').value = state.columns;
  $('#rows').value = state.rows;
  $('#viewOrder').value = state.viewOrder;
  $('#eyeSpacing').value = state.camera.eyeSpacing;
  $('#convergenceDepth').value = state.camera.convergenceDepth;
  $('#rotation').value = state.config.rotation;
  $('#pitch').value = state.config.pitch;
  $('#slope').value = state.config.slope;
  $('#centerPhase').value = state.config.centerPhase;
  $('#subpixelOrder').value = state.config.subpixelOrder;
  $('#singleView').value = state.config.singleView;
  $('#singleView').max = state.views - 1;
  for (const [key, label] of [['pitch', 'pitchVal'], ['slope', 'slopeVal'], ['centerPhase', 'phaseVal']]) {
    $('#' + label).textContent = state.config[key];
  }
  $('#eyeVal').textContent = state.camera.eyeSpacing;
  $('#convVal').textContent = state.camera.convergenceDepth;
}

function bind() {
  $('#preset').addEventListener('change', (e) => applyPreset(e.target.value));

  // A. quilt 布局
  for (const id of ['views', 'columns', 'rows']) {
    $('#' + id).addEventListener('change', (e) => {
      state[id] = Number(e.target.value);
      rebuild(true);
    });
  }
  $('#viewOrder').addEventListener('change', (e) => {
    state.viewOrder = e.target.value;
    rebuild(true);
  });

  // 相机
  $('#eyeSpacing').addEventListener('input', (e) => {
    state.camera.eyeSpacing = Number(e.target.value);
    $('#eyeVal').textContent = e.target.value;
    rebuild(false);
  });
  $('#convergenceDepth').addEventListener('input', (e) => {
    state.camera.convergenceDepth = Number(e.target.value);
    $('#convVal').textContent = e.target.value;
    scene = buildScene({ convergenceDepth: state.camera.convergenceDepth });
    renderer.uploadScene(scene);
    rebuild(false);
  });

  // B. 透镜与子像素
  const lensBind = (id, key, isInt = false) => {
    $('#' + id).addEventListener('input', (e) => {
      state.config[key] = isInt ? Number(e.target.value) : Number(e.target.value);
      $('#' + (key === 'centerPhase' ? 'phaseVal' : key + 'Val')).textContent = e.target.value;
      draw();
      updateReadout();
    });
  };
  lensBind('pitch', 'pitch');
  lensBind('slope', 'slope');
  lensBind('centerPhase', 'centerPhase');
  $('#subpixelOrder').addEventListener('change', (e) => {
    state.config.subpixelOrder = e.target.value;
    draw();
    updateReadout();
  });

  // C. 显示方向
  $('#rotation').addEventListener('change', (e) => {
    state.config.rotation = Number(e.target.value);
    draw();
    updateReadout();
  });

  // 模式
  document.querySelectorAll('.mode-btn').forEach((b) => {
    b.addEventListener('click', () => setMode(b.dataset.mode));
  });
  $('#singleView').addEventListener('input', (e) => {
    state.config.singleView = Number(e.target.value);
    $('#singleViewVal').textContent = e.target.value;
    draw();
  });
  $('#scale').addEventListener('change', (e) => {
    state.scale = Number(e.target.value);
    rebuild(false);
  });
}

function fillStaticOptions() {
  const orderSel = $('#viewOrder');
  for (const [value, label] of Object.entries(VIEW_ORDER_LABELS)) {
    orderSel.append(new Option(label, value));
  }
  const subSel = $('#subpixelOrder');
  for (const o of SUBPIXEL_ORDERS) subSel.append(new Option(o, o));
  const presetSel = $('#preset');
  for (const [key, p] of Object.entries(CALIBRATION_PRESETS)) {
    presetSel.append(new Option(p.label, key));
  }
  const rotSel = $('#rotation');
  for (const r of [0, 90, 180, 270]) rotSel.append(new Option(r + '°', r));
}

function init() {
  const canvas = $('#glcanvas');
  renderer = new LenticularRenderer(canvas);
  scene = buildScene({ convergenceDepth: state.camera.convergenceDepth });
  renderer.uploadScene(scene);
  tileSize = { ...currentPreset().tile };
  fillStaticOptions();
  bind();
  syncControls();
  rebuild(true);
}

window.addEventListener('DOMContentLoaded', init);

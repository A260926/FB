// Browser application: three panels (flat texture, normal map, parallax with
// self-occlusion), controls, the frozen-pixel inspector, and the reference
// artifacts (analytic-ramp table + stair occlusion map).
//
// Each panel owns its own WebGL2 context, so the frozen-pixel pass can render
// into the parallax panel and read its colour back directly. All panels share
// the same fragment shader and the same uniform state; only the mode differs.
//
// The inspector's CPU ray is built from the SAME ingredients as the shader:
//   base point (uv from the camera ray / wall plane) -> unnormalised
//   object-space eye vector -> clamped observation depth -> march.
// The shadow ray then starts at the CPU hit's raw uv and height.

import { DEG, perspective, lookAt, mat4Mul, cameraBasis, rayFromNdc } from './src/math.js';
import { makePanelContext, replacePanelTextures, drawPanel, drawPixel, readPixel } from './src/gl.js';
import { DEFAULT_SCENE, LIGHT_COLOR, CLEAR_COLOR, sceneEye, sceneLightDir, makeBundle } from './src/scene.js';
import { tracePixelRay } from './src/parallax.js';
import { buildRampComparison } from './src/artifacts.js';

const PANELS = [
  { key: 'flat', mode: 0, title: '01 平面纹理', sub: 'albedo · 无高度位移' },
  { key: 'normal', mode: 1, title: '02 法线贴图', sub: '切线空间法线 · 无位移' },
  { key: 'parallax', mode: 2, title: '03 视差 + 自遮挡', sub: '同一交点采样与二次遮挡' },
];

const state = {
  scene: {
    ...DEFAULT_SCENE,
    scale: [...DEFAULT_SCENE.scale],
    camera: { ...DEFAULT_SCENE.camera },
    light: { ...DEFAULT_SCENE.light },
    params: { ...DEFAULT_SCENE.params },
  },
  bundle: null,
  contexts: {},
  pick: null,
  frozen: false,
  dpr: Math.min(2, window.devicePixelRatio || 1),
  ramp: null,
};

const app = document.getElementById('app');
app.innerHTML = `
  <header class="masthead">
    <div>
      <h1>浮雕砖墙 · 视差交点与自遮挡</h1>
      <p class="lede">高度图程序生成台阶与斜坡 · 不增加网格面数 · JavaScript + WebGL2，无渲染引擎</p>
    </div>
    <div class="mast-right"><span class="badge" id="gpuBadge">检查 WebGL2…</span></div>
  </header>

  <section class="stage" id="stage">
    ${PANELS.map((p) => `
      <figure class="panel" data-panel="${p.key}">
        <canvas></canvas>
        <span class="pick-marker" hidden></span>
        <figcaption><b>${p.title}</b><span>${p.sub}</span></figcaption>
      </figure>`).join('')}
  </section>

  <section class="controls">
    <div class="group">
      <h2>观察角度</h2>
      <label>方位 <output id="oAz"></output><input id="az" type="range" min="-80" max="80" step="1"></label>
      <label>仰角 <output id="oEl"></output><input id="el" type="range" min="10" max="82" step="1"></label>
      <label>距离 <output id="oDist"></output><input id="dist" type="range" min="1.4" max="4.5" step="0.02"></label>
    </div>
    <div class="group">
      <h2>灯光</h2>
      <label>方位 <output id="oLaz"></output><input id="laz" type="range" min="-85" max="85" step="1"></label>
      <label>仰角 <output id="oLEl"></output><input id="lel" type="range" min="4" max="84" step="1"></label>
    </div>
    <div class="group">
      <h2>非均匀缩放</h2>
      <label>X 缩放 <output id="oSx"></output><input id="sx" type="range" min="0.55" max="1.8" step="0.01"></label>
      <label>Y 缩放 <output id="oSy"></output><input id="sy" type="range" min="0.55" max="1.8" step="0.01"></label>
      <label>深度 Z <output id="oSz"></output><input id="sz" type="range" min="0.5" max="1.9" step="0.01"></label>
      <button id="resetScale" class="ghost">复原 1 : 1 : 1</button>
    </div>
    <div class="group">
      <h2>高度图与边界</h2>
      <div class="seg" id="patternSeg">
        <button data-pattern="steps" class="on">台阶</button>
        <button data-pattern="ramp">斜坡</button>
      </div>
      <div class="seg" id="ruleSeg">
        <button data-rule="clamp" class="on">裁剪 clamp</button>
        <button data-rule="repeat">重复 repeat</button>
      </div>
      <label class="check"><input id="occ" type="checkbox" checked> 二次遮挡</label>
      <label class="check"><input id="highlight" type="checkbox"> 遮挡高亮</label>
    </div>
    <div class="group">
      <h2>求交预算</h2>
      <label>主射线步数 <output id="oSteps"></output><input id="steps" type="range" min="8" max="96" step="4"></label>
      <label>细化迭代 <output id="oRefine"></output><input id="refine" type="range" min="0" max="26" step="1"></label>
      <label>阴影步数 <output id="oShadow"></output><input id="shadow" type="range" min="8" max="96" step="4"></label>
      <button id="resetBudget" class="ghost">恢复默认</button>
    </div>
  </section>

  <section class="workspace">
    <div class="inspect">
      <div class="inspect-head">
        <h2>冻结像素 · 求交检查</h2>
        <div>
          <button id="freezeBtn" class="ghost small">冻结</button>
          <button id="clearPick" class="ghost small">清除</button>
        </div>
      </div>
      <p class="hint">在 03 面板上悬停即显示该像素；点击固定。数字来自 CPU 求交器，与 GPU 使用同一套参数和同一条观察射线。</p>
      <div class="readout" id="readout"><div class="empty">尚未选择像素</div></div>
      <canvas class="trace-canvas" id="traceCanvas" width="640" height="176"></canvas>
    </div>
    <div class="reference">
      <h2>解析斜坡数值对照</h2>
      <p class="hint">线性斜坡 H(u)=0.42u 的闭式交点 vs. 逐像素求交，误差限 1e-6。数据由 <code>tools/record-artifacts.mjs</code> 生成。</p>
      <div class="table-wrap"><table id="rampTable"></table></div>
      <p class="table-note" id="rampSummary"></p>
      <div class="formula">
        <code>k = slope · HS · Vx/Vz</code><br>
        <code>z = slope·u₀ / (1−k)&nbsp;&nbsp;u = u₀ + z·HS·Vx/Vz</code>
      </div>
    </div>
  </section>

  <section class="artifact">
    <div class="artifact-text">
      <h2>台阶自遮挡图（96 × 96）</h2>
      <p class="hint">每个像素先求观察射线交点，再从<em>同一交点</em>发出阴影射线。白 = 可见，深 = 自遮挡，中灰 = 未命中或界外。由 CPU 求交器离线生成：<code>artifacts/occlusion-map.png</code>。</p>
      <div class="legend">
        <span><i style="background:#ebebeb"></i>可见</span>
        <span><i style="background:#181818"></i>自遮挡</span>
        <span><i style="background:#808080"></i>未命中 / 界外</span>
      </div>
    </div>
    <img id="occMapImg" alt="台阶自遮挡覆盖图" />
  </section>

  <footer class="foot">
    <p>观察射线自浮雕体顶部向基准面步进，首个穿越即交点；光照采样与二次遮挡都以该交点为起点。掠射角对观察深度做下限；细化用带保护的深度差做割线步并以二分兜底。UV 越界由同一规则在两条射线路径上解析。非均匀缩放时方向、法线与切线基在缩放后的空间中重算。</p>
  </footer>
`;

const el = (id) => document.getElementById(id);
const fmt = (v, n = 2) => (Number.isFinite(v) ? v.toFixed(n) : '—');

// --------------------------------------------------------------------------
// scene uniforms
// --------------------------------------------------------------------------
function canvasMetrics(canvas) {
  const rect = canvas.getBoundingClientRect();
  const dpr = state.dpr;
  const w = Math.max(1, Math.round(rect.width * dpr));
  const h = Math.max(1, Math.round(rect.height * dpr));
  if (canvas.width !== w || canvas.height !== h) { canvas.width = w; canvas.height = h; }
  return { cssW: rect.width, cssH: rect.height, w, h, dpr };
}

function panelScene(mode, w, h) {
  const s = state.scene;
  const eye = sceneEye(s.camera);
  const proj = perspective(s.camera.fovyDeg * DEG, Math.max(0.01, w / h), 0.05, 40);
  const view = lookAt(eye, [0, 0, 0], [0, 1, 0]);
  return {
    viewProj: mat4Mul(proj, view),
    eye,
    lightDir: sceneLightDir(s.light),
    lightColor: LIGHT_COLOR,
    scale: s.scale,
    rule: s.rule,
    params: s.params,
    hs: state.bundle.hs,
    res: state.bundle.res,
    occlusionOn: s.occlusionOn,
    highlightOcclusion: s.highlightOcclusion,
    clearColor: CLEAR_COLOR,
    mode,
  };
}

function render() {
  if (!state.bundle) return;
  for (const p of PANELS) {
    const canvas = document.querySelector(`[data-panel="${p.key}"] canvas`);
    const ctx = state.contexts[p.key];
    if (!ctx) continue;
    const m = canvasMetrics(canvas);
    drawPanel(ctx, panelScene(p.mode, m.w, m.h), p.mode);
  }
  updateMarker();
  if (state.pick) analysePick();
  const gl = state.contexts.parallax && state.contexts.parallax.gl;
  if (gl) el('gpuBadge').textContent = 'WebGL2 · ' + (gl.getParameter(gl.RENDERER) || 'GPU');
}

// --------------------------------------------------------------------------
// picking: screen pixel -> base uv -> CPU ray -> GPU pixel readback
// --------------------------------------------------------------------------
function pixelGeom(canvas, cssX, cssY) {
  const rect = canvas.getBoundingClientRect();
  const wDev = canvas.width, hDev = canvas.height;
  const sx = wDev / Math.max(1, rect.width);
  const sy = hDev / Math.max(1, rect.height);
  const px = Math.min(wDev - 1, Math.max(0, Math.floor(cssX * sx)));
  // WebGL pixel rows start at the bottom; image rows at the top.
  const py = Math.min(hDev - 1, Math.max(0, hDev - 1 - Math.floor(cssY * sy)));
  const ndcX = ((px + 0.5) / wDev) * 2 - 1;
  const ndcY = ((py + 0.5) / hDev) * 2 - 1;

  // Camera ray through the pixel -> wall base plane (world z = 0) -> uv.
  // uv is then exactly the vUv the vertex shader supplies for that pixel.
  const eye = sceneEye(state.scene.camera);
  const cam = cameraBasis(eye, [0, 0, 0]);
  const ray = rayFromNdc(cam, ndcX, ndcY, wDev / hDev, state.scene.camera.fovyDeg * DEG);
  if (!(ray.dir[2] < -1e-9)) return { px, py, uv0: null };
  const t = -ray.origin[2] / ray.dir[2];
  if (!(t > 0)) return { px, py, uv0: null };
  const wx = ray.origin[0] + ray.dir[0] * t;
  const wy = ray.origin[1] + ray.dir[1] * t;
  const scale = state.scene.scale;
  const uv0 = [wx / scale[0] + 0.5, wy / scale[1] + 0.5];
  return { px, py, uv0, inside: uv0[0] >= 0 && uv0[0] <= 1 && uv0[1] >= 0 && uv0[1] <= 1 };
}

function updateMarker() {
  const figure = document.querySelector('[data-panel="parallax"]');
  const marker = figure.querySelector('.pick-marker');
  if (!state.pick) { marker.hidden = true; return; }
  marker.hidden = false;
  marker.style.left = state.pick.cssX + 'px';
  marker.style.top = state.pick.cssY + 'px';
  marker.classList.toggle('frozen', state.frozen);
}

function analysePick() {
  const canvas = document.querySelector('[data-panel="parallax"] canvas');
  const ctx = state.contexts.parallax;
  if (!ctx || !state.pick) return;
  const m = canvasMetrics(canvas);
  const g = pixelGeom(canvas, state.pick.cssX, state.pick.cssY);

  if (!g.uv0) {
    setReadout('<div class="row"><span>像素</span><b>射线未指向墙面</b></div>');
    clearTracePlot();
    return;
  }
  if (!g.inside) {
    setReadout(`<div class="row"><span>像素</span><b>${g.px}, ${g.py}</b></div>
      <div class="row"><span>基准 UV</span><b>${g.uv0[0].toFixed(4)}, ${g.uv0[1].toFixed(4)}</b></div>
      <div class="row"><span>状态</span><b>像素位于墙面四边形之外（未着色）</b></div>`);
    clearTracePlot();
    return;
  }

  const s = state.scene;
  const eye = sceneEye(s.camera);
  const scale = s.scale;
  // Same unnormalised object-space eye vector the fragment shader forms.
  const viewObj = [
    eye[0] / scale[0] - (g.uv0[0] - 0.5),
    eye[1] / scale[1] - (g.uv0[1] - 0.5),
    eye[2] / scale[2],
  ];
  const lightW = sceneLightDir(s.light);
  const lightObj = [lightW[0] / scale[0], lightW[1] / scale[1], lightW[2] / scale[2]];
  const zStart = Math.min(1, Math.max(0, viewObj[2] / state.bundle.hs));

  const traced = tracePixelRay({
    uv0: g.uv0,
    viewDirObj: viewObj,
    lightDirObj: lightObj,
    hs: state.bundle.hs,
    sampler: state.bundle.sampler,
    rayLength: state.bundle.hs,
    zStart,
    params: { ...s.params, recordTrace: true },
  });

  // Render just this pixel and read it back. The scissor keeps the rest of
  // the panel untouched, so no restoring redraw is needed.
  drawPixel(ctx, panelScene(2, m.w, m.h), 2, g.px, g.py);
  const gpu = readPixel(ctx, g.px, g.py);

  renderReadout(traced, g, gpu, canvas);
  drawTracePlot(traced);
}

function setReadout(html) {
  el('readout').innerHTML = html;
}

function clearTracePlot() {
  el('traceCanvas').getContext('2d').clearRect(0, 0, 640, 176);
}

function renderReadout(traced, g, gpu, canvas) {
  const p = traced.primary, sh = traced.shadow, hit = p.hit;
  const rows = [];
  rows.push(['像素 (设备)', `${g.px}, ${g.py} / ${canvas.width}×${canvas.height}`]);
  rows.push(['基准 UV', `${g.uv0[0].toFixed(5)}, ${g.uv0[1].toFixed(5)}`]);
  rows.push(['主射线步进', `${p.steps} / ${p.maxSteps}`]);
  if (hit) {
    rows.push(['交点 raw UV', `${hit.uvRaw[0].toFixed(6)}, ${hit.uvRaw[1].toFixed(6)}`]);
    rows.push(['交点高度 z', hit.z.toFixed(6)]);
    rows.push(['z − h(uv)', hit.depthResidual.toExponential(2)]);
    rows.push(['细化 步/割线/二分', `${hit.refine.iterations} / ${hit.refine.secantSteps} / ${hit.refine.bisectSteps}`]);
    rows.push(['UV 越界', hit.outsideUv ? '是 → 按规则解析' : '否']);
    rows.push(['解析 UV', `${hit.uvResolved[0].toFixed(4)}, ${hit.uvResolved[1].toFixed(4)}`]);
  } else {
    rows.push(['交点', '无（射线到达基准面仍未穿越）']);
  }
  if (sh) {
    rows.push(['阴影步进', `${sh.steps} / ${sh.maxSteps}`]);
    rows.push(['阴影起点 UV', `${sh.start.uvRaw[0].toFixed(6)}, ${sh.start.uvRaw[1].toFixed(6)}`]);
    rows.push(['二次遮挡', sh.blocked ? '遮挡' : '可见']);
    if (sh.blockedAt) {
      rows.push(['遮挡交点 UV', `${sh.blockedAt.uvRaw[0].toFixed(6)}, ${sh.blockedAt.uvRaw[1].toFixed(6)}`]);
      rows.push(['遮挡高度 z', sh.blockedAt.z.toFixed(6)]);
    }
  }
  rows.push(['GPU 该像素', `rgb(${gpu[0]}, ${gpu[1]}, ${gpu[2]})`]);
  setReadout(rows.map(([k, v]) => `<div class="row"><span>${k}</span><b>${v}</b></div>`).join(''));
}

function drawTracePlot(traced) {
  const canvas = el('traceCanvas');
  const c2 = canvas.getContext('2d');
  const w = canvas.width, h = canvas.height, pad = 18, ph = h - pad * 2;
  c2.fillStyle = '#0b1017';
  c2.fillRect(0, 0, w, h);
  c2.strokeStyle = '#1e2839';
  for (let k = 0; k <= 4; k++) {
    const y = pad + (k / 4) * ph;
    c2.beginPath(); c2.moveTo(pad, y); c2.lineTo(w - pad, y); c2.stroke();
  }
  const tr = traced.primary.trace || [];
  const n = Math.max(1, tr.length - 1);
  const xOf = (i) => pad + (i / n) * (w - pad * 2);
  const yOf = (z) => pad + (1 - z) * ph;
  let prev = null;
  for (let i = 0; i < tr.length; i++) {
    const s = tr[i];
    if (s.uv == null || s.h == null) continue;
    const x = xOf(i);
    if (prev) {
      c2.strokeStyle = 'rgba(122,162,255,.85)';
      c2.beginPath(); c2.moveTo(prev.x, yOf(prev.z)); c2.lineTo(x, yOf(s.z)); c2.stroke();
      c2.strokeStyle = 'rgba(244,162,97,.85)';
      c2.beginPath(); c2.moveTo(prev.x, yOf(prev.h)); c2.lineTo(x, yOf(s.h)); c2.stroke();
    }
    prev = { x, z: s.z, h: s.h };
  }
  let hitX = null;
  for (let i = 0; i < tr.length; i++) {
    if (tr[i].kind !== 'refine') continue;
    const x = xOf(i);
    c2.fillStyle = tr[i].bisect ? '#94a7c9' : '#3ddc84';
    c2.beginPath(); c2.arc(x, yOf(tr[i].z), 2, 0, Math.PI * 2); c2.fill();
    if (hitX == null) hitX = x;
  }
  if (hitX != null) {
    c2.strokeStyle = 'rgba(61,220,132,.55)';
    c2.beginPath(); c2.moveTo(hitX, pad); c2.lineTo(hitX, h - pad); c2.stroke();
  }
  c2.font = '11px ui-monospace, Menlo, monospace';
  c2.fillStyle = '#c9d4e7'; c2.fillText('z', 4, 12);
  c2.fillStyle = 'rgba(122,162,255,.95)'; c2.fillText('射线高度', pad, h - 4);
  c2.fillStyle = 'rgba(244,162,97,.95)'; c2.fillText('高度场', pad + 58, h - 4);
  c2.fillStyle = '#8fa0bd'; c2.fillText('● 割线  ● 二分', w - 132, h - 4);
}

// --------------------------------------------------------------------------
// controls
// --------------------------------------------------------------------------
function bindControls() {
  const s = state.scene, c = s.camera, l = s.light;
  const inputs = {
    az: el('az'), el: el('el'), dist: el('dist'), laz: el('laz'), lel: el('lel'),
    sx: el('sx'), sy: el('sy'), sz: el('sz'), steps: el('steps'), refine: el('refine'), shadow: el('shadow'),
  };
  const outs = {
    az: el('oAz'), el: el('oEl'), dist: el('oDist'), laz: el('oLaz'), lel: el('oLEl'),
    sx: el('oSx'), sy: el('oSy'), sz: el('oSz'), steps: el('oSteps'), refine: el('oRefine'), shadow: el('oShadow'),
  };
  const sync = () => {
    outs.az.textContent = c.azimuthDeg + '°';
    outs.el.textContent = c.elevationDeg + '°';
    outs.dist.textContent = fmt(c.distance, 2);
    outs.laz.textContent = l.azimuthDeg + '°';
    outs.lel.textContent = l.elevationDeg + '°';
    outs.sx.textContent = fmt(s.scale[0], 2) + '×';
    outs.sy.textContent = fmt(s.scale[1], 2) + '×';
    outs.sz.textContent = fmt(s.scale[2], 2) + '×';
    outs.steps.textContent = s.params.maxSteps;
    outs.refine.textContent = s.params.refineIters;
    outs.shadow.textContent = s.params.shadowSteps;
  };
  inputs.az.value = c.azimuthDeg; inputs.el.value = c.elevationDeg; inputs.dist.value = c.distance;
  inputs.laz.value = l.azimuthDeg; inputs.lel.value = l.elevationDeg;
  inputs.sx.value = s.scale[0]; inputs.sy.value = s.scale[1]; inputs.sz.value = s.scale[2];
  inputs.steps.value = s.params.maxSteps;
  inputs.refine.value = s.params.refineIters;
  inputs.shadow.value = s.params.shadowSteps;

  const refresh = () => { sync(); render(); };
  inputs.az.oninput = () => { c.azimuthDeg = Number(inputs.az.value); refresh(); };
  inputs.el.oninput = () => { c.elevationDeg = Number(inputs.el.value); refresh(); };
  inputs.dist.oninput = () => { c.distance = Number(inputs.dist.value); refresh(); };
  inputs.laz.oninput = () => { l.azimuthDeg = Number(inputs.laz.value); refresh(); };
  inputs.lel.oninput = () => { l.elevationDeg = Number(inputs.lel.value); refresh(); };
  inputs.sx.oninput = () => { s.scale[0] = Number(inputs.sx.value); refresh(); };
  inputs.sy.oninput = () => { s.scale[1] = Number(inputs.sy.value); refresh(); };
  inputs.sz.oninput = () => { s.scale[2] = Number(inputs.sz.value); refresh(); };
  inputs.steps.oninput = () => { s.params.maxSteps = Number(inputs.steps.value); refresh(); };
  inputs.refine.oninput = () => { s.params.refineIters = Number(inputs.refine.value); refresh(); };
  inputs.shadow.oninput = () => { s.params.shadowSteps = Number(inputs.shadow.value); refresh(); };

  el('resetScale').onclick = () => {
    s.scale = [1, 1, 1]; inputs.sx.value = 1; inputs.sy.value = 1; inputs.sz.value = 1; refresh();
  };
  el('resetBudget').onclick = () => {
    s.params = { ...DEFAULT_SCENE.params };
    inputs.steps.value = s.params.maxSteps;
    inputs.refine.value = s.params.refineIters;
    inputs.shadow.value = s.params.shadowSteps;
    refresh();
  };
  el('occ').onchange = (e) => { s.occlusionOn = e.target.checked; render(); };
  el('highlight').onchange = (e) => { s.highlightOcclusion = e.target.checked; render(); };
  el('patternSeg').onclick = (e) => {
    const b = e.target.closest('[data-pattern]'); if (!b) return;
    segmentOn('patternSeg', b);
    s.pattern = b.dataset.pattern;
    rebuildBundle();
  };
  el('ruleSeg').onclick = (e) => {
    const b = e.target.closest('[data-rule]'); if (!b) return;
    segmentOn('ruleSeg', b);
    s.rule = b.dataset.rule;
    rebuildBundle();
  };
  el('freezeBtn').onclick = () => {
    if (!state.pick) {
      // No hovered pixel: freeze the panel centre so the feature is usable
      // without a pointing device.
      const canvas = document.querySelector('[data-panel="parallax"] canvas');
      const rect = canvas.getBoundingClientRect();
      state.pick = { cssX: rect.width / 2, cssY: rect.height / 2 };
    }
    state.frozen = !state.frozen;
    el('freezeBtn').textContent = state.frozen ? '解冻' : '冻结';
    updateMarker();
    render();
  };
  el('clearPick').onclick = () => {
    state.pick = null; state.frozen = false;
    el('freezeBtn').textContent = '冻结';
    setReadout('<div class="empty">尚未选择像素</div>');
    clearTracePlot();
    updateMarker();
    render();
  };
  sync();
}

function segmentOn(id, btn) {
  for (const b of el(id).querySelectorAll('button')) b.classList.toggle('on', b === btn);
}

function rebuildBundle() {
  state.bundle = makeBundle(state.scene);
  for (const key of Object.keys(state.contexts)) replacePanelTextures(state.contexts[key], state.bundle);
  render();
}

// --------------------------------------------------------------------------
// ramp table
// --------------------------------------------------------------------------
function renderRampTable(ramp) {
  el('rampTable').innerHTML = `
    <thead><tr>
      <th>仰角</th><th>方位</th><th>u₀</th><th>闭式 u</th><th>求交 u</th><th>Δu</th><th>闭式 z</th><th>求交 z</th><th>Δz</th>
    </tr></thead>
    <tbody>${ramp.rows.map((r) => `
      <tr><td>${r.elevationDeg}°</td><td>${r.azimuthDeg}°</td><td>${r.u0.toFixed(2)}</td>
      <td>${r.expected.u.toFixed(6)}</td><td>${r.marched.u.toFixed(6)}</td><td>${r.absErrorU.toExponential(1)}</td>
      <td>${r.expected.z.toFixed(6)}</td><td>${r.marched.z.toFixed(6)}</td><td>${r.absErrorZ.toExponential(1)}</td></tr>`).join('')}
    </tbody>`;
  el('rampSummary').textContent =
    `${ramp.rows.length} 行 · max |Δu| = ${ramp.maxErrorU.toExponential(2)} · max |Δz| = ${ramp.maxErrorZ.toExponential(2)} · ${ramp.pass ? '通过' : '未通过'}`;
}

// --------------------------------------------------------------------------
// boot
// --------------------------------------------------------------------------
function boot() {
  state.bundle = makeBundle(state.scene);
  let ok = true;
  for (const p of PANELS) {
    const canvas = document.querySelector(`[data-panel="${p.key}"] canvas`);
    try {
      state.contexts[p.key] = makePanelContext(canvas, state.bundle);
    } catch (err) {
      ok = false;
      el('gpuBadge').textContent = 'WebGL2 不可用';
      const box = document.createElement('p');
      box.className = 'error';
      box.textContent = '无法创建 WebGL2 上下文：' + err.message;
      el('stage').prepend(box);
      break;
    }
  }

  bindControls();
  state.ramp = buildRampComparison();
  renderRampTable(state.ramp);
  el('occMapImg').src = 'artifacts/occlusion-map.png';

  if (ok) {
    render();
    window.addEventListener('resize', () => render());

    const canvas = document.querySelector('[data-panel="parallax"] canvas');
    const setPick = (ev) => {
      const rect = canvas.getBoundingClientRect();
      state.pick = { cssX: ev.clientX - rect.left, cssY: ev.clientY - rect.top };
    };
    canvas.addEventListener('mousemove', (ev) => {
      if (state.frozen) return;
      setPick(ev);
      updateMarker();
      analysePick();
    });
    canvas.addEventListener('mouseleave', () => {
      if (state.frozen) return;
      state.pick = null;
      updateMarker();
      setReadout('<div class="empty">尚未选择像素</div>');
      clearTracePlot();
      render();
    });
    canvas.addEventListener('click', (ev) => {
      setPick(ev);
      state.frozen = true;
      el('freezeBtn').textContent = '解冻';
      updateMarker();
      analysePick();
    });
  }
}

boot();

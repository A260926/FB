import * as m from './math.js';
import { GLView, COLORS } from './glview.js';

const $ = (id) => document.getElementById(id);
const deg = (r) => (r * 180) / Math.PI;
const rad = (d) => (d * Math.PI) / 180;
const fmt = (v) => (Math.abs(v) < 1e-9 ? 0 : Number(v.toFixed(3)));

const state = {
  project: null,
  selectedPointId: null,
  // Virtual tool pose being edited, stored in millimetres relative to the
  // first workpiece frame — the same representation as taught points.
  editorPose: m.identity(),
  samples: [],
  playT: 0,
  playing: false,
};

let view;

async function api(path, options) {
  const res = await fetch(path, {
    headers: { 'Content-Type': 'application/json' },
    ...options,
  });
  const body = await res.json().catch(() => ({}));
  if (!res.ok) throw new Error(body.error || `HTTP ${res.status}`);
  return body;
}

function setStatus(text, isError = false) {
  const el = $('status');
  el.textContent = text;
  el.classList.toggle('error', isError);
  if (text) setTimeout(() => { if (el.textContent === text) el.textContent = ''; }, 4000);
}

const unit = () => state.project.units;
const disp = (mmVal) => m.fromMm(mmVal, unit());
// Parse a display-unit entry back to millimetres; blank/invalid input
// yields null so callers can keep the previous value instead of sending
// NaN to the server.
const entered = (inputVal) => {
  const n = Number(inputVal);
  return Number.isFinite(n) ? m.toMm(n, unit()) : null;
};

function frame() {
  return state.project.frames[0];
}
function tool() {
  return state.project.tools[0];
}

// ---------- persistence ----------

async function loadState() {
  state.project = await api('/api/state');
  if (state.project.points.length) state.selectedPointId = state.project.points[0].id;
  const sel = selectedPoint();
  state.editorPose = sel ? structuredClone(sel.pose) : m.identity();
  $('unit-select').value = state.project.units;
  rebuildSamples();
  renderAll();
}

async function putState() {
  // The whole document is saved server-side (stdlib JSON) on each edit.
  state.project = await api('/api/state', {
    method: 'PUT',
    body: JSON.stringify(state.project),
  });
  rebuildSamples();
  renderAll();
}

// Persist with a visible status; failed saves surface as an error banner
// instead of an unhandled promise rejection.
async function persist(label) {
  try {
    await putState();
    if (label) setStatus(label);
  } catch (err) {
    setStatus(err.message, true);
  }
}

// ---------- selection / points ----------

function selectedPoint() {
  return state.project.points.find((p) => p.id === state.selectedPointId) || null;
}

let pointSeq = 0;
function newId(prefix) {
  pointSeq += 1;
  return `${prefix}-${Date.now().toString(36)}-${pointSeq}`;
}

function addPoint() {
  const pt = {
    id: newId('p'),
    name: `点 ${state.project.points.length + 1}`,
    frameId: frame().id,
    toolId: tool().id,
    pose: structuredClone(state.editorPose),
  };
  state.project.points.push(pt);
  state.selectedPointId = pt.id;
  const path = state.project.paths[0];
  if (path) path.pointIds.push(pt.id);
  persist('已保存到工件坐标系（局部坐标）');
}

function deletePoint() {
  const sel = selectedPoint();
  if (!sel) return;
  state.project.points = state.project.points.filter((p) => p.id !== sel.id);
  for (const path of state.project.paths) {
    path.pointIds = path.pointIds.filter((id) => id !== sel.id);
  }
  state.selectedPointId = state.project.points[0]?.id || null;
  if (state.selectedPointId) state.editorPose = structuredClone(selectedPoint().pose);
  persist();
}

// ---------- path sampling (JS mirror of project.ResolvePath) ----------

function rebuildSamples() {
  const path = state.project.paths[0];
  state.samples = [];
  if (!path || path.pointIds.length < 2) return;
  const steps = path.segmentsPerSample || 10;
  const tips = [];
  const offsets = [];
  for (const id of path.pointIds) {
    const pt = state.project.points.find((p) => p.id === id);
    const f = state.project.frames.find((x) => x.id === pt.frameId);
    const t = state.project.tools.find((x) => x.id === pt.toolId);
    tips.push(m.tipWorldPose(f.base, pt.pose));
    offsets.push(t.tip);
  }
  // Rigid tool link: derive each flange from the interpolated tip using
  // the segment start point's tool offset, mirroring Go ResolvePath.
  for (let i = 0; i + 1 < tips.length; i++) {
    const offsetInv = m.inverse(offsets[i]);
    for (let k = 0; k < steps; k++) {
      const t = k / steps;
      const tip = m.interpolate(tips[i], tips[i + 1], t);
      state.samples.push({
        t: (i + t) / (tips.length - 1),
        tip,
        flange: m.compose(tip, offsetInv),
      });
    }
  }
  const last = tips.length - 1;
  const tip = tips[last];
  state.samples.push({ t: 1, tip, flange: m.compose(tip, m.inverse(offsets[last])) });
}

function sampleAt(t) {
  const s = state.samples;
  if (!s.length) return null;
  if (t <= 0) return s[0];
  if (t >= 1) return s[s.length - 1];
  const idx = t * (s.length - 1);
  const i = Math.floor(idx);
  const u = idx - i;
  const tip = m.interpolate(s[i].tip, s[Math.min(i + 1, s.length - 1)].tip, u);
  // Keep the rigid link exact at sub-sample playback positions too:
  // derive the flange instead of interpolating two flange poses.
  return { t, tip, flange: m.compose(tip, m.inverse(tool().tip)) };
}

// ---------- rendering ----------

function renderAll() {
  renderPointList();
  renderEditor();
  renderViewOptions();
  renderReadout();
  renderRecalForm();
  renderToolForm();
  renderScene();
}

function renderPointList() {
  const ul = $('point-list');
  ul.innerHTML = '';
  for (const pt of state.project.points) {
    const li = document.createElement('li');
    if (pt.id === state.selectedPointId) li.classList.add('selected');
    const name = document.createElement('span');
    name.textContent = pt.name;
    const meta = document.createElement('span');
    meta.className = 'meta';
    const p = pt.pose.p;
    meta.textContent = `(${fmt(disp(p.x))}, ${fmt(disp(p.y))}, ${fmt(disp(p.z))}) ${unit()}`;
    li.append(name, meta);
    li.addEventListener('click', () => {
      state.selectedPointId = pt.id;
      state.editorPose = structuredClone(pt.pose);
      renderAll();
    });
    ul.appendChild(li);
  }
}

function renderEditor() {
  $('edit-frame-hint').textContent = `（局部坐标，相对「${frame().name}」，内部存毫米）`;
  const p = state.editorPose.p;
  $('pose-x').value = fmt(disp(p.x));
  $('pose-y').value = fmt(disp(p.y));
  $('pose-z').value = fmt(disp(p.z));
  const q = state.editorPose.q;
  $('pose-quat').textContent = [q.w, q.x, q.y, q.z].map((v) => fmt(v)).join(', ');
  const stepMm = 10;
  $('step-label').textContent = `${fmt(m.fromMm(stepMm, unit()))} ${unit()}`;
}

function renderViewOptions() {
  const sel = $('view-frame');
  const prev = sel.value;
  sel.innerHTML = '';
  const options = [['base', '基座坐标系 base']];
  for (const f of state.project.frames) options.push([f.id, `工件坐标系 ${f.name}`]);
  for (const t of state.project.tools) options.push([t.id, `工具坐标系 ${t.name}`]);
  for (const [value, label] of options) {
    const o = document.createElement('option');
    o.value = value;
    o.textContent = label;
    sel.appendChild(o);
  }
  sel.value = options.some(([v]) => v === prev) ? prev : 'base';
}

function renderReadout() {
  const dl = $('pose-readout');
  const pt = selectedPoint();
  if (!pt) {
    dl.innerHTML = '<dt>提示</dt><dd>请先选择一个示教点</dd>';
    return;
  }
  const f = state.project.frames.find((x) => x.id === pt.frameId);
  const t = state.project.tools.find((x) => x.id === pt.toolId);
  const tipWorld = m.tipWorldPose(f.base, pt.pose);

  const choice = $('view-frame').value;
  let pose;
  if (choice === 'base') {
    pose = tipWorld;
  } else if (choice === t.id) {
    // Mirror Go PoseInFrame: orientation-only tool frame at world origin.
    pose = m.poseInFrame(tipWorld, { p: m.vec3(), q: t.tip.q });
  } else {
    const target = state.project.frames.find((x) => x.id === choice) || f;
    pose = m.poseInFrame(tipWorld, target.base);
  }

  const { axis, angle } = m.axisAngle(pose.q);
  const rows = [
    ['位置 X', `${fmt(disp(pose.p.x))} ${unit()}`],
    ['位置 Y', `${fmt(disp(pose.p.y))} ${unit()}`],
    ['位置 Z', `${fmt(disp(pose.p.z))} ${unit()}`],
    ['旋转角', `${fmt(deg(angle))}°`],
    ['旋转轴', `(${fmt(axis.x)}, ${fmt(axis.y)}, ${fmt(axis.z)})`],
    ['四元数 w', fmt(pose.q.w)],
    ['四元数 xyz', `(${fmt(pose.q.x)}, ${fmt(pose.q.y)}, ${fmt(pose.q.z)})`],
  ];
  dl.innerHTML = rows.map(([k, v]) => `<dt>${k}</dt><dd>${v}</dd>`).join('');
}

function renderRecalForm() {
  const sel = $('recal-frame');
  sel.innerHTML = '';
  for (const f of state.project.frames) {
    const o = document.createElement('option');
    o.value = f.id;
    o.textContent = f.name;
    sel.appendChild(o);
  }
  const f = state.project.frames.find((x) => x.id === sel.value) || frame();
  $('recal-x').value = fmt(disp(f.base.p.x));
  $('recal-y').value = fmt(disp(f.base.p.y));
  $('recal-z').value = fmt(disp(f.base.p.z));
}

function renderToolForm() {
  const t = tool();
  $('tool-x').value = fmt(disp(t.tip.p.x));
  $('tool-y').value = fmt(disp(t.tip.p.y));
  $('tool-z').value = fmt(disp(t.tip.p.z));
  const { angle } = m.axisAngle(t.tip.q);
  $('tool-angle').value = fmt(deg(angle));
}

function renderScene() {
  const proj = state.project;
  const scene = { frames: [], triads: [], cubes: [], lines: [], polylines: [] };

  // Base frame and workpiece frames.
  scene.frames.push({ transform: m.identity(), axisSize: 110 });
  for (const f of proj.frames) scene.frames.push({ transform: f.base, axisSize: 90 });

  // Taught tip positions.
  for (const pt of proj.points) {
    const f = proj.frames.find((x) => x.id === pt.frameId);
    const tipWorld = m.tipWorldPose(f.base, pt.pose);
    scene.cubes.push({
      center: tipWorld.p,
      size: pt.id === state.selectedPointId ? 16 : 10,
      color: pt.id === state.selectedPointId ? COLORS.tip : COLORS.marker,
    });
  }

  // Parallel trajectories: tip (cyan) and flange (orange).
  if (state.samples.length) {
    scene.polylines.push({
      points: state.samples.map((s) => s.tip.p),
      color: COLORS.tip,
    });
    scene.polylines.push({
      points: state.samples.map((s) => s.flange.p),
      color: COLORS.flange,
    });
  }

  // Virtual tool being edited, plus its flange and the tool link.
  const f0 = frame();
  const editorWorld = m.tipWorldPose(f0.base, state.editorPose);
  const editorFlange = m.flangeWorldPose(editorWorld, tool().tip);
  scene.triads.push({ transform: editorWorld, size: 45 });
  scene.triads.push({ transform: editorFlange, size: 35 });
  scene.lines.push({ a: editorFlange.p, b: editorWorld.p, color: COLORS.tool });

  // Playback marker.
  const cur = sampleAt(state.playT);
  if (cur) {
    scene.triads.push({ transform: cur.tip, size: 40 });
    scene.triads.push({ transform: cur.flange, size: 30 });
    scene.lines.push({ a: cur.flange.p, b: cur.tip.p, color: COLORS.tool });
  }

  view.render(scene);
  $('play-time').textContent = `t=${state.playT.toFixed(2)}`;
}

// ---------- editor interactions ----------

function commitEditorPose() {
  const vals = [entered($('pose-x').value), entered($('pose-y').value), entered($('pose-z').value)];
  if (vals.some((v) => v === null)) {
    setStatus('位置输入无效，已保留原值', true);
    renderEditor();
    return;
  }
  state.editorPose.p = m.vec3(vals[0], vals[1], vals[2]);
  const sel = selectedPoint();
  if (sel) {
    sel.pose = structuredClone(state.editorPose);
    persist();
  } else {
    renderAll();
  }
}

function nudge(axisName, dir) {
  const stepMm = 10 * dir;
  state.editorPose.p[axisName] += stepMm;
  const sel = selectedPoint();
  if (sel) {
    sel.pose = structuredClone(state.editorPose);
    persist();
  } else {
    renderAll();
  }
}

function applyLocalRotation(axisName, angleDeg) {
  const dq = m.fromAxisAngle(m.vec3(axisName === 'x' ? 1 : 0, axisName === 'y' ? 1 : 0, axisName === 'z' ? 1 : 0), rad(angleDeg));
  // Rotate about the tool's own local axis: post-multiply.
  state.editorPose.q = m.qmul(state.editorPose.q, dq);
  const sel = selectedPoint();
  if (sel) {
    sel.pose = structuredClone(state.editorPose);
    persist();
  } else {
    renderAll();
  }
}

function buildNewFrameBase() {
  const p = m.vec3(entered($('recal-x').value), entered($('recal-y').value), entered($('recal-z').value));
  const axisName = $('recal-axis').value;
  const q = m.fromAxisAngle(
    m.vec3(axisName === 'x' ? 1 : 0, axisName === 'y' ? 1 : 0, axisName === 'z' ? 1 : 0),
    rad(Number($('recal-angle').value || 0)),
  );
  return { p, q };
}

async function recalibrate(mode) {
  const frameId = $('recal-frame').value;
  const newBase = buildNewFrameBase();
  try {
    const body = await api('/api/recalibrate', {
      method: 'POST',
      body: JSON.stringify({ frameId, mode, newBase }),
    });
    state.project = body.project;
    const sel = selectedPoint();
    if (sel) state.editorPose = structuredClone(sel.pose);
    rebuildSamples();
    const label = mode === 'keep_world' ? '保持空间位姿不变' : '路径随工件移动';
    $('recal-result').textContent =
      `已按「${label}」保存（${body.result.pointsKept} 个点），模式=${body.result.mode}，两种语义不会混用。`;
    renderAll();
    setStatus('重新标定已保存');
  } catch (err) {
    setStatus(err.message, true);
  }
}

async function applyTool() {
  const vals = [entered($('tool-x').value), entered($('tool-y').value), entered($('tool-z').value)];
  if (vals.some((v) => v === null)) {
    setStatus('工具偏置输入无效，未修改', true);
    renderToolForm();
    return;
  }
  const p = m.vec3(vals[0], vals[1], vals[2]);
  const axisName = $('tool-axis').value;
  const q = m.fromAxisAngle(
    m.vec3(axisName === 'x' ? 1 : 0, axisName === 'y' ? 1 : 0, axisName === 'z' ? 1 : 0),
    rad(Number($('tool-angle').value || 0)),
  );
  tool().tip = { p, q };
  await persist('工具偏置已更新：刀尖与法兰两条轨迹同时重算');
}

// ---------- wiring ----------

function wire() {
  $('btn-reload').addEventListener('click', () => loadState().catch((err) => setStatus(err.message, true)));
  $('btn-save').addEventListener('click', async () => {
    try {
      const r = await api('/api/save', { method: 'POST' });
      setStatus(`已保存到 ${r.saved}`);
    } catch (err) {
      setStatus(err.message, true);
    }
  });

  // Unit switch changes display/entry only; stored millimetres are never
  // rescaled, so toggling units cannot double-scale old points.
  $('unit-select').addEventListener('change', async (e) => {
    state.project.units = e.target.value;
    await persist(`单位切换为 ${e.target.value}，旧点坐标未缩放`);
  });

  $('btn-add-point').addEventListener('click', addPoint);
  $('btn-delete-point').addEventListener('click', deletePoint);

  for (const id of ['pose-x', 'pose-y', 'pose-z']) $(id).addEventListener('change', commitEditorPose);
  document.querySelectorAll('[data-nudge]').forEach((btn) => {
    btn.addEventListener('click', () => {
      const [axis, dir] = btn.dataset.nudge.split('-');
      nudge(axis, dir === '+' ? 1 : -1);
    });
  });
  $('btn-apply-rot').addEventListener('click', () => {
    applyLocalRotation($('rot-axis').value, Number($('rot-angle').value || 0));
  });
  document.querySelectorAll('[data-rot]').forEach((btn) => {
    btn.addEventListener('click', () => {
      const [axis, dir] = btn.dataset.rot.split('-');
      applyLocalRotation(axis, dir === '+' ? 5 : -5);
    });
  });

  $('view-frame').addEventListener('change', renderReadout);
  $('recal-frame').addEventListener('change', renderRecalForm);
  $('btn-keep-world').addEventListener('click', () => recalibrate('keep_world'));
  $('btn-move-frame').addEventListener('click', () => recalibrate('move_with_frame'));
  $('btn-apply-tool').addEventListener('click', applyTool);

  $('scrub').addEventListener('input', (e) => {
    state.playT = Number(e.target.value) / 1000;
    state.playing = false;
    renderScene();
  });
  $('btn-play').addEventListener('click', () => {
    state.playing = !state.playing;
    $('btn-play').textContent = state.playing ? '⏸ 暂停' : '▶ 播放';
    if (state.playing) requestAnimationFrame(playTick);
  });
}

let lastFrame = 0;
function playTick(ts) {
  if (!state.playing) {
    lastFrame = 0; // reset so resuming does not jump by the paused gap
    return;
  }
  if (!lastFrame) lastFrame = ts;
  const dt = (ts - lastFrame) / 1000;
  lastFrame = ts;
  state.playT = (state.playT + dt * 0.25) % 1;
  $('scrub').value = Math.round(state.playT * 1000);
  renderScene();
  requestAnimationFrame(playTick);
}

async function boot() {
  view = new GLView($('glcanvas'));
  wire();
  try {
    await loadState();
  } catch (err) {
    setStatus(err.message, true);
  }
  // Continuous rendering keeps the orbit view responsive.
  const loop = () => {
    if (state.project) renderScene();
    requestAnimationFrame(loop);
  };
  requestAnimationFrame(loop);
}

boot();

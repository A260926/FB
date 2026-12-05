// webgl-view.test.mjs —— 用桩 WebGL 上下文验证 CellView 的渲染帧路径、
// 模型上传与射线拾取/拖动平面换算（真实 GPU 行为由浏览器与 tools/dom-smoke.mjs 覆盖）。
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { CellView } from '../src/webgl-view.js';
import * as C from '../src/cryst-core.js';

function makeFakeGL() {
  const calls = [];
  const noop = () => {};
  const gl = {
    // WebGL 常量（值在桩中不参与真实校验）
    VERTEX_SHADER: 35633, FRAGMENT_SHADER: 35632, COMPILE_STATUS: 35713, LINK_STATUS: 35714,
    ARRAY_BUFFER: 34962, ELEMENT_ARRAY_BUFFER: 34963, STATIC_DRAW: 35044, DYNAMIC_DRAW: 35048,
    FLOAT: 5126, UNSIGNED_SHORT: 5123, TRIANGLES: 4, LINES: 1,
    DEPTH_TEST: 2929, BLEND: 3042, SRC_ALPHA: 770, ONE_MINUS_SRC_ALPHA: 771,
    DEPTH_BUFFER_BIT: 256, COLOR_BUFFER_BIT: 16384,
    calls,
    createShader: () => ({}), shaderSource: noop, compileShader: noop,
    getShaderParameter: () => true, getShaderInfoLog: () => '',
    createProgram: () => ({}), attachShader: noop, linkProgram: noop,
    getProgramParameter: () => true, getProgramInfoLog: () => '',
    getAttribLocation: (_p, name) => (name === 'aNormal' ? 1 : 0),
    getUniformLocation: () => ({}),
    createBuffer: () => ({}), bindBuffer: noop, bufferData: noop,
    enableVertexAttribArray: noop, vertexAttribPointer: noop,
    useProgram: () => calls.push(['useProgram']),
    uniformMatrix4fv: () => calls.push(['uniformMatrix4fv']),
    uniform3f: noop, uniform1f: noop, uniform4f: noop,
    viewport: noop, clearColor: noop, clear: noop, enable: noop, disable: noop,
    blendFunc: noop, depthMask: noop,
    drawArrays: (mode, first, count) => calls.push(['drawArrays', count]),
    drawElements: (mode, count) => calls.push(['drawElements', count]),
  };
  return gl;
}

function makeFakeDocument() {
  return {
    createElement(tag) {
      return {
        tag, style: {}, className: '', textContent: '', children: [],
        appendChild(c) { this.children.push(c); },
        append(...kids) { this.children.push(...kids); },
        addEventListener() {}, setAttribute() {},
      };
    },
  };
}

function makeCanvas(gl) {
  const listeners = {};
  return {
    clientWidth: 800, clientHeight: 600, width: 0, height: 0,
    style: {},
    getContext: () => gl,
    addEventListener: (type, fn) => { (listeners[type] ||= []).push(fn); },
    setPointerCapture: () => {},
    getBoundingClientRect: () => ({ left: 0, top: 0, width: 800, height: 600 }),
    _listeners: listeners,
  };
}

function vecSub(a, b) { return [a[0] - b[0], a[1] - b[1], a[2] - b[2]]; }
function vecNorm(v) { const l = Math.hypot(v[0], v[1], v[2]) || 1; return [v[0] / l, v[1] / l, v[2] / l]; }

function buildViewModel(presetDoc) {
  const model = C.computeModel(presetDoc);
  assert.ok(model.ok, model.groupError?.overflow?.message || JSON.stringify(model.groupError?.errors));
  const orbit = model.orbit;
  const guide = C.buildGuideGeometry(model.group);
  const active = C.buildActiveGeometry(model.group, orbit);
  const src = C.parsePoint(presetDoc.atom.position).value.map(C.R.toNumber);
  return {
    model,
    viewModel: {
      source: { p: src },
      orbit: orbit.points.map((p) => ({ p: p.p.map(C.R.toNumber), key: p.key })),
      selectedKey: null, selectedIndex: -1,
      geometry: { ...guide, ...active },
    },
  };
}

test('CellView 桩 WebGL：五个预设均可完成渲染帧且产生绘制调用', () => {
  globalThis.document = makeFakeDocument();
  globalThis.window = { addEventListener() {}, devicePixelRatio: 1 };
  globalThis.requestAnimationFrame = () => 0;
  globalThis.cancelAnimationFrame = () => {};
  globalThis.ResizeObserver = class { observe() {} unobserve() {} disconnect() {} };

  for (const preset of C.PRESETS) {
    const gl = makeFakeGL();
    const overlay = { appendChild() {} };
    const view = new CellView(makeCanvas(gl), overlay);
    assert.equal(view.unavailable, undefined, `${preset.id}：桩 GL 应被接受`);
    const { viewModel } = buildViewModel(preset.doc);
    assert.doesNotThrow(() => view.setModel(viewModel), `${preset.id}：setModel`);
    assert.doesNotThrow(() => view._frame(16), `${preset.id}：渲染一帧`);
    const draws = gl.calls.filter((c) => c[0] === 'drawArrays' || c[0] === 'drawElements');
    assert.ok(draws.length > 0, `${preset.id}：应有绘制调用（实际 ${draws.length}）`);
    view.dispose();
  }
});

test('CellView 射线拾取源原子并把拖动平面交点换算回分数坐标', () => {
  globalThis.document = makeFakeDocument();
  globalThis.window = { addEventListener() {}, devicePixelRatio: 1 };
  globalThis.requestAnimationFrame = () => 0;
  globalThis.cancelAnimationFrame = () => {};
  globalThis.ResizeObserver = class { observe() {} unobserve() {} disconnect() {} };

  const gl = makeFakeGL();
  const view = new CellView(makeCanvas(gl), { appendChild() {} });
  const { viewModel } = buildViewModel(C.PRESETS[1].doc); // C2 轴上 (0,0,1/3)
  view.setModel(viewModel);
  view._frame(16);

  // 从相机穿过源原子世界位置构造射线
  const basis = view._cameraBasis();
  const srcWorld = [viewModel.source.p[0] - 0.5, viewModel.source.p[1] - 0.5, viewModel.source.p[2] - 0.5];
  const dir = vecNorm(vecSub(srcWorld, basis.eye));
  const ray = { origin: basis.eye, dir };
  const hit = view._pickAtom(ray);
  assert.ok(hit, '应拾取到原子');
  assert.equal(hit.kind, 'source', '穿过源原子的射线优先命中源原子');

  // XY 拖动平面固定 z=1/3：交点应回到同一分数 z，x/y 可用于吸附
  view.dragPlane = { type: 'axis', axis: 2, fixed: viewModel.source.p[2] };
  const w = view._rayDragPlane(ray);
  assert.ok(w, '射线与拖动平面相交');
  const f = [w[0] + 0.5, w[1] + 0.5, w[2] + 0.5];
  assert.ok(Math.abs(f[2] - viewModel.source.p[2]) < 1e-9, '固定轴坐标保持');
  assert.ok(f[0] >= -1e-9 && f[0] <= 1 + 1e-9 && f[1] >= -1e-9 && f[1] <= 1 + 1e-9, '交点在晶胞附近');

  // 相机平面模式也能求交
  view.dragPlane = { type: 'camera' };
  assert.ok(view._rayDragPlane(ray));
  view.dispose();
});

test('CellView 指针事件全链路：屏幕坐标按下源原子→拖动→抬起回调分数坐标', () => {
  globalThis.document = makeFakeDocument();
  globalThis.window = { addEventListener() {}, devicePixelRatio: 1 };
  globalThis.requestAnimationFrame = () => 0;
  globalThis.cancelAnimationFrame = () => {};
  globalThis.ResizeObserver = class { observe() {} unobserve() {} disconnect() {} };

  const gl = makeFakeGL();
  const canvas = makeCanvas(gl);
  const view = new CellView(canvas, { appendChild() {} });
  const { viewModel } = buildViewModel(C.PRESETS[0].doc); // C4 一般位置
  view.setModel(viewModel);
  view._frame(16);
  view.dragPlane = { type: 'axis', axis: 2, fixed: viewModel.source.p[2] };

  // 把源原子世界坐标投影到桩画布的 CSS 像素
  const { vp } = view._cameraBasis();
  const w = [viewModel.source.p[0] - 0.5, viewModel.source.p[1] - 0.5, viewModel.source.p[2] - 0.5];
  const cx = vp[0] * w[0] + vp[4] * w[1] + vp[8] * w[2] + vp[12];
  const cy = vp[1] * w[0] + vp[5] * w[1] + vp[9] * w[2] + vp[13];
  const cw = vp[3] * w[0] + vp[7] * w[1] + vp[11] * w[2] + vp[15];
  const nx = cx / cw, ny = cy / cw;
  const clientX = (nx * 0.5 + 0.5) * 800;
  const clientY = (0.5 - ny * 0.5) * 600;

  const events = [];
  view.handlers.onSourceDrag = (info) => events.push(info);

  view._onDown({ pointerId: 7, clientX, clientY });
  assert.equal(view._drag?.mode, 'source', '投影到源原子的按下进入拖动源模式');
  assert.equal(events[0]?.phase, 'start');

  view._onMove({ pointerId: 7, clientX: clientX + 40, clientY: clientY + 25 });
  const move = events.find((e) => e.phase === 'move');
  assert.ok(move && Array.isArray(move.frac) && move.frac.length === 3, '移动回调带分数坐标');
  assert.ok(move.frac.every((x) => Number.isFinite(x)), '坐标为有限数');
  assert.ok(Math.abs(move.frac[2] - viewModel.source.p[2]) < 1e-9, '固定 z 平面坐标不变');

  view._onUp({ pointerId: 7 });
  assert.equal(events.at(-1)?.phase, 'end', '抬起回调 end');
  view.dispose();
});

test('CellView 射线未命中任何原子时返回 null', () => {
  globalThis.document = makeFakeDocument();
  globalThis.window = { addEventListener() {}, devicePixelRatio: 1 };
  globalThis.requestAnimationFrame = () => 0;
  globalThis.cancelAnimationFrame = () => {};
  globalThis.ResizeObserver = class { observe() {} unobserve() {} disconnect() {} };

  const gl = makeFakeGL();
  const view = new CellView(makeCanvas(gl), { appendChild() {} });
  const { viewModel } = buildViewModel(C.PRESETS[0].doc);
  view.setModel(viewModel);
  const basis = view._cameraBasis();
  // 指向远离晶胞的方向
  const ray = { origin: basis.eye, dir: vecNorm([1, 0.2, 0.1]) };
  assert.equal(view._pickAtom(ray), null);
  view.dispose();
});

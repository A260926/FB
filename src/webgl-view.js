// webgl-view.js —— 原生 WebGL1 晶胞视图（无任何库）。
// 职责：晶胞/网格/轴标签绘制、等价原子与对称元素渲染、轨道相机、
//       射线拾取原子、把拖动换算回分数坐标（精确吸附由 app/core 完成）。

import { R } from './cryst-core.js';

const FOV = Math.PI / 4.2;
const CELL_HALF = 0.5; // 分数 [0,1]³ 映射到世界 [-0.5,0.5]³（边长 1）

function fracToWorld(f) {
  return [f[0] - CELL_HALF, f[1] - CELL_HALF, f[2] - CELL_HALF];
}
function worldToFrac(w) {
  return [w[0] + CELL_HALF, w[1] + CELL_HALF, w[2] + CELL_HALF];
}

/* ---------------- 最小 mat4 / vec3 工具（列主序） ---------------- */

function perspective(fovy, aspect, near, far) {
  const f = 1 / Math.tan(fovy / 2);
  const nf = 1 / (near - far);
  return new Float32Array([
    f / aspect, 0, 0, 0,
    0, f, 0, 0,
    0, 0, (far + near) * nf, -1,
    0, 0, 2 * far * near * nf, 0,
  ]);
}

function normalize3(v) {
  const l = Math.hypot(v[0], v[1], v[2]) || 1;
  return [v[0] / l, v[1] / l, v[2] / l];
}
function cross3(a, b) {
  return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
}
function dot3(a, b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

function lookAt(eye, center, upHint) {
  const z = normalize3([eye[0] - center[0], eye[1] - center[1], eye[2] - center[2]]); // 相机后方
  let up = upHint;
  if (Math.abs(dot3(z, up)) > 0.999) up = [0, 0, 1];
  const x = normalize3(cross3(up, z));
  const y = cross3(z, x);
  return new Float32Array([
    x[0], y[0], z[0], 0,
    x[1], y[1], z[1], 0,
    x[2], y[2], z[2], 0,
    -dot3(x, eye), -dot3(y, eye), -dot3(z, eye), 1,
  ]);
}

function mul4(a, b) {
  const out = new Float32Array(16);
  for (let c = 0; c < 4; c++) {
    for (let r = 0; r < 4; r++) {
      out[c * 4 + r] =
        a[0 * 4 + r] * b[c * 4 + 0] +
        a[1 * 4 + r] * b[c * 4 + 1] +
        a[2 * 4 + r] * b[c * 4 + 2] +
        a[3 * 4 + r] * b[c * 4 + 3];
    }
  }
  return out;
}

function modelSphere(t, r) {
  return new Float32Array([
    r, 0, 0, 0,
    0, r, 0, 0,
    0, 0, r, 0,
    t[0], t[1], t[2], 1,
  ]);
}

/** 把单位圆柱（沿 +Y、半径 1、高 1、中心原点）变换到线段 p1→p2。 */
function modelCylinder(p1, p2, radius) {
  const d = [p2[0] - p1[0], p2[1] - p1[1], p2[2] - p1[2]];
  const len = Math.hypot(d[0], d[1], d[2]) || 1e-6;
  const y = [d[0] / len, d[1] / len, d[2] / len];
  const helper = Math.abs(y[1]) > 0.9 ? [1, 0, 0] : [0, 1, 0];
  const x = normalize3(cross3(helper, y));
  const z = cross3(x, y);
  const mid = [(p1[0] + p2[0]) / 2, (p1[1] + p2[1]) / 2, (p1[2] + p2[2]) / 2];
  return new Float32Array([
    x[0] * radius, x[1] * radius, x[2] * radius, 0,
    y[0] * len, y[1] * len, y[2] * len, 0,
    z[0] * radius, z[1] * radius, z[2] * radius, 0,
    mid[0], mid[1], mid[2], 1,
  ]);
}

function raySphere(origin, dir, center, radius) {
  const oc = [origin[0] - center[0], origin[1] - center[1], origin[2] - center[2]];
  const b = dot3(oc, dir);
  const c = dot3(oc, oc) - radius * radius;
  const disc = b * b - c;
  if (disc < 0) return null;
  const t = -b - Math.sqrt(disc);
  return t > 0 ? t : (-b + Math.sqrt(disc) > 0 ? -b + Math.sqrt(disc) : null);
}

/* ---------------- 着色器 ---------------- */

const LIT_VS = `
attribute vec3 aPos;
attribute vec3 aNormal;
uniform mat4 uVP;
uniform mat4 uModel;
varying vec3 vN;
varying vec3 vW;
void main() {
  vec4 w = uModel * vec4(aPos, 1.0);
  vW = w.xyz;
  vN = mat3(uModel) * aNormal;
  gl_Position = uVP * w;
}`;

const LIT_FS = `
precision mediump float;
varying vec3 vN;
varying vec3 vW;
uniform vec3 uColor;
uniform vec3 uCam;
uniform float uAlpha;
uniform float uEmissive;
void main() {
  vec3 N = normalize(vN);
  vec3 L = normalize(vec3(0.45, 0.85, 0.6));
  float diff = max(dot(N, L), 0.0);
  float ambient = 0.5 + 0.18 * max(N.y, 0.0);
  vec3 V = normalize(uCam - vW);
  vec3 H = normalize(L + V);
  float spec = pow(max(dot(N, H), 0.0), 28.0) * 0.22;
  vec3 col = uColor * (ambient + 0.55 * diff) + spec + uColor * uEmissive;
  gl_FragColor = vec4(col, uAlpha);
}`;

const FLAT_VS = `
attribute vec3 aPos;
uniform mat4 uVP;
uniform mat4 uModel;
void main() { gl_Position = uVP * uModel * vec4(aPos, 1.0); }`;

const FLAT_FS = `
precision mediump float;
uniform vec4 uColor;
void main() { gl_FragColor = uColor; }`;

function compile(gl, type, src) {
  const sh = gl.createShader(type);
  gl.shaderSource(sh, src);
  gl.compileShader(sh);
  if (!gl.getShaderParameter(sh, gl.COMPILE_STATUS)) {
    throw new Error('WebGL 着色器编译失败：' + gl.getShaderInfoLog(sh));
  }
  return sh;
}
function program(gl, vs, fs) {
  const p = gl.createProgram();
  gl.attachShader(p, compile(gl, gl.VERTEX_SHADER, vs));
  gl.attachShader(p, compile(gl, gl.FRAGMENT_SHADER, fs));
  gl.linkProgram(p);
  if (!gl.getProgramParameter(p, gl.LINK_STATUS)) throw new Error('WebGL 程序链接失败：' + gl.getProgramInfoLog(p));
  return p;
}

function buildSphere(lat = 18, lon = 28) {
  const pos = [], norm = [], idx = [];
  for (let i = 0; i <= lat; i++) {
    const theta = (i / lat) * Math.PI;
    for (let j = 0; j <= lon; j++) {
      const phi = (j / lon) * Math.PI * 2;
      const x = Math.sin(theta) * Math.cos(phi);
      const y = Math.cos(theta);
      const z = Math.sin(theta) * Math.sin(phi);
      pos.push(x, y, z); norm.push(x, y, z);
    }
  }
  for (let i = 0; i < lat; i++) {
    for (let j = 0; j < lon; j++) {
      const a = i * (lon + 1) + j, b = a + lon + 1;
      idx.push(a, b, a + 1, b, b + 1, a + 1);
    }
  }
  return { pos: new Float32Array(pos), norm: new Float32Array(norm), idx: new Uint16Array(idx) };
}

function buildCylinder(seg = 24) {
  // 沿 Y、半径 1、高 1（y ∈ [-0.5,0.5]），带盖
  const pos = [], idx = [];
  for (let j = 0; j <= seg; j++) {
    const a = (j / seg) * Math.PI * 2;
    const x = Math.cos(a), z = Math.sin(a);
    pos.push(x, -0.5, z, x, 0.5, z);
  }
  for (let j = 0; j < seg; j++) {
    const b0 = j * 2, t0 = b0 + 1, b1 = (j + 1) * 2, t1 = b1 + 1;
    idx.push(b0, b1, t0, t0, b1, t1);
  }
  const bottomCenter = pos.length / 3;
  pos.push(0, -0.5, 0);
  const topCenter = pos.length / 3;
  pos.push(0, 0.5, 0);
  for (let j = 0; j < seg; j++) {
    const b0 = j * 2, b1 = (j + 1) * 2;
    const t0 = j * 2 + 1, t1 = (j + 1) * 2 + 1;
    idx.push(bottomCenter, b1, b0);
    idx.push(topCenter, t0, t1);
  }
  return { pos: new Float32Array(pos), idx: new Uint16Array(idx) };
}

function triangulatePolygons(polys) {
  const tris = [];
  for (const poly of polys) {
    const pts = poly.points;
    for (let i = 1; i < pts.length - 1; i++) tris.push(...pts[0], ...pts[i], ...pts[i + 1]);
  }
  return tris;
}

export class CellView {
  constructor(canvas, overlay) {
    this.canvas = canvas;
    this.overlay = overlay;
    this.gl = canvas.getContext('webgl', { antialias: true, alpha: true, premultipliedAlpha: false })
      || canvas.getContext('experimental-webgl');
    if (!this.gl) {
      this.unavailable = true;
      this.handlers?.onUnavailable?.();
      return;
    }
    const gl = this.gl;
    this.lit = program(gl, LIT_VS, LIT_FS);
    this.flat = program(gl, FLAT_VS, FLAT_FS);
    this.litLoc = {
      aPos: gl.getAttribLocation(this.lit, 'aPos'),
      aNormal: gl.getAttribLocation(this.lit, 'aNormal'),
      uVP: gl.getUniformLocation(this.lit, 'uVP'),
      uModel: gl.getUniformLocation(this.lit, 'uModel'),
      uColor: gl.getUniformLocation(this.lit, 'uColor'),
      uCam: gl.getUniformLocation(this.lit, 'uCam'),
      uAlpha: gl.getUniformLocation(this.lit, 'uAlpha'),
      uEmissive: gl.getUniformLocation(this.lit, 'uEmissive'),
    };
    this.flatLoc = {
      aPos: gl.getAttribLocation(this.flat, 'aPos'),
      uVP: gl.getUniformLocation(this.flat, 'uVP'),
      uModel: gl.getUniformLocation(this.flat, 'uModel'),
      uColor: gl.getUniformLocation(this.flat, 'uColor'),
    };

    this.sphere = buildSphere();
    this.cylinder = buildCylinder();
    this._makeMeshBuffers();

    // 静态：晶胞 12 条棱（世界 ±0.5 立方体）
    const C = [
      [-0.5, -0.5, -0.5], [0.5, -0.5, -0.5], [0.5, 0.5, -0.5], [-0.5, 0.5, -0.5],
      [-0.5, -0.5, 0.5], [0.5, -0.5, 0.5], [0.5, 0.5, 0.5], [-0.5, 0.5, 0.5],
    ];
    const edges = [[0, 1], [1, 2], [2, 3], [3, 0], [4, 5], [5, 6], [6, 7], [7, 4], [0, 4], [1, 5], [2, 6], [3, 7]];
    this.edgeData = new Float32Array(edges.flatMap(([a, b]) => [...C[a], ...C[b]]));

    // 静态：底面（z=-0.5）1/12 网格
    const grid = [];
    const N = 12;
    for (let k = 0; k <= N; k++) {
      const t = k / N - 0.5;
      grid.push(t, -0.5, -0.5, t, 0.5, -0.5);
      grid.push(-0.5, t, -0.5, 0.5, t, -0.5);
    }
    this.gridData = new Float32Array(grid);

    const gl0 = this.gl;
    this.edgeBuf = gl0.createBuffer();
    gl0.bindBuffer(gl0.ARRAY_BUFFER, this.edgeBuf);
    gl0.bufferData(gl0.ARRAY_BUFFER, this.edgeData, gl0.STATIC_DRAW);
    this.gridBuf = gl0.createBuffer();
    gl0.bindBuffer(gl0.ARRAY_BUFFER, this.gridBuf);
    gl0.bufferData(gl0.ARRAY_BUFFER, this.gridData, gl0.STATIC_DRAW);

    this.overlayLineData = new Float32Array(0);
    this.guidePolyData = new Float32Array(0);
    this.activePolyData = new Float32Array(0);
    this.overlayLineBuf = gl0.createBuffer();
    this.guidePolyBuf = gl0.createBuffer();
    this.activePolyBuf = gl0.createBuffer();

    // 相机
    this.cam = { yaw: -0.72, pitch: 0.38, distance: 2.9 };
    this.showGrid = true;
    this.model = null;
    this.selectedKey = null;
    this.dragPlane = { type: 'axis', axis: 2, fixed: 1 / 3 };
    this.handlers = {};
    this._pointers = new Map();
    this._pinchDist = 0;
    this._drag = null;

    this._makeLabels();
    this._bindEvents();
    this._resize();
    this._ro = new ResizeObserver(() => this._resize());
    this._ro.observe(canvas);
    this._raf = requestAnimationFrame((t) => this._frame(t));
  }

  _makeMeshBuffers() {
    const gl = this.gl;
    this.spherePosBuf = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, this.spherePosBuf);
    gl.bufferData(gl.ARRAY_BUFFER, this.sphere.pos, gl.STATIC_DRAW);
    this.sphereNormBuf = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, this.sphereNormBuf);
    gl.bufferData(gl.ARRAY_BUFFER, this.sphere.norm, gl.STATIC_DRAW);
    this.sphereIdxBuf = gl.createBuffer();
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, this.sphereIdxBuf);
    gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, this.sphere.idx, gl.STATIC_DRAW);

    this.cylPosBuf = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, this.cylPosBuf);
    gl.bufferData(gl.ARRAY_BUFFER, this.cylinder.pos, gl.STATIC_DRAW);
    this.cylIdxBuf = gl.createBuffer();
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, this.cylIdxBuf);
    gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, this.cylinder.idx, gl.STATIC_DRAW);
  }

  _makeLabels() {
    this.labelEls = [];
    const defs = [
      { text: 'a', cls: 'cv-label-a', w: [0.62, -0.5, -0.5] },
      { text: 'b', cls: 'cv-label-b', w: [-0.5, 0.62, -0.5] },
      { text: 'c', cls: 'cv-label-c', w: [-0.5, -0.5, 0.62] },
      { text: '0', cls: 'cv-label-o', w: [-0.6, -0.6, -0.6] },
    ];
    for (const d of defs) {
      const el = document.createElement('div');
      el.className = `cv-label ${d.cls}`;
      el.textContent = d.text;
      this.overlay.appendChild(el);
      this.labelEls.push({ el, w: d.w });
    }
  }

  setModel(model) {
    this.model = model;
    const gl = this.gl;
    // 动态对称引导线
    const lines = [];
    for (const s of model.geometry?.guideSegments || []) {
      lines.push(...s.a, ...s.b);
    }
    this.overlayLineData = new Float32Array(lines);
    gl.bindBuffer(gl.ARRAY_BUFFER, this.overlayLineBuf);
    gl.bufferData(gl.ARRAY_BUFFER, this.overlayLineData, gl.DYNAMIC_DRAW);
    // 动态对称多边形（扇形三角化，顶点已按极角排序），引导/活动分开缓冲与颜色
    this.guidePolyData = new Float32Array(triangulatePolygons(model.geometry?.guidePolygons || []));
    gl.bindBuffer(gl.ARRAY_BUFFER, this.guidePolyBuf);
    gl.bufferData(gl.ARRAY_BUFFER, this.guidePolyData, gl.DYNAMIC_DRAW);
    this.activePolyData = new Float32Array(triangulatePolygons(model.geometry?.activePolygons || []));
    gl.bindBuffer(gl.ARRAY_BUFFER, this.activePolyBuf);
    gl.bufferData(gl.ARRAY_BUFFER, this.activePolyData, gl.DYNAMIC_DRAW);
  }

  setCamera(cam) { Object.assign(this.cam, cam); }
  getCamera() { return { ...this.cam }; }
  setShowGrid(v) { this.showGrid = v; }

  _resize() {
    if (!this.gl) return;
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const w = Math.max(1, Math.round(this.canvas.clientWidth * dpr));
    const h = Math.max(1, Math.round(this.canvas.clientHeight * dpr));
    if (this.canvas.width !== w || this.canvas.height !== h) {
      this.canvas.width = w; this.canvas.height = h;
    }
  }

  _cameraBasis() {
    const { yaw, pitch, distance: d } = this.cam;
    const cp = Math.cos(pitch), sp = Math.sin(pitch);
    const eye = [d * cp * Math.sin(yaw), d * sp, d * cp * Math.cos(yaw)];
    const target = [0, 0, 0];
    const forward = normalize3([target[0] - eye[0], target[1] - eye[1], target[2] - eye[2]]);
    let upHint = [0, 1, 0];
    if (Math.abs(dot3(forward, upHint)) > 0.999) upHint = [0, 0, 1];
    const right = normalize3(cross3(forward, upHint));
    const up = cross3(right, forward);
    const view = lookAt(eye, target, [0, 1, 0]);
    const aspect = this.canvas.width / Math.max(1, this.canvas.height);
    const proj = perspective(FOV, aspect, 0.05, 50);
    const vp = mul4(proj, view);
    return { eye, forward, right, up, vp, aspect };
  }

  _eventRay(e) {
    const rect = this.canvas.getBoundingClientRect();
    const nx = ((e.clientX - rect.left) / rect.width) * 2 - 1;
    const ny = 1 - ((e.clientY - rect.top) / rect.height) * 2;
    const { eye, forward, right, up, aspect } = this._cameraBasis();
    const tan = Math.tan(FOV / 2);
    const dir = normalize3([
      forward[0] + right[0] * nx * tan * aspect + up[0] * ny * tan,
      forward[1] + right[1] * nx * tan * aspect + up[1] * ny * tan,
      forward[2] + right[2] * nx * tan * aspect + up[2] * ny * tan,
    ]);
    return { origin: eye, dir };
  }

  _pickAtom(ray) {
    if (!this.model) return null;
    const hits = [];
    const src = this.model.source;
    if (src) {
      const w = fracToWorld(src.p);
      const t = raySphere(ray.origin, ray.dir, w, 0.11);
      if (t !== null) hits.push({ kind: 'source', t, world: w });
    }
    (this.model.orbit || []).forEach((o, i) => {
      const w = fracToWorld(o.p);
      const t = raySphere(ray.origin, ray.dir, w, 0.085);
      if (t !== null) hits.push({ kind: 'orbit', index: i, t, world: w });
    });
    if (!hits.length) return null;
    hits.sort((a, b) => a.t - b.t);
    return hits[0];
  }

  _rayDragPlane(ray) {
    const dp = this.dragPlane;
    if (dp.type === 'camera') {
      const srcW = fracToWorld(this.model.source.p);
      const n = this._cameraBasis().forward;
      const denom = dot3(ray.dir, n);
      if (Math.abs(denom) < 1e-9) return null;
      const t = dot3([srcW[0] - ray.origin[0], srcW[1] - ray.origin[1], srcW[2] - ray.origin[2]], n) / denom;
      return [ray.origin[0] + ray.dir[0] * t, ray.origin[1] + ray.dir[1] * t, ray.origin[2] + ray.dir[2] * t];
    }
    const axis = dp.axis;
    const planeW = dp.fixed - CELL_HALF;
    const n = [0, 0, 0]; n[axis] = 1;
    const denom = ray.dir[axis];
    if (Math.abs(denom) < 1e-9) return null;
    const t = (planeW - ray.origin[axis]) / denom;
    return [ray.origin[0] + ray.dir[0] * t, ray.origin[1] + ray.dir[1] * t, ray.origin[2] + ray.dir[2] * t];
  }

  _bindEvents() {
    const cv = this.canvas;
    cv.addEventListener('pointerdown', (e) => this._onDown(e));
    cv.addEventListener('pointermove', (e) => this._onMove(e));
    window.addEventListener('pointerup', (e) => this._onUp(e));
    cv.addEventListener('pointercancel', () => this._endDrag());
    cv.addEventListener('wheel', (e) => {
      e.preventDefault();
      this.cam.distance = Math.max(1.25, Math.min(9, this.cam.distance * Math.exp(e.deltaY * 0.0011)));
      this.handlers.onCameraChange?.();
    }, { passive: false });
    cv.addEventListener('contextmenu', (e) => e.preventDefault());
  }

  _onDown(e) {
    if (this.unavailable) return;
    this.canvas.setPointerCapture?.(e.pointerId);
    this._pointers.set(e.pointerId, { x: e.clientX, y: e.clientY });
    if (this._pointers.size === 2) {
      const [a, b] = [...this._pointers.values()];
      this._pinchDist = Math.hypot(a.x - b.x, a.y - b.y);
      this._drag = null;
      return;
    }
    const ray = this._eventRay(e);
    const hit = this._pickAtom(ray);
    if (hit?.kind === 'source') {
      this._drag = { mode: 'source', pointerId: e.pointerId };
      this.canvas.style.cursor = 'grabbing';
      this.handlers.onSourceDrag?.({ phase: 'start' });
    } else if (hit?.kind === 'orbit') {
      this._drag = { mode: 'select', index: hit.index, pointerId: e.pointerId };
      this.handlers.onSelectOrbit?.(hit.index);
    } else {
      this._drag = { mode: 'orbit', x: e.clientX, y: e.clientY, pointerId: e.pointerId, moved: false };
      this.canvas.style.cursor = 'grabbing';
    }
  }

  _onMove(e) {
    if (this.unavailable) return;
    if (this._pointers.has(e.pointerId)) this._pointers.set(e.pointerId, { x: e.clientX, y: e.clientY });
    // 双指缩放
    if (this._pointers.size === 2) {
      const [a, b] = [...this._pointers.values()];
      const d = Math.hypot(a.x - b.x, a.y - b.y);
      if (this._pinchDist > 0) {
        this.cam.distance = Math.max(1.25, Math.min(9, this.cam.distance * (this._pinchDist / d)));
        this.handlers.onCameraChange?.();
      }
      this._pinchDist = d;
      return;
    }
    const drag = this._drag;
    if (!drag) {
      // 悬停光标
      const ray = this._eventRay(e);
      const hit = this._pickAtom(ray);
      this.canvas.style.cursor = hit ? (hit.kind === 'source' ? 'grab' : 'pointer') : 'default';
      return;
    }
    if (drag.mode === 'source') {
      const ray = this._eventRay(e);
      const w = this._rayDragPlane(ray);
      if (w) {
        const f = worldToFrac(w);
        this.handlers.onSourceDrag?.({ phase: 'move', frac: f });
      }
    } else if (drag.mode === 'orbit') {
      const dx = e.clientX - drag.x, dy = e.clientY - drag.y;
      if (Math.abs(dx) + Math.abs(dy) > 2) drag.moved = true;
      drag.x = e.clientX; drag.y = e.clientY;
      this.cam.yaw -= dx * 0.0085;
      this.cam.pitch = Math.max(-1.45, Math.min(1.45, this.cam.pitch + dy * 0.0085));
      this.handlers.onCameraChange?.();
    }
  }

  _onUp(e) {
    this._pointers.delete(e.pointerId);
    if (this._pointers.size < 2) this._pinchDist = 0;
    const drag = this._drag;
    if (!drag) return;
    if (drag.mode === 'source') {
      this.handlers.onSourceDrag?.({ phase: 'end' });
    }
    this._drag = null;
    this.canvas.style.cursor = 'default';
  }

  _endDrag() {
    if (this._drag?.mode === 'source') this.handlers.onSourceDrag?.({ phase: 'end' });
    this._drag = null;
    this._pointers.clear();
  }

  /* ---------------- 渲染 ---------------- */

  _bindSphereAttribs() {
    const gl = this.gl, L = this.litLoc;
    gl.bindBuffer(gl.ARRAY_BUFFER, this.spherePosBuf);
    gl.enableVertexAttribArray(L.aPos);
    gl.vertexAttribPointer(L.aPos, 3, gl.FLOAT, false, 0, 0);
    gl.bindBuffer(gl.ARRAY_BUFFER, this.sphereNormBuf);
    gl.enableVertexAttribArray(L.aNormal);
    gl.vertexAttribPointer(L.aNormal, 3, gl.FLOAT, false, 0, 0);
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, this.sphereIdxBuf);
  }

  _drawSphere(t, r, color, { alpha = 1, emissive = 0 } = {}) {
    const gl = this.gl, L = this.litLoc;
    gl.uniformMatrix4fv(L.uModel, false, modelSphere(t, r));
    gl.uniform3f(L.uColor, color[0], color[1], color[2]);
    gl.uniform1f(L.uAlpha, alpha);
    gl.uniform1f(L.uEmissive, emissive);
    gl.drawElements(gl.TRIANGLES, this.sphere.idx.length, gl.UNSIGNED_SHORT, 0);
  }

  _drawCylinder(p1, p2, radius, color, alpha = 1) {
    const gl = this.gl, L = this.flatLoc;
    gl.useProgram(this.flat);
    gl.uniformMatrix4fv(L.uVP, false, this._vp);
    gl.uniformMatrix4fv(L.uModel, false, modelCylinder(p1, p2, radius));
    gl.uniform4f(L.uColor, color[0], color[1], color[2], alpha);
    gl.bindBuffer(gl.ARRAY_BUFFER, this.cylPosBuf);
    gl.enableVertexAttribArray(L.aPos);
    gl.vertexAttribPointer(L.aPos, 3, gl.FLOAT, false, 0, 0);
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, this.cylIdxBuf);
    gl.drawElements(gl.TRIANGLES, this.cylinder.idx.length, gl.UNSIGNED_SHORT, 0);
  }

  /** 用 flat 程序绘制一组已在缓冲中的线段（LINES）。 */
  _drawLineBuffer(buf, vertexCount, color, alpha) {
    const gl = this.gl, L = this.flatLoc;
    gl.useProgram(this.flat);
    gl.uniformMatrix4fv(L.uVP, false, this._vp);
    gl.uniformMatrix4fv(L.uModel, false, IDENTITY);
    gl.uniform4f(L.uColor, color[0], color[1], color[2], alpha);
    gl.bindBuffer(gl.ARRAY_BUFFER, buf);
    gl.enableVertexAttribArray(L.aPos);
    gl.vertexAttribPointer(L.aPos, 3, gl.FLOAT, false, 0, 0);
    gl.drawArrays(gl.LINES, 0, vertexCount);
  }

  /** 用 flat 程序绘制一组已在缓冲中的三角形。 */
  _drawTriangleBuffer(buf, vertexCount, color, alpha) {
    const gl = this.gl, L = this.flatLoc;
    gl.useProgram(this.flat);
    gl.uniformMatrix4fv(L.uVP, false, this._vp);
    gl.uniformMatrix4fv(L.uModel, false, IDENTITY);
    gl.uniform4f(L.uColor, color[0], color[1], color[2], alpha);
    gl.bindBuffer(gl.ARRAY_BUFFER, buf);
    gl.enableVertexAttribArray(L.aPos);
    gl.vertexAttribPointer(L.aPos, 3, gl.FLOAT, false, 0, 0);
    gl.drawArrays(gl.TRIANGLES, 0, vertexCount);
  }

  _frame(timeMs) {
    this._raf = requestAnimationFrame((t) => this._frame(t));
    if (this.unavailable || !this.gl) return;
    this._resize();
    const gl = this.gl;
    const { eye, vp } = this._cameraBasis();
    this._eye = eye; this._vp = vp;

    gl.viewport(0, 0, this.canvas.width, this.canvas.height);
    gl.clearColor(0, 0, 0, 0);
    gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
    gl.enable(gl.DEPTH_TEST);
    gl.enable(gl.BLEND);
    gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA);
    gl.disable(gl.CULL_FACE);

    // ---- 静态线：晶胞棱 ----
    this._drawLineBuffer(this.edgeBuf, this.edgeData.length / 3, [0.29, 0.33, 0.42], 0.95);

    // ---- 彩色 a/b/c 轴棱（从分数原点角出发的三条边） ----
    const O = [-0.5, -0.5, -0.5];
    this._drawCylinder(O, [0.5, -0.5, -0.5], 0.006, [0.89, 0.19, 0.19], 0.95);
    this._drawCylinder(O, [-0.5, 0.5, -0.5], 0.006, [0.18, 0.62, 0.27], 0.95);
    this._drawCylinder(O, [-0.5, -0.5, 0.5], 0.006, [0.10, 0.45, 0.76], 0.95);

    // ---- 底面网格 ----
    if (this.showGrid) {
      this._drawLineBuffer(this.gridBuf, this.gridData.length / 3, [0.55, 0.60, 0.68], 0.28);
    }

    // ---- 对称元素多边形（半透明，先画引导、再画活动） ----
    gl.depthMask(false);
    if (this.guidePolyData.length) {
      this._drawTriangleBuffer(this.guidePolyBuf, this.guidePolyData.length / 3, [0.42, 0.30, 0.85], 0.09);
    }
    if (this.activePolyData.length) {
      this._drawTriangleBuffer(this.activePolyBuf, this.activePolyData.length / 3, [0.36, 0.24, 0.78], 0.20);
    }
    gl.depthMask(true);

    // ---- 引导对称轴（细线） ----
    if (this.overlayLineData.length) {
      this._drawLineBuffer(this.overlayLineBuf, this.overlayLineData.length / 3, [0.52, 0.36, 0.85], 0.55);
    }

    // ---- 活动对称轴（粗圆柱） ----
    for (const s of this.model?.geometry?.activeSegments || []) {
      this._drawCylinder(s.a, s.b, 0.008, [0.36, 0.22, 0.78], 0.95);
    }

    // ---- 此后全部使用光照球体程序 ----
    gl.useProgram(this.lit);
    gl.uniformMatrix4fv(this.litLoc.uVP, false, vp);
    gl.uniform3f(this.litLoc.uCam, eye[0], eye[1], eye[2]);
    this._bindSphereAttribs();
    for (const p of this.model?.geometry?.activePoints || []) {
      this._drawSphere(p, 0.03, [0.36, 0.22, 0.78], { emissive: 0.25 });
    }

    // ---- 等价原子 ----
    const m = this.model;
    if (m) {
      const orbit = m.orbit || [];
      orbit.forEach((o, i) => {
        const w = fracToWorld(o.p);
        if (o.key === m.selectedKey || i === m.selectedIndex) {
          this._drawSphere(w, 0.058, [0.98, 0.72, 0.10], { emissive: 0.35 });
        } else {
          this._drawSphere(w, 0.046, [0.11, 0.49, 0.84], { emissive: 0.08 });
        }
      });
      // 源原子 + 脉冲光晕
      if (m.source) {
        const sw = fracToWorld(m.source.p);
        const pulse = 1 + 0.1 * Math.sin(timeMs * 0.004);
        gl.enable(gl.BLEND);
        gl.depthMask(false);
        this._drawSphere(sw, 0.105 * pulse, [0.91, 0.34, 0.05], { alpha: 0.16, emissive: 0.4 });
        gl.depthMask(true);
        this._drawSphere(sw, 0.06, [0.91, 0.34, 0.05], { emissive: 0.28 });
      }
    }

    // ---- HTML 轴标签投影 ----
    this._updateLabels(vp);
  }

  _updateLabels(vp) {
    const rect = this.canvas.getBoundingClientRect();
    for (const { el, w } of this.labelEls) {
      const x = vp[0] * w[0] + vp[4] * w[1] + vp[8] * w[2] + vp[12];
      const y = vp[1] * w[0] + vp[5] * w[1] + vp[9] * w[2] + vp[13];
      const z = vp[2] * w[0] + vp[6] * w[1] + vp[10] * w[2] + vp[14];
      const ww = vp[3] * w[0] + vp[7] * w[1] + vp[11] * w[2] + vp[15];
      if (ww <= 0) { el.style.display = 'none'; continue; }
      el.style.display = '';
      const nx = x / ww, ny = y / ww;
      const sx = (nx * 0.5 + 0.5) * rect.width;
      const sy = (-ny * 0.5 + 0.5) * rect.height;
      el.style.transform = `translate(${sx}px, ${sy}px) translate(-50%, -50%)`;
    }
  }

  dispose() {
    cancelAnimationFrame(this._raf);
    this._ro?.disconnect();
  }
}

const IDENTITY = new Float32Array([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]);

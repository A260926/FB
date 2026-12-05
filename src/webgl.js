/**
 * 原生 WebGL 渲染器（无任何第三方库）。
 * 只负责把引擎状态画出来：长方体构件、AABB 边线、退让通道扫掠体、
 * 退出方向箭头、临时支撑示意、地面网格；提供轨道相机与 AABB 射线拾取。
 * 所有判定仍在 engine.js，本文件不做领域规则。
 */
import { axisMotion } from './engine.js';

/* ---------------- 极简 mat4（列主序） ---------------- */

function mat4Identity() {
  return new Float32Array([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]);
}

function mat4Multiply(a, b) {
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

function mat4Perspective(fovy, aspect, near, far) {
  const f = 1 / Math.tan(fovy / 2);
  const nf = 1 / (near - far);
  return new Float32Array([
    f / aspect, 0, 0, 0,
    0, f, 0, 0,
    0, 0, (far + near) * nf, -1,
    0, 0, 2 * far * near * nf, 0,
  ]);
}

function mat4LookAt(eye, center, up) {
  let zx = eye[0] - center[0], zy = eye[1] - center[1], zz = eye[2] - center[2];
  let zl = Math.hypot(zx, zy, zz) || 1;
  zx /= zl; zy /= zl; zz /= zl;
  let xx = up[1] * zz - up[2] * zy;
  let xy = up[2] * zx - up[0] * zz;
  let xz = up[0] * zy - up[1] * zx;
  let xl = Math.hypot(xx, xy, xz) || 1;
  xx /= xl; xy /= xl; xz /= xl;
  const yx = zy * xz - zz * xy;
  const yy = zz * xx - zx * xz;
  const yz = zx * xy - zy * xx;
  return new Float32Array([
    xx, yx, zx, 0,
    xy, yy, zy, 0,
    xz, yz, zz, 0,
    -(xx * eye[0] + xy * eye[1] + xz * eye[2]),
    -(yx * eye[0] + yy * eye[1] + yz * eye[2]),
    -(zx * eye[0] + zy * eye[1] + zz * eye[2]),
    1,
  ]);
}

function mat4Translate(x, y, z) {
  const m = mat4Identity();
  m[12] = x; m[13] = y; m[14] = z;
  return m;
}

function mat4Scale(x, y, z) {
  const m = mat4Identity();
  m[0] = x; m[5] = y; m[10] = z;
  return m;
}

function mat4RotX(a) {
  const c = Math.cos(a), s = Math.sin(a);
  return new Float32Array([1, 0, 0, 0, 0, c, s, 0, 0, -s, c, 0, 0, 0, 0, 1]);
}

function mat4RotZ(a) {
  const c = Math.cos(a), s = Math.sin(a);
  return new Float32Array([c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]);
}

/** 把 +Y 轴旋转到单位方向 d（仅支持六个轴向）。 */
function orientYToDir(d) {
  if (d[1] > 0.9) return mat4Identity();
  if (d[1] < -0.9) return mat4RotZ(Math.PI);
  if (d[0] > 0.9) return mat4RotZ(-Math.PI / 2);
  if (d[0] < -0.9) return mat4RotZ(Math.PI / 2);
  if (d[2] > 0.9) return mat4RotX(Math.PI / 2);
  if (d[2] < -0.9) return mat4RotX(-Math.PI / 2);
  return mat4Identity();
}

/* ---------------- 着色器 ---------------- */

const LIT_VS = `
attribute vec3 aPosition;
attribute vec3 aNormal;
uniform mat4 uVP;
uniform mat4 uModel;
varying vec3 vNormal;
void main() {
  vec4 world = uModel * vec4(aPosition, 1.0);
  vNormal = normalize(mat3(uModel) * aNormal);
  gl_Position = uVP * world;
}`;

const LIT_FS = `
precision mediump float;
uniform vec3 uColor;
uniform vec3 uLightDir;
uniform float uAlpha;
uniform float uEmissive;
varying vec3 vNormal;
void main() {
  vec3 n = normalize(vNormal);
  float diff = max(dot(n, normalize(uLightDir)), 0.0);
  float sky = 0.50 + 0.22 * max(n.y, 0.0);
  vec3 lit = uColor * (sky + 0.55 * diff);
  vec3 col = mix(lit, uColor, clamp(uEmissive, 0.0, 1.0));
  gl_FragColor = vec4(col, uAlpha);
}`;

const FLAT_VS = `
attribute vec3 aPosition;
uniform mat4 uVP;
uniform mat4 uModel;
void main() { gl_Position = uVP * uModel * vec4(aPosition, 1.0); }`;

const FLAT_FS = `
precision mediump float;
uniform vec4 uColor;
void main() { gl_FragColor = uColor; }`;

function compileShader(gl, type, src) {
  const sh = gl.createShader(type);
  gl.shaderSource(sh, src);
  gl.compileShader(sh);
  if (!gl.getShaderParameter(sh, gl.COMPILE_STATUS)) {
    throw new Error('Shader 编译失败：' + gl.getShaderInfoLog(sh));
  }
  return sh;
}

function createProgram(gl, vsSrc, fsSrc) {
  const p = gl.createProgram();
  gl.attachShader(p, compileShader(gl, gl.VERTEX_SHADER, vsSrc));
  gl.attachShader(p, compileShader(gl, gl.FRAGMENT_SHADER, fsSrc));
  gl.linkProgram(p);
  if (!gl.getProgramParameter(p, gl.LINK_STATUS)) {
    throw new Error('Program 链接失败：' + gl.getProgramInfoLog(p));
  }
  return p;
}

/* ---------------- 几何构建 ---------------- */

function buildUnitBox() {
  const faces = [
    { n: [0, 0, 1], v: [[-0.5, -0.5, 0.5], [0.5, -0.5, 0.5], [0.5, 0.5, 0.5], [-0.5, 0.5, 0.5]] },
    { n: [0, 0, -1], v: [[0.5, -0.5, -0.5], [-0.5, -0.5, -0.5], [-0.5, 0.5, -0.5], [0.5, 0.5, -0.5]] },
    { n: [1, 0, 0], v: [[0.5, -0.5, 0.5], [0.5, -0.5, -0.5], [0.5, 0.5, -0.5], [0.5, 0.5, 0.5]] },
    { n: [-1, 0, 0], v: [[-0.5, -0.5, -0.5], [-0.5, -0.5, 0.5], [-0.5, 0.5, 0.5], [-0.5, 0.5, -0.5]] },
    { n: [0, 1, 0], v: [[-0.5, 0.5, 0.5], [0.5, 0.5, 0.5], [0.5, 0.5, -0.5], [-0.5, 0.5, -0.5]] },
    { n: [0, -1, 0], v: [[-0.5, -0.5, -0.5], [0.5, -0.5, -0.5], [0.5, -0.5, 0.5], [-0.5, -0.5, 0.5]] },
  ];
  const positions = [];
  const normals = [];
  const indices = [];
  faces.forEach((f, fi) => {
    const base = fi * 4;
    for (const p of f.v) { positions.push(p[0], p[1], p[2]); normals.push(f.n[0], f.n[1], f.n[2]); }
    indices.push(base, base + 1, base + 2, base, base + 2, base + 3);
  });
  return { positions: new Float32Array(positions), normals: new Float32Array(normals), indices: new Uint16Array(indices) };
}

function buildUnitEdges() {
  const c = [-0.5, 0.5];
  const corners = [];
  for (const x of c) for (const y of c) for (const z of c) corners.push([x, y, z]);
  const positions = [];
  for (let i = 0; i < corners.length; i++) {
    for (let j = i + 1; j < corners.length; j++) {
      const a = corners[i], b = corners[j];
      const diff = (a[0] !== b[0]) + (a[1] !== b[1]) + (a[2] !== b[2]);
      if (diff === 1) positions.push(...a, ...b);
    }
  }
  return { positions: new Float32Array(positions) };
}

/** 沿 +Y、总长 length 的箭头（轴杆 + 圆锥头），返回带面法线的非索引几何。 */
function buildArrow(length) {
  const positions = [];
  const normals = [];
  const pushTri = (a, b, c, n) => {
    positions.push(...a, ...b, ...c);
    for (let i = 0; i < 3; i++) normals.push(n[0], n[1], n[2]);
  };
  const shaftR = 0.05;
  const headLen = Math.min(0.4, Math.max(0.22, length * 0.28));
  const headR = 0.17;
  const shaftTop = length - headLen;
  // 轴杆（用两个四边形的三角，法线取轴向面）
  const h = shaftTop / 2;
  const sx = shaftR, sz = shaftR;
  const shaftFaces = [
    { n: [0, 0, 1], q: [[-sx, 0, sz], [sx, 0, sz], [sx, shaftTop, sz], [-sx, shaftTop, sz]] },
    { n: [0, 0, -1], q: [[sx, 0, -sz], [-sx, 0, -sz], [-sx, shaftTop, -sz], [sx, shaftTop, -sz]] },
    { n: [1, 0, 0], q: [[sx, 0, sz], [sx, 0, -sz], [sx, shaftTop, -sz], [sx, shaftTop, sz]] },
    { n: [-1, 0, 0], q: [[-sx, 0, -sz], [-sx, 0, sz], [-sx, shaftTop, sz], [-sx, shaftTop, -sz]] },
  ];
  for (const f of shaftFaces) {
    const [a, b, c, d] = f.q;
    pushTri(a, b, c, f.n);
    pushTri(a, c, d, f.n);
  }
  // 圆锥头（16 段，平面法线）
  const seg = 16;
  const baseY = shaftTop;
  const tip = [0, length, 0];
  for (let i = 0; i < seg; i++) {
    const a0 = (i / seg) * Math.PI * 2;
    const a1 = ((i + 1) / seg) * Math.PI * 2;
    const p0 = [headR * Math.cos(a0), baseY, headR * Math.sin(a0)];
    const p1 = [headR * Math.cos(a1), baseY, headR * Math.sin(a1)];
    const e1 = [p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]];
    const e2 = [tip[0] - p0[0], tip[1] - p0[1], tip[2] - p0[2]];
    let nx = e1[1] * e2[2] - e1[2] * e2[1];
    let ny = e1[2] * e2[0] - e1[0] * e2[2];
    let nz = e1[0] * e2[1] - e1[1] * e2[0];
    const nl = Math.hypot(nx, ny, nz) || 1;
    pushTri(p0, p1, tip, [nx / nl, ny / nl, nz / nl]);
  }
  return { positions: new Float32Array(positions), normals: new Float32Array(normals), count: positions.length / 3 };
}

function buildGrid(minX, maxX, minZ, maxZ) {
  const positions = [];
  const y = 0.015; // 略高于地面板，避免深度冲突
  const x0 = Math.floor(minX) - 1, x1 = Math.ceil(maxX) + 1;
  const z0 = Math.floor(minZ) - 1, z1 = Math.ceil(maxZ) + 1;
  for (let x = x0; x <= x1; x++) positions.push(x, y, z0 - 1, x, y, z1 + 1);
  for (let z = z0; z <= z1; z++) positions.push(x0 - 1, y, z, x1 + 1, y, z);
  return new Float32Array(positions);
}

/* ---------------- 查看器 ---------------- */

const COLORS = {
  background: [0.933, 0.945, 0.965],
  ground: [0.87, 0.89, 0.93],
  grid: [0.72, 0.75, 0.82, 0.55],
  edge: [0.16, 0.11, 0.07, 0.55],
  selected: [1.0, 0.62, 0.05, 1],
  blocker: [0.86, 0.16, 0.12, 1],
  cycle: [0.55, 0.27, 0.86, 1],
  temp: [0.20, 0.45, 0.90, 1],
  clear: [0.10, 0.62, 0.28, 1],
  blocked: [0.86, 0.16, 0.12, 1],
  prop: [0.30, 0.48, 0.78],
};

export class WebGLViewer {
  constructor(canvas, handlers = {}) {
    this.canvas = canvas;
    this.handlers = handlers;
    const gl = canvas.getContext('webgl', { antialias: true, alpha: false })
      || canvas.getContext('experimental-webgl');
    if (!gl) throw new Error('当前浏览器不支持 WebGL，无法显示 3D 讲解场景');
    this.gl = gl;

    this.lit = { program: createProgram(gl, LIT_VS, LIT_FS) };
    this.lit.u = {
      uVP: gl.getUniformLocation(this.lit.program, 'uVP'),
      uModel: gl.getUniformLocation(this.lit.program, 'uModel'),
      uColor: gl.getUniformLocation(this.lit.program, 'uColor'),
      uLightDir: gl.getUniformLocation(this.lit.program, 'uLightDir'),
      uAlpha: gl.getUniformLocation(this.lit.program, 'uAlpha'),
      uEmissive: gl.getUniformLocation(this.lit.program, 'uEmissive'),
      aPosition: gl.getAttribLocation(this.lit.program, 'aPosition'),
      aNormal: gl.getAttribLocation(this.lit.program, 'aNormal'),
    };
    this.flat = { program: createProgram(gl, FLAT_VS, FLAT_FS) };
    this.flat.u = {
      uVP: gl.getUniformLocation(this.flat.program, 'uVP'),
      uModel: gl.getUniformLocation(this.flat.program, 'uModel'),
      uColor: gl.getUniformLocation(this.flat.program, 'uColor'),
      aPosition: gl.getAttribLocation(this.flat.program, 'aPosition'),
    };

    const box = buildUnitBox();
    this.boxBuf = this._makeIndexed(box.positions, box.normals, box.indices);
    const edges = buildUnitEdges();
    this.edgeBuf = this._makeLines(edges.positions);

    this.gridBuf = null;
    this.groundBuf = null;
    this.arrowBuf = null;
    this.arrowKey = '';

    this.model = { dataset: null, state: null, selectionId: null, corridor: null, highlight: {} };
    this.visualOffset = new Map();
    this.cam = { theta: 0.85, phi: 1.12, radius: 11.5, target: [0.6, 2.1, 0.2] };
    this.fov = (42 * Math.PI) / 180;
    this.vp = mat4Identity();
    this.eye = [0, 0, 10];

    this.pointers = new Map();
    this.drag = null;
    this._bindPointer();
    this._resize = this.resize.bind(this);
    window.addEventListener('resize', this._resize);
    if ('ResizeObserver' in window) new ResizeObserver(this._resize).observe(canvas.parentElement || canvas);
    this.resize();

    this._last = performance.now();
    this._loop = this._loop.bind(this);
    requestAnimationFrame(this._loop);
  }

  _makeIndexed(positions, normals, indices) {
    const gl = this.gl;
    const p = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, p); gl.bufferData(gl.ARRAY_BUFFER, positions, gl.STATIC_DRAW);
    const n = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, n); gl.bufferData(gl.ARRAY_BUFFER, normals, gl.STATIC_DRAW);
    const i = gl.createBuffer();
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, i); gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, indices, gl.STATIC_DRAW);
    return { p, n, i, count: indices.length };
  }

  _makeLines(positions) {
    const gl = this.gl;
    const p = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, p); gl.bufferData(gl.ARRAY_BUFFER, positions, gl.STATIC_DRAW);
    return { p, count: positions.length / 3 };
  }

  /** 应用层每帧前同步视图模型。 */
  update(model) {
    const prevDs = this.model.dataset;
    this.model = { ...this.model, ...model, highlight: model.highlight || this.model.highlight };
    if (model.dataset && model.dataset !== prevDs) this.frameScene(model.dataset);
  }

  frameScene(ds) {
    let min = [Infinity, Infinity, Infinity];
    let max = [-Infinity, -Infinity, -Infinity];
    for (const p of ds.parts) {
      if (!p.box) continue;
      for (let a = 0; a < 3; a++) {
        min[a] = Math.min(min[a], p.box.min[a]);
        max[a] = Math.max(max[a], p.box.max[a]);
      }
    }
    if (!Number.isFinite(min[0])) { min = [-2, 0, -2]; max = [2, 4, 2]; }
    const center = [(min[0] + max[0]) / 2, (min[1] + max[1]) / 2, (min[2] + max[2]) / 2];
    const extent = Math.max(max[0] - min[0], max[1] - min[1], max[2] - min[2]);
    this.cam.target = center;
    this.cam.radius = Math.max(7, extent * 1.35 + 2.5);
    this.cam.theta = 0.85;
    this.cam.phi = 1.12;

    const gl = this.gl;
    if (this.gridBuf) gl.deleteBuffer(this.gridBuf.p);
    this.gridBuf = this._makeLines(buildGrid(min[0], max[0], min[2], max[2]));

    // 地面大板
    const gx = Math.max(6, (max[0] - min[0]) * 0.9 + 3);
    const gz = Math.max(6, (max[2] - min[2]) * 0.9 + 3);
    const gy = 0;
    const groundPos = new Float32Array([
      center[0] - gx, gy, center[2] - gz, center[0] + gx, gy, center[2] - gz, center[0] + gx, gy, center[2] + gz,
      center[0] - gx, gy, center[2] - gz, center[0] + gx, gy, center[2] + gz, center[0] - gx, gy, center[2] + gz,
    ]);
    const gp = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, gp); gl.bufferData(gl.ARRAY_BUFFER, groundPos, gl.STATIC_DRAW);
    this.groundBuf = { p: gp, count: 6 };
  }

  resize() {
    const canvas = this.canvas;
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const w = Math.max(1, canvas.clientWidth);
    const h = Math.max(1, canvas.clientHeight);
    const bw = Math.round(w * dpr), bh = Math.round(h * dpr);
    if (canvas.width !== bw || canvas.height !== bh) {
      canvas.width = bw; canvas.height = bh;
    }
    this._dpr = dpr;
  }

  /* ---------------- 相机与拾取 ---------------- */

  _cameraMatrices() {
    const { theta, phi, radius, target } = this.cam;
    const sp = Math.sin(phi), cp = Math.cos(phi);
    const eye = [
      target[0] + radius * sp * Math.sin(theta),
      target[1] + radius * cp,
      target[2] + radius * sp * Math.cos(theta),
    ];
    this.eye = eye;
    const view = mat4LookAt(eye, target, [0, 1, 0]);
    const aspect = this.canvas.clientWidth / Math.max(1, this.canvas.clientHeight);
    const proj = mat4Perspective(this.fov, aspect, 0.1, 200);
    this.vp = mat4Multiply(proj, view);
    return { view, proj };
  }

  project(x, y, z) {
    const m = this.vp;
    const cw = m[3] * x + m[7] * y + m[11] * z + m[15];
    if (cw <= 0.001) return { visible: false, x: 0, y: 0 };
    const cx = m[0] * x + m[4] * y + m[8] * z + m[12];
    const cy = m[1] * x + m[5] * y + m[9] * z + m[13];
    const nx = cx / cw, ny = cy / cw;
    return {
      visible: Math.abs(nx) <= 1.15 && Math.abs(ny) <= 1.15,
      x: (nx * 0.5 + 0.5) * this.canvas.clientWidth,
      y: (-ny * 0.5 + 0.5) * this.canvas.clientHeight,
    };
  }

  /** 屏幕坐标 → 射线与当前渲染 AABB 求交，返回最近构件 id。 */
  pick(clientX, clientY) {
    const rect = this.canvas.getBoundingClientRect();
    const ndcX = ((clientX - rect.left) / rect.width) * 2 - 1;
    const ndcY = -(((clientY - rect.top) / rect.height) * 2 - 1);
    const { target } = this.cam;
    const eye = this.eye;
    let fx = target[0] - eye[0], fy = target[1] - eye[1], fz = target[2] - eye[2];
    const fl = Math.hypot(fx, fy, fz) || 1; fx /= fl; fy /= fl; fz /= fl;
    // right = cross(forward, up(0,1,0)) = (-f.z, 0, f.x)
    let rx = -fz, ry = 0, rz = fx;
    const rl = Math.hypot(rx, ry, rz) || 1; rx /= rl; ry /= rl; rz /= rl;
    // upCam = right × forward
    const ux = ry * fz - rz * fy, uy = rz * fx - rx * fz, uz = rx * fy - ry * fx;
    const tanF = Math.tan(this.fov / 2);
    const aspect = rect.width / Math.max(1, rect.height);
    let dx = fx + rx * ndcX * tanF * aspect + ux * ndcY * tanF;
    let dy = fy + ry * ndcX * tanF * aspect + uy * ndcY * tanF;
    let dz = fz + rz * ndcX * tanF * aspect + uz * ndcY * tanF;
    const dl = Math.hypot(dx, dy, dz) || 1; dx /= dl; dy /= dl; dz /= dl;

    const { dataset, state } = this.model;
    if (!dataset || !state) return null;
    let best = null;
    let bestT = Infinity;
    for (const p of dataset.parts) {
      if (!p.box) continue;
      const off = this._currentOffset(p);
      const mot = axisMotion(p.exitDir);
      const cx = (p.box.min[0] + p.box.max[0]) / 2 + (mot ? mot.s * (mot.k === 0 ? off : 0) : 0);
      const cy = (p.box.min[1] + p.box.max[1]) / 2 + (mot ? mot.s * (mot.k === 1 ? off : 0) : 0);
      const cz = (p.box.min[2] + p.box.max[2]) / 2 + (mot ? mot.s * (mot.k === 2 ? off : 0) : 0);
      const hx = (p.box.max[0] - p.box.min[0]) / 2;
      const hy = (p.box.max[1] - p.box.min[1]) / 2;
      const hz = (p.box.max[2] - p.box.min[2]) / 2;
      const t = rayAabb(eye, [dx, dy, dz], [cx - hx, cy - hy, cz - hz], [cx + hx, cy + hy, cz + hz]);
      if (t !== null && t < bestT) { bestT = t; best = p.id; }
    }
    return best;
  }

  _currentOffset(p) {
    const target = this.model.state?.installed[p.id] ? 0 : this._parkDistance(p);
    const cur = this.visualOffset.get(p.id) ?? target;
    return cur;
  }

  /** 供 HTML 标签定位：返回构件当前渲染姿态的顶面中心世界坐标。 */
  getPartAnchor(id) {
    const p = this.model.dataset?.partById[id];
    if (!p?.box) return null;
    const off = this.visualOffset.get(id) ?? 0;
    const mot = axisMotion(p.exitDir);
    const cx = (p.box.min[0] + p.box.max[0]) / 2 + (mot && mot.k === 0 ? mot.s * off : 0);
    const cy = (p.box.min[1] + p.box.max[1]) / 2 + (mot && mot.k === 1 ? mot.s * off : 0);
    const cz = (p.box.min[2] + p.box.max[2]) / 2 + (mot && mot.k === 2 ? mot.s * off : 0);
    const topY = p.box.max[1] + (mot && mot.k === 1 ? mot.s * off : 0);
    return [cx, Math.max(cy, topY) + 0.18, cz];
  }

  _parkDistance(p) {
    return (p.retreat > 0 ? p.retreat : 1) + 0.9;
  }

  /* ---------------- 指针交互 ---------------- */

  _bindPointer() {
    const c = this.canvas;
    c.addEventListener('contextmenu', (e) => e.preventDefault());
    c.addEventListener('pointerdown', (e) => {
      c.setPointerCapture(e.pointerId);
      this.pointers.set(e.pointerId, { x: e.clientX, y: e.clientY });
      if (this.pointers.size === 1) {
        this.drag = { x: e.clientX, y: e.clientY, moved: 0, button: e.button, pan: e.button === 2 || e.shiftKey };
      } else if (this.pointers.size === 2) {
        const pts = [...this.pointers.values()];
        this.drag = { pinch: Math.hypot(pts[0].x - pts[1].x, pts[0].y - pts[1].y), midX: (pts[0].x + pts[1].x) / 2, midY: (pts[0].y + pts[1].y) / 2, moved: 99 };
      }
    });
    c.addEventListener('pointermove', (e) => {
      if (!this.pointers.has(e.pointerId)) return;
      const prev = this.pointers.get(e.pointerId);
      this.pointers.set(e.pointerId, { x: e.clientX, y: e.clientY });
      const d = this.drag;
      if (!d) return;
      if (d.pinch !== undefined && this.pointers.size === 2) {
        const pts = [...this.pointers.values()];
        const dist = Math.hypot(pts[0].x - pts[1].x, pts[0].y - pts[1].y);
        if (d.pinch > 0) this.cam.radius = clamp(this.cam.radius * (d.pinch / dist), 3, 45);
        d.pinch = dist;
        const mx = (pts[0].x + pts[1].x) / 2, my = (pts[0].y + pts[1].y) / 2;
        this._pan(mx - d.midX, my - d.midY);
        d.midX = mx; d.midY = my;
        return;
      }
      const dx = e.clientX - prev.x;
      const dy = e.clientY - prev.y;
      d.moved += Math.abs(dx) + Math.abs(dy);
      if (d.pan) this._pan(dx, dy);
      else {
        this.cam.theta -= dx * 0.008;
        this.cam.phi = clamp(this.cam.phi - dy * 0.008, 0.18, Math.PI - 0.18);
      }
    });
    const end = (e) => {
      const wasDrag = this.drag;
      this.pointers.delete(e.pointerId);
      if (this.pointers.size === 0) {
        if (wasDrag && wasDrag.moved < 6 && e.button === 0 && this.handlers.onSelect) {
          const id = this.pick(e.clientX, e.clientY);
          this.handlers.onSelect(id);
        }
        this.drag = null;
      } else if (this.pointers.size === 1) {
        const [p] = [...this.pointers.values()];
        this.drag = { x: p.x, y: p.y, moved: 99, button: 0, pan: false };
      }
    };
    c.addEventListener('pointerup', end);
    c.addEventListener('pointercancel', end);
    c.addEventListener('wheel', (e) => {
      e.preventDefault();
      this.cam.radius = clamp(this.cam.radius * Math.exp(e.deltaY * 0.0011), 3, 45);
    }, { passive: false });
  }

  _pan(dx, dy) {
    const scale = this.cam.radius * 0.0016;
    // 沿相机右向量与上向量平移目标
    const theta = this.cam.theta;
    const rx = Math.cos(theta), rz = -Math.sin(theta); // right ≈ (cosθ,0,-sinθ)（与 lookAt 约定一致）
    this.cam.target[0] -= rx * dx * scale;
    this.cam.target[2] -= rz * dx * scale;
    this.cam.target[1] += dy * scale;
  }

  /* ---------------- 绘制辅助 ---------------- */

  _drawLit(geo, model, color, alpha = 1, emissive = 0) {
    const gl = this.gl, u = this.lit.u;
    gl.useProgram(this.lit.program);
    gl.uniformMatrix4fv(u.uVP, false, this.vp);
    gl.uniformMatrix4fv(u.uModel, false, model);
    gl.uniform3fv(u.uColor, color);
    gl.uniform3f(u.uLightDir, 0.45, 0.85, 0.35);
    gl.uniform1f(u.uAlpha, alpha);
    gl.uniform1f(u.uEmissive, emissive);
    gl.bindBuffer(gl.ARRAY_BUFFER, geo.p);
    gl.enableVertexAttribArray(u.aPosition);
    gl.vertexAttribPointer(u.aPosition, 3, gl.FLOAT, false, 0, 0);
    gl.bindBuffer(gl.ARRAY_BUFFER, geo.n);
    gl.enableVertexAttribArray(u.aNormal);
    gl.vertexAttribPointer(u.aNormal, 3, gl.FLOAT, false, 0, 0);
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, geo.i);
    gl.drawElements(gl.TRIANGLES, geo.count, gl.UNSIGNED_SHORT, 0);
  }

  _drawFlatLines(buf, model, color4, mode = null) {
    const gl = this.gl, u = this.flat.u;
    gl.useProgram(this.flat.program);
    gl.uniformMatrix4fv(u.uVP, false, this.vp);
    gl.uniformMatrix4fv(u.uModel, false, model);
    gl.uniform4fv(u.uColor, color4);
    gl.bindBuffer(gl.ARRAY_BUFFER, buf.p);
    gl.enableVertexAttribArray(u.aPosition);
    gl.vertexAttribPointer(u.aPosition, 3, gl.FLOAT, false, 0, 0);
    gl.drawArrays(mode || gl.LINES, 0, buf.count);
  }

  _drawFlatTriangles(buf, model, color4) {
    const gl = this.gl, u = this.flat.u;
    gl.useProgram(this.flat.program);
    gl.uniformMatrix4fv(u.uVP, false, this.vp);
    gl.uniformMatrix4fv(u.uModel, false, model);
    gl.uniform4fv(u.uColor, color4);
    gl.bindBuffer(gl.ARRAY_BUFFER, buf.p);
    gl.enableVertexAttribArray(u.aPosition);
    gl.vertexAttribPointer(u.aPosition, 3, gl.FLOAT, false, 0, 0);
    gl.drawArrays(gl.TRIANGLES, 0, buf.count);
  }

  /** 非索引的 lit 几何（箭头，顶点自带面法线）。 */
  _drawLitArrays(geo, model, color, alpha = 1, emissive = 0) {
    const gl = this.gl, u = this.lit.u;
    gl.useProgram(this.lit.program);
    gl.uniformMatrix4fv(u.uVP, false, this.vp);
    gl.uniformMatrix4fv(u.uModel, false, model);
    gl.uniform3fv(u.uColor, color);
    gl.uniform3f(u.uLightDir, 0.45, 0.85, 0.35);
    gl.uniform1f(u.uAlpha, alpha);
    gl.uniform1f(u.uEmissive, emissive);
    gl.bindBuffer(gl.ARRAY_BUFFER, geo.p);
    gl.enableVertexAttribArray(u.aPosition);
    gl.vertexAttribPointer(u.aPosition, 3, gl.FLOAT, false, 0, 0);
    gl.bindBuffer(gl.ARRAY_BUFFER, geo.n);
    gl.enableVertexAttribArray(u.aNormal);
    gl.vertexAttribPointer(u.aNormal, 3, gl.FLOAT, false, 0, 0);
    gl.drawArrays(gl.TRIANGLES, 0, geo.count);
  }

  _boxModel(p, offset) {
    const b = p.box;
    const mot = axisMotion(p.exitDir);
    const cx = (b.min[0] + b.max[0]) / 2 + (mot && mot.k === 0 ? mot.s * offset : 0);
    const cy = (b.min[1] + b.max[1]) / 2 + (mot && mot.k === 1 ? mot.s * offset : 0);
    const cz = (b.min[2] + b.max[2]) / 2 + (mot && mot.k === 2 ? mot.s * offset : 0);
    const sx = b.max[0] - b.min[0];
    const sy = b.max[1] - b.min[1];
    const sz = b.max[2] - b.min[2];
    return mat4Multiply(mat4Translate(cx, cy, cz), mat4Scale(sx, sy, sz));
  }

  /* ---------------- 主循环 ---------------- */

  _loop(now) {
    requestAnimationFrame(this._loop);
    const gl = this.gl;
    const dt = Math.min(0.05, (now - this._last) / 1000);
    this._last = now;
    this.resize();
    this._cameraMatrices();

    const { dataset: ds, state, selectionId, corridor, highlight = {} } = this.model;
    const time = now / 1000;

    gl.viewport(0, 0, this.canvas.width, this.canvas.height);
    gl.clearColor(...COLORS.background, 1);
    gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
    gl.enable(gl.DEPTH_TEST);
    gl.depthFunc(gl.LEQUAL);
    gl.disable(gl.CULL_FACE);
    gl.disable(gl.BLEND);
    gl.depthMask(true);

    // 地面与网格
    if (this.groundBuf) this._drawFlatTriangles(this.groundBuf, mat4Identity(), [...COLORS.ground, 1]);
    if (this.gridBuf) this._drawFlatLines(this.gridBuf, mat4Identity(), COLORS.grid);

    if (ds && state) {
      // 视觉偏移缓动（拆下件沿退出方向滑到停放位）
      for (const p of ds.parts) {
        const target = state.installed[p.id] ? 0 : this._parkDistance(p);
        const cur = this.visualOffset.get(p.id) ?? target;
        const next = cur + (target - cur) * Math.min(1, dt * 7);
        this.visualOffset.set(p.id, Math.abs(next - target) < 0.001 ? target : next);
      }

      const blockerIds = new Set(highlight.blockerIds || []);
      const cycleIds = new Set(highlight.cycleIds || []);
      const tempIds = new Set(highlight.tempIds || []);
      const unsupportedIds = new Set(highlight.unsupportedIds || []);
      const pulse = 0.55 + 0.45 * Math.sin(time * 5);

      // 临时支撑示意（先画，位于构件旁）
      for (const targetId of Object.keys(state.tempSupports)) {
        const tp = ds.partById[targetId];
        if (tp?.box) this._drawProp(tp, state, ds);
      }

      // 构件实体
      for (const p of ds.parts) {
        if (!p.box) continue;
        const off = this.visualOffset.get(p.id) ?? 0;
        const model = this._boxModel(p, off);
        const baseColor = p.color || [0.72, 0.55, 0.36];
        const isSel = p.id === selectionId;
        let emissive = 0;
        if (isSel) emissive = 0.22;
        else if (blockerIds.has(p.id)) emissive = 0.10 + 0.18 * pulse;
        else if (unsupportedIds.has(p.id)) emissive = 0.12 + 0.1 * pulse;
        this._drawLit(this.boxBuf, model, baseColor, 1, emissive);

        // 边线颜色优先级：选中 > 遮挡 > 环 > 临时撑 > 悬空 > 默认
        let edge = COLORS.edge;
        if (unsupportedIds.has(p.id)) edge = [0.86, 0.16, 0.12, 0.55 + 0.4 * pulse];
        if (tempIds.has(p.id)) edge = COLORS.temp;
        if (cycleIds.has(p.id)) edge = COLORS.cycle;
        if (blockerIds.has(p.id)) edge = [COLORS.blocker[0], COLORS.blocker[1], COLORS.blocker[2], 0.65 + 0.35 * pulse];
        if (isSel) edge = COLORS.selected;
        this._drawFlatLines(this.edgeBuf, model, edge);
        if (isSel) {
          // 选中件再描一圈略放大的亮边，强化轮廓
          const b = p.box;
          const grow = 1.025;
          const m2 = mat4Multiply(
            mat4Translate(
              (b.min[0] + b.max[0]) / 2 + (axisMotion(p.exitDir)?.k === 0 ? axisMotion(p.exitDir).s * off : 0),
              (b.min[1] + b.max[1]) / 2 + (axisMotion(p.exitDir)?.k === 1 ? axisMotion(p.exitDir).s * off : 0),
              (b.min[2] + b.max[2]) / 2 + (axisMotion(p.exitDir)?.k === 2 ? axisMotion(p.exitDir).s * off : 0),
            ),
            mat4Scale((b.max[0] - b.min[0]) * grow, (b.max[1] - b.min[1]) * grow, (b.max[2] - b.min[2]) * grow),
          );
          this._drawFlatLines(this.edgeBuf, m2, [1.0, 0.85, 0.35, 0.9]);
        }
      }

      // 选中构件的退让通道扫掠体（半透明）
      if (corridor?.sweptBox && selectionId) {
        const sp = ds.partById[selectionId];
        if (sp?.box) {
          const sb = corridor.sweptBox;
          const c = [(sb.min[0] + sb.max[0]) / 2, (sb.min[1] + sb.max[1]) / 2, (sb.min[2] + sb.max[2]) / 2];
          const sz = [sb.max[0] - sb.min[0], sb.max[1] - sb.min[1], sb.max[2] - sb.min[2]];
          const model = mat4Multiply(mat4Translate(...c), mat4Scale(...sz));
          const col = corridor.ok ? COLORS.clear : COLORS.blocked;
          gl.enable(gl.BLEND);
          gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA);
          gl.depthMask(false);
          this._drawLit(this.boxBuf, model, [col[0], col[1], col[2]], 0.10, 0.35);
          gl.depthMask(true);
          this._drawFlatLines(this.edgeBuf, model, [col[0], col[1], col[2], 0.9]);
          gl.disable(gl.BLEND);
        }
      }

      // 退出方向箭头（长度与所需退让一致，颜色随通道结论）
      if (selectionId && corridor?.hasGeometry) {
        const p = ds.partById[selectionId];
        if (p?.box) this._drawDirectionArrow(p, corridor);
      }
    }

    if (this.handlers.onFrame) this.handlers.onFrame(this);
  }

  _drawDirectionArrow(p, corridor) {
    const gl = this.gl;
    const mot = axisMotion(p.exitDir);
    if (!mot) return;
    const b = p.box;
    const center = [(b.min[0] + b.max[0]) / 2, (b.min[1] + b.max[1]) / 2, (b.min[2] + b.max[2]) / 2];
    const size = [b.max[0] - b.min[0], b.max[1] - b.min[1], b.max[2] - b.min[2]];
    // 箭头从退出面外侧出发
    const anchor = [...center];
    anchor[mot.k] += mot.s * (size[mot.k] / 2 + 0.06);
    const length = Math.max(0.7, Math.min(4.2, p.retreat || 1));
    const key = length.toFixed(2);
    if (this.arrowKey !== key) {
      if (this.arrowBuf) { gl.deleteBuffer(this.arrowBuf.p); gl.deleteBuffer(this.arrowBuf.n); }
      const geo = buildArrow(length);
      const pb = gl.createBuffer();
      gl.bindBuffer(gl.ARRAY_BUFFER, pb); gl.bufferData(gl.ARRAY_BUFFER, geo.positions, gl.STATIC_DRAW);
      const nb = gl.createBuffer();
      gl.bindBuffer(gl.ARRAY_BUFFER, nb); gl.bufferData(gl.ARRAY_BUFFER, geo.normals, gl.STATIC_DRAW);
      this.arrowBuf = { p: pb, n: nb, count: geo.count };
      this.arrowKey = key;
    }
    const orient = orientYToDir(p.exitDir);
    const model = mat4Multiply(mat4Translate(anchor[0], anchor[1], anchor[2]), orient);
    const col = corridor.ok ? COLORS.clear : COLORS.blocked;
    this._drawLitArrays(this.arrowBuf, model, [col[0], col[1], col[2]], 1, 0.35);
  }

  /** 临时支撑：在目标构件旁选一个不与其他盒子相交的位置画撑杆 + 顶托。 */
  _drawProp(target, state, ds) {
    const gl = this.gl;
    const b = target.box;
    const cx = (b.min[0] + b.max[0]) / 2;
    const cz = (b.min[2] + b.max[2]) / 2;
    const topY = b.min[1];
    const halfX = (b.max[0] - b.min[0]) / 2;
    const halfZ = (b.max[2] - b.min[2]) / 2;
    const offsets = [
      [halfX + 0.45, 0], [-halfX - 0.45, 0], [0, halfZ + 0.45], [0, -halfZ - 0.45],
      [halfX + 0.9, halfZ + 0.9], [-halfX - 0.9, halfZ + 0.9],
    ];
    let px = cx + offsets[0][0], pz = cz + offsets[0][1];
    for (const [ox, oz] of offsets) {
      const tx = cx + ox, tz = cz + oz;
      const pole = { min: [tx - 0.07, 0, tz - 0.07], max: [tx + 0.07, topY + 0.05, tz + 0.07] };
      let hit = false;
      for (const q of ds.parts) {
        if (!q.box || q.id === target.id || !state.installed[q.id]) continue;
        if (aabbOverlap(pole, q.box, 0.02)) { hit = true; break; }
      }
      if (!hit) { px = tx; pz = tz; break; }
    }
    const poleH = topY;
    const poleModel = mat4Multiply(mat4Translate(px, poleH / 2, pz), mat4Scale(0.14, poleH, 0.14));
    this._drawLit(this.boxBuf, poleModel, COLORS.prop, 1, 0.1);
    // 顶托
    const capModel = mat4Multiply(mat4Translate(px, topY + 0.04, pz), mat4Scale(0.42, 0.1, 0.42));
    this._drawLit(this.boxBuf, capModel, [0.55, 0.68, 0.92], 1, 0.15);
    // 底座
    const baseModel = mat4Multiply(mat4Translate(px, 0.05, pz), mat4Scale(0.5, 0.1, 0.5));
    this._drawLit(this.boxBuf, baseModel, [0.25, 0.36, 0.62], 1, 0);
  }

  dispose() {
    cancelAnimationFrame(this._loop);
    window.removeEventListener('resize', this._resize);
  }
}

function clamp(v, lo, hi) { return Math.max(lo, Math.min(hi, v)); }

function rayAabb(ro, rd, mn, mx) {
  let tmin = 0, tmax = Infinity;
  for (let a = 0; a < 3; a++) {
    if (Math.abs(rd[a]) < 1e-9) {
      if (ro[a] < mn[a] || ro[a] > mx[a]) return null;
    } else {
      let t1 = (mn[a] - ro[a]) / rd[a];
      let t2 = (mx[a] - ro[a]) / rd[a];
      if (t1 > t2) { const t = t1; t1 = t2; t2 = t; }
      tmin = Math.max(tmin, t1);
      tmax = Math.min(tmax, t2);
      if (tmin > tmax) return null;
    }
  }
  return tmin;
}

function aabbOverlap(a, b, eps = 0) {
  return a.min[0] < b.max[0] - eps && a.max[0] > b.min[0] + eps &&
    a.min[1] < b.max[1] - eps && a.max[1] > b.min[1] + eps &&
    a.min[2] < b.max[2] - eps && a.max[2] > b.min[2] + eps;
}

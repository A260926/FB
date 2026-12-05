// Minimal native-WebGL scene renderer: orbit camera, RGB axis triads,
// polylines and wireframe markers. No libraries, no shader assets.

import { qrotate } from './math.js';

const VERT = `
attribute vec3 aPos;
attribute vec3 aColor;
uniform mat4 uViewProj;
uniform mat4 uModel;
varying vec3 vColor;
void main() {
  gl_Position = uViewProj * uModel * vec4(aPos, 1.0);
  vColor = aColor;
}`;

const FRAG = `
precision mediump float;
varying vec3 vColor;
void main() { gl_FragColor = vec4(vColor, 1.0); }`;

export const COLORS = {
  x: [0.93, 0.26, 0.24],
  y: [0.29, 0.72, 0.32],
  z: [0.25, 0.45, 0.95],
  tip: [0.1, 0.85, 0.75],
  flange: [0.98, 0.62, 0.18],
  grid: [0.72, 0.74, 0.78],
  marker: [0.95, 0.95, 0.97],
  tool: [0.78, 0.55, 0.95],
};

function compile(gl, type, src) {
  const s = gl.createShader(type);
  gl.shaderSource(s, src);
  gl.compileShader(s);
  if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) {
    throw new Error(gl.getShaderInfoLog(s));
  }
  return s;
}

// Column-major 4x4 helpers.
export const mat4 = {
  identity() {
    return new Float32Array([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]);
  },
  multiply(a, b) {
    const o = new Float32Array(16);
    for (let c = 0; c < 4; c++) {
      for (let r = 0; r < 4; r++) {
        o[c * 4 + r] =
          a[r] * b[c * 4] +
          a[4 + r] * b[c * 4 + 1] +
          a[8 + r] * b[c * 4 + 2] +
          a[12 + r] * b[c * 4 + 3];
      }
    }
    return o;
  },
  fromTransform(t) {
    const { w, x, y, z } = t.q;
    // Rotation matrix from unit quaternion.
    const r00 = 1 - 2 * (y * y + z * z);
    const r01 = 2 * (x * y - z * w);
    const r02 = 2 * (x * z + y * w);
    const r10 = 2 * (x * y + z * w);
    const r11 = 1 - 2 * (x * x + z * z);
    const r12 = 2 * (y * z - x * w);
    const r20 = 2 * (x * z - y * w);
    const r21 = 2 * (y * z + x * w);
    const r22 = 1 - 2 * (x * x + y * y);
    return new Float32Array([
      r00, r10, r20, 0,
      r01, r11, r21, 0,
      r02, r12, r22, 0,
      t.p.x, t.p.y, t.p.z, 1,
    ]);
  },
  perspective(fovy, aspect, near, far) {
    const f = 1 / Math.tan(fovy / 2);
    const nf = 1 / (near - far);
    return new Float32Array([
      f / aspect, 0, 0, 0,
      0, f, 0, 0,
      0, 0, (far + near) * nf, -1,
      0, 0, 2 * far * near * nf, 0,
    ]);
  },
  lookAt(eye, target, up) {
    const z = norm3(sub3(eye, target));
    const x = norm3(cross3(up, z));
    const y = cross3(z, x);
    return new Float32Array([
      x[0], y[0], z[0], 0,
      x[1], y[1], z[1], 0,
      x[2], y[2], z[2], 0,
      -dot3(x, eye), -dot3(y, eye), -dot3(z, eye), 1,
    ]);
  },
};

const sub3 = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const dot3 = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const cross3 = (a, b) => [
  a[1] * b[2] - a[2] * b[1],
  a[2] * b[0] - a[0] * b[2],
  a[0] * b[1] - a[1] * b[0],
];
const norm3 = (v) => {
  const n = Math.sqrt(dot3(v, v)) || 1;
  return [v[0] / n, v[1] / n, v[2] / n];
};

class LineBuilder {
  constructor() {
    this.pos = [];
    this.col = [];
  }
  segment(a, b, color) {
    this.pos.push(a.x, a.y, a.z, b.x, b.y, b.z);
    for (let i = 0; i < 2; i++) this.col.push(...color);
  }
  polyline(points, color) {
    for (let i = 0; i + 1 < points.length; i++) this.segment(points[i], points[i + 1], color);
  }
}

function addTriad(lb, t, size) {
  const o = t.p;
  // Rotate axis tips by the frame orientation, then translate.
  const tip = (d) => {
    const r = qrotate(t.q, { x: d.x, y: d.y, z: d.z });
    return { x: o.x + r.x, y: o.y + r.y, z: o.z + r.z };
  };
  lb.segment(o, tip({ x: size, y: 0, z: 0 }), COLORS.x);
  lb.segment(o, tip({ x: 0, y: size, z: 0 }), COLORS.y);
  lb.segment(o, tip({ x: 0, y: 0, z: size }), COLORS.z);
}

function addCube(lb, center, size, color) {
  const s = size / 2;
  const p = [
    { x: center.x - s, y: center.y - s, z: center.z - s },
    { x: center.x + s, y: center.y - s, z: center.z - s },
    { x: center.x + s, y: center.y + s, z: center.z - s },
    { x: center.x - s, y: center.y + s, z: center.z - s },
    { x: center.x - s, y: center.y - s, z: center.z + s },
    { x: center.x + s, y: center.y - s, z: center.z + s },
    { x: center.x + s, y: center.y + s, z: center.z + s },
    { x: center.x - s, y: center.y + s, z: center.z + s },
  ];
  const edges = [[0, 1], [1, 2], [2, 3], [3, 0], [4, 5], [5, 6], [6, 7], [7, 4], [0, 4], [1, 5], [2, 6], [3, 7]];
  for (const [i, j] of edges) lb.segment(p[i], p[j], color);
}

export class GLView {
  constructor(canvas) {
    const gl = canvas.getContext('webgl', { antialias: true });
    if (!gl) throw new Error('WebGL unavailable');
    this.gl = gl;
    const prog = gl.createProgram();
    gl.attachShader(prog, compile(gl, gl.VERTEX_SHADER, VERT));
    gl.attachShader(prog, compile(gl, gl.FRAGMENT_SHADER, FRAG));
    gl.linkProgram(prog);
    if (!gl.getProgramParameter(prog, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(prog));
    gl.useProgram(prog);
    this.loc = {
      pos: gl.getAttribLocation(prog, 'aPos'),
      color: gl.getAttribLocation(prog, 'aColor'),
      viewProj: gl.getUniformLocation(prog, 'uViewProj'),
      model: gl.getUniformLocation(prog, 'uModel'),
    };
    this.posBuf = gl.createBuffer();
    this.colBuf = gl.createBuffer();
    this.camera = { az: -0.7, el: 0.45, dist: 900, target: { x: 200, y: 0, z: 100 } };
    this.attachControls(canvas);
    gl.clearColor(0.105, 0.115, 0.135, 1);
    gl.enable(gl.DEPTH_TEST);
  }

  attachControls(canvas) {
    const drag = { on: false, x: 0, y: 0, button: 0 };
    canvas.addEventListener('mousedown', (e) => {
      drag.on = true;
      drag.x = e.clientX;
      drag.y = e.clientY;
      drag.button = e.button;
    });
    window.addEventListener('mouseup', () => (drag.on = false));
    window.addEventListener('mousemove', (e) => {
      if (!drag.on) return;
      const dx = e.clientX - drag.x;
      const dy = e.clientY - drag.y;
      drag.x = e.clientX;
      drag.y = e.clientY;
      if (drag.button === 2) {
        const k = this.camera.dist * 0.0015;
        this.camera.target.x -= dx * k;
        this.camera.target.z += dy * k;
      } else {
        this.camera.az -= dx * 0.01;
        this.camera.el = Math.max(-1.45, Math.min(1.45, this.camera.el + dy * 0.01));
      }
    });
    canvas.addEventListener('contextmenu', (e) => e.preventDefault());
    canvas.addEventListener('wheel', (e) => {
      e.preventDefault();
      this.camera.dist = Math.max(80, Math.min(4000, this.camera.dist * (1 + Math.sign(e.deltaY) * 0.1)));
    }, { passive: false });
  }

  render(scene) {
    const gl = this.gl;
    const canvas = gl.canvas;
    const dpr = window.devicePixelRatio || 1;
    const w = Math.max(1, Math.floor(canvas.clientWidth * dpr));
    const h = Math.max(1, Math.floor(canvas.clientHeight * dpr));
    if (canvas.width !== w || canvas.height !== h) {
      canvas.width = w;
      canvas.height = h;
    }
    gl.viewport(0, 0, w, h);
    gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);

    const { az, el, dist, target } = this.camera;
    const eye = {
      x: target.x + dist * Math.cos(el) * Math.cos(az),
      y: target.y + dist * Math.cos(el) * Math.sin(az),
      z: target.z + dist * Math.sin(el),
    };
    const proj = mat4.perspective(Math.PI / 4, w / h, 10, 8000);
    const view = mat4.lookAt(
      [eye.x, eye.y, eye.z],
      [target.x, target.y, target.z],
      [0, 0, 1],
    );
    const viewProj = mat4.multiply(proj, view);

    const lb = new LineBuilder();
    this.buildGrid(lb);
    for (const f of scene.frames) {
      addTriad(lb, f.transform, f.axisSize || 70);
      addCube(lb, f.transform.p, 10, COLORS.marker);
    }
    for (const t of scene.triads) addTriad(lb, t.transform, t.size);
    for (const c of scene.cubes) addCube(lb, c.center, c.size, c.color);
    for (const line of scene.lines) lb.segment(line.a, line.b, line.color);
    for (const path of scene.polylines) lb.polyline(path.points, path.color);

    gl.uniformMatrix4fv(this.loc.viewProj, false, viewProj);
    gl.uniformMatrix4fv(this.loc.model, false, mat4.identity());

    gl.bindBuffer(gl.ARRAY_BUFFER, this.posBuf);
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(lb.pos), gl.STATIC_DRAW);
    gl.enableVertexAttribArray(this.loc.pos);
    gl.vertexAttribPointer(this.loc.pos, 3, gl.FLOAT, false, 0, 0);

    gl.bindBuffer(gl.ARRAY_BUFFER, this.colBuf);
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(lb.col), gl.STATIC_DRAW);
    gl.enableVertexAttribArray(this.loc.color);
    gl.vertexAttribPointer(this.loc.color, 3, gl.FLOAT, false, 0, 0);

    gl.drawArrays(gl.LINES, 0, lb.pos.length / 3);
  }

  buildGrid(lb) {
    const step = 100;
    const n = 6;
    const c = this.camera.target;
    const cx = Math.round(c.x / step) * step;
    const cy = Math.round(c.y / step) * step;
    for (let i = -n; i <= n; i++) {
      const x = cx + i * step;
      const y = cy + i * step;
      lb.segment({ x, y: cy - n * step, z: 0 }, { x, y: cy + n * step, z: 0 }, COLORS.grid);
      lb.segment({ x: cx - n * step, y, z: 0 }, { x: cx + n * step, y, z: 0 }, COLORS.grid);
    }
  }
}

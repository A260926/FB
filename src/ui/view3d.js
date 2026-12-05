// 原生 WebGL 三维楦面视图：轨道相机、双面材质（正反面不同色）、
// 接缝/锚点高亮、翻转三角形红色覆盖。不依赖任何在线模型或第三方库。

const VERT = `
attribute vec3 aPosition;
attribute vec3 aNormal;
attribute vec3 aColor;
uniform mat4 uViewProj;
varying vec3 vNormal;
varying vec3 vColor;
varying vec3 vWorld;
void main() {
  vWorld = aPosition;
  vNormal = aNormal;
  vColor = aColor;
  gl_Position = uViewProj * vec4(aPosition, 1.0);
}`;

const FRAG = `
precision mediump float;
varying vec3 vNormal;
varying vec3 vColor;
varying vec3 vWorld;
uniform vec3 uLightDir;
uniform vec3 uOverride;     // 非空时覆盖颜色（高亮覆盖层用）
uniform float uUseOverride;
uniform float uAlpha;
void main() {
  vec3 base = mix(vColor, uOverride, uUseOverride);
  // gl_FrontFacing 直接区分材料正/反面，正反面给不同明度。
  vec3 n = normalize(vNormal);
  if (!gl_FrontFacing) { n = -n; base = mix(base, vec3(0.18), 0.45); }
  float diff = max(dot(n, normalize(uLightDir)), 0.0);
  vec3 lit = base * (0.35 + 0.65 * diff);
  gl_FragColor = vec4(lit, uAlpha);
}`;

const LINE_VERT = `
attribute vec3 aPosition;
uniform mat4 uViewProj;
uniform float uPointSize;
void main() {
  gl_Position = uViewProj * vec4(aPosition, 1.0);
  gl_PointSize = uPointSize;
}`;

const LINE_FRAG = `
precision mediump float;
uniform vec3 uColor;
void main() { gl_FragColor = vec4(uColor, 1.0); }`;

function compile(gl, type, src) {
  const sh = gl.createShader(type);
  gl.shaderSource(sh, src);
  gl.compileShader(sh);
  if (!gl.getShaderParameter(sh, gl.COMPILE_STATUS)) {
    throw new Error('着色器编译失败: ' + gl.getShaderInfoLog(sh));
  }
  return sh;
}

function program(gl, vs, fs) {
  const p = gl.createProgram();
  gl.attachShader(p, compile(gl, gl.VERTEX_SHADER, vs));
  gl.attachShader(p, compile(gl, gl.FRAGMENT_SHADER, fs));
  gl.linkProgram(p);
  if (!gl.getProgramParameter(p, gl.LINK_STATUS)) {
    throw new Error('着色器链接失败: ' + gl.getProgramInfoLog(p));
  }
  return p;
}

// 4x4 列主序矩阵。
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

function mat4LookAt(eye, target, up) {
  const z = norm3(sub3(eye, target));
  const x = norm3(cross3(up, z));
  const y = cross3(z, x);
  return new Float32Array([
    x[0], y[0], z[0], 0,
    x[1], y[1], z[1], 0,
    x[2], y[2], z[2], 0,
    -dot3(x, eye), -dot3(y, eye), -dot3(z, eye), 1,
  ]);
}

function mat4Mul(a, b) {
  const o = new Float32Array(16);
  for (let c = 0; c < 4; c++) {
    for (let r = 0; r < 4; r++) {
      o[c * 4 + r] =
        a[0 * 4 + r] * b[c * 4 + 0] +
        a[1 * 4 + r] * b[c * 4 + 1] +
        a[2 * 4 + r] * b[c * 4 + 2] +
        a[3 * 4 + r] * b[c * 4 + 3];
    }
  }
  return o;
}

const sub3 = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const dot3 = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const cross3 = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const norm3 = (a) => {
  const l = Math.hypot(a[0], a[1], a[2]) || 1;
  return [a[0] / l, a[1] / l, a[2] / l];
};

function hexToRgb(hex) {
  const n = parseInt(hex.slice(1), 16);
  return [((n >> 16) & 255) / 255, ((n >> 8) & 255) / 255, (n & 255) / 255];
}

export class View3D {
  constructor(canvas) {
    this.canvas = canvas;
    const gl = canvas.getContext('webgl', { antialias: true, alpha: false });
    if (!gl) throw new Error('当前浏览器不支持 WebGL');
    this.gl = gl;
    this.prog = program(gl, VERT, FRAG);
    this.lineProg = program(gl, LINE_VERT, LINE_FRAG);
    this.yaw = -0.9;
    this.pitch = 0.35;
    this.distance = 260;
    this.target = [50, 0, 8];
    this.highlightTris = new Set();
    this.seamLines = [];
    this.anchorPoints = [];
    this._bindControls();
  }

  // 载入网格并按裁片着色；panelColors: Map<panelId, hex>。
  setMesh(vertices, triangles, panelOfTri, panelColors) {
    const gl = this.gl;
    this.vertexCount = vertices.length;
    this.triangles = triangles;

    // 逐面法线（小网格，面法线足够；相邻面不平均以保留折面棱角）。
    const normals = new Array(vertices.length);
    const sums = vertices.map(() => [0, 0, 0]);
    for (const tri of triangles) {
      const [a, b, c] = tri;
      const n = cross3(sub3(vertices[b], vertices[a]), sub3(vertices[c], vertices[a]));
      for (const v of tri) {
        sums[v][0] += n[0];
        sums[v][1] += n[1];
        sums[v][2] += n[2];
      }
    }
    for (let i = 0; i < vertices.length; i++) normals[i] = norm3(sums[i]);

    const colors = vertices.map((_, i) => {
      // 顶点颜色取其所属任一裁片颜色。
      let hex = '#8a8f99';
      for (const [pid, tris] of panelOfTri) {
        if (tris.some((t) => triangles[t].includes(i))) {
          hex = panelColors.get(pid) || hex;
          break;
        }
      }
      return hexToRgb(hex);
    });

    this.posBuf = this._buffer(new Float32Array(vertices.flat()));
    this.normBuf = this._buffer(new Float32Array(normals.flat()));
    this.colorBuf = this._buffer(new Float32Array(colors.flat()));
    this.indexBuf = this._indexBuffer(new Uint16Array(triangles.flat()));
    this.indexCount = triangles.length * 3;

    // 翻转/冲突三角形覆盖层索引。
    this.overlayIndexBuf = this._indexBuffer(new Uint16Array([0]));
    this.overlayCount = 0;

    gl.enable(gl.DEPTH_TEST);
    gl.disable(gl.CULL_FACE); // 双面都画，靠 gl_FrontFacing 区分正反面。
  }

  setHighlightTriangles(triIndices) {
    const gl = this.gl;
    this.highlightTris = new Set(triIndices);
    const idx = [];
    for (const t of triIndices) idx.push(...this.triangles[t]);
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, this.overlayIndexBuf);
    gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, new Uint16Array(idx), gl.DYNAMIC_DRAW);
    this.overlayCount = idx.length;
  }

  // 接缝折线（顶点 id 序列列表）与锚点（顶点 id 列表）。
  setOverlays(vertices, seamPaths, anchorIds) {
    this.seamLines = seamPaths.map((path) => path.map((v) => vertices[v]));
    this.anchorPoints = anchorIds.map((v) => vertices[v]);
    const gl = this.gl;
    const linePts = [];
    for (const path of this.seamLines) {
      path.forEach((p) => linePts.push(...p));
    }
    this.lineBuf = this._buffer(new Float32Array(linePts));
    this.lineCount = linePts.length / 3;
    this.linePathStarts = [];
    let acc = 0;
    for (const path of this.seamLines) {
      this.linePathStarts.push(acc);
      acc += path.length;
    }
    this.linePathLengths = this.seamLines.map((p) => p.length);
    this.pointBuf = this._buffer(new Float32Array(this.anchorPoints.flat()));
    this.pointCount = this.anchorPoints.length;
  }

  _buffer(data) {
    const gl = this.gl;
    const b = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, b);
    gl.bufferData(gl.ARRAY_BUFFER, data, gl.STATIC_DRAW);
    return b;
  }

  _indexBuffer(data) {
    const gl = this.gl;
    const b = gl.createBuffer();
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, b);
    gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, data, gl.STATIC_DRAW);
    return b;
  }

  _bindControls() {
    const c = this.canvas;
    let drag = null;
    c.addEventListener('pointerdown', (e) => {
      c.setPointerCapture(e.pointerId);
      drag = { x: e.clientX, y: e.clientY, button: e.button, shift: e.shiftKey };
    });
    c.addEventListener('pointermove', (e) => {
      if (!drag) return;
      const dx = e.clientX - drag.x;
      const dy = e.clientY - drag.y;
      drag.x = e.clientX;
      drag.y = e.clientY;
      if (drag.button === 2 || drag.shift) {
        const s = this.distance * 0.0015;
        const right = [Math.cos(this.yaw), 0, -Math.sin(this.yaw)];
        this.target = [
          this.target[0] - dx * s * right[0],
          this.target[1] - dy * s,
          this.target[2] - dx * s * right[2],
        ];
      } else {
        this.yaw -= dx * 0.01;
        this.pitch = Math.max(-1.45, Math.min(1.45, this.pitch + dy * 0.01));
      }
      this.render();
    });
    c.addEventListener('pointerup', () => (drag = null));
    c.addEventListener('contextmenu', (e) => e.preventDefault());
    c.addEventListener('wheel', (e) => {
      e.preventDefault();
      this.distance = Math.max(30, Math.min(900, this.distance * (1 + Math.sign(e.deltaY) * 0.1)));
      this.render();
    }, { passive: false });
  }

  _eye() {
    const cp = Math.cos(this.pitch);
    return [
      this.target[0] + this.distance * cp * Math.sin(this.yaw),
      this.target[1] + this.distance * Math.sin(this.pitch),
      this.target[2] + this.distance * cp * Math.cos(this.yaw),
    ];
  }

  render() {
    const gl = this.gl;
    const dpr = Math.min(2, window.devicePixelRatio || 1);
    const w = Math.floor(this.canvas.clientWidth * dpr);
    const h = Math.floor(this.canvas.clientHeight * dpr);
    if (this.canvas.width !== w || this.canvas.height !== h) {
      this.canvas.width = w;
      this.canvas.height = h;
    }
    gl.viewport(0, 0, this.canvas.width, this.canvas.height);
    gl.clearColor(0.965, 0.97, 0.98, 1);
    gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);

    const proj = mat4Perspective(Math.PI / 5, this.canvas.width / this.canvas.height, 1, 3000);
    const view = mat4LookAt(this._eye(), this.target, [0, 1, 0]);
    const vp = mat4Mul(proj, view);

    // 主体网格。
    gl.useProgram(this.prog);
    this._attrib('aPosition', this.posBuf, 3);
    this._attrib('aNormal', this.normBuf, 3);
    this._attrib('aColor', this.colorBuf, 3);
    gl.uniformMatrix4fv(gl.getUniformLocation(this.prog, 'uViewProj'), false, vp);
    gl.uniform3fv(gl.getUniformLocation(this.prog, 'uLightDir'), new Float32Array(norm3([0.4, 0.8, 0.6])));
    gl.uniform1f(gl.getUniformLocation(this.prog, 'uUseOverride'), 0);
    gl.uniform1f(gl.getUniformLocation(this.prog, 'uAlpha'), 1);
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, this.indexBuf);
    gl.drawElements(gl.TRIANGLES, this.indexCount, gl.UNSIGNED_SHORT, 0);

    // 翻转/冲突三角形红色半透明覆盖。
    if (this.overlayCount > 0) {
      gl.enable(gl.BLEND);
      gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA);
      gl.uniform1f(gl.getUniformLocation(this.prog, 'uUseOverride'), 1);
      gl.uniform3fv(gl.getUniformLocation(this.prog, 'uOverride'), new Float32Array([0.85, 0.1, 0.08]));
      gl.uniform1f(gl.getUniformLocation(this.prog, 'uAlpha'), 0.55);
      gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, this.overlayIndexBuf);
      gl.drawElements(gl.TRIANGLES, this.overlayCount, gl.UNSIGNED_SHORT, 0);
      gl.disable(gl.BLEND);
      gl.uniform1f(gl.getUniformLocation(this.prog, 'uUseOverride'), 0);
    }

    // 接缝亮线与锚点。
    gl.useProgram(this.lineProg);
    gl.uniformMatrix4fv(gl.getUniformLocation(this.lineProg, 'uViewProj'), false, vp);
    gl.uniform1f(gl.getUniformLocation(this.lineProg, 'uPointSize'), 1);
    gl.bindBuffer(gl.ARRAY_BUFFER, this.lineBuf);
    const loc = gl.getAttribLocation(this.lineProg, 'aPosition');
    gl.enableVertexAttribArray(loc);
    gl.vertexAttribPointer(loc, 3, gl.FLOAT, false, 0, 0);
    gl.uniform3fv(gl.getUniformLocation(this.lineProg, 'uColor'), new Float32Array([0.95, 0.55, 0.05]));
    for (let i = 0; i < this.linePathStarts.length; i++) {
      gl.drawArrays(gl.LINE_STRIP, this.linePathStarts[i], this.linePathLengths[i]);
    }
    gl.bindBuffer(gl.ARRAY_BUFFER, this.pointBuf);
    gl.enableVertexAttribArray(loc);
    gl.vertexAttribPointer(loc, 3, gl.FLOAT, false, 0, 0);
    gl.uniform3fv(gl.getUniformLocation(this.lineProg, 'uColor'), new Float32Array([0.1, 0.15, 0.9]));
    gl.uniform1f(gl.getUniformLocation(this.lineProg, 'uPointSize'), 9);
    gl.drawArrays(gl.POINTS, 0, this.pointCount);
  }

  _attrib(name, buf, size) {
    const gl = this.gl;
    gl.bindBuffer(gl.ARRAY_BUFFER, buf);
    const loc = gl.getAttribLocation(this.prog, name);
    gl.enableVertexAttribArray(loc);
    gl.vertexAttribPointer(loc, size, gl.FLOAT, false, 0, 0);
  }
}

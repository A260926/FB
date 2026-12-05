/*!
 * 原生 WebGL 分子视图（无任何第三方库）。
 * - 原子用低细分 UV 球、键用圆柱（双键/三键画并行圆柱），几何在构建时烘焙到世界坐标，
 *   一次原子绘制 + 一次键绘制；
 * - 轨道相机（拖拽旋转 / 滚轮缩放 / 自动旋转）只改变视图矩阵，绝不回写分子状态；
 * - mirrored 选项把几何 x 反射，用于“镜像对照”画布；
 * - project() 供 HTML 槽位标签联动；pointer 点击做射线-球拾取并回调 onPick。
 */
(function (root) {
  'use strict';
  const C = root.StereoCore;

  /* ---------------- 小矩阵库（column-major Float32Array） ---------------- */
  function mat4Perspective(fovy, aspect, near, far) {
    const f = 1 / Math.tan(fovy / 2), nf = 1 / (near - far);
    return new Float32Array([
      f / aspect, 0, 0, 0,
      0, f, 0, 0,
      0, 0, (far + near) * nf, -1,
      0, 0, 2 * far * near * nf, 0
    ]);
  }
  function mat4LookAt(eye, center, up) {
    const z = C.vnorm(C.vsub(eye, center));
    let u = up.slice();
    if (Math.abs(C.vdot(z, u)) > 0.999) u = [0, 0, 1];
    const x = C.vnorm(C.vcross(u, z));
    const y = C.vcross(z, x);
    return new Float32Array([
      x[0], y[0], z[0], 0,
      x[1], y[1], z[1], 0,
      x[2], y[2], z[2], 0,
      -C.vdot(x, eye), -C.vdot(y, eye), -C.vdot(z, eye), 1
    ]);
  }
  function mat4Mul(a, b) {
    const o = new Float32Array(16);
    for (let col = 0; col < 4; col++) {
      for (let row = 0; row < 4; row++) {
        o[col * 4 + row] =
          a[0 * 4 + row] * b[col * 4 + 0] +
          a[1 * 4 + row] * b[col * 4 + 1] +
          a[2 * 4 + row] * b[col * 4 + 2] +
          a[3 * 4 + row] * b[col * 4 + 3];
      }
    }
    return o;
  }
  function transformPoint(m, p) {
    const x = p[0], y = p[1], z = p[2];
    const w = m[3] * x + m[7] * y + m[11] * z + m[15];
    return [
      (m[0] * x + m[4] * y + m[8] * z + m[12]) / w,
      (m[1] * x + m[5] * y + m[9] * z + m[13]) / w,
      (m[2] * x + m[6] * y + m[10] * z + m[14]) / w,
      w
    ];
  }
  function hexToRgb(hex) {
    const h = hex.replace('#', '');
    return [parseInt(h.slice(0, 2), 16) / 255, parseInt(h.slice(2, 4), 16) / 255, parseInt(h.slice(4, 6), 16) / 255];
  }
  function hash01(s) {
    let h = 2166136261;
    for (let i = 0; i < s.length; i++) { h ^= s.charCodeAt(i); h = Math.imul(h, 16777619); }
    return ((h >>> 0) % 1000) / 1000;
  }
  function basisPerp(d) {
    const ref = Math.abs(d[1]) < 0.9 ? [0, 1, 0] : [1, 0, 0];
    const u = C.vnorm(C.vcross(d, ref));
    const v = C.vcross(d, u);
    return [u, v];
  }

  /* ---------------- 3D 场景构建（槽位四面体锚点 + 子树确定性展开） ---------------- */
  function buildMoleculeScene(state) {
    const atoms = [];
    const bonds = [];
    const anchors = [];
    const BOND_INTERNAL = 1.12;
    const BOND_CENTER = C.ANCHOR_LENGTH;

    atoms.push({ id: 'center', slot: -1, atomId: 'center', element: 'C', pos: [0, 0, 0], radius: 0.62, color: hexToRgb('#2b2f3a') });

    state.slots.forEach((slot, i) => {
      const graph = slot.graph;
      const dir = C.vnorm(C.TETRA[i]);
      const anchor = C.vscale(dir, BOND_CENTER);
      anchors[i] = { pos: anchor.slice(), slot: i };
      bonds.push({ p0: [0, 0, 0], p1: anchor.slice(), radius: 0.085, color: hexToRgb('#8a91a6'), kind: 'center' });

      if (!graph.rootId) return;
      const tree = C.rootedTree(graph);
      const posMap = new Map();
      posMap.set(graph.rootId, anchor.slice());

      (function place(id, incoming) {
        const kids = tree.children.get(id) || [];
        const nodePos = posMap.get(id);
        const [u, v] = basisPerp(incoming);
        kids.forEach((ch, j) => {
          const k = kids.length;
          const phi = (j / Math.max(k, 1)) * Math.PI * 2 + (hash01(id + '|' + ch.id) * Math.PI * 2);
          const spread = Math.sqrt(8 / 9); // 使新键与来路方向夹角满足四面体 109.47°
          const radial = C.vadd(C.vscale(u, Math.cos(phi)), C.vscale(v, Math.sin(phi)));
          const d = C.vnorm(C.vadd(C.vscale(incoming, 1 / 3), C.vscale(radial, spread)));
          const childAtom = C.findAtom(graph, ch.id);
          const len = childAtom && childAtom.element === 'H' ? BOND_INTERNAL * 0.92 : BOND_INTERNAL;
          posMap.set(ch.id, C.vadd(nodePos, C.vscale(d, len)));
          place(ch.id, d);
        });
      })(graph.rootId, dir);

      for (const a of graph.atoms) {
        const p = posMap.get(a.id);
        if (!p) continue;
        const meta = C.ELEMENTS[a.element];
        atoms.push({ id: i + ':' + a.id, slot: i, atomId: a.id, element: a.element, pos: p.slice(), radius: meta.radius3d, color: hexToRgb(meta.color) });
      }

      for (const b of graph.bonds) {
        const p0 = posMap.get(b.a), p1 = posMap.get(b.b);
        if (!p0 || !p1) continue;
        const d = C.vnorm(C.vsub(p1, p0));
        const [u, v] = basisPerp(d);
        const offs = b.order === 1 ? [0] : b.order === 2 ? [-0.085, 0.085] : [-0.11, 0, 0.11];
        const rad = b.order === 1 ? 0.082 : 0.052;
        offs.forEach((o, oi) => {
          // 三键的三条线绕轴均匀分布
          let offVec;
          if (b.order === 3) {
            const ang = (oi / 3) * Math.PI * 2;
            offVec = C.vadd(C.vscale(u, Math.cos(ang) * 0.105), C.vscale(v, Math.sin(ang) * 0.105));
          } else {
            offVec = C.vscale(u, o);
          }
          bonds.push({
            p0: C.vadd(p0, offVec), p1: C.vadd(p1, offVec),
            radius: rad, color: hexToRgb('#8b92a8'), kind: 'internal', order: b.order
          });
        });
      }
    });

    return { atoms, bonds, anchors };
  }

  /* ---------------- 几何烘焙（非索引三角形 + 交错顶点） ---------------- */
  function pushVertex(out, p, n, color) {
    out.push(p[0], p[1], p[2], n[0], n[1], n[2], color[0], color[1], color[2]);
  }
  function buildSphereMesh(scene, mirrored) {
    const out = [];
    const LAT = 12, LON = 18;
    const xf = (p) => mirrored ? [-p[0], p[1], p[2]] : p.slice();
    const xn = (n) => mirrored ? [-n[0], n[1], n[2]] : n.slice();
    for (const a of scene.atoms) {
      const c = xf(a.pos);
      const grid = [];
      for (let i = 0; i <= LAT; i++) {
        const theta = Math.PI * i / LAT;
        const row = [];
        for (let j = 0; j <= LON; j++) {
          const phi = 2 * Math.PI * j / LON;
          const n = [Math.sin(theta) * Math.cos(phi), Math.cos(theta), Math.sin(theta) * Math.sin(phi)];
          row.push({ p: [c[0] + n[0] * a.radius, c[1] + n[1] * a.radius, c[2] + n[2] * a.radius], n: xn(n) });
        }
        grid.push(row);
      }
      for (let i = 0; i < LAT; i++) {
        for (let j = 0; j < LON; j++) {
          const q = [grid[i][j], grid[i + 1][j], grid[i + 1][j + 1], grid[i][j + 1]];
          pushVertex(out, q[0].p, q[0].n, a.color); pushVertex(out, q[1].p, q[1].n, a.color); pushVertex(out, q[2].p, q[2].n, a.color);
          pushVertex(out, q[0].p, q[0].n, a.color); pushVertex(out, q[2].p, q[2].n, a.color); pushVertex(out, q[3].p, q[3].n, a.color);
        }
      }
    }
    return new Float32Array(out);
  }
  function buildBondMesh(scene, mirrored) {
    const out = [];
    const RAD = 10;
    const xf = (p) => mirrored ? [-p[0], p[1], p[2]] : p.slice();
    for (const bnd of scene.bonds) {
      const p0 = xf(bnd.p0), p1 = xf(bnd.p1);
      const d = C.vnorm(C.vsub(p1, p0));
      const [u, v] = basisPerp(d);
      const ring = (p) => {
        const arr = [];
        for (let j = 0; j <= RAD; j++) {
          const ang = 2 * Math.PI * j / RAD;
          const n = C.vadd(C.vscale(u, Math.cos(ang)), C.vscale(v, Math.sin(ang)));
          arr.push({ p: C.vadd(p, C.vscale(n, bnd.radius)), n });
        }
        return arr;
      };
      const r0 = ring(p0), r1 = ring(p1);
      for (let j = 0; j < RAD; j++) {
        const q = [r0[j], r1[j], r1[j + 1], r0[j + 1]];
        pushVertex(out, q[0].p, q[0].n, bnd.color); pushVertex(out, q[1].p, q[1].n, bnd.color); pushVertex(out, q[2].p, q[2].n, bnd.color);
        pushVertex(out, q[0].p, q[0].n, bnd.color); pushVertex(out, q[2].p, q[2].n, bnd.color); pushVertex(out, q[3].p, q[3].n, bnd.color);
      }
    }
    return new Float32Array(out);
  }

  const VERT_SRC = `
    attribute vec3 aPosition;
    attribute vec3 aNormal;
    attribute vec3 aColor;
    uniform mat4 uVP;
    varying vec3 vNormal;
    varying vec3 vColor;
    void main() {
      vNormal = aNormal;
      vColor = aColor;
      gl_Position = uVP * vec4(aPosition, 1.0);
    }`;
  const FRAG_SRC = `
    precision mediump float;
    varying vec3 vNormal;
    varying vec3 vColor;
    uniform vec3 uLightDir;
    void main() {
      vec3 n = normalize(vNormal);
      float diff = max(dot(n, normalize(uLightDir)), 0.0);
      float sky = 0.5 + 0.5 * n.y;
      vec3 col = vColor * (0.40 + 0.62 * diff + 0.16 * sky);
      vec3 h = normalize(normalize(uLightDir) + vec3(0.0, 0.0, 1.0));
      float spec = pow(max(dot(n, h), 0.0), 28.0) * 0.22;
      gl_FragColor = vec4(col + spec, 1.0);
    }`;

  // 选中高亮壳（半透明蓝色球壳，独立程序 + 混合，不写深度）
  const HALO_VERT = `
    attribute vec3 aPosition;
    uniform mat4 uVP;
    void main() { gl_Position = uVP * vec4(aPosition, 1.0); }`;
  const HALO_FRAG = `
    precision mediump float;
    uniform vec4 uHaloColor;
    void main() { gl_FragColor = uHaloColor; }`;

  class MoleculeGL {
    constructor(canvas, opts) {
      this.canvas = canvas;
      opts = opts || {};
      this.mirrored = !!opts.mirrored;
      this.autoDriver = !!opts.autoDriver; // 共享相机时只让主视图推进自动旋转，避免双倍速
      this.camera = opts.camera || { yaw: 0.62, pitch: 0.30, dist: 9.6, auto: false };
      this.onPick = opts.onPick || null;
      this.onFrame = opts.onFrame || null;
      this.scene = { atoms: [], bonds: [], anchors: [] };
      this.ok = false;
      this._vp = mat4Perspective(0.73, 1, 0.1, 100);
      this._cssW = 1; this._cssH = 1;

      const gl = canvas.getContext('webgl', { antialias: true, alpha: false }) ||
        canvas.getContext('experimental-webgl', { antialias: true, alpha: false });
      if (!gl) { this._showFallback(); return; }
      this.gl = gl;
      this._initProgram();
      this.atomBuf = gl.createBuffer();
      this.bondBuf = gl.createBuffer();
      this.haloBuf = gl.createBuffer();
      this.atomCount = 0; this.bondCount = 0; this.haloCount = 0;
      this.selection = null;
      gl.enable(gl.DEPTH_TEST);
      gl.clearColor(0.929, 0.945, 0.976, 1);

      this._bindPointer();
      this._loop = this._loop.bind(this);
      requestAnimationFrame(this._loop);
      this.ok = true;
    }

    _showFallback() {
      const parent = this.canvas.parentElement;
      if (parent && !parent.querySelector('.gl-fallback')) {
        const d = document.createElement('div');
        d.className = 'gl-fallback';
        d.textContent = '当前浏览器未启用 WebGL：SVG 结构图、优先级判定与测试仍可正常使用。';
        parent.appendChild(d);
      }
    }

    _compile(type, src) {
      const gl = this.gl;
      const sh = gl.createShader(type);
      gl.shaderSource(sh, src); gl.compileShader(sh);
      if (!gl.getShaderParameter(sh, gl.COMPILE_STATUS)) {
        console.error('WebGL shader error:', gl.getShaderInfoLog(sh));
        return null;
      }
      return sh;
    }
    _initProgram() {
      const gl = this.gl;
      const vs = this._compile(gl.VERTEX_SHADER, VERT_SRC);
      const fs = this._compile(gl.FRAGMENT_SHADER, FRAG_SRC);
      const prog = gl.createProgram();
      gl.attachShader(prog, vs); gl.attachShader(prog, fs); gl.linkProgram(prog);
      if (!gl.getProgramParameter(prog, gl.LINK_STATUS)) {
        console.error('WebGL program link error:', gl.getProgramInfoLog(prog));
      }
      this.prog = prog;
      this.loc = {
        pos: gl.getAttribLocation(prog, 'aPosition'),
        nrm: gl.getAttribLocation(prog, 'aNormal'),
        col: gl.getAttribLocation(prog, 'aColor'),
        vp: gl.getUniformLocation(prog, 'uVP'),
        light: gl.getUniformLocation(prog, 'uLightDir')
      };
      this._initHaloProgram();
    }

    _initHaloProgram() {
      const gl = this.gl;
      const vs = this._compile(gl.VERTEX_SHADER, HALO_VERT);
      const fs = this._compile(gl.FRAGMENT_SHADER, HALO_FRAG);
      const prog = gl.createProgram();
      gl.attachShader(prog, vs); gl.attachShader(prog, fs); gl.linkProgram(prog);
      if (!gl.getProgramParameter(prog, gl.LINK_STATUS)) {
        console.error('WebGL halo program link error:', gl.getProgramInfoLog(prog));
      }
      this.haloProg = prog;
      this.haloLoc = {
        pos: gl.getAttribLocation(prog, 'aPosition'),
        vp: gl.getUniformLocation(prog, 'uVP'),
        color: gl.getUniformLocation(prog, 'uHaloColor')
      };
    }

    /** 选择同步：{slot, atomId} 与 SVG/卡片/拾取共享同一 selection。 */
    setSelection(sel) {
      this.selection = sel || null;
      this._buildHalo();
    }

    _buildHalo() {
      if (!this.ok) return;
      let data = new Float32Array(0);
      const target = this.selection && this.scene
        ? this.scene.atoms.find((a) => a.slot === this.selection.slot && a.atomId === this.selection.atomId)
        : null;
      if (target) {
        const out = [];
        const LAT = 10, LON = 14, radius = target.radius * 1.55;
        const c = this.mirrored ? [-target.pos[0], target.pos[1], target.pos[2]] : target.pos;
        for (let i = 0; i < LAT; i++) {
          const t0 = Math.PI * i / LAT, t1 = Math.PI * (i + 1) / LAT;
          for (let j = 0; j < LON; j++) {
            const p0 = 2 * Math.PI * j / LON, p1 = 2 * Math.PI * (j + 1) / LON;
            const pt = (theta, phi) => {
              const n = [Math.sin(theta) * Math.cos(phi), Math.cos(theta), Math.sin(theta) * Math.sin(phi)];
              return { p: [c[0] + n[0] * radius, c[1] + n[1] * radius, c[2] + n[2] * radius], n };
            };
            const q = [pt(t0, p0), pt(t1, p0), pt(t1, p1), pt(t0, p1)];
            const col = [0.18, 0.42, 1.0];
            pushVertex(out, q[0].p, q[0].n, col); pushVertex(out, q[1].p, q[1].n, col); pushVertex(out, q[2].p, q[2].n, col);
            pushVertex(out, q[0].p, q[0].n, col); pushVertex(out, q[2].p, q[2].n, col); pushVertex(out, q[3].p, q[3].n, col);
          }
        }
        data = new Float32Array(out);
      }
      const gl = this.gl;
      gl.bindBuffer(gl.ARRAY_BUFFER, this.haloBuf);
      gl.bufferData(gl.ARRAY_BUFFER, data, gl.DYNAMIC_DRAW);
      this.haloCount = data.length / 9;
    }

    _drawHalo() {
      if (!this.haloCount) return;
      const gl = this.gl, loc = this.haloLoc;
      gl.enable(gl.BLEND);
      gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA);
      gl.depthMask(false);
      gl.useProgram(this.haloProg);
      gl.uniformMatrix4fv(loc.vp, false, this._vp);
      gl.uniform4f(loc.color, 0.16, 0.42, 1.0, 0.30);
      gl.bindBuffer(gl.ARRAY_BUFFER, this.haloBuf);
      gl.enableVertexAttribArray(loc.pos);
      gl.vertexAttribPointer(loc.pos, 3, gl.FLOAT, false, 36, 0);
      gl.drawArrays(gl.TRIANGLES, 0, this.haloCount);
      gl.depthMask(true);
      gl.disable(gl.BLEND);
      gl.useProgram(this.prog);
    }

    setScene(scene) {
      this.scene = scene || { atoms: [], bonds: [], anchors: [] };
      if (!this.ok) return;
      const gl = this.gl;
      const atomData = buildSphereMesh(this.scene, this.mirrored);
      const bondData = buildBondMesh(this.scene, this.mirrored);
      gl.bindBuffer(gl.ARRAY_BUFFER, this.atomBuf);
      gl.bufferData(gl.ARRAY_BUFFER, atomData, gl.STATIC_DRAW);
      this.atomCount = atomData.length / 9;
      gl.bindBuffer(gl.ARRAY_BUFFER, this.bondBuf);
      gl.bufferData(gl.ARRAY_BUFFER, bondData, gl.STATIC_DRAW);
      this.bondCount = bondData.length / 9;
      this._buildHalo();
    }

    resetView() {
      this.camera.yaw = 0.62; this.camera.pitch = 0.30; this.camera.dist = 9.6;
    }

    _resize() {
      const canvas = this.canvas;
      const dpr = Math.min(window.devicePixelRatio || 1, 2);
      const w = Math.max(1, canvas.clientWidth), h = Math.max(1, canvas.clientHeight);
      this._cssW = w; this._cssH = h;
      const bw = Math.round(w * dpr), bh = Math.round(h * dpr);
      if (canvas.width !== bw || canvas.height !== bh) { canvas.width = bw; canvas.height = bh; }
    }

    _cameraEye() {
      const cam = this.camera;
      const cp = Math.cos(cam.pitch), sp = Math.sin(cam.pitch);
      return [cam.dist * cp * Math.sin(cam.yaw), cam.dist * sp, cam.dist * cp * Math.cos(cam.yaw)];
    }

    project(p) {
      const clip = transformPoint(this._vp, p);
      const w = clip[3] || 1e-6;
      const ndcX = clip[0] / w, ndcY = clip[1] / w;
      return {
        x: (ndcX * 0.5 + 0.5) * this._cssW,
        y: (1 - (ndcY * 0.5 + 0.5)) * this._cssH,
        behind: clip[3] <= 0
      };
    }

    _drawMesh(buffer, count) {
      const gl = this.gl, loc = this.loc;
      gl.bindBuffer(gl.ARRAY_BUFFER, buffer);
      const stride = 9 * 4;
      gl.enableVertexAttribArray(loc.pos);
      gl.vertexAttribPointer(loc.pos, 3, gl.FLOAT, false, stride, 0);
      gl.enableVertexAttribArray(loc.nrm);
      gl.vertexAttribPointer(loc.nrm, 3, gl.FLOAT, false, stride, 12);
      gl.enableVertexAttribArray(loc.col);
      gl.vertexAttribPointer(loc.col, 3, gl.FLOAT, false, stride, 24);
      gl.drawArrays(gl.TRIANGLES, 0, count);
    }

    _render() {
      if (!this.ok) return;
      const gl = this.gl;
      this._resize();
      gl.viewport(0, 0, this.canvas.width, this.canvas.height);
      gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);

      const aspect = this.canvas.width / this.canvas.height;
      const proj = mat4Perspective(0.73, aspect, 0.1, 100);
      const eye = this._cameraEye();
      const view = mat4LookAt(eye, [0, 0, 0], [0, 1, 0]);
      this._vp = mat4Mul(proj, view);

      gl.useProgram(this.prog);
      gl.uniformMatrix4fv(this.loc.vp, false, this._vp);
      gl.uniform3f(this.loc.light, 0.45, 0.82, 0.55);
      this._drawMesh(this.bondBuf, this.bondCount);
      this._drawMesh(this.atomBuf, this.atomCount);
      this._drawHalo();
    }

    _loop() {
      requestAnimationFrame(this._loop);
      if (this.autoDriver && this.camera.auto) this.camera.yaw += 0.0042;
      this._render();
      if (this.onFrame) { try { this.onFrame(this); } catch (e) { console.error(e); } }
    }

    /* ---------------- 指针交互：轨道 + 拾取 ---------------- */
    _bindPointer() {
      const canvas = this.canvas;
      let dragging = false, lastX = 0, lastY = 0, moved = 0, pointerId = null;
      canvas.style.touchAction = 'none';

      canvas.addEventListener('pointerdown', (e) => {
        dragging = true; pointerId = e.pointerId; moved = 0;
        lastX = e.clientX; lastY = e.clientY;
        try { canvas.setPointerCapture(e.pointerId); } catch (_) {}
      });
      canvas.addEventListener('pointermove', (e) => {
        if (!dragging || e.pointerId !== pointerId) return;
        const dx = e.clientX - lastX, dy = e.clientY - lastY;
        lastX = e.clientX; lastY = e.clientY;
        moved += Math.abs(dx) + Math.abs(dy);
        this.camera.yaw -= dx * 0.0075;
        this.camera.pitch = Math.max(-1.45, Math.min(1.45, this.camera.pitch + dy * 0.0075));
      });
      const end = (e) => {
        if (!dragging) return;
        dragging = false;
        try { canvas.releasePointerCapture(pointerId); } catch (_) {}
        if (moved < 6 && this.onPick) this._pick(e);
      };
      canvas.addEventListener('pointerup', end);
      canvas.addEventListener('pointercancel', () => { dragging = false; });
      canvas.addEventListener('wheel', (e) => {
        e.preventDefault();
        this.camera.dist = Math.max(4.6, Math.min(18, this.camera.dist * Math.exp(e.deltaY * 0.0011)));
      }, { passive: false });
    }

    _pick(e) {
      const rect = this.canvas.getBoundingClientRect();
      const nx = ((e.clientX - rect.left) / rect.width) * 2 - 1;
      const ny = -(((e.clientY - rect.top) / rect.height) * 2 - 1);
      const eye = this._cameraEye();
      const f = C.vnorm(C.vsub([0, 0, 0], eye));
      let up0 = [0, 1, 0];
      if (Math.abs(C.vdot(f, up0)) > 0.999) up0 = [0, 0, 1];
      const right = C.vnorm(C.vcross(f, up0));
      const up = C.vcross(right, f);
      const tan = Math.tan(0.73 / 2);
      const aspect = rect.width / rect.height;
      const dir = C.vnorm(C.vadd(f, C.vadd(
        C.vscale(right, nx * tan * aspect), C.vscale(up, ny * tan))));

      let best = null, bestT = Infinity;
      for (const a of this.scene.atoms) {
        const oc = C.vsub(eye, a.pos);
        const b = C.vdot(oc, dir);
        const cc = C.vdot(oc, oc) - a.radius * a.radius;
        const disc = b * b - cc;
        if (disc < 0) continue;
        const t = -b - Math.sqrt(disc);
        if (t > 0 && t < bestT) { bestT = t; best = a; }
      }
      if (best && this.onPick) this.onPick({ slot: best.slot, atomId: best.atomId, element: best.element });
    }
  }

  root.MoleculeGL = MoleculeGL;
  root.buildMoleculeScene = buildMoleculeScene;
})(typeof self !== 'undefined' ? self : globalThis);

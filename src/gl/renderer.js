// WebGL 渲染层（原生 WebGL1，无第三方依赖）。
// 职责：把场景按各视点离轴渲染进 quilt FBO，再用透镜片元着色器
// 模拟屏幕输出。所有角度/相位的权威公式在 domain/lenticular.js，
// 本文件只负责把同一套配置喂给 GLSL。

import { SCENE_VERT, SCENE_FRAG, QUAD_VERT, LENTICULAR_FRAG } from './shaders.js';
import { tileUVRect } from '../domain/lenticular.js';

// 自带所需 GL 枚举，避免依赖浏览器全局 WebGLRenderingContext（便于 Node 测试）。
const GL = {
  VERTEX_SHADER: 0x8b31, FRAGMENT_SHADER: 0x8b30, COMPILE_STATUS: 0x8b81,
  LINK_STATUS: 0x8b82, ARRAY_BUFFER: 0x8892, STATIC_DRAW: 0x88e4,
  TEXTURE_2D: 0x0de1, RGBA: 0x1908, UNSIGNED_BYTE: 0x1401,
  TEXTURE_MIN_FILTER: 0x2801, TEXTURE_MAG_FILTER: 0x2800,
  TEXTURE_WRAP_S: 0x2802, TEXTURE_WRAP_T: 0x2803,
  NEAREST: 0x2600, CLAMP_TO_EDGE: 0x812f,
  FRAMEBUFFER: 0x8d40, COLOR_ATTACHMENT0: 0x8ce0, FRAMEBUFFER_COMPLETE: 0x8cd5,
  COLOR_BUFFER_BIT: 0x4000, DEPTH_TEST: 0x0b71, TRIANGLES: 0x0004, LINES: 0x0001,
  UNPACK_FLIP_Y_WEBGL: 0x9240,
};

function compile(gl, type, src) {
  const sh = gl.createShader(type);
  gl.shaderSource(sh, src);
  gl.compileShader(sh);
  if (!gl.getShaderParameter(sh, GL.COMPILE_STATUS)) {
    throw new Error('着色器编译失败: ' + gl.getShaderInfoLog(sh));
  }
  return sh;
}

function program(gl, vsSrc, fsSrc) {
  const p = gl.createProgram();
  gl.attachShader(p, compile(gl, GL.VERTEX_SHADER, vsSrc));
  gl.attachShader(p, compile(gl, GL.FRAGMENT_SHADER, fsSrc));
  gl.linkProgram(p);
  if (!gl.getProgramParameter(p, GL.LINK_STATUS)) {
    throw new Error('程序链接失败: ' + gl.getProgramInfoLog(p));
  }
  return p;
}

// 每个像素 3 子像素时的通道编码，与 LENTICULAR_FRAG 的 uSubOrder 对应。
const CHANNEL_CODE = { r: 0, g: 1, b: 2, w: 3 };

export function subOrderCodes(order) {
  return order.split('').map((ch) => CHANNEL_CODE[ch.toLowerCase()] ?? 0);
}

export class LenticularRenderer {
  constructor(canvas) {
    const gl = canvas.getContext('webgl', { antialias: false, preserveDrawingBuffer: true });
    if (!gl) throw new Error('当前浏览器不支持 WebGL');
    this.gl = gl;
    this.sceneProg = program(gl, SCENE_VERT, SCENE_FRAG);
    this.lensProg = program(gl, QUAD_VERT, LENTICULAR_FRAG);
    this.meshes = [];
    this.quilt = null;
    this.diagTexture = null;
    this._initQuad();
    gl.disable(GL.DEPTH_TEST); // 演示场景按深度手工排序，线条与方块混合更可控
  }

  _initQuad() {
    const gl = this.gl;
    const buf = gl.createBuffer();
    gl.bindBuffer(GL.ARRAY_BUFFER, buf);
    gl.bufferData(GL.ARRAY_BUFFER, new Float32Array([-1, -1, 3, -1, -1, 3]), GL.STATIC_DRAW);
    this.quadBuf = buf;
  }

  uploadScene(scene) {
    const gl = this.gl;
    this.meshes = scene.groups.map((g) => {
      const posBuf = gl.createBuffer();
      gl.bindBuffer(GL.ARRAY_BUFFER, posBuf);
      gl.bufferData(GL.ARRAY_BUFFER, g.positions, GL.STATIC_DRAW);
      const colBuf = gl.createBuffer();
      gl.bindBuffer(GL.ARRAY_BUFFER, colBuf);
      gl.bufferData(GL.ARRAY_BUFFER, g.colors, GL.STATIC_DRAW);
      return { mode: g.mode, count: g.positions.length / 3, posBuf, colBuf };
    });
  }

  // 诊断 quilt：每图块一块纯色 + 视点/图块编号 + 边框，编号错位可直接肉眼识别。
  uploadDiagnostic(layout, tileW, tileH) {
    const gl = this.gl;
    const cols = layout.columns, rows = layout.rows;
    const canvas = document.createElement('canvas');
    canvas.width = cols * tileW;
    canvas.height = rows * tileH;
    const ctx = canvas.getContext('2d');
    ctx.fillStyle = '#ff00ff'; // 空格：品红，正常画面中绝不应出现
    ctx.fillRect(0, 0, canvas.width, canvas.height);
    for (let view = 0; view < layout.views; view++) {
      const tile = layout.tileOfView[view];
      const r = Math.floor(tile / cols), c = tile % cols;
      const x = c * tileW, y = r * tileH;
      const hue = Math.round((view / layout.views) * 360);
      ctx.fillStyle = `hsl(${hue},80%,55%)`;
      ctx.fillRect(x, y, tileW, tileH);
      ctx.strokeStyle = '#000';
      ctx.lineWidth = Math.max(2, tileW / 120);
      ctx.strokeRect(x + 2, y + 2, tileW - 4, tileH - 4);
      ctx.fillStyle = '#fff';
      ctx.strokeStyle = '#000';
      ctx.textAlign = 'center';
      ctx.font = `bold ${Math.round(tileH * 0.42)}px system-ui, sans-serif`;
      ctx.strokeText(String(view), x + tileW / 2, y + tileH * 0.52);
      ctx.fillText(String(view), x + tileW / 2, y + tileH * 0.52);
      ctx.font = `${Math.round(tileH * 0.12)}px system-ui, sans-serif`;
      ctx.strokeText(`view ${view} / tile ${tile}`, x + tileW / 2, y + tileH * 0.82);
      ctx.fillText(`view ${view} / tile ${tile}`, x + tileW / 2, y + tileH * 0.82);
    }
    const tex = gl.createTexture();
    gl.bindTexture(GL.TEXTURE_2D, tex);
    // canvas 自上而下绘制（图块行 0 在顶部）；翻转 Y 后图块行 0 落到纹理顶部高 t，
    // 与场景 FBO 的 tileUVRect 朝向一致，且图块内文字在屏幕上保持正向。
    gl.pixelStorei(GL.UNPACK_FLIP_Y_WEBGL, true);
    gl.texImage2D(GL.TEXTURE_2D, 0, GL.RGBA, GL.RGBA, GL.UNSIGNED_BYTE, canvas);
    gl.pixelStorei(GL.UNPACK_FLIP_Y_WEBGL, false);
    gl.texParameteri(GL.TEXTURE_2D, GL.TEXTURE_MIN_FILTER, GL.NEAREST);
    gl.texParameteri(GL.TEXTURE_2D, GL.TEXTURE_MAG_FILTER, GL.NEAREST);
    gl.texParameteri(GL.TEXTURE_2D, GL.TEXTURE_WRAP_S, GL.CLAMP_TO_EDGE);
    gl.texParameteri(GL.TEXTURE_2D, GL.TEXTURE_WRAP_T, GL.CLAMP_TO_EDGE);
    this.diagTexture = tex;
    this.diagSize = [canvas.width, canvas.height];
  }

  // 创建（或按尺寸重建）quilt 离屏目标。
  ensureQuilt(cols, rows, tileW, tileH) {
    const gl = this.gl;
    const w = cols * tileW, h = rows * tileH;
    if (this.quilt && this.quilt.w === w && this.quilt.h === h) return this.quilt;
    if (this.quilt) {
      gl.deleteTexture(this.quilt.tex);
      gl.deleteFramebuffer(this.quilt.fbo);
    }
    const tex = gl.createTexture();
    gl.bindTexture(GL.TEXTURE_2D, tex);
    // 先显式分配并由 clear 初始化全部纹素，保证空格图块也不会是未初始化纹理。
    gl.texImage2D(GL.TEXTURE_2D, 0, GL.RGBA, w, h, 0, GL.RGBA, GL.UNSIGNED_BYTE, null);
    gl.texParameteri(GL.TEXTURE_2D, GL.TEXTURE_MIN_FILTER, GL.NEAREST);
    gl.texParameteri(GL.TEXTURE_2D, GL.TEXTURE_MAG_FILTER, GL.NEAREST);
    gl.texParameteri(GL.TEXTURE_2D, GL.TEXTURE_WRAP_S, GL.CLAMP_TO_EDGE);
    gl.texParameteri(GL.TEXTURE_2D, GL.TEXTURE_WRAP_T, GL.CLAMP_TO_EDGE);
    const fbo = gl.createFramebuffer();
    gl.bindFramebuffer(GL.FRAMEBUFFER, fbo);
    gl.framebufferTexture2D(GL.FRAMEBUFFER, GL.COLOR_ATTACHMENT0, GL.TEXTURE_2D, tex, 0);
    if (gl.checkFramebufferStatus(GL.FRAMEBUFFER) !== GL.FRAMEBUFFER_COMPLETE) {
      throw new Error('quilt 帧缓冲不完整');
    }
    gl.bindFramebuffer(GL.FRAMEBUFFER, null);
    this.quilt = { tex, fbo, w, h, cols, rows, tileW, tileH };
    return this.quilt;
  }

  // 逐视点离轴渲染进 quilt。相机矩阵来自 domain 的 buildCameraArray。
  renderQuilt(cameraArray, layout, tileW, tileH) {
    const gl = this.gl;
    const quilt = this.ensureQuilt(layout.columns, layout.rows, tileW, tileH);
    gl.bindFramebuffer(GL.FRAMEBUFFER, quilt);
    gl.viewport(0, 0, quilt.w, quilt.h);
    // 整张 quilt 统一清屏：所有图块（含空格）都被初始化为确定颜色。
    gl.clearColor(0.06, 0.0, 0.09, 1.0);
    gl.clear(GL.COLOR_BUFFER_BIT);

    gl.useProgram(this.sceneProg);
    const uView = gl.getUniformLocation(this.sceneProg, 'uView');
    const uProj = gl.getUniformLocation(this.sceneProg, 'uProj');
    const aPos = gl.getAttribLocation(this.sceneProg, 'aPosition');
    const aCol = gl.getAttribLocation(this.sceneProg, 'aColor');

    for (let view = 0; view < cameraArray.views; view++) {
      const tile = layout.tileOfView[view];
      const r = Math.floor(tile / layout.columns);
      const c = tile % layout.columns;
      // 图块行号 r=0 在 quilt 顶部；FBO 视口原点在左下。
      gl.viewport(c * tileW, (layout.rows - 1 - r) * tileH, tileW, tileH);

      const cam = cameraArray.cameras[view];
      const viewMat = new Float32Array(16);
      viewMat[0] = 1; viewMat[5] = 1; viewMat[10] = 1; viewMat[15] = 1;
      viewMat[12] = -cam.eye[0]; // 相机仅沿 X 平移，光轴保持平行
      gl.uniformMatrix4fv(uView, false, viewMat);
      gl.uniformMatrix4fv(uProj, false, cam.projection);

      for (const m of this.meshes) {
        gl.bindBuffer(GL.ARRAY_BUFFER, m.posBuf);
        gl.enableVertexAttribArray(aPos);
        gl.vertexAttribPointer(aPos, 3, GL.FLOAT, false, 0, 0);
        gl.bindBuffer(GL.ARRAY_BUFFER, m.colBuf);
        gl.enableVertexAttribArray(aCol);
        gl.vertexAttribPointer(aCol, 3, GL.FLOAT, false, 0, 0);
        gl.drawArrays(m.mode, 0, m.count);
      }
    }
    gl.bindFramebuffer(GL.FRAMEBUFFER, null);
    return quilt;
  }

  /**
   * 透镜输出 / 单视点 / quilt 总览全屏通道。
   * @param {object} opts
   * @param {object} opts.layout      quilt 布局（domain）
   * @param {object} opts.config      透镜与屏幕配置
   * @param {'lens'|'single'|'quilt'} opts.mode
   * @param {number} opts.singleView
   * @param {boolean} [opts.diag]     为 true 时以诊断编号纹理为输入源
   */
  drawOutput(opts) {
    const gl = this.gl;
    const { layout, config, mode } = opts;
    const canvas = gl.canvas;
    gl.bindFramebuffer(GL.FRAMEBUFFER, null);
    gl.viewport(0, 0, canvas.width, canvas.height);
    gl.useProgram(this.lensProg);

    const buf = this.quadBuf;
    const aPos = gl.getAttribLocation(this.lensProg, 'aPos');
    gl.bindBuffer(GL.ARRAY_BUFFER, buf);
    gl.enableVertexAttribArray(aPos);
    gl.vertexAttribPointer(aPos, 2, GL.FLOAT, false, 0, 0);

    const useDiag = opts.diag === true;
    const sourceTex = useDiag ? this.diagTexture : this.quilt.tex;
    const sourceSize = useDiag ? this.diagSize : [this.quilt.w, this.quilt.h];
    gl.activeTexture(GL.TEXTURE0);
    gl.bindTexture(GL.TEXTURE_2D, sourceTex);
    gl.uniform1i(gl.getUniformLocation(this.lensProg, 'uQuilt'), 0);

    const subCount = config.subpixelOrder.length;
    const tileOfView = new Int32Array(16).fill(-1);
    for (let v = 0; v < layout.views; v++) tileOfView[v] = layout.tileOfView[v];
    const subCodes = new Int32Array(4).fill(-1);
    subOrderCodes(config.subpixelOrder).forEach((code, k) => { subCodes[k] = code; });

    const u = (name) => gl.getUniformLocation(this.lensProg, name);
    gl.uniform2f(u('uDisplay'), canvas.width, canvas.height);
    gl.uniform2f(u('uQuiltSize'), sourceSize[0], sourceSize[1]);
    gl.uniform1i(u('uRotation'), config.rotation);
    gl.uniform1f(u('uPitch'), config.pitch);
    gl.uniform1f(u('uSlope'), config.slope);
    gl.uniform1f(u('uCenterPhase'), config.centerPhase);
    gl.uniform1i(u('uViews'), layout.views);
    gl.uniform1i(u('uCols'), layout.columns);
    gl.uniform1i(u('uRows'), layout.rows);
    gl.uniform1i(u('uSubCount'), subCount);
    gl.uniform1iv(u('uTileOfView'), tileOfView);
    gl.uniform1iv(u('uSubOrder'), subCodes);
    const modeCode = { lens: 0, single: 1, quilt: 2 }[mode] ?? 0;
    gl.uniform1i(u('uMode'), modeCode);
    gl.uniform1i(u('uSingleView'), opts.singleView ?? 0);

    gl.drawArrays(GL.TRIANGLES, 0, 3);
  }

  // 读回当前画布像素，供浏览器内自检使用。
  readPixels() {
    const gl = this.gl;
    const { width, height } = gl.canvas;
    const px = new Uint8Array(width * height * 4);
    gl.readPixels(0, 0, width, height, GL.RGBA, GL.UNSIGNED_BYTE, px);
    return { px, width, height };
  }

  readQuiltPixel(tileX, tileY) {
    const gl = this.gl;
    const q = this.quilt;
    const px = new Uint8Array(4);
    gl.bindFramebuffer(GL.FRAMEBUFFER, q.fbo);
    gl.readPixels(tileX, tileY, 1, 1, GL.RGBA, GL.UNSIGNED_BYTE, px);
    gl.bindFramebuffer(GL.FRAMEBUFFER, null);
    return px;
  }
}

// 供自检对照：图块内像素 -> quilt FBO 像素坐标（左下原点）。
export function tilePixelOrigin(layout, tile, tileW, tileH) {
  const r = Math.floor(tile / layout.columns);
  const c = tile % layout.columns;
  return { x: c * tileW, y: (layout.rows - 1 - r) * tileH, w: tileW, h: tileH };
}

export { tileUVRect };

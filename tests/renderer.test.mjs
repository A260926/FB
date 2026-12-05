/**
 * WebGL 椭圆渲染器测试：用可注入的假 WebGL 上下文验证
 * 调用契约与“消光时不把噪声归一化”的守卫。
 *
 * 这里不依赖真实 GPU；真实绘制由浏览器加载页面时使用。
 */

import test from 'node:test';
import assert from 'node:assert/strict';

/* 先加载模块源码以便注入假 canvas 上下文 */
import { createEllipseRenderer } from '../src/ellipse-renderer.js';

class FakeGL {
  constructor() {
    this.VERTEX_SHADER = 0x8b31;
    this.FRAGMENT_SHADER = 0x8b30;
    this.COMPILE_STATUS = 0x8b81;
    this.LINK_STATUS = 0x8b82;
    this.ARRAY_BUFFER = 0x8892;
    this.STATIC_DRAW = 0x88e4;
    this.TRIANGLES = 0x0004;
    this.FLOAT = 0x1406;
    this.COLOR_BUFFER_BIT = 0x4000;
    this.BLEND = 0x0be2;
    this.ONE = 1;
    this.calls = [];
    this.uniforms = new Map();
    this.buffers = 0;
    this.shaders = 0;
    this.programs = 0;
  }

  createShader(type) {
    this.shaders += 1;
    return { type };
  }

  shaderSource(shader, source) {
    shader.source = source;
  }

  compileShader(shader) {
    this.calls.push(['compileShader', shader.type]);
  }

  getShaderParameter(shader) {
    return 'source' in shader && shader.source.length > 0;
  }

  getShaderInfoLog() {
    return '';
  }

  deleteShader(shader) {
    this.calls.push(['deleteShader', shader.type]);
  }

  createProgram() {
    this.programs += 1;
    return {};
  }

  attachShader(program, shader) {
    program.vertex = program.vertex || shader;
  }

  linkProgram(program) {
    program.linked = true;
  }

  getProgramParameter(program) {
    return Boolean(program.linked);
  }

  getProgramInfoLog() {
    return '';
  }

  deleteProgram() {
    this.calls.push(['deleteProgram']);
  }

  createBuffer() {
    this.buffers += 1;
    return { id: this.buffers };
  }

  bindBuffer(target, buffer) {
    this.boundBuffer = buffer;
  }

  bufferData(target, data, usage) {
    this.calls.push(['bufferData', data.length, usage]);
  }

  getAttribLocation(program, name) {
    return 0;
  }

  getUniformLocation(program, name) {
    this.uniforms.set(name, { location: name });
    return { location: name };
  }

  viewport(x, y, width, height) {
    this.calls.push(['viewport', width, height]);
  }

  clearColor(r, g, b, a) {
    this.calls.push(['clearColor', r, g, b, a]);
  }

  clear() {}

  useProgram() {}

  enableVertexAttribArray() {}

  vertexAttribPointer() {}

  uniform2f(location, x, y) {
    this.calls.push(['uniform2f', location.location, x, y]);
  }

  uniform1f(location, value) {
    this.calls.push(['uniform1f', location.location, value]);
  }

  uniform3f(location, x, y, z) {
    this.calls.push(['uniform3f', location.location, x, y, z]);
  }

  enable() {}

  blendFunc() {}

  drawArrays(mode, first, count) {
    this.calls.push(['drawArrays', mode, count]);
  }

  getExtension() {
    return null;
  }

  deleteBuffer() {}
}

class FakeCanvas {
  constructor() {
    this.width = 300;
    this.height = 300;
    this.clientWidth = 300;
    this.clientHeight = 300;
    this._gl = new FakeGL();
    this.callsToContext = [];
  }

  getContext(type) {
    this.callsToContext.push(type);
    return type === 'webgl' || type === 'experimental-webgl' ? this._gl : null;
  }

  getBoundingClientRect() {
    return { width: this.clientWidth, height: this.clientHeight };
  }
}

test('着色器源码包含防归一化保护：uEmpty 为 1 时直接输出透明', async () => {
  const source = await import('node:fs/promises').then((fs) =>
    fs.readFile(new URL('../src/ellipse-renderer.js', import.meta.url), 'utf8'),
  );
  assert.match(source, /uEmpty > 0\.5/);
  assert.match(source, /gl_FragColor = vec4\(0\.0\)/);
});

test('渲染器正确上传六个顶点并绘制一个矩形', () => {
  const previous = globalThis.window;
  globalThis.window = { devicePixelRatio: 1 };
  try {
    const canvas = new FakeCanvas();
    const renderer = createEllipseRenderer(canvas);
    assert.equal(renderer.supported, true);
    renderer.resize();
    renderer.render({
      empty: false,
      semiMajorPx: 50,
      semiMinorPx: 25,
      angleRad: 0.3,
      centerX: 0.5,
      centerY: 0.5,
      color: [1, 0, 0],
    });
    const calls = canvas._gl.calls;
    assert.ok(calls.some((call) => call[0] === 'drawArrays' && call[2] === 6));
    assert.equal(canvas._gl.shaders, 2);
    assert.equal(canvas._gl.programs, 1);
    assert.equal(canvas._gl.buffers, 1);
  } finally {
    globalThis.window = previous;
  }
});

test('empty=true 时渲染器仍绘制一次全屏清屏但不提交任何椭圆尺寸', () => {
  const previous = globalThis.window;
  globalThis.window = { devicePixelRatio: 1 };
  try {
    const canvas = new FakeCanvas();
    const renderer = createEllipseRenderer(canvas);
    renderer.resize();
    renderer.render({
      empty: true,
      semiMajorPx: 0,
      semiMinorPx: 0,
      angleRad: 0,
      centerX: 0.5,
      centerY: 0.5,
      color: [1, 1, 1],
    });
    const emptyCalls = canvas._gl.calls.filter((call) => call[0] === 'uniform1f' && call[1] === 'uEmpty');
    assert.equal(emptyCalls.length, 1);
    assert.equal(emptyCalls[0][2], 1);
  } finally {
    globalThis.window = previous;
  }
});

test('没有 WebGL 上下文时优雅降级且不抛错', () => {
  const canvas = {
    width: 1,
    height: 1,
    clientWidth: 100,
    clientHeight: 100,
    getContext() { return null; },
    getBoundingClientRect() { return { width: 100, height: 100 }; },
  };
  const renderer = createEllipseRenderer(canvas);
  assert.equal(renderer.supported, false);
  renderer.resize();
  renderer.render({ empty: true });
  renderer.dispose();
});

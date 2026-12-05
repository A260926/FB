// 轻量 DOM/Canvas/WebGL 模拟：仅用于在 Node 中驱动 src/ui 的真实代码路径。
// 不做像素光栅化，但记录全部绘制调用与参数，足以验证渲染流程与交互接线。

function create2DContext() {
  const calls = [];
  const rec = (name) => (...args) => calls.push({ name, args });
  return {
    calls,
    fillStyle: '',
    strokeStyle: '',
    lineWidth: 1,
    font: '',
    textAlign: '',
    setTransform: rec('setTransform'),
    clearRect: rec('clearRect'),
    fillRect: rec('fillRect'),
    beginPath: rec('beginPath'),
    moveTo: rec('moveTo'),
    lineTo: rec('lineTo'),
    closePath: rec('closePath'),
    fill: rec('fill'),
    stroke: rec('stroke'),
    clip: rec('clip'),
    save: rec('save'),
    restore: rec('restore'),
    arc: rec('arc'),
    fillText: rec('fillText'),
  };
}

export function createCanvas(width = 640, height = 480) {
  const listeners = new Map();
  const canvas = {
    width,
    height,
    clientWidth: width,
    clientHeight: height,
    style: {},
    listeners,
    addEventListener(type, fn) {
      if (!listeners.has(type)) listeners.set(type, []);
      listeners.get(type).push(fn);
    },
    dispatch(type, event) {
      for (const fn of listeners.get(type) || []) fn(event);
    },
    setPointerCapture() {},
    releasePointerCapture() {},
    getBoundingClientRect() {
      return { left: 0, top: 0, width: this.clientWidth, height: this.clientHeight };
    },
    getContext(kind) {
      if (kind === '2d') return this._ctx2d || (this._ctx2d = create2DContext());
      if (kind === 'webgl') return this._gl || (this._gl = createMockGL());
      return null;
    },
  };
  return canvas;
}

// 最小 WebGL 模拟：着色器/程序恒成功，缓冲与绘制调用全部计数。
function createMockGL() {
  const gl = {
    drawCalls: [],
    createShader: () => ({}),
    shaderSource() {},
    compileShader() {},
    getShaderParameter: () => true,
    getShaderInfoLog: () => '',
    createProgram: () => ({}),
    attachShader() {},
    linkProgram() {},
    getProgramParameter: () => true,
    getProgramInfoLog: () => '',
    createBuffer: () => ({}),
    bindBuffer() {},
    bufferData() {},
    getAttribLocation: (_p, name) => (name === 'aPosition' ? 0 : name === 'aNormal' ? 1 : name === 'aColor' ? 2 : 3),
    getUniformLocation: (_p, name) => ({ name }),
    enableVertexAttribArray() {},
    vertexAttribPointer() {},
    enable() {},
    disable() {},
    useProgram() {},
    uniformMatrix4fv() {},
    uniform3fv() {},
    uniform1f() {},
    viewport() {},
    clearColor() {},
    clear() {},
    blendFunc() {},
    drawElements(mode, count) {
      gl.drawCalls.push({ what: 'elements', count });
    },
    drawArrays(mode, first, count) {
      gl.drawCalls.push({ what: 'arrays', mode, first, count });
    },
  };
  // 常量
  const consts = {
    VERTEX_SHADER: 1, FRAGMENT_SHADER: 2, COMPILE_STATUS: 3, LINK_STATUS: 4,
    ARRAY_BUFFER: 5, ELEMENT_ARRAY_BUFFER: 6, STATIC_DRAW: 7, DYNAMIC_DRAW: 8,
    FLOAT: 9, TRIANGLES: 10, DEPTH_TEST: 11, CULL_FACE: 12, BLEND: 13,
    COLOR_BUFFER_BIT: 14, DEPTH_BUFFER_BIT: 15, SRC_ALPHA: 16, ONE_MINUS_SRC_ALPHA: 17,
    POINTS: 18, LINE_STRIP: 19, UNSIGNED_SHORT: 20,
  };
  Object.assign(gl, consts);
  return gl;
}

export function installWindow() {
  globalThis.window = { devicePixelRatio: 1, addEventListener() {}, confirm: () => true, alert() {} };
}

function createElement(tag) {
  return {
    tag,
    innerHTML: '',
    textContent: '',
    value: '',
    dataset: {},
    style: {},
    href: '',
    download: '',
    files: [],
    classList: { add() {}, remove() {}, toggle() {} },
    listeners: {},
    addEventListener(type, fn) {
      (this.listeners[type] || (this.listeners[type] = [])).push(fn);
    },
    dispatch(type, event) {
      for (const fn of this.listeners[type] || []) fn(event);
    },
    appendChild() {},
    click() {},
  };
}

// 最小 document：按 id 返回元素，两个 canvas id 返回模拟画布。
export function createDocument(canvasGl, canvas2d) {
  const els = new Map();
  const get = (id) => {
    if (!els.has(id)) {
      if (id === 'gl') return canvasGl;
      if (id === 'canvas2d') return canvas2d;
      els.set(id, createElement('div'));
    }
    return els.get(id);
  };
  return {
    getElementById: get,
    createElement,
    querySelectorAll: () => [],
    body: createElement('body'),
  };
}

export function createLocalStorage() {
  const m = new Map();
  return {
    getItem: (k) => (m.has(k) ? m.get(k) : null),
    setItem: (k, v) => m.set(k, v),
    removeItem: (k) => m.delete(k),
    _data: m,
  };
}

export function installBrowserMocks(fixture, { document, localStorage }) {
  globalThis.document = document;
  globalThis.localStorage = localStorage;
  globalThis.fetch = async () => ({ ok: true, status: 200, json: async () => fixture });
  globalThis.Blob = class {
    constructor(parts) { this.parts = parts; }
  };
  globalThis.URL = { createObjectURL: () => 'blob:mock', revokeObjectURL() {} };
  globalThis.setTimeout = (fn) => fn();
}


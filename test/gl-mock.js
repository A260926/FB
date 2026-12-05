// 录制式 WebGL1 mock：不做真实光栅化，只记录渲染器的 GL 调用序列，
// 供 Node 下验证视口/图块映射、清屏保护、uniform 打包等 CPU 侧行为。
// 像素级正确性由浏览器内真 WebGL 自检（selfcheck.html）覆盖。

export const GL_CONSTANTS = {
  VERTEX_SHADER: 0x8b31, FRAGMENT_SHADER: 0x8b30, COMPILE_STATUS: 0x8b81,
  LINK_STATUS: 0x8b82, ARRAY_BUFFER: 0x8892, STATIC_DRAW: 0x88e4,
  TEXTURE_2D: 0x0de1, RGBA: 0x1908, UNSIGNED_BYTE: 0x1401,
  TEXTURE_MIN_FILTER: 0x2801, TEXTURE_MAG_FILTER: 0x2800,
  TEXTURE_WRAP_S: 0x2802, TEXTURE_WRAP_T: 0x2803,
  NEAREST: 0x2600, CLAMP_TO_EDGE: 0x812f,
  FRAMEBUFFER: 0x8d40, COLOR_ATTACHMENT0: 0x8ce0, FRAMEBUFFER_COMPLETE: 0x8cd5,
  COLOR_BUFFER_BIT: 0x4000, DEPTH_TEST: 0x0b71, TRIANGLES: 4, LINES: 1,
  UNPACK_FLIP_Y_WEBGL: 0x9240,
};

export function createMockCanvas(width = 480, height = 270) {
  const calls = [];
  const textures = new Map();
  const framebuffers = new Map();
  const buffers = [];
  let idSeq = 0;
  const state = {
    viewports: [], clearCalls: [], draws: [], uniforms: {}, uniformHistory: {},
    currentFbo: null, textureAllocs: [], fboTextureHooks: [],
  };

  const record = (kind, name, value) => {
    state.uniforms[name] = value; // 最新值
    (state.uniformHistory[name] ??= []).push(value);
  };

  const gl = {
    canvas: null,
    ...GL_CONSTANTS,
    calls, state, textures, framebuffers,
    createShader: () => ({ id: ++idSeq }),
    shaderSource: (sh, src) => { sh.src = src; },
    compileShader: () => {},
    getShaderParameter: () => true,
    getShaderInfoLog: () => '',
    createProgram: () => ({ id: ++idSeq }),
    attachShader: () => {},
    linkProgram: () => {},
    getProgramParameter: () => true,
    getProgramInfoLog: () => '',
    createBuffer: () => { const b = { id: ++idSeq }; buffers.push(b); return b; },
    bindBuffer: () => {},
    bufferData: (target, data) => { calls.push(['bufferData', data.length]); },
    createTexture: () => { const t = { id: ++idSeq }; textures.set(t.id, t); return t; },
    bindTexture: () => {},
    pixelStorei: () => {},
    texImage2D: (...args) => {
      // 两种重载：9 参数显式尺寸（source 为 null）或 6 参数 DOM 源。
      let w, h, source;
      if (args.length === 9) {
        [, , , w, h, , , , source] = args;
      } else {
        source = args[5];
        w = source.width; h = source.height;
      }
      // 记录每次纹素分配：source 为 null 表示显式分配（未初始化需靠 clear 兜底）
      state.textureAllocs.push({ w, h, initialized: source !== null });
      calls.push(['texImage2D', w, h, source === null ? 'null' : 'source']);
    },
    texParameteri: () => {},
    createFramebuffer: () => { const f = { id: ++idSeq }; framebuffers.set(f.id, f); return f; },
    bindFramebuffer: (target, fbo) => { state.currentFbo = fbo; calls.push(['bindFramebuffer', fbo ? fbo.id : null]); },
    framebufferTexture2D: (target, attach, texTarget, tex) => { state.fboTextureHooks.push(tex.id); },
    checkFramebufferStatus: () => GL_CONSTANTS.FRAMEBUFFER_COMPLETE,
    useProgram: (p) => { calls.push(['useProgram', p.id]); },
    getUniformLocation: (p, name) => ({ name }),
    getAttribLocation: (p, name) => name === 'aPosition' ? 0 : name === 'aColor' ? 1 : name === 'aPos' ? 2 : 3,
    enableVertexAttribArray: () => {},
    vertexAttribPointer: () => {},
    activeTexture: () => {},
    viewport: (x, y, w, h) => { state.viewports.push({ x, y, w, h }); calls.push(['viewport', x, y, w, h]); },
    clearColor: (r, g, b, a) => { calls.push(['clearColor', r, g, b, a]); },
    clear: (mask) => { state.clearCalls.push({ fbo: state.currentFbo?.id ?? null, viewport: state.viewports.at(-1) }); },
    disable: () => {},
    drawArrays: (mode, first, count) => {
      state.draws.push({ mode, count, fbo: state.currentFbo?.id ?? null, viewport: state.viewports.at(-1) });
    },
    uniform1i: (loc, v) => { record('uniform1i', loc.name, v); },
    uniform1f: (loc, v) => { record('uniform1f', loc.name, v); },
    uniform2f: (loc, a, b) => { record('uniform2f', loc.name, [a, b]); },
    uniformMatrix4fv: (loc, transpose, m) => { record('matrix4', loc.name, new Float32Array(m)); },
    uniform1iv: (loc, arr) => { record('uniform1iv', loc.name, Array.from(arr)); },
    readPixels: (x, y, w, h, fmt, type, out) => {
      for (let i = 0; i < out.length; i++) out[i] = (i + x + y) % 256;
    },
    deleteTexture: (t) => { textures.delete(t.id); },
    deleteFramebuffer: (f) => { framebuffers.delete(f.id); },
  };

  const canvas = { width, height, getContext: () => gl };
  gl.canvas = canvas;
  return { canvas, gl, state };
}

// 最小 document mock，供 uploadDiagnostic 使用 2D canvas 生成编号图。
export function installMockDocument() {
  const noop = () => {};
  const ctx2d = new Proxy({}, {
    get: (t, prop) => {
      if (prop === 'measureText') return () => ({ width: 10 });
      return typeof prop === 'string' ? noop : undefined;
    },
    set: () => true,
  });
  const created = [];
  globalThis.document = {
    createElement: (tag) => {
      const el = { tag, width: 0, height: 0, getContext: () => ctx2d };
      created.push(el);
      return el;
    },
  };
  return created;
}

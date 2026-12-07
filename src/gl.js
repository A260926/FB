// WebGL2 plumbing. One context per panel keeps readback simple: the frozen
// pixel pass renders into the parallax panel's own canvas.

import { VERT, FRAG } from './glsl.js';

function compile(gl, type, source) {
  const sh = gl.createShader(type);
  gl.shaderSource(sh, source);
  gl.compileShader(sh);
  if (!gl.getShaderParameter(sh, gl.COMPILE_STATUS)) {
    const log = gl.getShaderInfoLog(sh);
    gl.deleteShader(sh);
    throw new Error('Shader compile failed: ' + log);
  }
  return sh;
}

export function createGL(canvas) {
  const gl = canvas.getContext('webgl2', {
    antialias: false,
    alpha: false,
    depth: false,
    preserveDrawingBuffer: true,
    powerPreference: 'high-performance',
  });
  if (!gl) throw new Error('WebGL2 unavailable');
  return gl;
}

export function buildProgram(gl) {
  const vs = compile(gl, gl.VERTEX_SHADER, VERT);
  const fs = compile(gl, gl.FRAGMENT_SHADER, FRAG);
  const prog = gl.createProgram();
  gl.attachShader(prog, vs);
  gl.attachShader(prog, fs);
  gl.bindAttribLocation(prog, 0, 'aObjXY');
  gl.linkProgram(prog);
  if (!gl.getProgramParameter(prog, gl.LINK_STATUS)) {
    throw new Error('Program link failed: ' + gl.getProgramInfoLog(prog));
  }
  gl.deleteShader(vs);
  gl.deleteShader(fs);

  const uniforms = {};
  const n = gl.getProgramParameter(prog, gl.ACTIVE_UNIFORMS);
  for (let i = 0; i < n; i++) {
    const info = gl.getActiveUniform(prog, i);
    uniforms[info.name.replace(/\[0\]$/, '')] = gl.getUniformLocation(prog, info.name);
  }
  return { program: prog, uniforms };
}

function createQuad(gl) {
  const vao = gl.createVertexArray();
  gl.bindVertexArray(vao);
  const buf = gl.createBuffer();
  gl.bindBuffer(gl.ARRAY_BUFFER, buf);
  gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-0.5, -0.5, 0.5, -0.5, -0.5, 0.5, 0.5, 0.5]), gl.STATIC_DRAW);
  gl.enableVertexAttribArray(0);
  gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);
  gl.bindVertexArray(null);
  return vao;
}

// Boundary rule is applied explicitly to the marched coordinate in the
// shader (resolveUv). Wrap state is set to match so that coordinates that
// fall outside the half-texel border filter identically on GPU and CPU.
function setTexParams(gl, rule) {
  const wrap = rule === 'repeat' ? gl.REPEAT : gl.CLAMP_TO_EDGE;
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, wrap);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, wrap);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_BASE_LEVEL, 0);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAX_LEVEL, 0);
}

function heightTexture(gl, pattern, rule) {
  const tex = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, tex);
  gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.R8, pattern.res, pattern.res, 0, gl.RED, gl.UNSIGNED_BYTE, pattern.height8);
  setTexParams(gl, rule);
  return tex;
}

function rgbaTexture(gl, data8, res, rule) {
  const tex = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, tex);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, res, res, 0, gl.RGBA, gl.UNSIGNED_BYTE, data8);
  setTexParams(gl, rule);
  return tex;
}

export function makePanelContext(canvas, bundle) {
  const gl = createGL(canvas);
  const ctx = {
    gl,
    program: buildProgram(gl),
    vao: createQuad(gl),
    heightTex: heightTexture(gl, bundle, bundle.sampler.rule),
    albedoTex: rgbaTexture(gl, bundle.albedo8, bundle.res, bundle.sampler.rule),
    normalTex: rgbaTexture(gl, bundle.normal8, bundle.res, bundle.sampler.rule),
  };
  return ctx;
}

export function replacePanelTextures(ctx, bundle) {
  const { gl } = ctx;
  for (const t of [ctx.heightTex, ctx.albedoTex, ctx.normalTex]) gl.deleteTexture(t);
  ctx.heightTex = heightTexture(gl, bundle, bundle.sampler.rule);
  ctx.albedoTex = rgbaTexture(gl, bundle.albedo8, bundle.res, bundle.sampler.rule);
  ctx.normalTex = rgbaTexture(gl, bundle.normal8, bundle.res, bundle.sampler.rule);
}

function uploadUniforms(gl, ctx, scene, mode) {
  const { program, uniforms: u } = ctx.program;
  gl.useProgram(program);

  gl.uniformMatrix4fv(u.uViewProj, false, scene.viewProj);
  gl.uniform3f(u.uScale, scene.scale[0], scene.scale[1], scene.scale[2]);
  gl.uniform3f(u.uWorldToObj, 1 / scene.scale[0], 1 / scene.scale[1], 1 / scene.scale[2]);
  gl.uniform3f(u.uCamWorld, scene.eye[0], scene.eye[1], scene.eye[2]);
  gl.uniform3f(u.uLightDirWorld, scene.lightDir[0], scene.lightDir[1], scene.lightDir[2]);
  gl.uniform3f(u.uLightColor, scene.lightColor[0], scene.lightColor[1], scene.lightColor[2]);

  gl.uniform1i(u.uMode, mode);
  gl.uniform1i(u.uRule, scene.rule === 'repeat' ? 1 : 0);
  gl.uniform1i(u.uMaxSteps, scene.params.maxSteps);
  gl.uniform1i(u.uRefineIters, scene.params.refineIters);
  gl.uniform1i(u.uShadowSteps, scene.params.shadowSteps);
  gl.uniform1f(u.uHeightScale, scene.hs);
  gl.uniform1f(u.uTexel, 1 / scene.res);
  gl.uniform1i(u.uOcclusionOn, scene.occlusionOn ? 1 : 0);
  gl.uniform1i(u.uHighlightOcclusion, scene.highlightOcclusion ? 1 : 0);

  gl.activeTexture(gl.TEXTURE0);
  gl.bindTexture(gl.TEXTURE_2D, ctx.heightTex);
  gl.uniform1i(u.uHeight, 0);
  gl.activeTexture(gl.TEXTURE1);
  gl.bindTexture(gl.TEXTURE_2D, ctx.albedoTex);
  gl.uniform1i(u.uAlbedo, 1);
  gl.activeTexture(gl.TEXTURE2);
  gl.bindTexture(gl.TEXTURE_2D, ctx.normalTex);
  gl.uniform1i(u.uNormal, 2);
}

function drawQuad(gl, ctx, clearColor) {
  gl.clearColor(clearColor[0], clearColor[1], clearColor[2], 1);
  gl.clear(gl.COLOR_BUFFER_BIT);
  gl.bindVertexArray(ctx.vao);
  gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  gl.bindVertexArray(null);
}

// Draw a full panel.
export function drawPanel(ctx, scene, mode) {
  const { gl } = ctx;
  const w = gl.drawingBufferWidth, h = gl.drawingBufferHeight;
  gl.viewport(0, 0, w, h);
  gl.disable(gl.SCISSOR_TEST);
  uploadUniforms(gl, ctx, scene, mode);
  drawQuad(gl, ctx, scene.clearColor);
}

// Draw exactly one pixel of the panel (WebGL coords, origin bottom-left).
// The pixel is overwritten by the quad; the rest of the panel is left intact.
export function drawPixel(ctx, scene, mode, px, py) {
  const { gl } = ctx;
  const w = gl.drawingBufferWidth, h = gl.drawingBufferHeight;
  gl.viewport(0, 0, w, h);
  gl.scissor(px, py, 1, 1);
  gl.enable(gl.SCISSOR_TEST);
  uploadUniforms(gl, ctx, scene, mode);
  gl.bindVertexArray(ctx.vao);
  gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  gl.bindVertexArray(null);
  gl.disable(gl.SCISSOR_TEST);
}

export function readPixel(ctx, px, py) {
  const buf = new Uint8Array(4);
  ctx.gl.readPixels(px, py, 1, 1, ctx.gl.RGBA, ctx.gl.UNSIGNED_BYTE, buf);
  return [buf[0], buf[1], buf[2], buf[3]];
}

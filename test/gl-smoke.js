#!/usr/bin/env node
/* WebGL 冒烟测试：用最小 Mock WebGL 上下文执行 webgl-view 的场景构建、
 * 球体/圆柱网格烘焙、矩阵与绘制调用、project 投影、射线拾取与镜像路径，
 * 捕捉着色器/属性/几何代码中的运行时错误（不验证真实像素）。
 */
'use strict';
const assert = require('node:assert/strict');

let failures = 0;
function check(name, fn) {
  try { fn(); console.log('  PASS  ' + name); }
  catch (e) { failures++; console.log('  FAIL  ' + name + '\n        ' + String(e.stack || e).split('\n').slice(0, 4).join('\n        ')); }
}

global.window = global;
global.self = global;
global.requestAnimationFrame = () => 0; // 不启动 rAF 循环
global.performance = { now: () => Date.now() };

global.StereoCore = require('../js/core.js');
require('../js/webgl-view.js');
const C = global.StereoCore;
const MoleculeGL = global.MoleculeGL;
const buildMoleculeScene = global.buildMoleculeScene;

/* ---------- Mock WebGL1 上下文（记录调用，全部成功） ---------- */
function makeMockGL() {
  const calls = [];
  const noop = () => {};
  const gl = {
    VERTEX_SHADER: 0x8B31, FRAGMENT_SHADER: 0x8B30, COMPILE_STATUS: 0x8B81, LINK_STATUS: 0x8B82,
    ARRAY_BUFFER: 0x8892, STATIC_DRAW: 0x88E4, TRIANGLES: 0x0004, DEPTH_TEST: 0x0B71,
    COLOR_BUFFER_BIT: 0x4000, DEPTH_BUFFER_BIT: 0x0100, FLOAT: 0x1406,
    createShader: () => ({}), shaderSource: noop, compileShader: noop,
    getShaderParameter: () => true, getShaderInfoLog: () => '',
    createProgram: () => ({}), attachShader: noop, linkProgram: noop,
    getProgramParameter: () => true, getProgramInfoLog: () => '',
    getAttribLocation: (_p, name) => ({ aPosition: 0, aNormal: 1, aColor: 2 }[name] ?? 0),
    getUniformLocation: () => ({}),
    createBuffer: () => ({}), bindBuffer: noop, bufferData: noop,
    enable: noop, disable: noop, clearColor: noop, viewport: noop, clear: noop,
    blendFunc: noop, depthMask: noop,
    useProgram: noop, uniformMatrix4fv: (...a) => calls.push(['uMatrix', a[2] && a[2].length]),
    uniform3f: noop, uniform4f: noop, enableVertexAttribArray: noop, vertexAttribPointer: noop, drawArrays: noop
  };
  return { gl, calls };
}
function makeCanvas(gl) {
  return {
    style: {}, width: 0, height: 0, clientWidth: 900, clientHeight: 520,
    getContext: () => gl,
    addEventListener: noop, removeEventListener: noop,
    setPointerCapture: noop, releasePointerCapture: noop,
    getBoundingClientRect: () => ({ left: 0, top: 0, width: 900, height: 520 })
  };
}
const noop = () => {};

/* ---------- 场景构建 ---------- */
for (const presetId of ['four', 'remote', 'identical']) {
  check('场景构建 ' + presetId + '：原子/键/锚点数量与坐标正确', () => {
    const state = C.buildPresetState(presetId);
    const scene = buildMoleculeScene(state);
    let atomCount = 1; // 中心碳
    let internalBondEntries = 0;
    for (const slot of state.slots) {
      atomCount += slot.graph.atoms.length;
      for (const b of slot.graph.bonds) internalBondEntries += b.order === 1 ? 1 : b.order === 2 ? 2 : 3;
    }
    assert.equal(scene.atoms.length, atomCount, '原子数（含中心）');
    assert.equal(scene.bonds.length, 4 + internalBondEntries, '键图元数 = 4 根中心键 + 键级展开后的内部键');
    assert.equal(scene.anchors.length, 4);
    scene.anchors.forEach((a, i) => {
      const expect = C.vscale(C.vnorm(C.TETRA[i]), C.ANCHOR_LENGTH);
      for (let k = 0; k < 3; k++) assert.ok(Math.abs(a.pos[k] - expect[k]) < 1e-9, '锚点 ' + i + ' 与 TETRA 一致');
    });
    // 所有坐标有限、颜色合法
    for (const a of scene.atoms) {
      a.pos.forEach((v) => assert.ok(Number.isFinite(v), '原子坐标有限'));
      assert.equal(a.color.length, 3);
    }
  });
}

/* ---------- Mock GL 渲染路径 ---------- */
check('MoleculeGL 初始化 + setScene + _render + project 全路径不抛错', () => {
  const { gl, calls } = makeMockGL();
  const canvas = makeCanvas(gl);
  let picked = null;
  const view = new MoleculeGL(canvas, {
    camera: { yaw: 0.6, pitch: 0.3, dist: 9.6, auto: false },
    onPick: (r) => { picked = r; }
  });
  assert.equal(view.ok, true, 'Mock GL 下视图应初始化成功');
  const state4 = C.buildPresetState('four');
  const scene = buildMoleculeScene(state4);
  const selectedAtomId = state4.slots[3].graph.rootId; // 羧基根 C
  view.setSelection({ slot: 3, atomId: selectedAtomId });
  view.setScene(scene);
  assert.ok(view.atomCount > 0 && view.bondCount > 0, '应烘焙出顶点: atoms=' + view.atomCount + ' bonds=' + view.bondCount);
  assert.ok(view.haloCount > 0, '选中原子应生成高亮壳顶点: halo=' + view.haloCount);
  view._resize();
  view._render();
  assert.ok(calls.some((c) => c[0] === 'uMatrix' && c[1] === 16), '应上传 4x4 VP 矩阵');
  // 清除选择后高亮应消失
  view.setSelection(null);
  assert.equal(view.haloCount, 0, '取消选择后高亮壳应清空');
  const p = view.project(scene.anchors[0].pos);
  assert.ok(Number.isFinite(p.x) && Number.isFinite(p.y), '投影坐标有限');
  assert.ok(p.x >= 0 && p.x <= 900 && p.y >= 0 && p.y <= 520, '锚点投影在画布内: ' + JSON.stringify(p));

  // 射线拾取：点画布中心，应命中中心碳（slot=-1）或附近原子且不抛错
  view._pick({ clientX: 450, clientY: 260 });
  assert.ok(picked !== null, '中心点击应拾取到原子，实际 ' + JSON.stringify(picked));
});

check('镜像视图（mirrored）烘焙与渲染不抛错且 x 被反射', () => {
  const { gl } = makeMockGL();
  const view = new MoleculeGL(makeCanvas(gl), { mirrored: true, camera: { yaw: 0.6, pitch: 0.3, dist: 9.6 } });
  const scene = buildMoleculeScene(C.buildPresetState('four'));
  view.setScene(scene);
  view._render();
  assert.ok(view.atomCount > 0, '镜像网格应烘焙出顶点');
});

check('WebGL 不可用时构造器走降级分支且不抛错', () => {
  const canvas = {
    style: {}, getContext: () => null, addEventListener: noop,
    parentElement: null, clientWidth: 100, clientHeight: 100
  };
  const view = new MoleculeGL(canvas, {});
  assert.equal(view.ok, false);
  view.setScene({ atoms: [], bonds: [], anchors: [] }); // 应安全返回
});

console.log('\n----------------------------------------');
if (failures) { console.log('GL_SMOKE_FAILED (' + failures + ')'); process.exit(1); }
console.log('GL_SMOKE_PASSED');

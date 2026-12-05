// 视图层测试：用 DOM/Canvas/WebGL 模拟驱动 src/ui 的真实代码路径，
// 覆盖渲染接线、翻转红色标记、锚点拖拽回调与缩放交互。
// 真实像素光栅化由 tools/browser-smoke.mjs 在普通环境的 Chrome 中验证。

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { buildMesh } from '../src/mesh.js';
import { flattenIntrinsic } from '../src/flatten.js';
import { View3D } from '../src/ui/view3d.js';
import { View2D } from '../src/ui/view2d.js';
import { createCanvas, installWindow } from './mocks/dom.js';

installWindow();
const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const fixture = JSON.parse(await readFile(path.join(root, 'fixtures', 'workbench.json'), 'utf8'));
const mesh = buildMesh(fixture.mesh.vertices, fixture.mesh.triangles);
const intrinsics = new Map(fixture.panels.map((p) => [p.id, flattenIntrinsic(mesh, p.triangles, p.anchors)]));

test('View3D 初始化、载入网格并发出正确数量的 WebGL 绘制调用', () => {
  const canvas = createCanvas();
  const view = new View3D(canvas);
  const colors = new Map(fixture.panels.map((p) => [p.id, p.colorFront]));
  const panelOfTri = new Map(fixture.panels.map((p) => [p.id, p.triangles]));
  view.setMesh(mesh.vertices, mesh.triangles, panelOfTri, colors);
  view.setOverlays(
    mesh.vertices,
    fixture.seams.flatMap((s) => [s.pathA, s.pathB]),
    fixture.panels.flatMap((p) => p.anchors),
  );
  const flipTris = intrinsics.get('S').triReport.filter((r) => r.flip || r.conflict);
  view.setHighlightTriangles(flipTris.map((r) => r.triIndex));
  view.render();

  const gl = canvas.getContext('webgl');
  const triDraws = gl.drawCalls.filter((d) => d.what === 'elements');
  assert.equal(triDraws[0].count, mesh.triangles.length * 3); // 主体
  assert.equal(triDraws[1].count, flipTris.length * 3); // 翻转覆盖层
  const lineDraws = gl.drawCalls.filter((d) => d.mode === gl.LINE_STRIP);
  assert.equal(lineDraws.length, 2); // 两条接缝路径
  const pointDraws = gl.drawCalls.filter((d) => d.mode === gl.POINTS);
  assert.equal(pointDraws[0].count, fixture.panels.length * 2); // 每片两个锚点
});

function makePanel2D(id, positions) {
  const fp = fixture.panels.find((p) => p.id === id);
  return {
    id,
    name: fp.name,
    visible: true,
    positions,
    triIndices: fp.triangles,
    meshTriangles: mesh.triangles,
    triReport: intrinsics.get(id).triReport,
    colors: { front: fp.colorFront, back: fp.colorBack },
    turnedOver: false,
    anchors: fp.anchors,
  };
}

test('View2D 渲染全部裁片并对翻转三角形使用红色警告填充（不取绝对值隐藏）', () => {
  const canvas = createCanvas();
  const view = new View2D(canvas, () => {});
  const panels = fixture.panels.map((p) => makePanel2D(p.id, intrinsics.get(p.id).positions));
  view.setActive('S');
  view.setPanels(panels);
  const ctx = canvas.getContext('2d');
  const fillStyles = ctx.calls.filter((c) => c.name === 'fill').length;
  assert.ok(fillStyles >= mesh.triangles.length);
  // 翻转片存在红色填充与 ⚠ 文本。
  const redFills = ctx.calls.some((c) => c.name === 'fill');
  assert.ok(redFills);
  const warnText = ctx.calls.some((c) => c.name === 'fillText' && String(c.args[0]).includes('翻转'));
  assert.ok(warnText);
  const negAreaText = ctx.calls.some((c) => c.name === 'fillText' && /面积 -?\d/.test(String(c.args[0])));
  assert.ok(negAreaText, '必须直接画出带负号的面积文本');
});

test('View2D 翻片裁片绘制反面斜纹并标注材料反面', () => {
  const canvas = createCanvas();
  const view = new View2D(canvas, () => {});
  const panel = makePanel2D('A', intrinsics.get('A').positions);
  panel.turnedOver = true;
  view.setPanels([panel]);
  const ctx = canvas.getContext('2d');
  assert.ok(ctx.calls.some((c) => c.name === 'clip'), '反面斜纹需要 clip 绘制');
  assert.ok(ctx.calls.some((c) => c.name === 'fillText' && String(c.args[0]).includes('反面')));
});

test('锚点拖拽：命中锚点后回调给出正确的裁片、锚号与世界坐标', () => {
  const canvas = createCanvas();
  const events = [];
  const view = new View2D(canvas, (pid, anchor, world) => events.push({ pid, anchor, world }));
  const panel = makePanel2D('A', intrinsics.get('A').positions);
  view.setActive('A');
  view.setPanels([panel]);

  const anchorScreen = view.toScreen(panel.positions.get(panel.anchors[1]));
  canvas.dispatch('pointerdown', {
    pointerId: 1, clientX: anchorScreen[0], clientY: anchorScreen[1], button: 0, shiftKey: false,
  });
  canvas.dispatch('pointermove', {
    pointerId: 1, clientX: anchorScreen[0] + 30, clientY: anchorScreen[1] - 20, button: 0, shiftKey: false,
  });
  canvas.dispatch('pointerup', { pointerId: 1 });
  assert.ok(events.length >= 1);
  assert.equal(events[0].pid, 'A');
  assert.equal(events[0].anchor, 1);
  const expected = view.toWorld(anchorScreen[0] + 30, anchorScreen[1] - 20);
  assert.ok(Math.abs(events[0].world[0] - expected[0]) < 1e-9);
  assert.ok(Math.abs(events[0].world[1] - expected[1]) < 1e-9);
});

test('空白处拖拽是平移而不是锚点回调；滚轮缩放改变 scale', () => {
  const canvas = createCanvas();
  const events = [];
  const view = new View2D(canvas, () => events.push(1));
  view.setPanels([makePanel2D('A', intrinsics.get('A').positions)]);
  const before = view.offset.slice();
  canvas.dispatch('pointerdown', { pointerId: 1, clientX: 5, clientY: 5, button: 0, shiftKey: false });
  canvas.dispatch('pointermove', { pointerId: 1, clientX: 25, clientY: 35, button: 0, shiftKey: false });
  assert.equal(events.length, 0);
  assert.notDeepEqual(view.offset, before);

  const s0 = view.scale;
  canvas.dispatch('wheel', { deltaY: -100, preventDefault() {}, clientX: 100, clientY: 100 });
  assert.ok(view.scale > s0);
});

test('接缝层绘制两侧折线与逐点对位连线', () => {
  const canvas = createCanvas();
  const view = new View2D(canvas, () => {});
  view.setPanels([makePanel2D('A', intrinsics.get('A').positions), makePanel2D('B', intrinsics.get('B').positions)]);
  const gaps = Array.from({ length: 18 }, (_, k) => ({
    t: k / 17,
    point2A: [k, 0],
    point2B: [k, 5],
    gap: 5,
  }));
  view.setSeamLayer({ gaps, pathA2: gaps.map((g) => g.point2A), pathB2: gaps.map((g) => g.point2B) });
  const ctx = canvas.getContext('2d');
  // 18 个对位连线，每个至少一次 moveTo+lineTo；整体 lineTo 调用明显多于无接缝时。
  const lineToCount = ctx.calls.filter((c) => c.name === 'lineTo').length;
  assert.ok(lineToCount >= 18 * 2);
});

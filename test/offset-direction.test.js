'use strict';
// 独立测试 1：切缝补偿的偏移方向。
// 核心约定：内部坐标 y 向上、角度逆时针为正；所有轮廓先规范化为 CCW，
// 外边界（包含层级偶数层）向 CCW 右侧 = 几何外部（废料侧）补偿；
// 孔洞（奇数层）向 CCW 左侧 = 孔内（废料侧）补偿。
// 作者绘制顺逆时针不影响结果。
const test = require('node:test');
const assert = require('node:assert/strict');
const C = require('../js/cutlab-core.js');

const L = C.makeLine;
const squareCCW = () => [L(0, 0, 100, 0), L(100, 0, 100, 100), L(100, 100, 0, 100), L(0, 100, 0, 0)];

function boundsOf(points) {
  return points.reduce((b, p) => ({
    minX: Math.min(b.minX, p.x), maxX: Math.max(b.maxX, p.x),
    minY: Math.min(b.minY, p.y), maxY: Math.max(b.maxY, p.y),
  }), { minX: Infinity, maxX: -Infinity, minY: Infinity, maxY: -Infinity });
}

test('补偿量 = 切缝宽度的一半', () => {
  const plan = C.buildPlan({ kerf: 4, contours: [{ id: 'o', segments: squareCCW() }] });
  assert.equal(plan.kerf, 4);
  assert.equal(plan.d, 2);
});

test('CCW 外方形向右（外侧）偏移 d：包围盒向外扩张 d，斜接角点为 (100+d,-d) 等', () => {
  const segs = C.orientCCW(squareCCW());
  const off = C.computeOffset(segs, 1, -1); // side=-1 右侧=外部
  assert.equal(off.selfHits.length, 0);
  const b = boundsOf(off.samples);
  assert.ok(Math.abs(b.minX - (-1)) < 1e-6, 'minX=' + b.minX);
  assert.ok(Math.abs(b.maxX - 101) < 1e-6, 'maxX=' + b.maxX);
  assert.ok(Math.abs(b.minY - (-1)) < 1e-6, 'minY=' + b.minY);
  assert.ok(Math.abs(b.maxY - 101) < 1e-6, 'maxY=' + b.maxY);
  // 斜接角点
  const corners = off.pieces.filter((p) => p.kind === 'line').map((p) => [p.a, p.b]).flat();
  const has = (x, y) => corners.some((p) => Math.abs(p.x - x) < 1e-6 && Math.abs(p.y - y) < 1e-6);
  assert.ok(has(101, -1) || off.samples.some((p) => Math.abs(p.x - 101) < 1e-6 && Math.abs(p.y + 1) < 1e-6));
  assert.ok(off.samples.some((p) => Math.abs(p.x + 1) < 1e-6 && Math.abs(p.y + 1) < 1e-6));
});

test('CCW 外方形向左（内侧）偏移 d：包围盒收缩 d（对照方向）', () => {
  const segs = C.orientCCW(squareCCW());
  const off = C.computeOffset(segs, 1, +1);
  const b = boundsOf(off.samples);
  assert.ok(Math.abs(b.minX - 1) < 1e-6);
  assert.ok(Math.abs(b.maxX - 99) < 1e-6);
  assert.ok(Math.abs(b.minY - 1) < 1e-6);
  assert.ok(Math.abs(b.maxY - 99) < 1e-6);
});

test('作者顺时针绘制的外边界，规划后仍向外补偿，几何与 CCW 一致', () => {
  const cw = C.reverseContour(squareCCW());
  const planCW = C.buildPlan({ kerf: 2, contours: [{ id: 'outer', name: '外', segments: cw }] });
  const nCW = planCW.nodeById.outer;
  assert.equal(nCW.authoredCCW, false);
  assert.equal(nCW.depth, 0);
  assert.equal(nCW.role, 'outer');
  assert.equal(nCW.side, -1, '外边界必须向外侧（CCW 右侧）补偿');
  const bCW = boundsOf(nCW.offset.samples);

  const planCCW = C.buildPlan({ kerf: 2, contours: [{ id: 'outer', name: '外', segments: squareCCW() }] });
  const nCCW = planCCW.nodeById.outer;
  const bCCW = boundsOf(nCCW.offset.samples);
  assert.ok(Math.abs(bCW.minX - bCCW.minX) < 1e-9);
  assert.ok(Math.abs(bCW.maxX - bCCW.maxX) < 1e-9);
  assert.ok(Math.abs(bCW.minY - bCCW.minY) < 1e-9);
  assert.ok(Math.abs(bCW.maxY - bCCW.maxY) < 1e-9);
  assert.equal(nCW.offset.selfHits.length, 0);
});

test('圆形外边界向外补偿：同心圆弧半径 r+d', () => {
  const doc = {
    kerf: 4,
    contours: [C.circleContour('outer', '圆板', 50, 50, 50, true)],
  };
  const plan = C.buildPlan(doc);
  const n = plan.nodeById.outer;
  assert.equal(n.side, -1);
  const arc = n.offset.pieces.find((p) => p.kind === 'arc' && !p.joinRole);
  assert.ok(arc, '应有偏移圆弧段');
  assert.ok(Math.abs(arc.r - 52) < 1e-9, '外圆补偿后半径应为 52，实际 ' + arc.r);
  assert.ok(Math.abs(arc.c.x - 50) < 1e-9 && Math.abs(arc.c.y - 50) < 1e-9);
});

test('孔洞向内补偿：即使作者顺时针画圆，偏移半径也是 r-d（方向由包含层级决定）', () => {
  const doc = {
    kerf: 4,
    contours: [
      C.roundedRect('outer', '外板', 0, 0, 200, 200, 10),
      C.circleContour('hole', '圆孔（顺时针）', 100, 100, 40, false),
    ],
  };
  const plan = C.buildPlan(doc);
  assert.deepEqual(plan.order, ['hole', 'outer'], '孔洞必须先于外边界');
  const h = plan.nodeById.hole;
  assert.equal(h.depth, 1);
  assert.equal(h.role, 'hole');
  assert.equal(h.authoredCCW, false, '该孔作者方向为 CW');
  assert.equal(h.side, +1, '孔洞必须向孔内（CCW 左侧）补偿');
  const arc = h.offset.pieces.find((p) => p.kind === 'arc' && !p.joinRole);
  assert.ok(Math.abs(arc.r - 38) < 1e-9, '孔补偿后半径应为 38，实际 ' + arc.r);
  assert.equal(h.offset.selfHits.length, 0);
});

test('双层嵌套：深度奇偶决定补偿方向（0/2 向外，1 向内），与绘制方向无关', () => {
  const plan = C.buildPlan(C.PRESET_DOUBLE_LAYER.doc);
  assert.deepEqual(plan.order, ['inner-nest', 'big-hole', 'outer']);
  assert.equal(plan.nodeById.outer.side, -1);
  assert.equal(plan.nodeById['big-hole'].side, +1);
  assert.equal(plan.nodeById['inner-nest'].side, -1);
  // 大孔作者为 CW，仍按孔洞向内
  assert.equal(plan.nodeById['big-hole'].authoredCCW, false);
  // 内层圆角方向外补偿后包围盒比原始略大
  const nest = plan.nodeById['inner-nest'];
  const ob = C.documentBounds({ contours: [{ id: 'x', segments: nest.rawSegments }] });
  const nb = boundsOf(nest.offset.samples);
  assert.ok(nb.maxX > ob.maxX - 1e-6 || nb.maxX > 108, '内层轮廓向外补偿');
});

test('公开样例 fixtures/sample.json 的顺序约定 hole -> outer 被满足', () => {
  const fs = require('node:fs');
  const path = require('node:path');
  const sample = JSON.parse(fs.readFileSync(path.join(__dirname, '..', 'fixtures', 'sample.json'), 'utf8'));
  const plan = C.buildPlan(sample);
  assert.deepEqual(plan.order, sample.expectedOrder);
  assert.equal(plan.nodeById.hole.side, +1);
  assert.equal(plan.nodeById.outer.side, -1);
});

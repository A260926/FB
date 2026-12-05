'use strict';
// 独立测试 2：几何退化与补偿校验。
// 覆盖：窄槽被切缝吞没（面积翻转/消失）、圆弧半径补偿为负、
// 未闭合轮廓、零长度段、轮廓相交、自交检测器本身，以及正常几何不误报。
const test = require('node:test');
const assert = require('node:assert/strict');
const C = require('../js/cutlab-core.js');

const findKinds = (plan, kind) => plan.issues.filter((i) => i.kind === kind);

test('正常双层示例没有任何 error 级问题', () => {
  const plan = C.buildPlan(C.PRESET_DOUBLE_LAYER.doc);
  assert.equal(plan.stats.errorCount, 0, plan.issues.map((i) => i.message).join('\n'));
  assert.ok(plan.issues.every((i) => i.severity !== 'error'));
  for (const id of plan.order) assert.ok(plan.nodeById[id].pathReady);
});

test('窄槽宽度 <= 切缝宽度时，指出对应轮廓 slot-thin（消失/翻转/自交）', () => {
  const plan = C.buildPlan(C.PRESET_NARROW_SLOT.doc);
  const thinIssues = plan.issues.filter((i) => i.contourIds.includes('slot-thin'));
  assert.ok(thinIssues.length >= 1, '应至少报告 slot-thin 的问题');
  assert.ok(thinIssues.some((i) => ['slot-disappeared', 'offset-self-intersection'].includes(i.kind)),
    '实际问题类型: ' + thinIssues.map((i) => i.kind).join(','));
  assert.ok(thinIssues.every((i) => i.severity === 'error'));
  assert.equal(plan.nodeById['slot-thin'].pathReady, false);
  // 同文档中更宽的槽 slot-ok（宽 10 > 切缝 6）必须正常
  const okIssues = plan.issues.filter((i) => i.contourIds.includes('slot-ok'));
  assert.equal(okIssues.length, 0, '宽槽不应报错: ' + okIssues.map((i) => i.message).join());
  assert.equal(plan.nodeById['slot-ok'].pathReady, true);
});

test('跑道形窄槽补偿后产生可检测的自交点，且问题携带定位点', () => {
  const stadium = {
    id: 'slot', name: '跑道窄槽',
    segments: [
      C.makeLine(10, 28, 110, 28),
      { kind: 'arc', c: { x: 110, y: 26 }, r: 2, a0: Math.PI / 2, da: Math.PI },
      C.makeLine(110, 24, 10, 24),
      { kind: 'arc', c: { x: 10, y: 26 }, r: 2, a0: -Math.PI / 2, da: Math.PI },
    ],
  };
  const plan = C.buildPlan({ kerf: 6, contours: [C.roundedRect('outer', '板', 0, 0, 140, 60, 8), stadium] });
  const n = plan.nodeById.slot;
  assert.ok(n.offset.selfHits.length >= 1, '应检测到补偿自交');
  const iss = findKinds(plan, 'offset-self-intersection')[0];
  assert.ok(iss && iss.contourIds.includes('slot'));
  assert.ok(iss.point && Number.isFinite(iss.point.x));
});

test('小孔半径小于补偿量时圆弧退化（半径变负/塌陷），报告 offset-degenerate', () => {
  const doc = {
    kerf: 4, // d=2 > r=1
    contours: [
      C.roundedRect('outer', '外板', 0, 0, 120, 120, 8),
      C.circleContour('tiny-hole', ' tiny 孔', 60, 60, 1, true),
    ],
  };
  const plan = C.buildPlan(doc);
  const deg = findKinds(plan, 'offset-degenerate');
  assert.ok(deg.length >= 1, '应报告圆弧退化');
  assert.ok(deg[0].contourIds.includes('tiny-hole'));
  assert.equal(plan.nodeById['tiny-hole'].offset.degenerations.length >= 1, true);
  assert.equal(plan.nodeById['tiny-hole'].pathReady, false);
});

test('未闭合轮廓（缺一条边）报告 not-closed 并指向轮廓', () => {
  const open = {
    id: 'open-c', name: '开口框',
    segments: [C.makeLine(0, 0, 100, 0), C.makeLine(100, 0, 100, 100), C.makeLine(100, 100, 0, 100)],
  };
  const plan = C.buildPlan({ kerf: 2, contours: [open] });
  const iss = findKinds(plan, 'not-closed');
  assert.equal(iss.length, 1);
  assert.deepEqual(iss[0].contourIds, ['open-c']);
});

test('零长度线段在解析阶段被拒绝，错误信息带轮廓名/id', () => {
  const doc = {
    kerf: 2,
    contours: [{
      id: 'bad', name: '坏轮廓',
      segments: [{ kind: 'line', a: { x: 5, y: 5 }, b: { x: 5, y: 5 } }],
    }],
  };
  assert.throws(() => C.parseDocument(doc), /坏轮廓|bad/);
});

test('两个相交轮廓报告 contour-intersection 并列出双方', () => {
  const a = C.rectContour('a', '甲', 0, 0, 60, 60);
  const b = C.rectContour('b', '乙', 40, 40, 100, 100); // 与甲重叠相交
  const plan = C.buildPlan({ kerf: 2, contours: [a, b] });
  const iss = findKinds(plan, 'contour-intersection');
  assert.equal(iss.length, 1);
  assert.ok(iss[0].contourIds.includes('a') && iss[0].contourIds.includes('b'));
});

test('自交检测器本身能识别蝴蝶结折线的交叉点', () => {
  const bowtie = [
    { x: 0, y: 0 }, { x: 10, y: 10 }, { x: 10, y: 0 }, { x: 0, y: 10 },
  ];
  const hits = C.polylineSelfHits(bowtie);
  assert.ok(hits.length >= 1);
  const p = hits[0].point;
  assert.ok(Math.abs(p.x - 5) < 1e-6 && Math.abs(p.y - 5) < 1e-6, '交叉点应为 (5,5)，实际 ' + JSON.stringify(p));
});

test('切缝宽度为 0/非法时报告 kerf-invalid，且不产生 NaN 路径', () => {
  const plan = C.buildPlan({ kerf: 0, contours: [{ id: 'o', segments: C.roundedRect('o', 'o', 0, 0, 80, 60, 6).segments }] });
  assert.ok(findKinds(plan, 'kerf-invalid').length >= 1);
  for (const n of plan.nodes) {
    for (const p of n.offset.pieces) {
      if (p.kind === 'line') assert.ok(Number.isFinite(p.a.x) && Number.isFinite(p.b.y));
      else assert.ok(Number.isFinite(p.r) && Number.isFinite(p.c.x));
    }
  }
});

test('跨轮廓补偿后相撞（薄壁）给出 warning 并列出两个轮廓', () => {
  // 嵌套层级中：大孔（depth1）向内缩，孔内偏心内层轮廓（depth2）向外扩，
  // 二者补偿圆半径 50 与 30、圆心距 30，必然相交 -> 环壁被切缝吃掉。
  const doc = {
    kerf: 20, // d=10
    contours: [
      C.roundedRect('outer', '外', 0, 0, 200, 200, 10),
      C.circleContour('hole', '大孔', 100, 100, 60, false),   // 补偿后 r=50
      C.circleContour('nest', '偏心内层', 130, 100, 20, true), // depth2 向外 r=30，圆心距 30
    ],
  };
  const plan = C.buildPlan(doc);
  assert.deepEqual(plan.order, ['nest', 'hole', 'outer']);
  const cross = findKinds(plan, 'offset-cross-contour');
  assert.ok(cross.length >= 1, '应报告补偿后跨轮廓相撞');
  const ids = cross[0].contourIds;
  assert.ok(ids.includes('hole') && ids.includes('nest'), JSON.stringify(ids));
});

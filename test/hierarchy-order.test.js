'use strict';
// 附加测试：包含层级判定（不依赖顺逆时针）与切割顺序（深层 -> 孔洞 -> 承载外边）。
const test = require('node:test');
const assert = require('node:assert/strict');
const C = require('../js/cutlab-core.js');

test('双层示例的包含树与后序切割顺序正确', () => {
  const plan = C.buildPlan(C.PRESET_DOUBLE_LAYER.doc);
  const by = plan.nodeById;
  assert.equal(by.outer.depth, 0);
  assert.equal(by['big-hole'].depth, 1);
  assert.equal(by['inner-nest'].depth, 2);
  assert.equal(by['big-hole'].parentId, 'outer');
  assert.equal(by['inner-nest'].parentId, 'big-hole');
  assert.deepEqual(by.outer.childIds, ['big-hole']);
  assert.deepEqual(by['big-hole'].childIds, ['inner-nest']);
  assert.deepEqual(plan.order, ['inner-nest', 'big-hole', 'outer']);
  // 顺序中每个父轮廓都排在其子轮廓之后（孔洞先于承载它的外边）
  for (const id of plan.order) {
    const n = by[id];
    if (n.parentId) {
      assert.ok(plan.order.indexOf(id) < plan.order.indexOf(n.parentId),
        `${id} 必须先于父轮廓 ${n.parentId} 切割`);
    }
  }
});

test('所有轮廓反向绘制时，层级与顺序不变（ containment 而非 winding）', () => {
  const doc = {
    kerf: 2,
    contours: [
      C.roundedRect('outer', '外', 10, 10, 170, 130, 20),
      C.circleContour('hole', '孔', 90, 70, 36, true),   // 改成 CCW（原示例为 CW）
      C.rectContour('nest', '内层', 72, 52, 108, 88, true), // 反向方
    ],
  };
  // 把 outer 也整体反向（圆角矩形用 reverseContour）
  doc.contours[0] = { ...doc.contours[0], segments: C.reverseContour(doc.contours[0].segments) };
  const plan = C.buildPlan(doc);
  assert.deepEqual(plan.order, ['nest', 'hole', 'outer']);
  assert.equal(plan.nodeById.outer.authoredCCW, false);
  assert.equal(plan.nodeById.hole.authoredCCW, true);
  assert.equal(plan.nodeById.nest.authoredCCW, false);
  assert.equal(plan.nodeById.outer.depth, 0);
  assert.equal(plan.nodeById.hole.depth, 1);
  assert.equal(plan.nodeById.nest.depth, 2);
  assert.equal(plan.stats.errorCount, 0, plan.issues.map((i) => i.message).join('\n'));
});

test('多个互不包含的外边界按文档顺序依次处理，各自的孔先于自身', () => {
  const doc = {
    kerf: 2,
    contours: [
      C.rectContour('a-outer', 'A 板', 0, 0, 80, 80),
      C.rectContour('a-hole', 'A 孔', 20, 20, 60, 60),
      C.rectContour('b-outer', 'B 板', 120, 0, 200, 80),
      C.rectContour('b-hole', 'B 孔', 140, 20, 180, 60),
    ],
  };
  const plan = C.buildPlan(doc);
  assert.deepEqual(plan.order, ['a-hole', 'a-outer', 'b-hole', 'b-outer']);
});

test('bounds 极简输入与 segments 输入得到同一层级结论', () => {
  const viaBounds = C.buildPlan({ kerf: 1, contours: [{ id: 'o', bounds: [0, 0, 100, 100] }, { id: 'h', bounds: [30, 30, 70, 70] }] });
  const viaSegs = C.buildPlan({
    kerf: 1,
    contours: [C.rectContour('o', 'o', 0, 0, 100, 100), C.rectContour('h', 'h', 30, 30, 70, 70)],
  });
  assert.deepEqual(viaBounds.order, ['h', 'o']);
  assert.deepEqual(viaSegs.order, ['h', 'o']);
  assert.equal(viaBounds.nodeById.h.depth, 1);
  assert.equal(viaSegs.nodeById.h.depth, 1);
});

test('教学路径清单包含免责声明且按安全顺序列出步骤', () => {
  const plan = C.buildPlan(C.PRESET_DOUBLE_LAYER.doc);
  const tp = C.buildTeachingPath(plan);
  assert.match(tp.notice, /教学/);
  assert.match(tp.notice, /不.*机器|不是机器控制/);
  assert.deepEqual(tp.steps.map((s) => s.contourId), ['inner-nest', 'big-hole', 'outer']);
  const text = C.buildTeachingText(plan);
  assert.match(text, /仅教学演示，不控制机器/);
  assert.match(text, /inner-nest|双层/);
});

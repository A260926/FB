'use strict';
// 独立测试 3：留桥的物理位置。
// 留桥锚定在【原始轮廓的材料点】上（坐标 + 规范弧长参数），
// 与走刀方向反转、路径点顺序无关；区间相撞按圆周弧长判定（含跨接缝）。
const test = require('node:test');
const assert = require('node:assert/strict');
const C = require('../js/cutlab-core.js');

const squareDoc = (bridges, kerf) => ({
  kerf: kerf || 2,
  defaultBridgeLength: 4,
  contours: [{ id: 'outer', name: '方板', segments: C.rectContour('outer', '方板', 0, 0, 100, 100).segments }],
  bridges,
});

test('留桥点击点被吸附到轮廓边，记录的材料锚点就是边上的物理点', () => {
  const plan = C.buildPlan(squareDoc([{ id: 'b1', contourId: 'outer', x: 50, y: 0.7, len: 4 }]));
  const b = plan.nodeById.outer.bridges[0];
  assert.ok(Math.abs(b.place.point.x - 50) < 1e-6);
  assert.ok(Math.abs(b.place.point.y - 0) < 1e-6);
  assert.ok(Math.abs(b.place.s - 50) < 1e-6, '底边中点弧长应为 50，实际 ' + b.place.s);
  assert.equal(b.place.segIndex, 0);
  // 刀路锚点在补偿后的刀路上：外边界向外 d=1 -> 底边 y=-1
  assert.ok(Math.abs(b.offAnchor.x - 50) < 1e-6);
  assert.ok(Math.abs(b.offAnchor.y - (-1)) < 1e-6);
});

test('圆弧边上的留桥映射到同心补偿圆弧的对应角度', () => {
  const doc = {
    kerf: 2,
    contours: [C.circleContour('outer', '圆板', 50, 50, 50, true)],
    bridges: [{ id: 'bc', contourId: 'outer', x: 100, y: 50, len: 4 }], // 角度 0 的最右点
  };
  const plan = C.buildPlan(doc);
  const b = plan.nodeById.outer.bridges[0];
  assert.ok(Math.abs(b.place.point.x - 100) < 1e-6 && Math.abs(b.place.point.y - 50) < 1e-6);
  assert.ok(Math.abs(b.offAnchor.x - 101) < 1e-6 && Math.abs(b.offAnchor.y - 50) < 1e-6,
    '外圆补偿 r=51，桥锚应在 (101,50)，实际 ' + JSON.stringify(b.offAnchor));
});

test('反转路径顺序（反向走刀）后，留桥仍在同一材料位置', () => {
  const doc = squareDoc([{ id: 'b1', contourId: 'outer', x: 50, y: 0, len: 6 }]);
  const planFwd = C.buildPlan(doc, { reversed: false });
  const nFwd = planFwd.nodeById.outer;
  const bFwd = nFwd.bridges[0];

  // 1) 直接把规范环整体反转，再对同一材料点做最近点吸附
  const reversedSegs = C.reverseContour(nFwd.segs);
  const snapRev = C.closestPointOnContour(reversedSegs, { x: 50, y: 0 });
  const snapFwd = C.closestPointOnContour(nFwd.segs, { x: 50, y: 0 });
  assert.ok(C.dist(snapRev.point, snapFwd.point) < 1e-9, '反转前后锚点世界坐标必须相同');
  assert.ok(Math.abs(snapRev.point.x - 50) < 1e-9 && Math.abs(snapRev.point.y) < 1e-9);

  // 2) 教学路径导出在正/反走刀下，留桥材料锚点完全一致
  const tpFwd = C.buildTeachingPath(planFwd, { reversed: false });
  const tpRev = C.buildTeachingPath(planFwd, { reversed: true });
  const bf = tpFwd.steps[0].bridges[0];
  const br = tpRev.steps[0].bridges[0];
  assert.deepEqual(br.materialAnchor, bf.materialAnchor);
  assert.deepEqual(br.toolPathAnchor, bf.toolPathAnchor);
  assert.equal(br.bridgeLength, bf.bridgeLength);
  assert.equal(tpRev.steps[0].travelDirection, 'reverse');
  assert.equal(tpFwd.steps[0].travelDirection, 'forward');

  // 3) 反向指令序列从闭合接缝点出发（与正向首点同为闭合斜接点）
  const mFwd = tpFwd.steps[0].moves[0];
  const mRev = tpRev.steps[0].moves[0];
  assert.ok(Math.abs(mRev.x - mFwd.x) < 1e-6 && Math.abs(mRev.y - mFwd.y) < 1e-6,
    '正/反路径的闭合起点应相同: fwd=(' + mFwd.x + ',' + mFwd.y + ') rev=(' + mRev.x + ',' + mRev.y + ')');
  // 反向序列中应能找到原正向最后一条指令的端点
  const fwdLast = tpFwd.steps[0].moves[tpFwd.steps[0].moves.length - 1];
  assert.ok(tpRev.steps[0].moves.some((m) => Math.abs(m.x - fwdLast.x) < 1e-6 && Math.abs(m.y - fwdLast.y) < 1e-6));
});

test('同边两个留桥区间重叠 -> bridge-collision 并列出两个桥 id', () => {
  const doc = squareDoc([
    { id: 'b-a', contourId: 'outer', x: 40, y: 0, len: 4 }, // 区间约 [38,42]
    { id: 'b-b', contourId: 'outer', x: 41, y: 0, len: 4 }, // 区间约 [39,43]
  ]);
  const plan = C.buildPlan(doc);
  const iss = plan.issues.filter((i) => i.kind === 'bridge-collision');
  assert.equal(iss.length, 1);
  assert.deepEqual(iss[0].bridgeIds.sort(), ['b-a', 'b-b']);
  assert.ok(plan.nodeById.outer.bridges.every((b) => b.collision));
});

test('不重叠的留桥不报错', () => {
  const doc = squareDoc([
    { id: 'b-a', contourId: 'outer', x: 20, y: 0, len: 4 },
    { id: 'b-b', contourId: 'outer', x: 70, y: 0, len: 4 },
  ]);
  const plan = C.buildPlan(doc);
  assert.equal(plan.issues.filter((i) => i.kind === 'bridge-collision').length, 0);
  assert.equal(plan.stats.errorCount, 0);
});

test('跨闭合接缝的留桥区间按圆周判定：接缝桥与邻近桥相撞', () => {
  const L = 400; // 100x100 方板周长
  // 接缝位于 (0,0)，桥长 6 -> 圆周区间跨 0：[397,400]∪[0,3]
  assert.equal(C.circularIntervalsOverlap(0, 6, 2, 2, L), true, '与 s=2 的桥应在接缝处相撞');
  assert.equal(C.circularIntervalsOverlap(0, 6, 50, 4, L), false, '与 s=50 的桥不应相撞');
  // 规划层面：放在 (0,0) 的跨缝桥与放在 (2,0) 的桥应报相撞
  const doc = squareDoc([
    { id: 'b-seam', contourId: 'outer', x: 0, y: 0, len: 6 },
    { id: 'b-near', contourId: 'outer', x: 2, y: 0, len: 2 },
  ]);
  const plan = C.buildPlan(doc);
  const coll = plan.issues.filter((i) => i.kind === 'bridge-collision');
  assert.equal(coll.length, 1);
  assert.deepEqual(coll[0].bridgeIds.sort(), ['b-near', 'b-seam']);
});

test('跨接缝留桥的渲染切分同时覆盖接缝两侧（bridgeRun 跨 s=0）', () => {
  const doc = C.PRESET_CROSS_SEAM.doc;
  const plan = C.buildPlan(doc);
  const outer = plan.nodeById.outer;
  const seam = outer.bridges.find((b) => b.id === 'b-seam');
  assert.ok(seam, '跨缝示例包含 b-seam');
  const runs = outer.view.runs.bridgeRuns;
  const seamRun = runs[outer.bridges.indexOf(seam)];
  assert.ok(seamRun.length >= 2, '桥段应被采样为多点');
  // 该桥中心 offS≈0，runBetween(-4,4) 得到的点应分布在 y≈-1（补偿后底边）且 x 跨越 14 两侧
  const xs = seamRun.map((p) => p.x);
  assert.ok(Math.min(...xs) < 14 && Math.max(...xs) > 14, '跨缝桥应覆盖接缝点两侧，xs=' + JSON.stringify(xs.map((x) => x.toFixed(1))));
  // 扣除桥区间后切割段数 = 桥数（4 座桥 -> 至多 4 段切路，接缝桥在圆周两侧合并为同一缺口）
  assert.ok(outer.view.runs.cutRuns.length >= 1);
});

test('留桥引用不存在的轮廓 -> bridge-orphan 错误', () => {
  const plan = C.buildPlan(squareDoc([{ id: 'b-x', contourId: 'ghost', x: 0, y: 0, len: 4 }]));
  assert.ok(plan.issues.some((i) => i.kind === 'bridge-orphan' && i.bridgeIds.includes('b-x')));
});

test('碰撞校验在反转文档桥序后结果不变（顺序无关）', () => {
  const mk = (order) => C.buildPlan(squareDoc(order.map((id, i) => ({
    id, contourId: 'outer', x: i === 0 ? 40 : 41, y: 0, len: 4,
  }))));
  const p1 = mk(['b-a', 'b-b']);
  const p2 = mk(['b-b', 'b-a']);
  assert.equal(p1.issues.filter((i) => i.kind === 'bridge-collision').length, 1);
  assert.equal(p2.issues.filter((i) => i.kind === 'bridge-collision').length, 1);
});

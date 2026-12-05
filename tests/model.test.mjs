// tests/model.test.mjs — 领域模型测试：交叉身份、双向归属、待确认点、翻转、分裂/合并次序。
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import {
  applyAction, createModel, getRope,
  traversalMembers, crossingWord, cyclicEquivalent, endpoints,
  PENDING, CONFIRMED,
} from '../app/js/model.mjs';
import { segmentIntersection } from '../app/js/geometry.mjs';

const root = path.join(path.dirname(fileURLToPath(import.meta.url)), '..');

function twoRopesModel() {
  let model = createModel();
  model = applyAction(model, {
    type: 'addRope',
    rope: { name: '甲', color: '#d83931', closed: false, points: [
      { x: 150, y: 80 }, { x: 150, y: 400 }, { x: 450, y: 400 },
    ] },
  });
  model = applyAction(model, {
    type: 'addRope',
    rope: { name: '乙', color: '#1f7a4d', closed: false, points: [
      { x: 60, y: 200 }, { x: 520, y: 200 },
    ] },
  });
  return model;
}

test('几何：线段相交返回参数，相接端点不算穿越', () => {
  const hit = segmentIntersection({ x: 0, y: 0 }, { x: 10, y: 10 }, { x: 0, y: 10 }, { x: 10, y: 0 });
  assert.ok(hit);
  assert.equal(Math.round(hit.x), 5);
  assert.equal(segmentIntersection({ x: 0, y: 0 }, { x: 10, y: 0 }, { x: 20, y: 0 }, { x: 30, y: 0 }), null);
  // 共享端点的 T 接不算穿越
  assert.equal(segmentIntersection({ x: 0, y: 0 }, { x: 10, y: 0 }, { x: 10, y: 0 }, { x: 10, y: 10 }), null);
});

test('新交点是待确认点，且同时属于两根绳的绳段，穿越词显示 ? 而非 O/U', () => {
  const model = twoRopesModel();
  assert.equal(model.crossings.length, 1); // 乙绳横穿甲绳的竖边
  for (const c of model.crossings) {
    assert.equal(c.status, PENDING);
    assert.equal(c.members.length, 2);
    assert.deepEqual([...new Set(c.members.map((m) => m.ropeId))].sort(), [model.ropes[0].id, model.ropes[1].id].sort());
  }
  const word = crossingWord(model, model.ropes[1].id);
  assert.deepEqual(word.map((w) => w.symbol), ['?']);
});

test('确认动作显式指定上穿绳股；交叉在两根绳的沿绳序列中双向归属', () => {
  let model = twoRopesModel();
  const c = model.crossings[0];
  const overMember = c.members.find((m) => m.ropeId === model.ropes[0].id);
  model = applyAction(model, {
    type: 'confirmCrossing', crossingId: c.id,
    overMember: { ropeId: overMember.ropeId, beforePointId: overMember.beforePointId, afterPointId: overMember.afterPointId },
  });
  const after = model.crossings.find((x) => x.id === c.id);
  assert.equal(after.status, CONFIRMED);
  assert.equal(after.overRopeId, model.ropes[0].id);
  assert.equal(after.members.find((m) => m.ropeId === model.ropes[0].id).over, true);
  assert.equal(after.members.find((m) => m.ropeId === model.ropes[1].id).over, false);

  // 双向归属：两根绳的沿绳序列都包含这个交叉
  for (const rope of model.ropes) {
    assert.ok(traversalMembers(model, rope.id).some((e) => e.crossing.id === c.id));
  }
  // 甲绳该股显示 O（上穿），乙绳该股显示 U（下穿）
  assert.equal(crossingWord(model, model.ropes[0].id).find((w) => w.crossingId === c.id).symbol, 'O');
  assert.equal(crossingWord(model, model.ropes[1].id).find((w) => w.crossingId === c.id).symbol, 'U');
});

test('普通拖动整理版面：交叉身份与上下关系保持不变（dragOnly 约定）', () => {
  let model = twoRopesModel();
  const c = model.crossings[0];
  const overMember = c.members.find((m) => m.ropeId === model.ropes[0].id);
  model = applyAction(model, {
    type: 'confirmCrossing', crossingId: c.id,
    overMember: { ropeId: overMember.ropeId, beforePointId: overMember.beforePointId, afterPointId: overMember.afterPointId },
  });
  const before = model.crossings.find((x) => x.id === c.id);
  const beforeOver = before.members.find((m) => m.over);

  // 拖动乙绳的一个端点，交点位置随之移动
  const end = model.ropes[1].points[1];
  model = applyAction(model, { type: 'movePoint', ropeId: model.ropes[1].id, pointId: end.id, x: 560, y: 340 });

  const after = model.crossings.find((x) => x.id === c.id);
  assert.ok(after, '交叉 id 必须保持');
  assert.equal(after.status, CONFIRMED);
  assert.equal(after.members.find((m) => m.over).ropeId, beforeOver.ropeId);
  assert.equal(after.members.find((m) => m.over).beforePointId, beforeOver.beforePointId);
  assert.notEqual(Math.round(after.y), Math.round(before.y), '交点坐标确实随拖动变化');
});

test('拖动造成新交叉时只新增待确认点，已确认讲解不被改写', () => {
  let model = twoRopesModel();
  const first = model.crossings[0];
  const overMember = first.members[0];
  model = applyAction(model, {
    type: 'confirmCrossing', crossingId: first.id,
    overMember: { ropeId: overMember.ropeId, beforePointId: overMember.beforePointId, afterPointId: overMember.afterPointId },
  });
  const confirmedCount = model.crossings.filter((c) => c.status === CONFIRMED).length;

  // 拖动乙绳端点，使其再穿过甲绳的横边，制造一个新交叉
  const p = model.ropes[1].points[1];
  model = applyAction(model, { type: 'movePoint', ropeId: model.ropes[1].id, pointId: p.id, x: 400, y: 450 });

  const fresh = model.crossings.filter((c) => c.status === PENDING);
  assert.equal(fresh.length, 1, '新交叉必须以待确认点出现');
  assert.equal(model.crossings.filter((c) => c.status === CONFIRMED).length, confirmedCount);
  const still = model.crossings.find((c) => c.id === first.id);
  assert.equal(still.status, CONFIRMED);
  assert.equal(still.members.find((m) => m.over).ropeId, overMember.ropeId);
});

test('翻转是显式动作：上穿变下穿，且不能对待确认点翻转', () => {
  let model = twoRopesModel();
  const c = model.crossings[0];
  const overMember = c.members[0];
  model = applyAction(model, {
    type: 'confirmCrossing', crossingId: c.id,
    overMember: { ropeId: overMember.ropeId, beforePointId: overMember.beforePointId, afterPointId: overMember.afterPointId },
  });
  const overRopeBefore = model.crossings.find((x) => x.id === c.id).overRopeId;
  model = applyAction(model, { type: 'flipCrossing', crossingId: c.id });
  const after = model.crossings.find((x) => x.id === c.id);
  assert.notEqual(after.overRopeId, overRopeBefore);
  assert.equal(after.members.filter((m) => m.over).length, 1);

  // 拖出一个新的待确认点：翻转必须显式确认后才能进行
  const end = model.ropes[1].points[1];
  model = applyAction(model, { type: 'movePoint', ropeId: model.ropes[1].id, pointId: end.id, x: 400, y: 450 });
  const pending = model.crossings.find((x) => x.status === PENDING);
  assert.ok(pending, '前置条件：拖动确实产生了待确认点');
  assert.throws(() => applyAction(model, { type: 'flipCrossing', crossingId: pending.id }), /已确认/);
});

test('绳段分裂（插入节点）后交叉身份、上下关系与沿绳次序保留', () => {
  let model = twoRopesModel();
  const c = model.crossings[0];
  const overMember = c.members[0];
  model = applyAction(model, {
    type: 'confirmCrossing', crossingId: c.id,
    overMember: { ropeId: overMember.ropeId, beforePointId: overMember.beforePointId, afterPointId: overMember.afterPointId },
  });
  const orderBefore = traversalMembers(model, model.ropes[1].id).map((e) => e.crossing.id);

  // 在乙绳中间插入节点，穿过交点所在绳段 → 该绳段分裂为两段
  model = applyAction(model, { type: 'addPoint', ropeId: model.ropes[1].id, index: 1, x: 300, y: 260 });
  const after = model.crossings.find((x) => x.id === c.id);
  assert.ok(after);
  assert.equal(after.status, CONFIRMED);
  assert.equal(after.members.find((m) => m.over).ropeId, overMember.ropeId);
  const orderAfter = traversalMembers(model, model.ropes[1].id).map((e) => e.crossing.id);
  assert.deepEqual(orderAfter, orderBefore, '沿绳穿越次序不变');
});

test('绳段合并（删除节点）后交叉身份与沿绳次序保留', () => {
  let model = twoRopesModel();
  const ids = model.crossings.map((c) => c.id);
  const ropeB = model.ropes[1];
  const orderBefore = traversalMembers(model, ropeB.id).map((e) => e.crossing.id);
  // 在乙绳边上插入共线节点：绳段分裂，交点位置与身份不变
  model = applyAction(model, { type: 'addPoint', ropeId: ropeB.id, index: 1, x: 300, y: 200 });
  assert.deepEqual(
    model.crossings.filter((c) => !c.dangling).map((c) => c.id).sort(),
    [...ids].sort(),
  );
  // 删除该节点 → 绳段合并
  const newPoint = model.ropes[1].points[1];
  model = applyAction(model, { type: 'deletePoint', ropeId: ropeB.id, pointId: newPoint.id });
  const restored = model.crossings.filter((c) => !c.dangling).map((c) => c.id).sort();
  assert.deepEqual(restored, [...ids].sort());
  assert.deepEqual(
    traversalMembers(model, ropeB.id).map((e) => e.crossing.id),
    orderBefore,
  );
});

test('封闭绳环：自交叉的两个成员同属一根绳，沿绳序列出现两次', async () => {
  const lesson = JSON.parse(await readFile(path.join(root, 'app/examples/single-loop.json'), 'utf8'));
  const model = lesson.steps.reduce((m, s) => applyAction(m, s.action), lesson.base);
  const rope = model.ropes[0];
  assert.equal(rope.closed, true);
  assert.equal(model.crossings.length, 3);
  for (const c of model.crossings) {
    assert.deepEqual([...new Set(c.members.map((m) => m.ropeId))], [rope.id]);
    assert.equal(c.members.length, 2);
  }
  const entries = traversalMembers(model, rope.id);
  assert.equal(entries.length, 6, '3 个自交叉各在沿绳序列中出现两次');
  for (const c of model.crossings) {
    assert.equal(entries.filter((e) => e.crossing.id === c.id).length, 2);
  }
});

test('循环阅读起点：穿越词只做旋转且循环等价；开口绳保留真实端点且不能换起点', async () => {
  const lesson = JSON.parse(await readFile(path.join(root, 'app/examples/single-loop.json'), 'utf8'));
  let model = lesson.base;
  let beforeOrigin = null;
  for (const step of lesson.steps) {
    if (step.action.type === 'setOrigin') beforeOrigin = model;
    model = applyAction(model, step.action);
  }
  const rope = model.ropes[0];
  const wAfter = crossingWord(model, rope.id);
  const wBefore = crossingWord(beforeOrigin, rope.id);
  assert.equal(wAfter.length, wBefore.length);
  assert.ok(cyclicEquivalent(wBefore, wAfter), '换起点后的穿越词必须与原词循环等价');
  assert.notDeepEqual(wAfter.map((w) => w.symbol), wBefore.map((w) => w.symbol), '起点确实改变了阅读顺序');
  assert.equal(lesson.meta.expected.wordBeforeOrigin, wBefore.map((w) => w.symbol).join(''));
  assert.equal(lesson.meta.expected.wordAfterOrigin, wAfter.map((w) => w.symbol).join(''));

  const open = twoRopesModel();
  const ep = endpoints(open, open.ropes[0].id);
  assert.ok(ep.start && ep.end && ep.start.id !== ep.end.id);
  assert.equal(endpoints(open, open.ropes[0].id).start.id, open.ropes[0].points[0].id);
  assert.throws(
    () => applyAction(open, { type: 'setOrigin', ropeId: open.ropes[0].id, pointId: open.ropes[0].points[0].id }),
    /封闭绳环/,
  );
});

test('公开 fixture 的 dragOnly 约定：拖动不改变交叉 id 与上下归属', async () => {
  const sample = JSON.parse(await readFile(path.join(root, 'fixtures/sample.json'), 'utf8'));
  assert.equal(sample.dragOnly, true);
  assert.equal(sample.crossings[0].over, 's1');
  assert.equal(sample.crossings[0].under, 's3');

  // 在模型里复刻该约定：一个已确认交叉 + 一次纯拖动
  let model = twoRopesModel();
  const c = model.crossings[0];
  const overMember = c.members[0];
  model = applyAction(model, {
    type: 'confirmCrossing', crossingId: c.id,
    overMember: { ropeId: overMember.ropeId, beforePointId: overMember.beforePointId, afterPointId: overMember.afterPointId },
  });
  const moved = model.ropes[0].points[0];
  model = applyAction(model, { type: 'movePoint', ropeId: model.ropes[0].id, pointId: moved.id, x: 120, y: 120 });
  const same = model.crossings.find((x) => x.id === c.id);
  assert.ok(same);
  assert.equal(same.members.find((m) => m.over).ropeId, overMember.ropeId);
});

test('封闭切换：节点不足时拒绝成环；成环后自动设置阅读起点，打开后清除起点', () => {
  let model = createModel();
  model = applyAction(model, {
    type: 'addRope',
    rope: { name: '短绳', color: '#2f6fed', closed: false, points: [
      { x: 100, y: 100 }, { x: 300, y: 200 },
    ] },
  });
  const ropeId = model.ropes[0].id;
  assert.throws(() => applyAction(model, { type: 'toggleClosed', ropeId }), /3 个节点/);

  model = applyAction(model, { type: 'addPoint', ropeId, index: 1, x: 200, y: 300 });
  model = applyAction(model, { type: 'toggleClosed', ropeId });
  assert.equal(getRope(model, ropeId).closed, true);
  assert.ok(getRope(model, ropeId).originPointId);

  model = applyAction(model, { type: 'toggleClosed', ropeId });
  assert.equal(getRope(model, ropeId).closed, false);
  assert.equal(getRope(model, ropeId).originPointId, null);
});

test('悬空确认点：几何消失时不静默删除已确认交叉，而是标记 dangling', () => {
  let model = twoRopesModel();
  const c = model.crossings[0];
  const overMember = c.members[0];
  model = applyAction(model, {
    type: 'confirmCrossing', crossingId: c.id,
    overMember: { ropeId: overMember.ropeId, beforePointId: overMember.beforePointId, afterPointId: overMember.afterPointId },
  });
  // 把乙绳整体拖到甲绳上方区域之外（两个端点都移走）
  const [p0, p1] = model.ropes[1].points;
  model = applyAction(model, { type: 'movePoint', ropeId: model.ropes[1].id, pointId: p0.id, x: 50, y: 20 });
  model = applyAction(model, { type: 'movePoint', ropeId: model.ropes[1].id, pointId: p1.id, x: 600, y: 20 });
  const dangling = model.crossings.find((x) => x.id === c.id);
  assert.ok(dangling, '已确认交叉不能被几何变化静默删除');
  assert.equal(dangling.dangling, true);
  assert.equal(dangling.status, CONFIRMED, '确认状态不被几何变化篡改');
  // 未悬空的已确认交叉不允许直接删除；悬空后允许显式移除
  const intact = twoRopesModel();
  const cc = intact.crossings[0];
  const mm = cc.members[0];
  const confirmed = applyAction(intact, {
    type: 'confirmCrossing', crossingId: cc.id,
    overMember: { ropeId: mm.ropeId, beforePointId: mm.beforePointId, afterPointId: mm.afterPointId },
  });
  assert.throws(() => applyAction(confirmed, { type: 'deleteCrossing', crossingId: cc.id }), /不能直接删除/);
  const removed = applyAction(model, { type: 'deleteCrossing', crossingId: c.id });
  assert.equal(removed.crossings.some((x) => x.id === c.id), false);
});

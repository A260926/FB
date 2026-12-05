// 纯 Node 测试：node --test test/run-tests.mjs
import { test } from 'node:test';
import assert from 'node:assert/strict';
import {
  createDraft, addJoint, addBar, addRail, assemble, solveDrag,
  analyzeDOF, findRedundant, minimalConflictSet, clonePose, History,
  mapReplacer, mapReviver, reselectBranch,
} from '../js/model.js';
import { circleIntersections, matrixRank, gaussianSolve, projectToLine } from '../js/geometry.js';
import { buildFourBar, buildSliderCrank, buildInconsistent, buildRedundantPair } from '../js/fixtures.js';

const EPS = 1e-6;
const d = (p, q) => Math.hypot(p.x - q.x, p.y - q.y);
function barLengths(draft, pose) {
  const out = [];
  for (const bar of draft.bars.values()) {
    out.push({ id: bar.id, want: bar.length, got: d(pose.get(bar.a), pose.get(bar.b)) });
  }
  return out;
}
function assertBarsKeepLength(draft, pose, tol = 1e-5) {
  for (const b of barLengths(draft, pose)) {
    assert.ok(Math.abs(b.got - b.want) <= tol, `杆 ${b.id} 长度被改变：期望 ${b.want} 实得 ${b.got}`);
  }
}

test('几何工具：两圆相交、相切、相离', () => {
  const two = circleIntersections(0, 0, 5, 8, 0, 5);
  assert.equal(two.length, 2);
  assert.ok(Math.abs(two[0].x - 4) < EPS && Math.abs(two[0].y - 3) < EPS);
  const tan = circleIntersections(0, 0, 5, 10, 0, 5);
  assert.equal(tan.length, 1);
  assert.equal(circleIntersections(0, 0, 1, 10, 0, 1), null);
});

test('几何工具：高斯消元与矩阵秩', () => {
  assert.deepEqual(gaussianSolve([[2, 0], [0, 4]], [8, 16]), [4, 4]);
  assert.equal(gaussianSolve([[1, 1], [2, 2]], [1, 3]), null);
  assert.equal(matrixRank([[1, 0], [0, 1], [1, 1]]), 2);
  assert.equal(matrixRank([[1, 1], [2, 2]]), 1);
  const proj = projectToLine(3, 4, 0, 0, 0);
  assert.ok(Math.abs(proj.x - 3) < EPS && Math.abs(proj.y) < EPS);
});

test('四杆机构：可装配，自由度为 1，所有杆长精确保持', () => {
  const { draft } = buildFourBar();
  const r = assemble(draft);
  assert.ok(r.ok, r.message);
  assertBarsKeepLength(draft, r.pose);
  const info = analyzeDOF(draft, r.pose);
  assert.equal(info.dof, 1);
  assert.equal(info.variables, 4); // B、C 各 2 个变量
  assert.equal(info.rank, 3);      // 三根杆各一个独立约束
});

test('曲柄滑块：可装配，滑轨把滑块降为 1 变量，自由度为 1', () => {
  const { draft } = buildSliderCrank();
  const r = assemble(draft);
  assert.ok(r.ok, r.message);
  assertBarsKeepLength(draft, r.pose);
  const C = r.pose.get('C');
  assert.ok(Math.abs(C.y) < EPS, '滑块必须在水平滑轨上');
  const info = analyzeDOF(draft, r.pose);
  assert.equal(info.variables, 3); // B 占 2，滑轨上的 C 占 1
  assert.equal(info.dof, 1);
});

test('矛盾装配：三边 40/30/100 不可闭合，报告冲突且杆长不被修改', () => {
  const { draft } = buildInconsistent();
  const r = assemble(draft);
  assert.equal(r.ok, false);
  assert.equal(r.reason, 'conflict');
  assert.ok(r.steps.length >= 1, '必须保留失败前的逐步姿态');
  // 失败前最后一个有效姿态中的杆仍保持原长
  const last = r.steps[r.steps.length - 1];
  for (const bar of draft.bars.values()) {
    if (last.has(bar.a) && last.has(bar.b)) {
      assert.ok(Math.abs(d(last.get(bar.a), last.get(bar.b)) - bar.length) < 1e-5);
    }
  }
  const mc = minimalConflictSet(draft);
  assert.ok(mc.conflict);
  assert.ok(mc.bars.length >= 2, '最小冲突集应定位到参与矛盾的多根杆');
  for (const bar of draft.bars.values()) {
    const kept = [40, 30, 100].some((L) => Math.abs(L - bar.length) < EPS);
    assert.ok(kept, '杆长被偷偷修改');
  }
});

test('矛盾装配：逐步姿态可回放，每一步都是当时约束的有效解', () => {
  const { draft } = buildInconsistent();
  const r = assemble(draft);
  assert.equal(r.ok, false);
  assert.equal(r.steps.length, r.stepMeta.length);
  for (let i = 0; i < r.steps.length; i++) {
    const pose = r.steps[i];
    for (const bar of draft.bars.values()) {
      if (pose.has(bar.a) && pose.has(bar.b)) {
        assert.ok(Math.abs(d(pose.get(bar.a), pose.get(bar.b)) - bar.length) < 1e-5,
          `第 ${i} 步（${r.stepMeta[i].note}）杆长失配`);
      }
    }
  }
});

test('重复表达 vs 矛盾：同对铰等长杆是冗余，不等长杆是冲突', () => {
  const dup = buildRedundantPair(false).draft;
  const red = findRedundant(dup);
  assert.equal(red.length, 1);
  assert.equal(red[0].kind, 'duplicate');
  const infoDup = analyzeDOF(dup, assemble(dup).pose);
  assert.ok(infoDup.redundant.some((m) => m.kind === 'bar'), '等长重复杆应在秩分析中表现为冗余行');

  const conflict = buildRedundantPair(true).draft;
  const red2 = findRedundant(conflict);
  assert.equal(red2[0].kind, 'conflicting-length');
  const rr = assemble(conflict);
  assert.equal(rr.ok, false);
});

test('杆长误差：四杆整周拖动后每根杆长度始终不变', () => {
  const { draft } = buildFourBar();
  let r = assemble(draft);
  assert.ok(r.ok);
  const A = draft.joints.get('A');
  const AB = draft.bars.values();
  const L_ab = [...draft.bars.values()].find((b) => b.a === 'A' && b.b === 'B').length;
  let pose = r.pose;
  let maxJump = 0;
  for (let deg = 1; deg <= 360; deg++) {
    const a = deg * Math.PI / 180;
    const target = { x: A.x + L_ab * Math.cos(a), y: A.y + L_ab * Math.sin(a) };
    const prevC = pose.get('C');
    const drag = solveDrag(draft, pose, 'B', target);
    assert.ok(drag.ok, `第 ${deg}° 拖动失败：${drag.message}`);
    assertBarsKeepLength(draft, drag.pose);
    maxJump = Math.max(maxJump, d(prevC, drag.pose.get('C')));
    pose = drag.pose;
  }
  // 每步 1°，C 的帧间位移应平滑（远小于机构尺度的跳变）
  assert.ok(maxJump < 8, `出现帧间翻面，最大跳变 ${maxJump}`);
});

test('死点两侧连续性：穿过相切姿态不翻面，两支路给出不同构型', () => {
  const { draft } = buildFourBar();
  const r = assemble(draft);
  let pose = r.pose;
  const side = (p) => {
    const A = pose.get('A') || draft.joints.get('A');
    const D = draft.joints.get('D');
    const C = p;
    return (D.x - A.x) * (C.y - A.y) - (D.y - A.y) * (C.x - A.x) >= 0 ? 1 : -1;
  };
  const startSide = side(r.pose.get('C'));
  let tangentSeen = false;
  const L_ab = 40; const A = draft.joints.get('A');
  for (let deg = 1; deg <= 720; deg++) {
    const a = deg * Math.PI / 180;
    const target = { x: A.x + L_ab * Math.cos(a), y: A.y + L_ab * Math.sin(a) };
    const drag = solveDrag(draft, pose, 'B', target);
    assert.ok(drag.ok, drag.message);
    if (drag.deadPoint) tangentSeen = true;
    assert.equal(side(drag.pose.get('C')), startSide, '穿死点时发生支路翻面');
    pose = drag.pose;
  }
  assert.ok(tangentSeen, '应至少经过一次相切（死点）姿态');

  // 同一输入位置上，另一支路应给出明显不同的 C 点
  const alt = reselectBranch(draft, pose, 'B');
  assert.ok(alt.ok);
  assert.ok(d(alt.pose.get('C'), pose.get('C')) > 1, '重新选择支路应得到另一侧构型');
  assertBarsKeepLength(draft, alt.pose);
});

test('滑块机构：整周拖动连续，过运动学死点不翻面、不跳变', () => {
  const { draft } = buildSliderCrank();
  let r = assemble(draft);
  let pose = r.pose;
  const A = draft.joints.get('A'); const L_ab = 40;
  let prevX = pose.get('C').x; let maxJump = 0;
  const increments = [];
  for (let deg = 1; deg <= 360; deg++) {
    const a = deg * Math.PI / 180;
    const target = { x: A.x + L_ab * Math.cos(a), y: A.y + L_ab * Math.sin(a) };
    const drag = solveDrag(draft, pose, 'B', target);
    assert.ok(drag.ok, drag.message);
    const C = drag.pose.get('C');
    assert.ok(Math.abs(C.y) < EPS, '滑块必须始终在滑轨上');
    assert.ok(C.x > 0, '近侧支路应保持在正行程一侧，不能翻到另一支路（负侧）');
    increments.push(Math.abs(C.x - prevX));
    maxJump = Math.max(maxJump, Math.abs(C.x - prevX));
    prevX = C.x;
    pose = drag.pose;
  }
  assert.ok(maxJump < 5, '滑块帧间跳变过大，发生翻面');
  // 运动学死点（曲柄与连杆共线，约在 0°/180° 附近）输出步进应明显小于行程中部
  const deadStep = Math.min(increments[0], increments[179]);
  const midStroke = Math.max(...increments.slice(80, 100));
  assert.ok(deadStep < midStroke, '死点附近滑块输出速度应趋近于零');
});

test('支路确实消失时才报错，且不返回翻面构型', () => {
  // B 为自由输入（无 AB 杆），把它拖到两圆无交点处
  const draft = createDraft();
  addJoint(draft, 0, 0, { id: 'D', fixed: true });
  addJoint(draft, 0, 0, { id: 'A', fixed: true });
  addJoint(draft, 40, 0, { id: 'B' });
  addJoint(draft, 60, 40, { id: 'C' });
  addBar(draft, 'B', 'C', 70);
  addBar(draft, 'C', 'D', 90);
  let pose = assemble(draft).pose;
  const before = pose.get('B');
  const drag = solveDrag(draft, pose, 'B', { x: 300, y: 300 });
  assert.equal(drag.ok, false);
  assert.equal(drag.deadPoint, true);
  assert.ok(drag.message.includes('重新选择'));
  // 失败时保留旧姿态，不翻面
  const kept = drag.pose.get('B');
  assert.ok(Math.abs(kept.x - before.x) < EPS && Math.abs(kept.y - before.y) < EPS);
});

test('固定观察件后拖动：被固定件不动，其余机构继续求解', () => {
  const { draft } = buildFourBar();
  let pose = assemble(draft).pose;
  const pinnedC = clonePose(new Map([['C', pose.get('C')]]));
  const A = draft.joints.get('A');
  const target = { x: A.x + 40 * Math.cos(0.5), y: A.y + 40 * Math.sin(0.5) };
  const drag = solveDrag(draft, pose, 'B', target, pinnedC);
  assert.ok(drag.ok, drag.message);
  assert.ok(d(drag.pose.get('C'), pinnedC.get('C')) < EPS, '观察件 C 应保持固定');
  assertBarsKeepLength(draft, drag.pose);
});

test('撤销恢复上次装配支路：多级撤销逐层还原姿态', () => {
  const { draft } = buildFourBar();
  const first = assemble(draft);
  const hist = new History();
  hist.push({ pose: first.pose, branch: first.branch });
  let pose = first.pose;
  const A = draft.joints.get('A');
  const checkpoints = [first.pose];
  for (let deg = 30; deg <= 90; deg += 30) {
    const a = deg * Math.PI / 180;
    const drag = solveDrag(draft, pose, 'B', { x: A.x + 40 * Math.cos(a), y: A.y + 40 * Math.sin(a) });
    assert.ok(drag.ok, drag.message);
    pose = drag.pose;
    hist.push({ pose, branch: new Map() });
    checkpoints.push(pose);
  }
  // 逐级撤销，每一级都应精确还原到对应检查点的姿态
  for (let k = checkpoints.length - 1; k >= 0; k--) {
    const restored = hist.undo();
    assert.ok(restored, '历史栈应能逐级撤销');
    assert.ok(d(restored.pose.get('C'), checkpoints[k].get('C')) < EPS,
      `第 ${k} 级撤销未还原该装配支路姿态`);
  }
  assert.equal(hist.undo(), null, '历史栈清空后撤销返回 null');
});

test('历史栈 Map 序列化往返', () => {
  const h = new History();
  h.push({ m: new Map([['x', { x: 1, y: 2 }]]) });
  const back = h.undo();
  assert.ok(back.m instanceof Map);
  assert.deepEqual(back.m.get('x'), { x: 1, y: 2 });
});

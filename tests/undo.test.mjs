// 操作撤销与保存复现测试：撤销补料/稀释恢复操作前的总量；
// 序列化后的项目重放时能复现每一次扰动。
import test from 'node:test';
import assert from 'node:assert/strict';
import {
  createProject,
  currentState,
  activeEvents,
  applySolve,
  applyFeed,
  applyDilute,
  undoLastPerturbation,
  serializeProject,
  parseProject,
  replayProject,
} from '../src/project.js';
import { amountsFromExtents } from '../src/chemistry.js';

const SETUP = { n0: { A: 1, B: 1, C: 0.2, D: 0 }, V: 1, K1: 2, K2: 0.5 };

function solvedProject() {
  const p = createProject(SETUP);
  const { event, report } = applySolve(p);
  assert.ok(event, `求解应成功：${report.message}`);
  return p;
}

test('撤销补料：恢复那次操作前的总量与状态', () => {
  const p = solvedProject();
  const before = currentState(p);
  applyFeed(p, 'A', 0.5);
  const fed = currentState(p);
  assert.ok(Math.abs(fed.totals.T1 - (before.totals.T1 + 0.5)) < 1e-12, '补料后总量应先改变');
  applySolve(p); // 补料后再平衡
  const undo = undoLastPerturbation(p);
  assert.ok(undo, '应能撤销补料');
  assert.equal(undo.target, p.events.find((e) => e.type === 'feed').id);
  const after = currentState(p);
  assert.ok(Math.abs(after.totals.T1 - before.totals.T1) < 1e-12, '撤销后 T1 必须恢复');
  assert.ok(Math.abs(after.totals.T2 - before.totals.T2) < 1e-12, '撤销后 T2 必须恢复');
  assert.deepEqual(after.anchor, before.anchor, '锚点必须恢复');
  assert.deepEqual(after.xi, before.xi, '反应程度必须恢复（补料后的求解一并失效）');
});

test('撤销稀释：容积与锚点一起恢复', () => {
  const p = solvedProject();
  const before = currentState(p);
  applyDilute(p, 2);
  assert.ok(Math.abs(currentState(p).V - 3) < 1e-12);
  applySolve(p);
  undoLastPerturbation(p);
  const after = currentState(p);
  assert.ok(Math.abs(after.V - before.V) < 1e-12, 'V 必须恢复');
  assert.deepEqual(after.anchor, before.anchor);
});

test('连续两次扰动，撤销只回退最近一次', () => {
  const p = solvedProject();
  const solved = currentState(p); // T1 = T2 = 1.2，V = 1
  applyFeed(p, 'B', 0.3);
  const mid = currentState(p); // T2 = 1.5
  applyDilute(p, 1);
  undoLastPerturbation(p); // 撤销稀释
  let cur = currentState(p);
  assert.ok(Math.abs(cur.totals.T2 - mid.totals.T2) < 1e-12 && Math.abs(cur.V - mid.V) < 1e-12, '应回到补 B 后、稀释前');
  undoLastPerturbation(p); // 再撤销补料
  cur = currentState(p);
  assert.ok(Math.abs(cur.totals.T1 - solved.totals.T1) < 1e-12, 'T1 应恢复到求解后的值');
  assert.ok(Math.abs(cur.totals.T2 - solved.totals.T2) < 1e-12, 'T2 应恢复到求解后的值');
  assert.deepEqual(cur.anchor, solved.anchor);
  assert.equal(undoLastPerturbation(p), null, '没有扰动可撤销时返回 null');
});

test('保存项目 → 载入 → 重放：每一次扰动都被复现', () => {
  const p = solvedProject();
  applyFeed(p, 'C', 0.4);
  applySolve(p);
  applyDilute(p, 1.5);
  applySolve(p);
  applyFeed(p, 'D', 0.2);
  undoLastPerturbation(p); // 撤销补 D
  applySolve(p);

  const json = serializeProject(p);
  const loaded = parseProject(json);
  const replay = replayProject(loaded);
  assert.ok(replay.ok, `重放不符：${JSON.stringify(replay.mismatches[0] ?? {})}`);

  // 每个非 undo 事件记录的状态都与重算一致（每一次扰动都可复现）
  const events = loaded.events.filter((e) => e.type !== 'undo');
  assert.equal(replay.states.size, events.length);
  for (const ev of events) {
    const recomputed = replay.states.get(ev.id);
    const recordedN = amountsFromExtents(ev.state.anchor, ev.state.xi);
    for (const s of ['A', 'B', 'C', 'D']) {
      assert.ok(Math.abs(recomputed.anchor[s] - ev.state.anchor[s]) < 1e-9, `${ev.id} 锚点 ${s} 不复现`);
      assert.ok(Math.abs(recomputed.n[s] - recordedN[s]) < 1e-9, `${ev.id} 物种 ${s} 不复现`);
    }
    assert.ok(Math.abs(recomputed.xi[0] - ev.state.xi[0]) < 1e-9, `${ev.id} ξ1 不复现`);
    assert.ok(Math.abs(recomputed.xi[1] - ev.state.xi[1]) < 1e-9, `${ev.id} ξ2 不复现`);
    assert.ok(Math.abs(recomputed.V - ev.state.V) < 1e-12, `${ev.id} V 不复现`);
  }
  // 最终状态逐字段一致
  const a = currentState(loaded), b = replay.final;
  assert.deepEqual(a.anchor, b.anchor);
  assert.deepEqual(a.xi, b.xi);
  assert.equal(a.V, b.V);
  // 活动事件序列：undo 之后的失效事件不参与当前状态
  const activeTypes = activeEvents(loaded).map((e) => e.type);
  assert.deepEqual(activeTypes, ['setup', 'solve', 'feed', 'solve', 'dilute', 'solve', 'solve']);
});

test('篡改检测：改动记录的状态后重放应报错', () => {
  const p = solvedProject();
  applyFeed(p, 'A', 0.5);
  const loaded = parseProject(serializeProject(p));
  loaded.events.find((e) => e.type === 'feed').state.anchor.A += 0.123; // 篡改
  const replay = replayProject(loaded);
  assert.equal(replay.ok, false, '被篡改的快照必须被重放校验发现');
  assert.ok(replay.mismatches.length >= 1);
});

test('项目文件结构校验', () => {
  const p = solvedProject();
  assert.throws(() => parseProject('{"version":999}'), /版本/);
  const bad = JSON.parse(serializeProject(p));
  bad.events.push({ id: 'eX', type: 'undo', target: 'nope' });
  assert.throws(() => parseProject(JSON.stringify(bad)), /未知目标/);
});

/**
 * 斗拱装配讲解器 —— 领域引擎测试
 *
 * 运行：npm test （node --test，无第三方依赖）
 *
 * 覆盖任务要求的三条主线：
 *   A. 退让不足（AABB 通道判定，量化接触距离/缺口）
 *   B. 承重冲突（唯一支撑禁止拆卸；临时支撑解锁）
 *   C. 临时支撑解除后的状态与“下一步可操作列表”变化
 * 另含：公开 fixtures/sample.json 约定、撤销恢复位置与临时支撑、
 *       装配偏序环检测且不与几何遮挡混淆、播放脚本与用户改动后的显式停下。
 * 每个场景同时断言“装配状态”和 computeOperability 的下一步可操作列表。
 */
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';

import {
  normalizeDataset,
  createInitialState,
  AssemblyStore,
  computeOperability,
  analyzeCorridor,
  evaluateAction,
  applyAction,
  evaluateScript,
  findCyclePath,
  cyclicMemberSet,
  topologicalOrder,
} from '../src/engine.js';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const readJson = (rel) => readFile(path.join(root, rel), 'utf8').then(JSON.parse);

const mainRaw = await readJson('data/dougong.json');
const cycleRaw = await readJson('data/cycle-demo.json');
const sampleRaw = await readJson('fixtures/sample.json');
const main = normalizeDataset(mainRaw);
const cycleDs = normalizeDataset(cycleRaw);

/* ------------------------------------------------------------------ */
/* 0. 数据集与公开样例约定                                              */
/* ------------------------------------------------------------------ */

test('随仓库交付的两个数据集都通过归一化，且构件数在十二件以内', () => {
  assert.equal(main.warnings.length, 0, main.warnings.join('; '));
  assert.equal(cycleDs.warnings.length, 0, cycleDs.warnings.join('; '));
  assert.ok(main.parts.length <= 12);
  assert.ok(cycleDs.parts.length <= 12);
  assert.equal(main.parts.length, 10);
  assert.equal(cycleDs.parts.length, 6);
  // 两条播放脚本都被识别
  assert.equal(main.scripts.length, 2);
  assert.ok(main.scripts[0].steps.length === 9);
  assert.ok(main.scripts[1].steps.length === 11);
});

test('公开最小样例 fixtures/sample.json：left 是 top 的唯一在场支撑，判定与 expected 一致', () => {
  // sample.json 本身没有 parts 数组，引擎按 supports/present/remove 合成最小数据集
  const ds = normalizeDataset({ ...sampleRaw, initialPresent: sampleRaw.present });
  assert.deepEqual(ds.parts.map((p) => p.id), ['top', 'left', 'right']);
  assert.deepEqual(ds.supports.top, ['left', 'right']);

  const state = createInitialState(ds);
  assert.deepEqual(state.installed, { top: true, left: true, right: false });

  const verdict = evaluateAction(ds, state, { type: 'remove', id: sampleRaw.remove });
  assert.equal(verdict.ok, false);
  assert.equal(verdict.code, sampleRaw.expected, '引擎判定码必须等于公开参考值');
  assert.match(verdict.message, /唯一有效支撑/);

  // 失败动作不得改变状态
  const after = applyAction(ds, state, { type: 'remove', id: 'left' });
  assert.equal(after.ok, false);
  assert.deepEqual(state.installed, { top: true, left: true, right: false });

  // 下一步可操作列表：top（上游件，可拆）、right（缺席，可装回）；left 被承重锁死
  const op = computeOperability(ds, state);
  assert.deepEqual(op.removable, ['top']);
  assert.deepEqual(op.installable, ['right']);
  assert.deepEqual(op.operable, ['top', 'right']);
});

/* ------------------------------------------------------------------ */
/* 1. AABB 退让通道的单元几何                                           */
/* ------------------------------------------------------------------ */

function channelFixture(parts, supports = {}) {
  return normalizeDataset({ id: 'channel-unit', parts, supports });
}

test('通道：前方有同向长方体遮挡时，给出首次接触距离与缺口并判不足', () => {
  const ds = channelFixture([
    { id: 'm', name: '移动件', box: { min: [-1, 0, -0.5], max: [1, 0.6, 0.5] }, exitDir: [1, 0, 0], retreat: 2.0 },
    { id: 'b', name: '遮挡件', box: { min: [1.4, 0, -0.6], max: [2.2, 0.6, 0.6] }, exitDir: [0, 1, 0], retreat: 1 },
  ]);
  const m = ds.partById.m;
  const ch = analyzeCorridor(m, [ds.partById.b]);
  assert.equal(ch.ok, false);
  assert.equal(ch.firstContact, 0.4); // 1.4 - 1.0 的端面间隙
  assert.equal(ch.blockers[0].id, 'b');
  assert.equal(ch.blockers[0].shortfall, 1.6); // 需求 2.0 - 可用 0.4
});

test('通道：所需退让恰好等于接触距离（端点贴面）视为可通过', () => {
  const ds = channelFixture([
    { id: 'm', name: 'm', box: { min: [0, 0, 0], max: [1, 1, 1] }, exitDir: [1, 0, 0], retreat: 1.0 },
    { id: 'b', name: 'b', box: { min: [2, 0, 0], max: [3, 1, 1] }, exitDir: [0, 1, 0], retreat: 1 },
  ]);
  const ch = analyzeCorridor(ds.partById.m, [ds.partById.b]);
  assert.equal(ch.firstContact, 1);
  assert.equal(ch.ok, true);
});

test('通道：间隙差一点（接触 0.9 < 需求 1.0）判不足', () => {
  const ds = channelFixture([
    { id: 'm', name: 'm', box: { min: [0, 0, 0], max: [1, 1, 1] }, exitDir: [1, 0, 0], retreat: 1.0 },
    { id: 'b', name: 'b', box: { min: [1.9, 0, 0], max: [2.9, 1, 1] }, exitDir: [0, 1, 0], retreat: 1 },
  ]);
  const ch = analyzeCorridor(ds.partById.m, [ds.partById.b]);
  assert.equal(ch.ok, false);
  assert.equal(ch.firstContact, 0.9);
});

test('通道：垂直截面不重叠（从旁边经过）不算遮挡', () => {
  const ds = channelFixture([
    { id: 'm', name: 'm', box: { min: [0, 0, 0], max: [1, 1, 1] }, exitDir: [1, 0, 0], retreat: 5 },
    { id: 'b', name: 'b', box: { min: [2, 0, 3], max: [3, 1, 4] }, exitDir: [0, 1, 0], retreat: 1 },
  ]);
  const ch = analyzeCorridor(ds.partById.m, [ds.partById.b]);
  assert.equal(ch.ok, true);
  assert.deepEqual(ch.blockers, []);
});

test('通道：运动方向相反时同一对盒的判定对称（-X 退出）', () => {
  const ds = channelFixture([
    { id: 'm', name: 'm', box: { min: [-1, 0, 0], max: [1, 1, 1] }, exitDir: [-1, 0, 0], retreat: 2 },
    { id: 'b', name: 'b', box: { min: [-2.4, 0, 0], max: [-1.6, 1, 1] }, exitDir: [0, 1, 0], retreat: 1 },
  ]);
  const ch = analyzeCorridor(ds.partById.m, [ds.partById.b]);
  assert.equal(ch.ok, false);
  assert.equal(ch.firstContact, 0.6); // m 端面 -1 到 b 端面 -1.6 的间隙
  assert.equal(ch.blockers[0].id, 'b');
});

/* ------------------------------------------------------------------ */
/* 2. 主数据集场景一：退让不足（华拱 / 交互斗）                           */
/* ------------------------------------------------------------------ */

test('主数据集：华拱 gongZ 的 +Z 退让通道被交互斗 jiaodou 挡住，缺口 2.4', () => {
  const state = createInitialState(main);
  const ch = analyzeCorridor(
    main.partById.gongZ,
    main.parts.filter((p) => state.installed[p.id] && p.id !== 'gongZ'),
  );
  assert.equal(ch.ok, false);
  assert.equal(ch.required, 2.8);
  assert.equal(ch.firstContact, 0.4);
  assert.deepEqual(ch.blockers.map((b) => b.id), ['jiaodou']);
  assert.equal(ch.blockers[0].shortfall, 2.4);

  const verdict = evaluateAction(main, state, { type: 'remove', id: 'gongZ' });
  assert.equal(verdict.ok, false);
  assert.equal(verdict.code, 'BLOCKED_CHANNEL');
  assert.equal(verdict.channel.blockers[0].id, 'jiaodou');
  // 同时承重图上 jiaodou 以 gongZ 为唯一支撑，两类原因都应被附上
  assert.ok(verdict.supportBlocks.length >= 1);
});

test('主数据集初始下一步可操作列表只有两个叶节点：交互斗与挑檐枋', () => {
  const op = computeOperability(main, createInitialState(main));
  assert.deepEqual(op.removable, ['jiaodou', 'yanfang']);
  assert.deepEqual(op.installable, []);
  assert.deepEqual(op.operable, ['jiaodou', 'yanfang']);
  assert.deepEqual(op.unsupported, []);
});

test('主数据集：按标准脚本逐层拆卸时，状态与可操作列表同步演进', () => {
  const store = new AssemblyStore(main);
  const expectedRemovable = [
    ['jiaodou', 'yanfang'],          // 初始
    ['jiaodou', 'qixin'],            // 拆 yanfang
    ['jiaodou', 'ling'],             // 拆 qixin
    ['douW', 'douE', 'jiaodou'],     // 拆 ling
    ['douE', 'jiaodou'],             // 拆 douW
    ['jiaodou'],                     // 拆 douE
    ['gongZ'],                       // 拆 jiaodou，华拱通道打开
    ['gongX'],                       // 拆 gongZ
    ['ludou'],                       // 拆 gongX
    [],                              // 拆 ludou 后只剩固定立柱
  ];
  // 第 0 个是初始快照，随后执行 9 步
  let op = store.operability();
  assert.deepEqual(op.removable, expectedRemovable[0]);
  main.scripts[0].steps.forEach((step, i) => {
    const r = store.dispatch(step.action);
    assert.equal(r.ok, true, `第 ${i + 1} 步应可执行：${r.code} ${r.message ?? ''}`);
    op = store.operability();
    assert.deepEqual(op.removable, expectedRemovable[i + 1], `第 ${i + 1} 步后的可拆列表`);
  });
  // 装配状态：仅固定基座 zhu 在位
  const installedIds = Object.entries(store.state.installed).filter(([, v]) => v).map(([id]) => id);
  assert.deepEqual(installedIds, ['zhu']);
  assert.deepEqual(store.state.tempSupports, {});
});

test('主数据集：先拆交互斗后，华拱通道恢复畅通且可拆', () => {
  const store = new AssemblyStore(main);
  assert.ok(store.dispatch({ type: 'remove', id: 'jiaodou' }).ok);
  const op = store.operability();
  assert.ok(op.removable.includes('gongZ'));
  const ch = op.perPart.gongZ.remove.channel;
  assert.equal(ch.ok, true);
  assert.deepEqual(ch.blockers, []);
});

/* ------------------------------------------------------------------ */
/* 3. 主数据集场景二：承重冲突与临时支撑                                  */
/* ------------------------------------------------------------------ */

test('主数据集：栌斗通道畅通，但作为泥道拱唯一支撑被禁止拆卸', () => {
  const state = createInitialState(main);
  const verdict = evaluateAction(main, state, { type: 'remove', id: 'ludou' });
  assert.equal(verdict.ok, false);
  assert.equal(verdict.code, 'blocked-unsupported-gongX');
  assert.equal(verdict.channel.ok, true, '几何通道本身应当畅通');
  assert.equal(verdict.supportBlocks[0].child, 'gongX');

  const op = computeOperability(main, state);
  assert.ok(!op.removable.includes('ludou'));
  // 栌斗的可行性明细里同时保留通道分析与承重冲突
  assert.equal(op.perPart.ludou.remove.channel.ok, true);
  assert.equal(op.perPart.ludou.remove.supportBlocks.length, 1);
});

test('主数据集：为泥道拱加临时支撑后，栌斗立即进入可操作列表', () => {
  const store = new AssemblyStore(main);
  const add = store.dispatch({ type: 'addTemp', target: 'gongX' });
  assert.equal(add.ok, true);
  assert.deepEqual(store.state.tempSupports, { gongX: true });

  const op = store.operability();
  assert.ok(op.removable.includes('ludou'), '加撑后栌斗应可拆');
  assert.deepEqual(op.heldByTemp, ['gongX']);
  assert.deepEqual(op.unsupported, []);

  const verdict = evaluateAction(store.dataset, store.state, { type: 'remove', id: 'ludou' });
  assert.equal(verdict.ok, true, verdict.message);
});

test('主数据集：解除临时支撑后，栌斗重新被锁，列表回退（临时支撑解除的变化）', () => {
  const store = new AssemblyStore(main);
  const initial = store.operability();
  assert.ok(!initial.removable.includes('ludou'));

  store.dispatch({ type: 'addTemp', target: 'gongX' });
  const propped = store.operability();
  assert.ok(propped.removable.includes('ludou'));
  assert.deepEqual(store.state.tempSupports, { gongX: true });

  const rm = store.dispatch({ type: 'removeTemp', target: 'gongX' });
  assert.equal(rm.ok, true);
  assert.deepEqual(store.state.tempSupports, {});

  const after = store.operability();
  assert.ok(!after.removable.includes('ludou'), '撤撑后唯一支撑冲突应恢复');
  assert.deepEqual(after.removable, initial.removable);
  assert.deepEqual(after.installable, initial.installable);
  assert.deepEqual(after.unsupported, []); // 栌斗仍在位，泥道拱仍有永久支撑
});

test('主数据集：加撑→拆栌斗→撤撑后，泥道拱进入承重悬空诊断，装回栌斗成为可操作项', () => {
  const store = new AssemblyStore(main);
  assert.ok(store.dispatch({ type: 'addTemp', target: 'gongX' }).ok);
  assert.ok(store.dispatch({ type: 'remove', id: 'ludou' }).ok);
  assert.equal(store.state.installed.ludou, false);
  assert.equal(store.state.installed.gongX, true);

  let op = store.operability();
  assert.deepEqual(op.heldByTemp, ['gongX']);
  assert.ok(op.installable.includes('ludou')); // 栌斗侧向装回通道畅通

  assert.ok(store.dispatch({ type: 'removeTemp', target: 'gongX' }).ok);
  op = store.operability();
  assert.deepEqual(op.unsupported, ['gongX'], '永久支撑栌斗已拆、临时支撑已撤 → 泥道拱悬空');
  assert.deepEqual(op.heldByTemp, []);
  assert.ok(op.installable.includes('ludou'), '装回栌斗仍是当前可操作动作');
  // 泥道拱自身仍因支撑着 douW/douE/gongZ 而不能拆
  assert.ok(!op.removable.includes('gongX'));
});

/* ------------------------------------------------------------------ */
/* 4. 撤销：恢复构件位置与临时支撑状态                                   */
/* ------------------------------------------------------------------ */

test('撤销拆卸：同时恢复栌斗在位与拆卸前的临时支撑状态', () => {
  const store = new AssemblyStore(main);
  store.dispatch({ type: 'addTemp', target: 'gongX' }); // S1
  const removed = store.dispatch({ type: 'remove', id: 'ludou' }); // S2
  assert.equal(removed.ok, true);
  assert.equal(store.state.installed.ludou, false);
  assert.deepEqual(store.state.tempSupports, { gongX: true });
  assert.equal(store.canUndo, true);

  const u1 = store.undo(); // 回到 S1：栌斗回来，撑还在
  assert.equal(u1.ok, true);
  assert.equal(store.state.installed.ludou, true, '撤销必须恢复构件位置（在位）');
  assert.deepEqual(store.state.tempSupports, { gongX: true }, '撤销必须恢复临时支撑状态');

  const u2 = store.undo(); // 回到 S0：初始无撑
  assert.equal(u2.ok, true);
  assert.equal(store.state.installed.ludou, true);
  assert.deepEqual(store.state.tempSupports, {});

  // redo 可重做
  assert.equal(store.redo().ok, true);
  assert.deepEqual(store.state.tempSupports, { gongX: true });
  assert.equal(store.state.installed.ludou, true);
  assert.equal(store.redo().ok, true);
  assert.equal(store.state.installed.ludou, false);
});

test('被拒绝的动作不入历史、不改状态', () => {
  const store = new AssemblyStore(main);
  const r = store.dispatch({ type: 'remove', id: 'ludou' }); // 承重冲突
  assert.equal(r.ok, false);
  assert.equal(r.code, 'blocked-unsupported-gongX');
  assert.equal(store.canUndo, false);
  assert.equal(store.state.installed.ludou, true);
  assert.deepEqual(store.state.tempSupports, {});
});

test('撤销“解除临时支撑”也能把撑恢复回来', () => {
  const store = new AssemblyStore(main);
  store.dispatch({ type: 'addTemp', target: 'gongX' });
  store.dispatch({ type: 'removeTemp', target: 'gongX' });
  assert.deepEqual(store.state.tempSupports, {});
  assert.ok(store.undo().ok);
  assert.deepEqual(store.state.tempSupports, { gongX: true });
});

/* ------------------------------------------------------------------ */
/* 5. 装配偏序环：环成员识别，且不与几何遮挡混淆                         */
/* ------------------------------------------------------------------ */

test('环样例：requires 有向环 a→b→c→a，环内三件被精确识别，环外 d/e/f 不在其中', () => {
  assert.deepEqual(findCyclePath(cycleDs), ['a', 'b', 'c']);
  assert.deepEqual(cyclicMemberSet(cycleDs), ['a', 'b', 'c']);
  const topo = topologicalOrder(cycleDs);
  assert.equal(topo.acyclic, false);
  assert.deepEqual(topo.cycle, ['a', 'b', 'c']);
  // Kahn 只能排出无环前缀 e,f；环上 a,b,c 与环外依赖者 d 留在环中
  assert.deepEqual(topo.order, ['e', 'f']);
  assert.ok(!topo.order.includes('a'));
});

test('环样例：e 的退让通道被 f 的 AABB 遮挡——这是几何依赖，与 requires 环互不相同', () => {
  const ch = analyzeCorridor(cycleDs.partById.e, cycleDs.parts);
  assert.equal(ch.ok, false);
  assert.equal(ch.firstContact, 0.4);
  assert.deepEqual(ch.blockers.map((b) => b.id), ['f']);

  const cycleSet = new Set(cyclicMemberSet(cycleDs));
  const channelBlockerIds = new Set(ch.blockers.map((b) => b.id));
  for (const id of channelBlockerIds) assert.ok(!cycleSet.has(id), `几何遮挡件 ${id} 不应被当成偏序环成员`);
  // e 本身也不在环内
  assert.ok(!cycleSet.has('e'));

  // 主数据集的 requires 是合法 DAG，拓扑序满足前置在前
  const topoMain = topologicalOrder(main);
  assert.equal(topoMain.acyclic, true);
  assert.deepEqual(topoMain.cycle, []);
  const pos = Object.fromEntries(topoMain.order.map((id, i) => [id, i]));
  assert.ok(pos.zhu < pos.ludou);
  assert.ok(pos.ludou < pos.gongX);
  assert.ok(pos.gongX < pos.ling);
  assert.ok(pos.douW < pos.ling && pos.douE < pos.ling);
  assert.ok(pos.ling < pos.qixin && pos.qixin < pos.yanfang);
});

test('环检测只读取 requires：即使 supports 图另有结构也不影响环结果', () => {
  const ds = normalizeDataset({
    id: 'cycle-only-requires',
    parts: [
      { id: 'x', name: 'x', box: { min: [0, 0, 0], max: [1, 1, 1] }, exitDir: [0, 1, 0], retreat: 1 },
      { id: 'y', name: 'y', box: { min: [0, 2, 0], max: [1, 3, 1] }, exitDir: [0, 1, 0], retreat: 1 },
    ],
    supports: { y: ['x'] },
    requires: { x: ['y'], y: ['x'] },
  });
  assert.deepEqual(cyclicMemberSet(ds), ['x', 'y']);
});

/* ------------------------------------------------------------------ */
/* 6. 播放脚本： happy path 与用户改动后的显式停下                       */
/* ------------------------------------------------------------------ */

test('两条交付脚本从初始状态逐条校验均成功，终态符合教学设计', () => {
  const r1 = evaluateScript(main, createInitialState(main), main.scripts[0]);
  assert.equal(r1.ok, true, JSON.stringify(r1.results.filter((x) => !x.ok)));
  assert.equal(r1.firstFailure, null);
  assert.deepEqual(Object.entries(r1.state.installed).filter(([, v]) => v).map(([id]) => id), ['zhu']);

  const r2 = evaluateScript(main, createInitialState(main), main.scripts[1]);
  assert.equal(r2.ok, true, JSON.stringify(r2.results.filter((x) => !x.ok)));
  assert.equal(r2.firstFailure, null);
  assert.deepEqual(r2.state.tempSupports, {}); // 最后一步解除遗留撑
  assert.equal(r2.state.installed.gongX, false);
  assert.equal(r2.state.installed.ludou, false);
});

test('播放中用户提前执行了脚本后续步骤（qixin），播放器在该步显式停下', () => {
  const store = new AssemblyStore(main);
  const script = main.scripts[0]; // 第 0 步 yanfang，第 1 步 qixin
  assert.ok(store.dispatch(script.steps[0].action).ok); // 播放执行第 1 步
  // 用户手动把脚本第 2 步的目标 qixin 先拆掉
  const manual = store.dispatch({ type: 'remove', id: 'qixin' });
  assert.equal(manual.ok, true);

  // 播放器继续校验从 index=1 开始的剩余脚本
  const ev = evaluateScript(main, store.state, script, 1);
  assert.equal(ev.ok, false);
  assert.equal(ev.firstFailure, 1);
  const failedResult = ev.results.find((r) => r.index === 1);
  assert.equal(failedResult.code, 'NOT_INSTALLED');

  // 用仓库直接执行该步同样被拒，且不产生状态变化/历史
  const beforePast = store.past.length;
  const stepResult = store.dispatch(script.steps[1].action);
  assert.equal(stepResult.ok, false);
  assert.equal(stepResult.code, 'NOT_INSTALLED');
  assert.equal(store.past.length, beforePast);
});

test('播放中用户手动撤掉了脚本依赖的临时支撑，后续拆支撑步骤以承重冲突显式停下', () => {
  const ds = normalizeDataset({
    id: 'play-temp-interference',
    parts: [
      { id: 'top', name: '顶件', box: { min: [-0.5, 1.5, -0.5], max: [0.5, 2.0, 0.5] }, exitDir: [0, 1, 0], retreat: 1 },
      { id: 'left', name: '唯一左撑', box: { min: [-1.2, 0, -0.5], max: [-0.4, 1.5, 0.5] }, exitDir: [-1, 0, 0], retreat: 1.2 },
    ],
    supports: { top: ['left'] },
    scripts: [{
      id: 'guided',
      steps: [
        { type: 'addTemp', target: 'top', label: '先给顶件加临时支撑' },
        { type: 'remove', id: 'left', label: '再拆唯一支撑 left' },
      ],
    }],
  });
  const store = new AssemblyStore(ds);
  const script = ds.scripts[0];

  assert.ok(store.dispatch(script.steps[0].action).ok); // 播放：加撑
  assert.deepEqual(store.state.tempSupports, { top: true });

  // 正常情况下第 2 步可行
  assert.equal(evaluateAction(ds, store.state, script.steps[1].action).ok, true);

  // 用户改动：手动解除临时支撑
  assert.ok(store.dispatch({ type: 'removeTemp', target: 'top' }).ok);

  const ev = evaluateScript(ds, store.state, script, 1);
  assert.equal(ev.ok, false);
  assert.equal(ev.firstFailure, 1);
  const failedResult = ev.results.find((r) => r.index === 1);
  assert.equal(failedResult.code, 'blocked-unsupported-top');
  assert.match(failedResult.message, /唯一有效支撑/);

  const blocked = store.dispatch(script.steps[1].action);
  assert.equal(blocked.ok, false);
  assert.equal(blocked.code, 'blocked-unsupported-top');
  assert.equal(store.state.installed.left, true, '停下时 left 未被拆除');
});

test('脚本遇到失效步骤时不会继续应用后续动作（evaluateScript 返回的 state 停在失败前）', () => {
  const ds = normalizeDataset({
    id: 'play-stop',
    parts: [
      { id: 'a', name: 'a', box: { min: [0, 0, 0], max: [1, 1, 1] }, exitDir: [0, 1, 0], retreat: 1 },
      { id: 'b', name: 'b', box: { min: [0, 2, 0], max: [1, 3, 1] }, exitDir: [0, 1, 0], retreat: 1 },
    ],
    supports: { b: ['a'] },
    scripts: [{
      id: 'bad-order',
      steps: [
        { type: 'remove', id: 'a' }, // a 是 b 的唯一支撑 → 立即失败
        { type: 'remove', id: 'b' }, // 不应被执行
      ],
    }],
  });
  const ev = evaluateScript(ds, createInitialState(ds), ds.scripts[0]);
  assert.equal(ev.firstFailure, 0);
  assert.equal(ev.results.length, 1);
  assert.equal(ev.state.installed.a, true);
  assert.equal(ev.state.installed.b, true);
});

/* ------------------------------------------------------------------ */
/* 7. 精简夹具：通道-only 与承重-only 的可操作列表精确断言               */
/* ------------------------------------------------------------------ */

test('精简通道夹具：遮挡件在列表中可拆，移动件不可拆；移除遮挡后列表翻转', () => {
  const ds = normalizeDataset({
    id: 'channel-only',
    parts: [
      { id: 'm', name: '梁', box: { min: [-1, 0, -0.5], max: [1, 0.6, 0.5] }, exitDir: [1, 0, 0], retreat: 2 },
      { id: 'b', name: '挡块', box: { min: [1.4, 0, -0.6], max: [2.2, 0.6, 0.6] }, exitDir: [0, 1, 0], retreat: 1 },
    ],
  });
  const store = new AssemblyStore(ds);
  let op = store.operability();
  assert.deepEqual(op.removable, ['b']);
  assert.deepEqual(op.installable, []);
  assert.deepEqual(op.operable, ['b']);

  assert.equal(store.dispatch({ type: 'remove', id: 'm' }).ok, false);
  assert.ok(store.dispatch({ type: 'remove', id: 'b' }).ok);

  op = store.operability();
  assert.deepEqual(Object.keys(store.state.installed).sort(), ['b', 'm']);
  assert.equal(store.state.installed.b, false);
  assert.deepEqual(op.removable, ['m']);
  assert.deepEqual(op.installable, ['b']);
  assert.deepEqual(op.operable, ['m', 'b']);
});

test('精简承重夹具：唯一支撑被锁；临时支撑只改变承重判定，不改变几何通道结论', () => {
  const ds = normalizeDataset({
    id: 'support-only',
    parts: [
      { id: 'p', name: '支柱', box: { min: [-0.6, 0, -0.6], max: [0.6, 1.4, 0.6] }, exitDir: [1, 0, 0], retreat: 2 },
      { id: 'q', name: '顶梁', box: { min: [-0.5, 1.4, -0.5], max: [0.5, 2.0, 0.5] }, exitDir: [0, 1, 0], retreat: 1 },
    ],
    supports: { q: ['p'] },
  });
  const store = new AssemblyStore(ds);
  let op = store.operability();
  // q 是叶节点（通道畅通、不支撑谁）→ 可拆；p 通道畅通但锁着 q → 不可拆
  assert.deepEqual(op.removable, ['q']);
  assert.deepEqual(op.operable, ['q']);

  const blocked = store.dispatch({ type: 'remove', id: 'p' });
  assert.equal(blocked.ok, false);
  assert.equal(blocked.code, 'blocked-unsupported-q');
  assert.equal(blocked.channel.ok, true); // 通道确实畅通

  store.dispatch({ type: 'addTemp', target: 'q' });
  op = store.operability();
  // 列表按数据集顺序遍历：p 在前、q 在后；加撑后 p 解锁，q 本就可拆
  assert.deepEqual(op.removable, ['p', 'q']);
  assert.deepEqual(op.operable, ['p', 'q']);

  // 撤撑 → p 重新被锁，列表恢复
  store.dispatch({ type: 'removeTemp', target: 'q' });
  op = store.operability();
  assert.deepEqual(op.removable, ['q']);
  assert.deepEqual(op.operable, ['q']);
});

test('固定基座不进入可操作列表且不可拆卸', () => {
  const ds = normalizeDataset({
    id: 'anchor',
    parts: [
      { id: 'base', name: '基座', fixed: true, box: { min: [-1, 0, -1], max: [1, 1, 1] }, exitDir: [0, 1, 0], retreat: 1 },
      { id: 'top', name: '顶件', box: { min: [-0.5, 1, -0.5], max: [0.5, 1.6, 0.5] }, exitDir: [0, 1, 0], retreat: 1 },
    ],
    supports: { top: ['base'] },
  });
  const state = createInitialState(ds);
  const op = computeOperability(ds, state);
  // base 固定不进列表；top 是无下游叶节点，可拆
  assert.deepEqual(op.removable, ['top']);
  assert.deepEqual(op.operable, ['top']);
  const r = evaluateAction(ds, state, { type: 'remove', id: 'base' });
  assert.equal(r.ok, false);
  assert.equal(r.code, 'FIXED_ANCHOR');
});

test('输入超过十二件时归一化直接报错', () => {
  const parts = Array.from({ length: 13 }, (_, i) => ({
    id: `p${i}`, name: `件${i}`,
    box: { min: [0, 0, 0], max: [1, 1, 1] }, exitDir: [0, 1, 0], retreat: 1,
  }));
  assert.throws(() => normalizeDataset({ id: 'too-many', parts }), /十二件以内/);
});

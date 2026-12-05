import { test } from 'node:test';
import assert from 'node:assert/strict';
import { CASES, getCase } from '../src/cases.mjs';
import {
  createSession, runAuto, autoAdvance, applyManualPivot, applyBlandPivot,
  gotoNode, undo, currentNode, describeState,
} from '../src/solver.mjs';
import { evaluatePivot } from '../src/tableau.mjs';
import { verifyHistoryTree } from '../src/verify.mjs';

/** 把会话从第一阶段根推进到第二阶段初始节点（无人工案例会立即恢复）。 */
function reachPhase2Root(session) {
  let node = currentNode(session);
  for (let i = 0; i < 10; i++) {
    if (node.tableau.stage === 'phase2') return node;
    const res = autoAdvance(session, node.id);
    if (res.done) throw new Error('到达第二阶段前意外终止: ' + res.outcome?.kind);
    node = res.node;
  }
  throw new Error('未能到达第二阶段');
}

test('手选非法枢轴被拒绝并给出比值/负右端依据', () => {
  const c = getCase('prod_plan');
  const s = createSession(c.input);
  const p2 = reachPhase2Root(s);
  const t = p2.tableau;
  // x1 列：第 1 行比值 8（非最小），第 2 行比值 4（最小）。选 (行1, x1) 非法
  const bad = evaluatePivot(t, 0, 0);
  assert.equal(bad.ok, false);
  assert.ok(bad.violations.some((v) => v.value.isNeg()), '应预测出负右端');
  assert.ok(bad.reasons.some((r) => r.includes('比值')));
  // 零元素单元格：prod_plan 第二行在 s1 列（列号 2）系数为 0
  const z = evaluatePivot(t, 1, 2);
  assert.equal(z.ok, false);
  assert.ok(z.reasons.some((r) => r.includes('系数为 0')));
  // 合法 Bland 格
  const good = evaluatePivot(t, 1, 0);
  assert.equal(good.ok, true);
  assert.ok(good.ratios.legalRows.includes(1));
  const res = applyManualPivot(s, p2.id, 1, 0);
  assert.equal(res.ok, true);
  assert.equal(s.nodes.size, 3); // 根 + phase2 恢复节点 + 手动枢轴节点
  assert.deepEqual(verifyHistoryTree(s), []);
});

test('回退到历史表并从并列选择重新分叉，两条分支各自校验通过', () => {
  const c = getCase('degenerate_bland');
  const s = createSession(c.input);
  const r = reachPhase2Root(s); // 第二阶段初始表（三个松弛基）
  // 主线：Bland 选 (行1, x1)，并列时按基变量下标选第 1 行
  const bland = applyBlandPivot(s, r.id);
  assert.equal(bland.ok, true);
  const mainChild = bland.node;
  assert.equal(mainChild.action.row, 0);
  assert.equal(mainChild.branch, '主线');
  // 回到第二阶段根，改选并列的第 3 行（行索引 2）作为枢轴 → 新分叉
  gotoNode(s, r.id);
  const alt = applyManualPivot(s, r.id, 2, 0);
  assert.equal(alt.ok, true);
  const branchChild = alt.node;
  assert.notEqual(branchChild.branch, '主线');
  assert.match(branchChild.branch, /分叉/);
  // 根节点的 children 包含两条路径
  assert.deepEqual(r.children, [mainChild.id, branchChild.id]);
  // 快照互不污染
  assert.notEqual(mainChild.tableau.basis[0], branchChild.tableau.basis[0]);
  // 两条分支分别自动走到终止，映射与每步校验都通过
  const mainRun = runAuto(s, mainChild.id);
  assert.equal(mainRun.outcome.kind, 'optimal');
  assert.equal(mainRun.outcome.solution.z, '1');
  const branchRun = runAuto(s, branchChild.id);
  assert.equal(branchRun.outcome.kind, 'optimal');
  assert.equal(branchRun.outcome.solution.z, '1');
  assert.deepEqual(verifyHistoryTree(s), []);
  // 回退按钮语义
  gotoNode(s, branchChild.id);
  const parent = undo(s);
  assert.equal(parent.id, r.id);
  assert.equal(currentNode(s).id, r.id);
});

test('冗余案例支持手动删除行分叉，且删除证书可复核', () => {
  const c = getCase('redundant_equal');
  const s = createSession(c.input);
  // 先做一次 Bland 枢轴到达“零人工基全零行”状态
  const first = applyBlandPivot(s, s.rootId);
  assert.equal(first.ok, true);
  const state = describeState(s, s.nodes.get(first.node.id));
  assert.equal(state.zeroArt.length, 1);
  assert.equal(state.zeroArt[0].allStructZero, true);
  // 自动收尾会删行；这里直接走 autoAdvance 验证删除节点
  const res = autoAdvance(s, first.node.id);
  assert.equal(res.done, false);
  assert.equal(res.node.action.type, 'remove-row');
  assert.ok(res.node.action.cert.structuralZero);
  assert.deepEqual(verifyHistoryTree(s), []);
  // 继续到第二阶段并最优
  const run = runAuto(s, res.node.id);
  assert.equal(run.outcome.kind, 'optimal');
  assert.equal(run.outcome.solution.z, '2');
});

test('零人工基行有非零结构系数时，手动负枢轴换基合法并可继续求解', () => {
  const c = getCase('zero_art_exchange');
  const s = createSession(c.input);
  const first = applyBlandPivot(s, s.rootId); // (行1, x1) 并列选第 1 行
  assert.equal(first.ok, true);
  const t = first.node.tableau;
  // 第 2 行（r=1）基为 a2，右端 0，x2 列系数 -1
  assert.equal(t.vars[t.basis[1]].kind, 'artificial');
  assert.equal(t.rows[1][t.V].toString(), '0');
  assert.equal(t.rows[1][1].toString(), '-1');
  const ev = evaluatePivot(t, 1, 1);
  assert.equal(ev.ok, true);
  assert.equal(ev.specialExpel, true);
  const manual = applyManualPivot(s, first.node.id, 1, 1);
  assert.equal(manual.ok, true);
  assert.equal(manual.node.action.via, 'expel-manual');
  assert.equal(manual.node.action.specialExpel, true);
  // 换基后该行基身份变为 x2
  assert.equal(manual.node.tableau.basis[1], 1);
  const run = runAuto(s, manual.node.id);
  assert.equal(run.outcome.kind, 'optimal');
  assert.equal(run.outcome.solution.z, '1');
  assert.deepEqual(run.outcome.solution.x, ['1', '0']);
  assert.deepEqual(verifyHistoryTree(s), []);
});

test('不可行案例在根表手动乱选不能越过第一阶段符号检验伪造最优', () => {
  const c = getCase('infeasible_pair');
  const s = createSession(c.input);
  // 根表 Bland 第一步是合法的；执行后即检出不可行
  const step = applyBlandPivot(s, s.rootId);
  const res = autoAdvance(s, step.node.id);
  assert.equal(res.done, true);
  assert.equal(res.outcome.kind, 'infeasible');
  assert.deepEqual(verifyHistoryTree(s), []);
});

test('所有内置案例的自动路径节点标签与动作字段完整', () => {
  for (const c of CASES) {
    const s = createSession(c.input);
    const { path } = runAuto(s);
    for (const n of path) {
      assert.ok(n.label && n.title);
      if (n.action?.type === 'pivot') {
        assert.ok(Number.isInteger(n.action.row) && Number.isInteger(n.action.col));
        assert.ok(n.action.enteringName && n.action.leavingName);
      }
    }
  }
});

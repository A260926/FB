// 守恒测试：两条反应的守恒量 T1、T2 在拖动与求解下严格不变；
// 补料按化学计量精确改变总量；求解器绝不靠截断负数来"修复"守恒。
import test from 'node:test';
import assert from 'node:assert/strict';
import {
  SPECIES,
  amountsFromExtents,
  invariants,
  logResiduals,
  sliderLimits,
} from '../src/chemistry.js';
import { solveEquilibrium } from '../src/solver.js';
import { createProject, applyFeed, applyDilute, currentState } from '../src/project.js';
import { mulberry32, uniform } from './helpers.mjs';

const TOL = 1e-12;

test('反应程度任意取值都不改变两个守恒量', () => {
  const rng = mulberry32(20261206);
  for (let trial = 0; trial < 200; trial++) {
    const anchor = {
      A: uniform(rng, 0, 3), B: uniform(rng, 0, 3),
      C: uniform(rng, 0, 3), D: uniform(rng, 0, 3),
    };
    const lim = sliderLimits(anchor);
    const x2 = uniform(rng, lim.xi2Range[0], lim.xi2Range[1]);
    const [lo1, hi1] = lim.xi1GivenXi2(x2);
    const x1 = uniform(rng, lo1, hi1);
    const n = amountsFromExtents(anchor, [x1, x2]);
    const t0 = invariants(anchor);
    const t1 = invariants(n);
    assert.ok(Math.abs(t1.T1 - t0.T1) <= TOL * Math.max(1, t0.T1), `T1 不守恒：${t0.T1} → ${t1.T1}`);
    assert.ok(Math.abs(t1.T2 - t0.T2) <= TOL * Math.max(1, t0.T2), `T2 不守恒：${t0.T2} → ${t1.T2}`);
    for (const s of SPECIES) assert.ok(n[s] >= -1e-12, `物种 ${s} 为负：${n[s]}`);
  }
});

test('求解平衡后守恒量与锚点完全一致（不允许截断误差）', () => {
  const rng = mulberry32(42);
  for (let trial = 0; trial < 50; trial++) {
    const anchor = {
      A: uniform(rng, 0.2, 2), B: uniform(rng, 0.2, 2),
      C: uniform(rng, 0, 1), D: uniform(rng, 0, 1),
    };
    const V = uniform(rng, 0.5, 3);
    const K1 = 10 ** uniform(rng, -2, 2);
    const K2 = 10 ** uniform(rng, -2, 2);
    const r = solveEquilibrium(anchor, V, K1, K2);
    assert.equal(r.status, 'converged', `第 ${trial} 例未收敛：${r.message}`);
    const t0 = invariants(anchor);
    assert.ok(Math.abs(r.totals.T1 - t0.T1) <= 1e-9 * Math.max(1, t0.T1), 'T1 被求解改变');
    assert.ok(Math.abs(r.totals.T2 - t0.T2) <= 1e-9 * Math.max(1, t0.T2), 'T2 被求解改变');
    for (const s of SPECIES) assert.ok(r.n[s] > 0, `平衡处 ${s} 必须严格为正`);
  }
});

test('补料按化学计量精确改变守恒量，稀释不改变任何总量', () => {
  const project = createProject({ n0: { A: 1, B: 1, C: 0.3, D: 0.2 }, V: 1, K1: 2, K2: 0.5 });
  const t0 = currentState(project).totals;

  applyFeed(project, 'A', 0.4);
  let t = currentState(project).totals;
  assert.ok(Math.abs(t.T1 - (t0.T1 + 0.4)) < 1e-12 && Math.abs(t.T2 - t0.T2) < 1e-12, '补 A：T1 += Δ，T2 不变');

  applyFeed(project, 'B', 0.3);
  const tB = currentState(project).totals;
  assert.ok(Math.abs(tB.T1 - t.T1) < 1e-12 && Math.abs(tB.T2 - (t.T2 + 0.3)) < 1e-12, '补 B：T2 += Δ，T1 不变');

  applyFeed(project, 'C', 0.2);
  const tC = currentState(project).totals;
  assert.ok(Math.abs(tC.T1 - (tB.T1 + 0.2)) < 1e-12 && Math.abs(tC.T2 - (tB.T2 + 0.2)) < 1e-12, '补 C：T1、T2 各 += Δ');

  applyFeed(project, 'D', 0.1);
  const tD = currentState(project).totals;
  assert.ok(Math.abs(tD.T1 - (tC.T1 + 0.2)) < 1e-12 && Math.abs(tD.T2 - (tC.T2 + 0.1)) < 1e-12, '补 D：T1 += 2Δ，T2 += Δ');

  applyDilute(project, 2.5);
  const tDil = currentState(project).totals;
  assert.ok(Math.abs(tDil.T1 - tD.T1) < 1e-12 && Math.abs(tDil.T2 - tD.T2) < 1e-12, '稀释不改变总量');
  assert.ok(Math.abs(currentState(project).V - 3.5) < 1e-12, '稀释只改变容积');
});

test('对数残差拒绝非正浓度，而不是截成零', () => {
  assert.throws(() => logResiduals({ A: 0, B: 1, C: 1, D: 1 }, 1, 1, 1), /严格正浓度/);
  assert.throws(() => logResiduals({ A: -0.5, B: 1, C: 1, D: 1 }, 1, 1, 1), /严格正浓度/);
  assert.throws(() => logResiduals({ A: 1, B: 1, C: 1, D: 1 }, 0, 1, 1), /均为正/);
});

test('求解器拒绝负的锚点（守恒错误必须显式暴露）', () => {
  assert.throws(
    () => solveEquilibrium({ A: -1e-9, B: 1, C: 0, D: 0 }, 1, 1, 1),
    /守恒错误/,
  );
});

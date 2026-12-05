// 求解器测试：对数残差牛顿法的收敛性、唯一性、边界与未收敛的明确区分、退化体系。
import test from 'node:test';
import assert from 'node:assert/strict';
import { SPECIES, reactionQuotients, invariants } from '../src/chemistry.js';
import { solveEquilibrium } from '../src/solver.js';
import { mulberry32, uniform } from './helpers.mjs';

test('平衡处 Q1=K1、Q2=K2，所有物种严格为正', () => {
  const rng = mulberry32(2026);
  for (let trial = 0; trial < 80; trial++) {
    const anchor = {
      A: uniform(rng, 0.2, 2), B: uniform(rng, 0.2, 2),
      C: uniform(rng, 0, 1.5), D: uniform(rng, 0, 1.5),
    };
    const V = uniform(rng, 0.3, 4);
    const K1 = 10 ** uniform(rng, -3, 3);
    const K2 = 10 ** uniform(rng, -3, 3);
    const r = solveEquilibrium(anchor, V, K1, K2);
    assert.equal(r.status, 'converged', `第 ${trial} 例：${r.message}`);
    const { Q1, Q2 } = reactionQuotients(r.n, V);
    assert.ok(Math.abs(Math.log(Q1 / K1)) < 1e-8, `Q1≠K1：${Q1} vs ${K1}`);
    assert.ok(Math.abs(Math.log(Q2 / K2)) < 1e-8, `Q2≠K2：${Q2} vs ${K2}`);
    for (const s of SPECIES) assert.ok(r.n[s] > 0);
  }
});

test('不同起点收敛到同一个平衡（唯一性抽查）', () => {
  const anchor = { A: 1.2, B: 0.9, C: 0.3, D: 0.1 };
  const V = 1.5, K1 = 3, K2 = 0.7;
  const starts = [[0, 0], [0.5, 0.2], [-0.2, -0.05], [0.8, -0.3]];
  const results = starts.map((s) => solveEquilibrium(anchor, V, K1, K2, { startXi: s }));
  for (const r of results) assert.equal(r.status, 'converged');
  for (let i = 1; i < results.length; i++) {
    assert.ok(Math.abs(results[i].xi[0] - results[0].xi[0]) < 1e-8, 'ξ1 不唯一');
    assert.ok(Math.abs(results[i].xi[1] - results[0].xi[1]) < 1e-8, 'ξ2 不唯一');
  }
});

test('极端 K：接近边界时如实标注，物种仍严格为正、守恒精确', () => {
  // K1 巨大、K2 微小 → B 与 D 都逼近 0，但平衡点严格在内部
  const r = solveEquilibrium({ A: 1, B: 1, C: 0, D: 0 }, 1, 1e12, 1e-12);
  assert.equal(r.status, 'converged');
  assert.equal(r.atNoiseFloor, true, '残差抵浮点噪声底时必须显式标注');
  assert.ok(r.nearBoundary, '接近边界必须给出物种名');
  for (const s of SPECIES) assert.ok(r.n[s] > 0, `${s} 必须严格为正，不得截断为零`);
  const t = invariants(r.n);
  assert.ok(Math.abs(t.T1 - 1) < 1e-9 && Math.abs(t.T2 - 1) < 1e-9, '守恒量不得被噪声破坏');
  const { Q1, Q2 } = reactionQuotients(r.n, 1);
  assert.ok(Math.abs(Math.log(Q1 / 1e12)) < 1e-6 && Math.abs(Math.log(Q2 / 1e-12)) < 1e-6, 'Q 仍应贴合 K');
});

test('未收敛被明确报告，而不是拿截断值冒充平衡', () => {
  // 把迭代上限压到 2 并禁用噪声兜底，强制未收敛
  const r = solveEquilibrium({ A: 1, B: 1, C: 0, D: 0 }, 1, 2, 0.5, { maxIter: 2, noiseTol: 0 });
  assert.equal(r.status, 'failed');
  assert.match(r.message, /未收敛/);
  assert.ok(r.residuals.some((f) => Math.abs(f) > 1e-11), '失败时必须如实保留残差');
});

test('退化体系：守恒量之一为零时反应程度恒为 0，明确说明而非假装求解', () => {
  const r1 = solveEquilibrium({ A: 1, B: 0, C: 0, D: 0 }, 1, 2, 0.5);
  assert.equal(r1.status, 'degenerate');
  assert.deepEqual(r1.xi, [0, 0]);
  assert.match(r1.message, /T2/);
  const r2 = solveEquilibrium({ A: 0, B: 1, C: 0, D: 0 }, 1, 2, 0.5);
  assert.equal(r2.status, 'degenerate');
  assert.match(r2.message, /T1/);
});

test('逐步记录完整：起点、每步 λ 与残差都可解释', () => {
  const r = solveEquilibrium({ A: 1, B: 1, C: 0, D: 0 }, 1, 2, 0.5);
  assert.ok(r.steps.length >= 2, '至少包含起点与若干牛顿步');
  assert.equal(r.steps[0].k, 0);
  assert.match(r.steps[0].note, /起点/);
  for (const s of r.steps) {
    assert.ok(Number.isFinite(s.normF), '每步都要记录残差范数');
    for (const sp of SPECIES) assert.ok(s.n[sp] > 0, '每一步的所有物种都必须为正');
  }
  // 残差总体单调下降（线搜索保证）
  for (let i = 1; i < r.steps.length; i++) {
    assert.ok(r.steps[i].normF <= r.steps[i - 1].normF * (1 + 1e-12), '线搜索应保证残差下降');
  }
});

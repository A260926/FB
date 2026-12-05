import { test } from 'node:test';
import assert from 'node:assert/strict';
import { LmsEqualizer, EQ_TAPS, EQ_DELAY } from '../src/equalizer.mjs';
import { runSimulation } from '../src/sim.mjs';
import { getMaterial } from '../src/materials.mjs';

test('LMS：训练步更新系数，判决步不更新；冻结后再训练直接报错', () => {
  const eq = new LmsEqualizer({ mu: 0.1 });
  const before = eq.weightsSnapshot();
  const r1 = eq.train(0.8, 1);
  assert.equal(r1.weights.length, EQ_TAPS);
  assert.ok(!r1.weights.every((v, i) => v === before[i]), '训练后系数应当变化');
  const wAfterTrain = eq.weightsSnapshot();
  const r2 = eq.evaluate(0.3); // 没有 target 参数
  assert.deepEqual(Array.from(eq.weightsSnapshot()), Array.from(wAfterTrain), '判决步不得改系数');
  assert.ok(Number.isFinite(r2.y));

  eq.freeze();
  assert.throws(() => eq.train(0.8, 1), /冻结/);
  const wFrozen = eq.weightsSnapshot();
  eq.evaluate(-0.9);
  assert.deepEqual(Array.from(eq.weightsSnapshot()), Array.from(wFrozen), '冻结后任何步骤都不得改系数');
});

test('流水线：只有训练区间的步骤携带目标并更新系数，更新次数恰为训练符号数', () => {
  const mat = getMaterial('multipath');
  const r = runSimulation(mat.params);
  const { trainStart, trainEnd, decStart } = r.regions;

  let trainSteps = 0;
  for (const s of r.steps) {
    if (s.mode === 'train') {
      trainSteps++;
      assert.notEqual(s.target, null, '训练步必须对齐到已知训练符号');
      assert.equal(s.target, r.symbols[s.d]);
      assert.ok(s.d >= trainStart && s.d < trainEnd);
    } else {
      assert.equal(s.target, null, '非训练步不得携带真实答案');
      assert.equal(s.e, null);
    }
    if (s.mode === 'decision') {
      assert.ok(s.d >= decStart, '正式判决只能出现在冻结排空之后');
    }
  }
  assert.equal(trainSteps, mat.params.trainSymbols);
  assert.equal(r.updates, mat.params.trainSymbols);
});

test('反作弊：用冻结系数对完整样本流只做 evaluate，正式段输出与主流水线逐位相同', () => {
  // 这条测试证明正式段的每个输出只依赖冻结系数与样本本身：
  // 重新构造一个均衡器、直接装入冻结权重、全程不调用一次 train()，
  // 在正式判决区间得到的 y 必须与主流水线完全一致。
  const mat = getMaterial('multipath');
  const r = runSimulation(mat.params);
  const eq = new LmsEqualizer({ mu: mat.params.mu, weights: r.frozenWeights });
  eq.freeze();

  const replay = new Array(r.sampled.length);
  for (let k = 0; k < r.sampled.length; k++) replay[k] = eq.evaluate(r.sampled[k]).y;

  for (const dec of r.decisions) {
    assert.ok(Math.abs(replay[dec.k] - dec.y) < 1e-12,
      `正式符号 ${dec.d} 的输出在“零训练重放”下不一致，说明正式段泄漏了答案`);
  }
  assert.throws(() => eq.train(0.1, 1), /冻结/);
});

test('正式误码统计排除启动、训练与冻结间隙，只统计 decision 区间', () => {
  const mat = getMaterial('multipath');
  const r = runSimulation(mat.params);
  const { decStart, lastDecision } = r.regions;
  assert.equal(r.stats.decisionCount, lastDecision - decStart + 1);
  assert.ok(r.decisions.every((d) => d.d >= decStart && d.d <= lastDecision));
  const recount = r.decisions.reduce((n, d) => n + (d.isError ? 1 : 0), 0);
  assert.equal(recount, r.stats.errors);
  assert.equal(r.stats.ber, r.stats.errors / r.stats.decisionCount);
  // 训练符号数远小于总符号数，正式段确实存在且占主体
  assert.ok(r.stats.decisionCount > mat.params.trainSymbols);
});

test('训练确实降低 MSE：前 10% 训练步均方误差明显高于后 10%', () => {
  const mat = getMaterial('multipath');
  const r = runSimulation(mat.params);
  const h = r.mseHistory;
  const head = h.slice(0, Math.max(2, h.length >> 3)).reduce((a, b) => a + b, 0) / (h.length >> 3);
  const tail = h.slice(-(h.length >> 3)).reduce((a, b) => a + b, 0) / (h.length >> 3);
  assert.ok(tail < head * 0.5, `LMS 未见收敛：head=${head}, tail=${tail}`);
  assert.ok(Number.isFinite(r.trainMse));
});

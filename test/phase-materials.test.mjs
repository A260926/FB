import { test } from 'node:test';
import assert from 'node:assert/strict';
import { runSimulation, SPS, EQ_DELAY } from '../src/sim.mjs';
import { MATERIALS, getMaterial } from '../src/materials.mjs';
import { polarSymbols } from '../src/prng.mjs';

test('采样位置严格为 k*8+phase：改相位会重取样本，而不是只换竖线位置', () => {
  const base = getMaterial('multipath').params;
  const r4 = runSimulation({ ...base, phase: 4 });
  const r1 = runSimulation({ ...base, phase: 1 });

  for (const r of [r4, r1]) {
    const pulseHalf = r.pulseHalf;
    for (let k = 0; k < r.sampled.length; k++) {
      assert.equal(r.sampleIndices[k], pulseHalf + k * SPS + (r.params.phase - SPS / 2));
      assert.equal(r.sampled[k], r.rxWave[r.sampleIndices[k]]);
    }
  }
  // 相位 1 与相位 4 取到的是同一条波形上不同位置的样本，序列必须不同
  assert.ok(!r4.sampled.every((v, k) => v === r1.sampled[k]));
  // 底层波形本身与相位无关（只由种子、脉冲、多径决定）
  assert.deepEqual(Array.from(r4.rxWave), Array.from(r1.rxWave));
});

test('改相位后训练目标与均衡延迟重新对齐：目标始终是 symbols[k-EQ_DELAY]', () => {
  const base = getMaterial('multipath').params;
  for (const phase of [0, 1, 3, 4, 7]) {
    const r = runSimulation({ ...base, phase });
    for (const s of r.steps) {
      if (s.mode === 'train') {
        assert.equal(s.d, s.k - EQ_DELAY);
        assert.equal(s.target, r.symbols[s.k - EQ_DELAY]);
        assert.ok(s.d >= r.regions.trainStart && s.d < r.regions.trainEnd);
      }
    }
    // 训练步数与判决区间边界不随相位漂移
    assert.equal(r.updates, base.trainSymbols);
    assert.equal(r.regions.decStart, r.regions.trainEnd + EQ_DELAY);
    for (const dec of r.decisions) {
      assert.equal(dec.sampleIndex,
        r.pulseHalf + (dec.d + EQ_DELAY) * SPS + phase - SPS / 2);
      assert.equal(dec.truth, r.symbols[dec.d]);
    }
  }
});

test('不同相位得到不同的冻结系数与判决结果，证明系数是按各自相位重新训练的', () => {
  const base = getMaterial('multipath').params;
  const r4 = runSimulation({ ...base, phase: 4 });
  const r1 = runSimulation({ ...base, phase: 1 });
  const moved = r4.frozenWeights.some((w, i) => Math.abs(w - r1.frozenWeights[i]) > 1e-9);
  assert.ok(moved, '两个相位下冻结系数完全相同，说明没有按新相位重新训练');
});

test('同参数重复运行逐位可复现（固定种子，无随机源）', () => {
  const params = getMaterial('badphase').params;
  const a = runSimulation(params);
  const b = runSimulation({ ...params });
  assert.deepEqual(Array.from(a.sampled), Array.from(b.sampled));
  assert.deepEqual(Array.from(a.frozenWeights), Array.from(b.frozenWeights));
  assert.deepEqual(a.stats, b.stats);
  const s1 = polarSymbols(100, 777);
  const s2 = polarSymbols(100, 777);
  assert.deepEqual(s1, s2);
  assert.ok(s1.every((v) => v === 1 || v === -1));
});

test('三组材料齐备：直达 / 多径 / 错误相位，且直达材料无 ISI、正式误码为零', () => {
  assert.deepEqual(MATERIALS.map((m) => m.id), ['direct', 'multipath', 'badphase']);
  const direct = runSimulation(getMaterial('direct').params);
  assert.equal(direct.stats.errors, 0, '直达径下均衡后正式误码应为 0');
  assert.equal(direct.stats.rawErrors, 0, '直达径相位 4 对准脉冲中心，不做均衡也应无误码');
  // 直达径相位 4 落在脉冲中心，判决样本幅度接近发送符号
  for (const dec of direct.decisions.slice(0, 20)) {
    assert.ok(Math.abs(Math.abs(dec.rawX) - 1) < 1e-9);
    assert.equal(dec.hat, dec.truth);
  }
  // 多径材料确实引入了 ISI：信道冲激在延迟 8/16 处非零，且存在非中心抽头权重
  const mp = runSimulation(getMaterial('multipath').params);
  assert.ok(mp.channelImpulse[8] > 0 && mp.channelImpulse[16] > 0);
  const sideWeights = mp.frozenWeights.filter((_, i) => i !== 2);
  assert.ok(sideWeights.some((w) => Math.abs(w) > 0.05), '多径下均衡器应长出非中心抽头');
  // 教学对比：未均衡采样确实产生误码，LMS 均衡后正式段归零
  assert.ok(mp.stats.rawErrors > 0, '材料 B 未均衡应存在误码，否则体现不出均衡价值');
  assert.equal(mp.stats.errors, 0);
  // 错误相位材料的采样点不在符号中心，且同样满足“未均衡有误码、均衡恢复”
  assert.equal(getMaterial('badphase').params.phase, 1);
  const bp = runSimulation(getMaterial('badphase').params);
  assert.ok(bp.stats.rawErrors > 0);
  assert.equal(bp.stats.errors, 0);
  assert.ok(bp.stats.errors <= bp.stats.rawErrors);
  // 两个相位的冻结系数不同，证明各自独立训练
  assert.ok(mp.frozenWeights.some((w, i) => Math.abs(w - bp.frozenWeights[i]) > 1e-9));
});

test('参数校验：非法相位与过长训练段被拒绝', () => {
  const base = getMaterial('multipath').params;
  assert.throws(() => runSimulation({ ...base, phase: 8 }), /相位/);
  assert.throws(() => runSimulation({ ...base, phase: -1 }), /相位/);
  assert.throws(() => runSimulation({ ...base, trainSymbols: 150 }), /训练段过长/);
});

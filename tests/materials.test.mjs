// 端到端材料测试：对应 REQUEST.md 要求的三组材料
// （饱和恢复、手自动切换、周期变更）外加播放倍率一致性。
// 材料本身在 tests/materials/ 下，可被页面直接复用展示。

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { run as runSaturation } from './materials/saturation.mjs';
import { run as runBumpless } from './materials/bumpless.mjs';
import { run as runPeriod } from './materials/period.mjs';
import { run as runPlayback } from './materials/playback.mjs';

const fixture = JSON.parse(
  await readFile(new URL('../fixtures/sample.json', import.meta.url), 'utf8'),
);

// —— 材料一：饱和恢复 ——
test('材料一 饱和恢复：回算回路可退出饱和，无回算回路持续贴边', () => {
  const r = runSaturation();
  const { withBackCalc, noBackCalc } = r.metrics;

  // 两条回路都真实进入过饱和
  assert.ok(withBackCalc.firstSatAt != null && noBackCalc.firstSatAt != null);
  assert.ok(withBackCalc.saturatedSamples > 0 && noBackCalc.saturatedSamples > 0);

  // 回算回路：最终脱离饱和，输出跟随未限幅算值，积分有界
  assert.equal(r.traces[0].points.at(-1).saturated, false);
  assert.ok(Math.abs(r.traces[0].points.at(-1).u - r.traces[0].points.at(-1).unsat) < 1e-12);
  assert.ok(withBackCalc.maxI < 1, '回算积分峰值有界');
  assert.ok(withBackCalc.saturationFraction < 0.5, '回算显著减少贴边时间');

  // 无回算回路：全程贴边、积分累积远超输出量程
  assert.equal(noBackCalc.firstRecoverAt, null);
  assert.equal(noBackCalc.saturationFraction, 1);
  assert.ok(noBackCalc.maxI > 5, '无回算积分累积到量程数倍');
  assert.ok(noBackCalc.maxI > withBackCalc.maxI * 5, '回算显著抑制积分累积');
});

// —— 材料二：手自动切换 ——
test('材料二 手自动切换：输出零跳变且反算积分符合 fixture 约定', () => {
  const r = runBumpless(fixture);
  const m = r.metrics;

  // 输出连续性
  assert.equal(m.jumpOnEnterManual, 0, '切手动当拍无跳变');
  assert.equal(m.jumpOnEnterAuto, 0, '切回自动当拍无跳变');
  assert.equal(m.outputAfter, fixture.manualOutput);

  // 手动期间积分分量逐点冻结
  assert.ok(m.manualIntegralValues.length >= 10);
  for (const v of m.manualIntegralValues) assert.equal(v, m.integralFrozenValue);

  // 反算积分：I = u − Kp·e − D，与公开 fixture 数值一致
  assert.equal(m.fixtureCheck.matchesFormula, true);
  assert.equal(m.fixtureCheck.matchesFixtureValue, true);
  assert.ok(Math.abs(m.integralBackCalc - fixture.expectedIntegralOnAuto) < 1e-12);
  assert.equal(m.fixtureCheck.pTerm, fixture.proportionalTerm);
  assert.equal(m.fixtureCheck.dTerm, fixture.derivativeTerm);
});

// —— 材料三：周期变更 ——
test('材料三 周期变更：状态零跳变、滞后时刻正确、两回路终态一致', () => {
  const r = runPeriod();
  const m = r.metrics;

  // setDt 前后物理状态完全不变
  assert.ok(m.boundaries.length === 2);
  for (const b of m.boundaries) {
    assert.equal(b.yJump, 0, '温度在周期切换时不跳变');
    assert.equal(b.iJump, 0, '积分分量在周期切换时不跳变');
  }

  // 纯滞后 θ=2s：首个响应采样点在 (θ, θ+dt]
  assert.equal(m.lagOk, true);
  for (const lag of m.lagTests) {
    assert.ok(lag.t > 2 && lag.t <= 2 + lag.dt + 1e-9);
  }

  // 延时队列时间戳语义
  assert.equal(m.queueOk, true);

  // 滞后队列保持真实 2 秒跨度（误差不超过当前一个采样周期）
  assert.ok(m.span.spanError <= m.span.currentDt + 1e-9);

  // 固定/变速两回路共同时间点接近、终态收敛到同一平衡点
  assert.ok(m.commonPointCount >= 70);
  assert.ok(m.maxCommonDiff < 0.2, '离散节奏差异只造成小数值差');
  assert.ok(m.finalDiff < 0.01, '终态温度一致');
});

// —— 材料四：播放倍率一致性 ——
test('材料四 播放倍率：1×/2×/4× 历史与单步参考逐点相等', () => {
  const r = runPlayback();
  for (const c of r.metrics.comparisons) {
    assert.equal(c.maxAbs, 0, `${c.speed}× 与参考逐点一致`);
    assert.equal(c.points, c.n2);
    // 倍率越高墙钟耗时越短
    if (c.speed === 1) assert.ok(c.wallTime > 55);
    if (c.speed === 4) assert.ok(c.wallTime < 20);
  }
});

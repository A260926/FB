import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { convolve, raisedCosine, upsampleAndPulse, SPS } from '../src/pulse.mjs';
import { applyChannel, channelImpulse } from '../src/channel.mjs';

test('full 卷积与公开参考值一致（fixtures/sample.json）', async () => {
  const sample = JSON.parse(await readFile(new URL('../fixtures/sample.json', import.meta.url), 'utf8'));
  const got = convolve(Float64Array.from(sample.symbols), Float64Array.from(sample.channel));
  assert.equal(got.length, sample.expectedConvolution.length);
  for (let i = 0; i < got.length; i++) {
    assert.ok(Math.abs(got[i] - sample.expectedConvolution[i]) < 1e-12, `索引 ${i} 卷积值不符`);
  }
});

test('卷积长度严格为两序列长度之和减一，边界零填充且保留完整拖尾', () => {
  const a = Float64Array.from([1, 2, 3]);
  const b = Float64Array.from([1, 0, -1]);
  const c = convolve(a, b);
  assert.deepEqual(Array.from(c), [1, 2, 2, -2, -3]);
  assert.equal(c.length, a.length + b.length - 1);

  // 多径信道输出必须保留输入结束后的拖尾，不能截断到原长度
  const waveform = new Float64Array(40).fill(0);
  waveform[waveform.length - 1] = 1; // 冲激放在输入末尾，回波必然落在原长度之外
  const { output, impulse } = applyChannel(waveform, [
    { delay: 0, gain: 1 }, { delay: 8, gain: 0.6 }, { delay: 16, gain: 0.3 }
  ]);
  assert.equal(impulse.length, 17);
  assert.equal(output.length, waveform.length + impulse.length - 1);
  assert.equal(output[waveform.length - 1], 1);
  assert.equal(output[waveform.length - 1 + 8], 0.6);
  assert.equal(output[waveform.length - 1 + 16], 0.3);
});

test('成型波形是 full 卷积，长度含两侧瞬态，峰值落在符号样本点', () => {
  const symbols = [1, -1, 1];
  const pulse = raisedCosine(0.5, 4, SPS);
  const tx = upsampleAndPulse(symbols, pulse, SPS);
  assert.equal(tx.length, symbols.length * SPS + pulse.length - 1);
  // 脉冲峰值为 1 且居中
  assert.equal(pulse[pulse.length >> 1], 1);
  // 直达采样点（相位 4 对应脉冲中心）单符号响应等于符号值
  const single = upsampleAndPulse([1], pulse, SPS);
  const half = pulse.length >> 1;
  assert.equal(single.length, SPS + pulse.length - 1);
  assert.ok(Math.abs(single[half] - 1) < 1e-12);
  assert.ok(Math.abs(single[0]) < 1e-9); // 启动边界在首个符号之前几乎为零
});

test('信道冲激响应把三条径放到指定延迟，零增益径不影响结果', () => {
  const h = channelImpulse([
    { delay: 0, gain: 1 }, { delay: 8, gain: 0 }, { delay: 16, gain: 0 }
  ]);
  assert.equal(h.length, 17);
  assert.equal(h[0], 1);
  assert.equal(h[8], 0);
  assert.equal(h[16], 0);
});

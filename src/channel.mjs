// 离散三径信道：每条路径给一个样本延迟与增益，合成信道冲激响应后做 full 卷积。
// 不引入噪声（题目为离线合成材料）；多径系数由页面滑块给定。
import { convolve } from './pulse.mjs';

// taps: [{ delay: 整数样本数, gain: 系数 }]，长度固定为 3。
// 返回信道冲激响应（长度 = 最大延迟 + 1），未使用的延迟位置保持 0。
export function channelImpulse(taps) {
  if (!Array.isArray(taps) || taps.length !== 3) {
    throw new Error('需要三条离散多径');
  }
  let maxDelay = 0;
  for (const t of taps) {
    if (!Number.isInteger(t.delay) || t.delay < 0 || t.delay > 24) {
      throw new Error('多径延迟必须是 0..24 的整数样本');
    }
    maxDelay = Math.max(maxDelay, t.delay);
  }
  const h = new Float64Array(maxDelay + 1);
  for (const t of taps) h[t.delay] += t.gain;
  return h;
}

// 对过采样接收波形施加多径。full 卷积：输出比输入长 h.length-1，
// 拖尾被完整保留，边界处按零输入处理（与 fixtures/sample.json 的约定一致）。
export function applyChannel(waveform, taps) {
  const h = channelImpulse(taps);
  return { impulse: h, output: convolve(waveform, h) };
}

// 端到端离线仿真流水线。所有环节都是确定性纯计算：
// 固定种子符号 → 升余弦成型 → 三径 full 卷积 → 按相位采样 → 训练/冻结两段式 LMS → 判决。
//
// 关键约束（对应课堂要求）：
//   1. 改变采样相位会重建整条流水线：采样位置、送入均衡器的序列、训练目标对齐、
//      均衡延迟对齐全部重算，而不是只移动画面上的竖线。
//   2. 训练目标按均衡器群延迟 EQ_DELAY 对齐：第 k 步输出对应第 k-EQ_DELAY 个符号，
//      只有该符号落在训练区间时才调用 eq.train()，其余步骤只调用 eq.evaluate()。
//   3. 正式判决从 trainEnd + EQ_DELAY 开始（冻结后还要等 EQ_DELAY 个样本排空延迟线），
//      滤波启动、训练段与冻结间隙都不计入正式误码。

import { polarSymbols } from './prng.mjs';
import { raisedCosine, upsampleAndPulse, SPS } from './pulse.mjs';
import { applyChannel } from './channel.mjs';
import { LmsEqualizer, EQ_DELAY, EQ_TAPS } from './equalizer.mjs';

export { SPS, EQ_DELAY, EQ_TAPS };

export const DEFAULTS = Object.freeze({
  seed: 20261206,
  numSymbols: 160,
  rolloff: 0.5,
  span: 4,
  mu: 0.05,
  phase: 4,
  guardSymbols: 6,
  trainSymbols: 40,
  // 三条离散多径：延迟固定为 0 / 8 / 16 个样本（0、1、2 个符号周期），增益可调。
  // 默认 1.0 / 0.8 / 0.5：未均衡采样约 24% 误码，五抽头 LMS 训练后可压到零。
  taps: [
    { delay: 0, gain: 1.0 },
    { delay: 8, gain: 0.8 },
    { delay: 16, gain: 0.5 }
  ]
});

export function normalizeParams(input = {}) {
  const d = DEFAULTS;
  const p = { ...d, ...input };
  p.taps = (input.taps ?? d.taps).map((t, i) => ({
    delay: Number.isInteger(t.delay) ? t.delay : d.taps[i].delay,
    gain: Number(t.gain)
  }));
  p.seed = (p.seed >>> 0);
  p.numSymbols = Math.trunc(p.numSymbols);
  p.phase = Math.trunc(p.phase);
  p.guardSymbols = Math.trunc(p.guardSymbols);
  p.trainSymbols = Math.trunc(p.trainSymbols);
  p.mu = Number(p.mu);
  p.rolloff = Number(p.rolloff);
  p.span = Math.trunc(p.span);
  return p;
}

export function validateParams(p) {
  if (p.numSymbols < 40 || p.numSymbols > 4096) throw new Error('符号数需在 40..4096');
  if (p.phase < 0 || p.phase >= SPS) throw new Error('采样相位需在 0..7');
  if (p.guardSymbols < 0) throw new Error('启动保护符号数不能为负');
  if (p.trainSymbols < 0) throw new Error('训练符号数不能为负');
  if (!(p.mu > 0 && p.mu <= 1)) throw new Error('LMS 步长需在 (0,1]');
  if (!(p.rolloff > 0 && p.rolloff <= 1)) throw new Error('滚降系数需在 (0,1]');
  const trainEnd = p.guardSymbols + p.trainSymbols;
  if (trainEnd + EQ_DELAY >= p.numSymbols - EQ_DELAY) {
    throw new Error('训练段过长，正式判决段至少要留出一个符号');
  }
  for (const t of p.taps) {
    if (!Number.isFinite(t.gain)) throw new Error('多径系数必须是有限数值');
  }
}

export function runSimulation(rawParams = {}) {
  const p = normalizeParams(rawParams);
  validateParams(p);
  const N = p.numSymbols;

  // 1) 固定种子的极性符号
  const symbols = polarSymbols(N, p.seed);

  // 2) 每符号 8 样本的升余弦成型（full 卷积，保留两侧瞬态）
  const pulse = raisedCosine(p.rolloff, p.span, SPS);
  const txWave = upsampleAndPulse(symbols, pulse, SPS);

  // 3) 三径信道（full 卷积，拖尾完整保留）
  const channel = applyChannel(txWave, p.taps);
  const rxWave = channel.output;
  const pulseHalf = (pulse.length - 1) >> 1;
  const channelTail = channel.impulse.length - 1;

  // 4) 按接收采样相位抽取符号速率样本。
  //    full 卷积后符号 k 的脉冲中心位于 pulseHalf + k*8；约定相位 4 正对中心，
  //    因此采样索引 = pulseHalf + k*8 + (phase-4)。改相位时这里整体重算。
  const sampleIndices = new Int32Array(N);
  const sampled = new Float64Array(N);
  for (let k = 0; k < N; k++) {
    sampleIndices[k] = pulseHalf + k * SPS + (p.phase - SPS / 2);
    sampled[k] = rxWave[sampleIndices[k]];
  }

  // 5) 符号区间划分
  const trainStart = p.guardSymbols;
  const trainEnd = trainStart + p.trainSymbols;
  const decStart = trainEnd + EQ_DELAY; // 冻结后排空均衡延迟线才开始正式判决
  const lastDecision = N - 1 - EQ_DELAY; // 最后 EQ_DELAY 个符号没有足够的未来样本形成输出

  // 6) LMS：训练步与冻结判决步走不同的代码路径（见 equalizer.mjs）
  const eq = new LmsEqualizer({ taps: EQ_TAPS, mu: p.mu });
  const steps = new Array(N);
  const mseHistory = [];
  let seSum = 0;
  let frozenAt = -1;

  for (let k = 0; k < N; k++) {
    const d = k - EQ_DELAY; // 当前输出估计的发送符号编号
    const inTraining = d >= trainStart && d < trainEnd;
    let rec;
    let mode;
    if (inTraining) {
      rec = eq.train(sampled[k], symbols[d]); // 唯一会更新系数的调用
      mode = 'train';
      seSum += rec.e * rec.e;
      mseHistory.push(rec.e * rec.e);
    } else {
      if (!eq.frozen && d >= trainEnd) { eq.freeze(); frozenAt = k; }
      rec = eq.evaluate(sampled[k]); // 只移位、只输出，没有目标参数
      if (d < 0) mode = 'fill';
      else if (d < trainStart) mode = 'fill';
      else if (d < decStart) mode = 'gap';
      else mode = 'decision';
    }
    steps[k] = {
      k, d, mode, x: sampled[k], sampleIndex: sampleIndices[k],
      y: rec.y, e: rec.e ?? null, target: inTraining ? symbols[d] : null,
      weights: rec.weights, input: rec.input
    };
  }
  if (frozenAt < 0) { eq.freeze(); frozenAt = N; }
  const frozenWeights = eq.weightsSnapshot();

  // 7) 正式判决（仅 decision 区间），同时记录未均衡的原始判决作对照
  const decisions = [];
  let errors = 0;
  let rawErrors = 0;
  for (let d = decStart; d <= lastDecision; d++) {
    const k = d + EQ_DELAY;
    const s = steps[k];
    const truth = symbols[d];
    const hat = s.y >= 0 ? 1 : -1;
    // 未均衡对照必须用属于符号 d 的那个样本 sampled[d]，
    // 而不是均衡器第 k=d+2 步刚移入的 sampled[k]（那属于符号 k）。
    const rawX = sampled[d];
    const rawHat = rawX >= 0 ? 1 : -1;
    const isError = hat !== truth;
    const isRawError = rawHat !== truth;
    errors += isError ? 1 : 0;
    rawErrors += isRawError ? 1 : 0;
    decisions.push({
      d, k, sampleIndex: s.sampleIndex, x: s.x, rawSampleIndex: sampleIndices[d],
      rawX, input: s.input,
      y: s.y, hat, truth, isError, rawHat, isRawError,
      weights: s.weights
    });
  }
  const decisionCount = decisions.length;
  const trainMse = mseHistory.length ? seSum / mseHistory.length : null;

  return {
    params: p,
    constants: { SPS, EQ_TAPS, EQ_DELAY },
    symbols,
    pulse,
    txWave,
    channelImpulse: channel.impulse,
    rxWave,
    pulseHalf,
    channelTail,
    startupLen: pulseHalf + channelTail,
    tailStart: pulseHalf + N * SPS,
    sampled,
    sampleIndices,
    steps,
    mseHistory,
    trainMse,
    frozenWeights,
    frozenAt,
    updates: eq.updates,
    decisions,
    regions: { trainStart, trainEnd, decStart, lastDecision, frozenAt },
    stats: {
      decisionCount,
      errors,
      ber: decisionCount ? errors / decisionCount : null,
      rawErrors,
      rawBer: decisionCount ? rawErrors / decisionCount : null,
      maxAbs: Math.max(1e-9, ...Array.from(rxWave, (v) => Math.abs(v)))
    }
  };
}

// 眼图折叠：以两个符号（16 样本）为窗，窗起点对齐符号 m 的实际采样时刻
// （pulseHalf + m*8 + phase-4），因此采样点在每条折叠轨迹的局部坐标 0 与 8 处。
// 逐符号滑动并按符号区间着色；滤波启动/训练/间隙/正式各自独立，互不混入。
export function eyeFolds(result) {
  const { rxWave, regions, params, pulse } = result;
  const N = params.numSymbols;
  const pulseHalf = (pulse.length - 1) >> 1;
  const { trainStart, trainEnd, decStart } = regions;
  const phaseOffset = params.phase - SPS / 2;
  const folds = [];
  for (let m = 0; m + 1 < N; m++) {
    const start = pulseHalf + m * SPS + phaseOffset;
    const values = new Float64Array(2 * SPS);
    for (let q = 0; q < 2 * SPS; q++) values[q] = rxWave[start + q];
    const region = m < trainStart ? 'startup'
      : m < trainEnd ? 'train'
        : m < decStart ? 'gap' : 'decision';
    folds.push({
      m, region, values, start,
      phaseSample: values[0],       // 符号 m 的实际判决样本
      phaseSampleNext: values[SPS]  // 符号 m+1 的实际判决样本
    });
  }
  return folds;
}

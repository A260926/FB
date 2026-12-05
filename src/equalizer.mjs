// 五抽头符号间隔 LMS 自适应均衡器。
//
// 结构：FIR，延迟线 u[0] 为最新样本，y = Σ w[j]·u[j]，u[j] = x[n-j]。
// 中心抽头 j=2 对应 x[n-2]，因此均衡器引入 eqDelay = floor(TAPS/2) = 2 个符号的
// 群延迟：第 n 步输出估计的是第 n-eqDelay 个发送符号。训练目标必须按此对齐。
//
// 训练与正式判决在代码路径上严格分开：
//   - train(x, target)：才会执行 LMS 系数更新；
//   - evaluate(x)：只移位、只输出，不接收目标、不触碰系数。
// 正式段误码统计因此在结构上不可能“偷看答案继续训练”。

export const EQ_TAPS = 5;
export const EQ_DELAY = Math.floor(EQ_TAPS / 2); // 2

function centerSpike(taps) {
  const w = new Float64Array(taps);
  w[Math.floor(taps / 2)] = 1;
  return w;
}

export class LmsEqualizer {
  constructor({ taps = EQ_TAPS, mu = 0.05, weights } = {}) {
    if (!Number.isInteger(taps) || taps < 1 || taps % 2 !== 1) {
      throw new Error('抽头数必须为正奇数');
    }
    this.taps = taps;
    this.mu = mu;
    this.initialWeights = weights ? Float64Array.from(weights) : centerSpike(taps);
    this.reset();
  }

  reset() {
    this.w = Float64Array.from(this.initialWeights);
    this.u = new Float64Array(this.taps); // 缺失的历史样本按零填充
    this.frozen = false;
    this.updates = 0;
  }

  // 移入一个新样本，返回当前抽头输入向量（u[0] 最新）。
  push(x) {
    this.u.copyWithin(1, 0, this.taps - 1);
    this.u[0] = x;
    return this.u;
  }

  output() {
    let y = 0;
    for (let j = 0; j < this.taps; j++) y += this.w[j] * this.u[j];
    return y;
  }

  weightsSnapshot() {
    return Float64Array.from(this.w);
  }

  // 训练步：移位 → 输出 → 计算误差 → LMS 更新。只有这条路径能改系数。
  train(x, target) {
    if (this.frozen) throw new Error('均衡器已冻结，不能再执行训练步');
    if (typeof target !== 'number') throw new Error('训练步必须提供已知训练符号作为目标');
    this.push(x);
    const y = this.output();
    const e = target - y;
    for (let j = 0; j < this.taps; j++) this.w[j] += this.mu * e * this.u[j];
    this.updates++;
    return { y, e, weights: this.weightsSnapshot(), input: Float64Array.from(this.u) };
  }

  // 正式判决步：只移位与输出。没有 target 参数，系数保持冻结。
  evaluate(x) {
    this.push(x);
    const y = this.output();
    return { y, weights: this.weightsSnapshot(), input: Float64Array.from(this.u) };
  }

  freeze() {
    this.frozen = true;
  }
}

// 纯滞后队列：保存带真实时间戳的历史输入，按时间（而非数组下标）取回滞后值。
// 这样无论采样周期如何改变，滞后时长 theta 始终具有真实秒数含义。

export class DelayQueue {
  // theta: 纯滞后时长（秒）
  constructor(theta) {
    this.theta = theta;
    /** @type {{t:number, v:number}[]} 按 t 升序 */
    this.samples = [];
  }

  // 记录 t 时刻施加的输入值
  push(t, v) {
    const last = this.samples[this.samples.length - 1];
    if (last && t < last.t) throw new Error('DelayQueue 只接受时间单调递增的样本');
    this.samples.push({ t, v });
    this._prune(t);
  }

  // 取回 t 时刻“生效”的输入，即 t-theta 时刻（或之前最近）写入的值。
  // 历史不足时返回 initialValue（启动阶段对象尚未感受到任何输入）。
  at(t, initialValue = 0) {
    const target = t - this.theta;
    if (this.samples.length === 0 || target < this.samples[0].t) return initialValue;
    // 二分找最后一个样本时间 <= target
    let lo = 0;
    let hi = this.samples.length - 1;
    while (lo < hi) {
      const mid = (lo + hi + 1) >> 1;
      if (this.samples[mid].t <= target) lo = mid;
      else hi = mid - 1;
    }
    return this.samples[lo].v;
  }

  // 丢弃已不可能再被取到的旧样本（其时间戳已早于当前 t-theta）
  _prune(t) {
    const cutoff = t - this.theta;
    let i = 0;
    while (i < this.samples.length - 1 && this.samples[i + 1].t <= cutoff) i++;
    if (i > 0) this.samples.splice(0, i);
  }

  // 采样周期变更时队列无需重建：队列携带的是真实时间戳，
  // 时间含义自动保留。仅当 theta 本身变化时调用本方法。
  setTheta(theta) {
    this.theta = theta;
  }

  // 队列中最早样本的时间戳（用于检查滞后是否已“填满”）
  firstTime() {
    return this.samples.length ? this.samples[0].t : null;
  }
}

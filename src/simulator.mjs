// 单回路仿真器：把 PID 与 FOPDT 对象按采样周期耦合，记录完整历史。
//
// 采样周期 h 可以在线修改：
//   - PID 的积分状态 I 是按 h·Ki·e 累加的真实量，微分使用本次实际 h 差分，
//     改 h 后下一拍自然按新周期计算，无需换算或清零；
//   - 滞后队列携带真实时间戳，改 h 后按时间取回的滞后量仍是 θ 秒之前的值；
//   - 对象离散公式对任意 h 都是 ZOH 精确解。
// 因此周期变更保留的是“物理状态”，而不是数组下标。

import { FopdtPlant } from './plant.mjs';
import { PID } from './pid.mjs';
import { MODEL, DEFAULT_DT, HISTORY_CAP } from './defaults.mjs';

export class Simulator {
  // pidParams: { kp, ki, kd, uMin, uMax, kb? }
  constructor(pidParams, opts = {}) {
    this.plant = new FopdtPlant(MODEL, opts.initialOutput ?? 0);
    this.pid = new PID(pidParams);
    this.dt = opts.dt ?? DEFAULT_DT;
    this.sp = opts.sp ?? MODEL.y0;
    this.stepCount = 0;
    this.history = [];
    this._record({
      u: opts.initialOutput ?? 0, unsat: opts.initialOutput ?? 0,
      p: 0, i: 0, d: 0, e: 0, saturated: false,
      windupCorrection: 0, mode: this.pid.mode,
    });
  }

  get t() { return this.plant.t; }
  get y() { return this.plant.y; }

  setSp(v) { this.sp = v; }

  setPidParams(params) { this.pid.setParams(params); }

  setDt(newDt) {
    if (!(newDt > 0)) throw new Error('采样周期必须为正数');
    this.dt = newDt; // 仅改变后续区间长度，状态量原样保留
  }

  enterManual() {
    this.pid.enterManual(this._lastOutput());
  }

  setManualOutput(u) {
    this.pid.setManualOutput(u);
  }

  enterAuto() {
    // 由当前真实输出反算积分状态
    this.pid.enterAuto(this.sp, this.plant.y);
  }

  get mode() { return this.pid.mode; }

  // 推进一个采样周期
  step() {
    const h = this.dt;
    const c = this.pid.update(this.sp, this.plant.y, h);
    const y = this.plant.step(h, c.u);
    this.stepCount++;
    this._record({ ...c, y });
    return c;
  }

  _lastOutput() {
    return this.history.length ? this.history[this.history.length - 1].u : 0;
  }

  _record(c) {
    this.history.push({
      t: this.plant.t,
      dt: this.dt,
      sp: this.sp,
      y: c.y ?? this.plant.y,
      u: c.u,
      unsat: c.unsat,
      p: c.p,
      i: c.i,
      d: c.d,
      e: c.e,
      saturated: c.saturated,
      windupCorrection: c.windupCorrection,
      uMax: this.pid.params.uMax,
      mode: c.mode,
    });
    if (this.history.length > HISTORY_CAP) {
      this.history.splice(0, this.history.length - HISTORY_CAP);
    }
  }

  latest() {
    return this.history[this.history.length - 1];
  }
}

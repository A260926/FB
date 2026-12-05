// 理想式 PID 控制器（输出量纲与执行器一致，0..1）
//
//   u = Kp·e + I + D,   e = SP − PV
//   I 的更新： I[k+1] = I[k] + h·( Ki·e + Kb·(u_sat − u_unsat) )
//
// 设计要点：
// 1. 积分状态 I 本身就是“积分分量”，单位与输出相同；按 Ki·e·h 累加，
//    所以改变采样周期 h 时 I 是真实物理量，不需要按数组长度换算。
// 2. 抗积分饱和采用回算法（back-calculation）：饱和时多出 (u_sat−u_unsat)
//    经回算增益 Kb 反馈回积分器，解除饱和后积分量已被拉回合理区间，
//    不会因历史积分过大而长时间贴边。
// 3. 微分作用于测量值：D = Kd·(PV[k−1]−PV[k])/h。设定值 SP 阶跃时
//    PV 不突变，因此不会产生微分冲击（derivative kick）。
// 4. 手动→自动无扰切换：按当前真实输出反算 I = u − Kp·e − D，
//    切换瞬间输出保持不变（fixtures/sample.json 的公开约定即此式）。

export class PID {
  // params: { kp, ki, kd, uMin, uMax, kb? }
  constructor(params) {
    this.setParams(params);
    this.mode = 'auto'; // 'auto' | 'manual'
    this.I = 0; // 积分状态（= 界面显示的积分分量）
    this.prevPv = null; // 上一采样时刻测量值，null 表示尚无差分
    this.manualOutput = this.params.uMin;
    this.lastError = 0;
  }

  setParams(params) {
    const p = { ...params };
    p.uMin = p.uMin ?? 0;
    p.uMax = p.uMax ?? 1;
    // 默认回算增益取 Kb = Ki/Kp，即回算时间 Tt = Ti = Kp/Ki
    if (p.kb == null) p.kb = p.kp > 0 ? p.ki / p.kp : p.ki;
    this.params = p;
  }

  // 稳态初始化：温度已在设定值附近时从干净状态启动
  reset(pv) {
    this.I = 0;
    this.prevPv = pv;
    this.mode = 'auto';
    this.manualOutput = this.params.uMin;
  }

  // 进入手动模式：冻结积分，输出交由外部直接指定
  enterManual(currentOutput) {
    this.mode = 'manual';
    this.manualOutput = this._clamp(currentOutput);
  }

  // 手动模式下直接改变执行器输出
  setManualOutput(u) {
    if (this.mode !== 'manual') throw new Error('仅手动模式可直接指定输出');
    this.manualOutput = this._clamp(u);
  }

  // 手动→自动：由当前输出反算积分状态，保证切换瞬间输出不跳变。
  // 切换瞬间测量值尚未产生新差分，取 D = 0。
  enterAuto(sp, pv) {
    const e = sp - pv;
    this.I = this.manualOutput - this.params.kp * e;
    this.prevPv = pv;
    this.mode = 'auto';
    return this.I;
  }

  // 一个采样周期的计算。h 为本次实际采样周期（秒），允许逐次不同。
  // 返回各分量与饱和标志，供界面显示与测试断言。
  update(sp, pv, h) {
    const { kp, ki, kd, kb, uMin, uMax } = this.params;
    if (this.mode === 'manual') {
      const u = this._clamp(this.manualOutput);
      // 手动期间不积分，但持续跟踪测量值，使切回自动后差分连续
      this.prevPv = pv;
      this.lastError = sp - pv;
      return {
        u, unsat: u, p: 0, i: this.I, d: 0,
        e: this.lastError, saturated: false, windupCorrection: 0, mode: 'manual',
      };
    }

    const e = sp - pv;
    const p = kp * e;
    // 微分作用于测量值：SP 不出现在差分中（写成 prev−pv 使零差分恰为 +0）
    let d = 0;
    if (this.prevPv != null && h > 0) d = kd * (this.prevPv - pv) / h;

    const unsat = p + this.I + d;
    const u = this._clamp(unsat);
    const saturated = u !== unsat;
    // 回算抗积分累积：未饱和时 (u-unsat)=0，退化为普通积分
    const windupCorrection = kb * (u - unsat);
    this.I += h * (ki * e + windupCorrection);

    this.prevPv = pv;
    this.lastError = e;
    return {
      u, unsat, p, i: this.I, d,
      e, saturated, windupCorrection, mode: 'auto',
    };
  }

  _clamp(v) {
    return Math.min(this.params.uMax, Math.max(this.params.uMin, v));
  }
}

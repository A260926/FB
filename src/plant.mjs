// 被控对象：一阶惯性 + 纯滞后（FOPDT）
//
//   连续模型： τ · dT/dt + (T − T0) = K · u(t − θ)
//
// 离散方法：控制器采样周期 h 下，对输入在一个采样区间内按零阶保持（ZOH）
// 精确离散化。令 a = exp(−h/τ)，则
//
//   T[k+1] = T0 + a·(T[k] − T0) + K·(1 − a)·u_delayed[k]
//
// 其中 u_delayed[k] 是经过 θ 秒纯滞后后的执行器输出，由 DelayQueue 按
// 真实时间戳取回。该公式是一阶线性 ODE 在分段恒定输入下的解析解，
// 不是前向欧拉近似；改变 h 时稳定性与稳态增益不变。

import { DelayQueue } from './delay-queue.mjs';

export class FopdtPlant {
  // params: { K, tau, theta, y0 }
  constructor(params, initialOutput = 0) {
    this.K = params.K;
    this.tau = params.tau;
    this.theta = params.theta;
    this.y0 = params.y0;
    this.t = 0; // 仿真时间 s
    this.y = params.y0; // 当前温度 °C
    // 启动阶段（滞后尚未填满）对象只感受到“初始恒定输出”
    this.delay = new DelayQueue(params.theta);
    this.initialOutput = initialOutput;
    this.delay.push(0, initialOutput);
  }

  // 施加执行器输出 u（在区间 [t, t+h) 内保持），推进一个采样区间 h。
  step(h, u) {
    // 先取本区间开始时刻生效的滞后输入 u(t−θ)，再把新输出按时间 t 入队，
    // 保证 t 时刻计算的输出最早在 t+θ 之后才被对象感受到。
    const uDelayed = this.delay.at(this.t, this.initialOutput);
    const a = Math.exp(-h / this.tau);
    this.y = this.y0 + a * (this.y - this.y0) + this.K * (1 - a) * uDelayed;
    this.delay.push(this.t, u);
    this.t += h;
    return this.y;
  }

  // 当前时刻对象“实际感受到”的滞后输入（供界面与测试核对滞后时刻）
  delayedInputNow() {
    return this.delay.at(this.t, this.initialOutput);
  }
}

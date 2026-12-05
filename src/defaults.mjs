// 全局限定与默认参数（演示对象固定：一阶惯性 + 2 秒纯滞后）
// 温度单位 °C，执行器输出 u 为 0..1 的归一化量。

// 固定被控对象：tau * dT/dt + (T - T0) = K * u(t - theta)
export const MODEL = {
  K: 40, // 静态增益 °C（u=1 稳态温升）
  tau: 10, // 惯性时间常数 s
  theta: 2, // 纯滞后 s（题目固定两秒）
  y0: 20, // 环境温度 / 初始温度 °C
};

export const DEFAULT_DT = 0.5; // 控制器采样周期 s（可调）

// 方案 A：温和整定
export const DEFAULT_PID_A = {
  kp: 0.08, // 比例 1/°C
  ki: 0.02, // 积分 1/(°C·s)
  kd: 0.1, // 微分 s/°C
  uMin: 0,
  uMax: 1,
  kb: null, // null 表示取默认回算增益 Ki/Kp（即 Tt = Ti）
};

// 方案 B：激进整定且执行器上限更低，便于演示饱和与抗积分累积
export const DEFAULT_PID_B = {
  kp: 0.15,
  ki: 0.05,
  kd: 0.05,
  uMin: 0,
  uMax: 0.7,
  kb: null,
};

export const HISTORY_CAP = 12000; // 每条曲线最多保留的采样点数
export const CHART_WINDOW_S = 60; // 图表滚动窗口 s

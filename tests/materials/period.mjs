// 材料三：采样周期变更（保留物理状态，而非数组下标）
//
// 两条同参回路跑同一设定值工况：
//   - 固定回路：dt 始终 0.5s；
//   - 变速回路：dt 在 0.5s → 1.0s → 0.25s 之间切换。
// 另做开环阶跃实验核对纯滞后时刻：输出在 t=0 阶跃，温度恰在 θ=2s
// 之后开始变化，首个出现响应的采样点落在 (θ, θ+dt] 内，与 dt 取值无关。
//
// 周期变更时积分状态 I 与温度 y 都是连续物理量，setDt 只改后续区间长度，
// 不允许状态突变或清零；滞后队列按真实时间戳工作，时间跨度始终为 θ 秒。

import { Simulator } from '../../src/simulator.mjs';
import { DelayQueue } from '../../src/delay-queue.mjs';
import { DEFAULT_PID_A, MODEL } from '../../src/defaults.mjs';

export const meta = {
  id: 'sample-period-change',
  title: '材料三 · 周期变更',
  desc: '运行中改变采样周期，检查状态连续性、2 秒滞后时刻与终值一致性。',
  checks: [
    'setDt 调用前后温度与积分分量逐字节不变（状态按物理量保留）',
    '开环阶跃后温度首个响应采样点落在 (θ, θ+dt]，与 dt 取值无关',
    '滞后队列按真实时间戳取回 θ 秒前的值（非数组下标）',
    '固定 dt 与变速 dt 两回路在共同时间点温度一致、终态相同',
  ],
};

// 直接对延时队列做时间戳语义测试：按真实使用顺序穿插写入/取回，
// 验证取回的永远是恰 θ 秒之前（含）最近写入的值，与写入节奏无关。
function queueSemantics() {
  const q = new DelayQueue(2);
  const r = {};
  q.push(0, 10);
  r.beforeFill = q.at(1.0, -1); // 滞后未填满 → 初始值 -1
  q.push(0.5, 11);
  q.push(1.5, 12);
  r.atTwo = q.at(2.0, -1); // 目标 t=0 → 值 10
  r.atTwoFour = q.at(2.4, -1); // 目标 t=0.4 → 仍是值 10
  q.push(2.0, 13);
  r.atTwoFive = q.at(2.5, -1); // 目标 t=0.5 → 值 11
  q.push(3.0, 14);
  q.push(4.25, 15);
  r.atLate = q.at(6.25, -1); // 目标 t=4.25 → 值 15
  return r;
}

// 开环阶跃：手动模式 t=0 起 u=1，找温度首次明显偏离初值的采样时刻
function firstResponseTime(dt, threshold = 0.05) {
  const sim = new Simulator({ ...DEFAULT_PID_A }, { sp: MODEL.y0, dt });
  sim.enterManual();
  sim.setManualOutput(1);
  for (let k = 0; k < 60; k++) {
    sim.step();
    if (Math.abs(sim.y - MODEL.y0) > threshold) return { t: sim.t, dt, y: sim.y };
  }
  return { t: null, dt, y: sim.y };
}

export function run() {
  // —— 闭环对比：固定 dt vs 变速 dt ——
  const fixed = new Simulator({ ...DEFAULT_PID_A }, { sp: 55, dt: 0.5 });
  const varied = new Simulator({ ...DEFAULT_PID_A }, { sp: 55, dt: 0.5 });
  const T_END = 80;
  const schedule = [
    { until: 20, dt: 0.5 },
    { until: 40, dt: 1.0 },
    { until: T_END, dt: 0.25 },
  ];

  const boundaries = [];
  for (const seg of schedule) {
    if (varied.t >= T_END - 1e-9) break;
    if (seg.dt !== varied.dt) {
      // 切换前快照 → setDt → 切换后立即快照：状态量必须完全不变
      const before = { t: varied.t, y: varied.y, I: varied.pid.I, dt: varied.dt };
      varied.setDt(seg.dt);
      const after = { t: varied.t, y: varied.y, I: varied.pid.I, dt: varied.dt };
      boundaries.push({
        at: before.t,
        dtFrom: before.dt,
        dtTo: after.dt,
        yJump: Math.abs(after.y - before.y),
        iJump: Math.abs(after.I - before.I),
      });
    }
    const segEnd = Math.min(seg.until, T_END);
    while (varied.t < segEnd - 1e-9) varied.step();
  }
  while (fixed.t < T_END - 1e-9) fixed.step();

  // 共同时间点（整数秒）温度对比：离散节奏不同只允许小幅数值差
  const fixedAt = new Map(fixed.history.map((p) => [Math.round(p.t * 1000) / 1000, p]));
  const common = [];
  let maxCommonDiff = 0;
  for (const p of varied.history) {
    const key = Math.round(p.t);
    if (Math.abs(p.t - key) > 1e-9) continue;
    const fp = fixedAt.get(key);
    if (fp) {
      const d = Math.abs(fp.y - p.y);
      maxCommonDiff = Math.max(maxCommonDiff, d);
      common.push({ t: key, yFixed: fp.y, yVaried: p.y, diff: d });
    }
  }

  // 滞后队列时间跨度：最老样本与 t−θ 的差不超过当前一个采样周期
  const queue = varied.plant.delay;
  const span = {
    now: varied.t,
    oldest: queue.firstTime(),
    theta: MODEL.theta,
    currentDt: varied.dt,
    spanError: queue.firstTime() != null
      ? Math.abs((varied.t - MODEL.theta) - queue.firstTime())
      : null,
  };

  // —— 开环滞后时刻，三种 dt ——
  const lagTests = [0.25, 0.5, 1.0].map((dt) => firstResponseTime(dt));
  // 首个响应采样点必须落在 (θ, θ+dt]
  const lagOk = lagTests.every((r) =>
    r.t != null && r.t > MODEL.theta + 1e-12 && r.t <= MODEL.theta + r.dt + 1e-9);

  const qs = queueSemantics();
  const queueOk = qs.atTwo === 10 && qs.atTwoFour === 10 && qs.atTwoFive === 11
    && qs.atLate === 15 && qs.beforeFill === -1;

  return {
    meta,
    traces: [
      { label: '固定 dt=0.5s', points: fixed.history },
      { label: '变速 dt 0.5/1.0/0.25', points: varied.history },
    ],
    events: boundaries.map((b) => ({ t: b.at, type: `dt → ${b.dtTo}s` })),
    summary: [
      `周期切换 ${boundaries.length} 次，setDt 前后温度/积分跳变均为 ${Math.max(0, ...boundaries.flatMap((b) => [b.yJump, b.iJump])).toExponential(0)}`,
      `滞后实验（θ=${MODEL.theta}s）：` + lagTests.map((r) => `dt=${r.dt}s 首个响应点 t=${r.t?.toFixed(2)}s`).join('；'),
      `共同时间点 ${common.length} 个，最大温度差 ${maxCommonDiff.toFixed(3)}°C；终值差 ${Math.abs(fixed.y - varied.y).toExponential(1)}°C`,
      `滞后队列最老样本 t=${span.oldest?.toFixed(2)}s，距 t−θ 误差 ${span.spanError?.toFixed(3)}s（≤ 当前 dt=${span.currentDt}s）`,
    ],
    metrics: {
      boundaries,
      commonPointCount: common.length,
      maxCommonDiff,
      span,
      lagTests,
      lagOk,
      queue: qs,
      queueOk,
      finalTempFixed: fixed.y,
      finalTempVaried: varied.y,
      finalDiff: Math.abs(fixed.y - varied.y),
    },
  };
}

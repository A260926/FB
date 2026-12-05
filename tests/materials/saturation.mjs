// 材料一：饱和恢复（回算抗积分累积）
//
// 场景：温度 20°C、设定值 60°C，大偏差使执行器立刻撞上 uMax。
// 对照两条回路：一条启用回算（Kb=Ki/Kp），另一条 Kb=0（饱和期间仍照常积分，
// 即典型积分累积）。比较两者退出饱和后是否长时间贴边。

import { Simulator } from '../../src/simulator.mjs';
import { DEFAULT_PID_B } from '../../src/defaults.mjs';

export const meta = {
  id: 'saturation-recovery',
  title: '材料一 · 饱和恢复',
  desc: '设定值阶跃到 45°C（uMax=0.7 对应稳态 48°C，可达）制造持续饱和，对比回算抗饱和与无回算（Kb=0）两条回路的贴边时长。',
  checks: [
    '两条回路都真实进入饱和（u = uMax）',
    '回算回路退出饱和后 u 立即跟随未饱和算值，不再贴边',
    '无回算回路因历史积分过大，退出饱和明显更晚',
    '回算回路积分分量始终有界，结束时 I < uMax',
  ],
};

function runOne(kb, steps = 200) {
  const params = { ...DEFAULT_PID_B, kb };
  const sim = new Simulator(params, { sp: 45 });
  const events = [];
  let wasSat = false;
  let firstSatAt = null;
  let firstRecoverAt = null;
  let satSamples = 0;
  let maxPinned = 0;
  let pinnedRun = 0;
  for (let k = 0; k < steps; k++) {
    const c = sim.step();
    if (c.saturated) {
      if (!wasSat) {
        if (firstSatAt == null) firstSatAt = sim.t;
        events.push({ t: sim.t, type: '进入饱和' });
      }
      satSamples++;
      pinnedRun++;
      wasSat = true;
    } else if (wasSat) {
      if (firstRecoverAt == null) firstRecoverAt = sim.t;
      maxPinned = Math.max(maxPinned, pinnedRun);
      pinnedRun = 0;
      wasSat = false;
      events.push({ t: sim.t, type: '退出饱和' });
    }
  }
  maxPinned = Math.max(maxPinned, pinnedRun);
  const last = sim.latest();
  const maxI = Math.max(...sim.history.map((p) => p.i));
  return {
    sim,
    events,
    points: sim.history,
    metrics: {
      uMax: params.uMax,
      firstSatAt,
      firstRecoverAt,
      saturatedAtEnd: last.saturated,
      saturatedSamples: satSamples,
      totalSamples: steps,
      saturationFraction: satSamples / steps,
      maxContiguousPinnedSteps: maxPinned,
      maxI,
      finalU: last.u,
      finalI: last.i,
      finalUnsat: last.unsat,
    },
  };
}

export function run() {
  const withBackCalc = runOne(null); // 默认 Kb = Ki/Kp
  const noBackCalc = runOne(0); // 饱和期间积分不回算，制造 windup
  return {
    meta,
    traces: [
      { label: '回算抗饱和', points: withBackCalc.points },
      { label: '无回算 Kb=0', points: noBackCalc.points },
    ],
    events: withBackCalc.events,
    summary: [
      `回算回路：${fmtSat(withBackCalc.metrics)}；积分峰值 I=${withBackCalc.metrics.maxI.toFixed(3)}`,
      `无回算：${fmtSat(noBackCalc.metrics)}；积分峰值 I=${noBackCalc.metrics.maxI.toFixed(3)}`,
      `结束时贴边比例：回算 ${(withBackCalc.metrics.saturationFraction * 100).toFixed(0)}% vs 无回算 ${(noBackCalc.metrics.saturationFraction * 100).toFixed(0)}%`,
    ],
    metrics: { withBackCalc: withBackCalc.metrics, noBackCalc: noBackCalc.metrics },
  };
}

function fmtSat(m) {
  return `${m.firstSatAt?.toFixed(1)}s 首次饱和 / ${m.firstRecoverAt == null ? '未恢复' : m.firstRecoverAt.toFixed(1) + 's 首次恢复'}，最长连贴 ${m.maxContiguousPinnedSteps} 拍`;
}

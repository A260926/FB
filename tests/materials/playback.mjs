// 材料四：不同播放倍率的一致性
//
// 同一参数、同一设定值工况，分别用 1×、2×、4× 倍率的 PlaybackClock
// 喂入不同的墙钟增量序列，推进到相同仿真时刻。由于仿真只按采样拍数
// 推进、与墙钟节奏无关，三条历史在相同仿真时间点上必须逐点相等。
// 另在中途改变采样周期，验证倍率与周期变更叠加后结论仍成立。

import { Simulator } from '../../src/simulator.mjs';
import { PlaybackClock } from '../../src/clock.mjs';
import { DEFAULT_PID_A } from '../../src/defaults.mjs';

export const meta = {
  id: 'playback-speed-consistency',
  title: '材料四 · 播放倍率一致性',
  desc: '1×/2×/4× 播放到同一仿真时刻，历史必须逐点一致；中途改采样周期亦然。',
  checks: [
    '不同倍率到达同一仿真时间所需墙钟时间不同，但拍数相同',
    '同一仿真时刻 t、SP、温度、输出、积分分量逐点相等',
    '倍率与周期变更叠加后，历史仍与单步参考仿真一致',
  ],
};

function runAtSpeed(speed, targetSimTime, changeDt) {
  const sim = new Simulator({ ...DEFAULT_PID_A }, { sp: 52, dt: 0.5 });
  const clock = new PlaybackClock(sim, speed);
  // 用不整齐的墙钟帧间隔（0.016s 上下抖动），模拟真实 rAF
  let wall = 0;
  let frame = 0;
  let changed = false;
  while (sim.t < targetSimTime - 1e-9) {
    const wallDt = 0.016 + (frame % 3) * 0.0017;
    clock.advance(wallDt);
    wall += wallDt;
    frame++;
    if (changeDt && !changed && sim.t >= 25) {
      sim.setDt(0.8);
      changed = true;
    }
  }
  return { sim, wall, frames: frame };
}

// 单步参考：完全不经过时钟，逐拍推进
function runReference(targetSimTime, changeDt) {
  const sim = new Simulator({ ...DEFAULT_PID_A }, { sp: 52, dt: 0.5 });
  let changed = false;
  while (sim.t < targetSimTime - 1e-9) {
    if (changeDt && !changed && sim.t >= 25) {
      sim.setDt(0.8);
      changed = true;
    }
    sim.step();
  }
  return sim;
}

function maxPointDiff(h1, h2) {
  const n = Math.min(h1.length, h2.length);
  let maxAbs = 0;
  let where = -1;
  for (let k = 0; k < n; k++) {
    const d = Math.max(
      Math.abs(h1[k].t - h2[k].t),
      Math.abs(h1[k].y - h2[k].y),
      Math.abs(h1[k].u - h2[k].u),
      Math.abs(h1[k].i - h2[k].i),
      Math.abs(h1[k].sp - h2[k].sp),
    );
    if (d > maxAbs) { maxAbs = d; where = k; }
  }
  return { maxAbs, where, n1: h1.length, n2: h2.length };
}

export function run() {
  const TARGET = 60;
  const ref = runReference(TARGET, true);
  const runs = [1, 2, 4].map((speed) => ({ speed, ...runAtSpeed(speed, TARGET, true) }));
  const comparisons = runs.map((r) => ({
    speed: r.speed,
    wallTime: r.wall,
    frames: r.frames,
    points: r.sim.history.length,
    ...maxPointDiff(r.sim.history, ref.history),
  }));

  return {
    meta,
    traces: [
      { label: '单步参考', points: ref.history },
      ...runs.map((r) => ({ label: `${r.speed}× 播放`, points: r.sim.history })),
    ],
    events: [],
    summary: comparisons.map((c) =>
      `${c.speed}×：墙钟 ${c.wallTime.toFixed(2)}s / ${c.frames} 帧，${c.points} 拍，对参考最大偏差 ${c.maxAbs.toExponential(1)}`),
    metrics: { comparisons, targetSimTime: TARGET },
  };
}

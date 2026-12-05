// 程序转弯与侧风 · 教学模拟核心（纯计算，无 DOM）
//
// 约定：
//   - 航向 heading 从正北顺时针，单位弧度；世界坐标 x=东，y=北。
//   - 速度 kt，距离 nm，时间 s。
//   - 所有段在同一条模拟时钟上推进。模拟器内部只按固定步长 stepSec 走“tick”；
//     播放倍率只决定每次画面更新执行多少个 tick，从不改变 tick 的步长或顺序，
//     因此不同倍率得到相同轨迹。
//   - 定时段按空中时间结束，与地速/顺风无关。
//   - 截获段每步都检测“相对参考线符号翻转”的跨越事件；即使粗步长一步跨过整条线，
//     也会在步内二分细化出真实落点。
//   - 暂停改风只更新后续积分所用的风；已有路径点保持原样，并在改风位置留下分界标记。

export const DEG = Math.PI / 180;
export const KT_TO_NM_PER_SEC = 1 / 3600;
export const EPS_T = 1e-10;
export const EPS_CROSS = 1e-12;
export const MAX_TICKS = 400000;
export const MAX_CROSSING_REFINEMENTS = 60;

export const REASON_LABELS = {
  duration: '空中时间到',
  crossed: '跨越参考线',
  timeout: '截获超时',
  complete: '计划完成',
};

export const REASON_HINTS = {
  duration: '按空中时间结束，地速再快也不会缩短',
  crossed: '检测到参考线跨越事件，落点已细化',
  timeout: '到达最大空中时间仍未跨越参考线',
  complete: '所有计划段执行完毕',
};

export class SimError extends Error {
  constructor(message) {
    super(message);
    this.name = 'SimError';
  }
}

export const wrapHeading = (rad) => {
  const tau = Math.PI * 2;
  return ((rad % tau) + tau) % tau;
};

export const headingRad = (deg) => wrapHeading(deg * DEG);
export const headingDeg = (rad) => ((rad / DEG) % 360 + 360) % 360;
export const clone = (value) => structuredClone(value);

/** 风“从 fromDeg 吹来”：吹向为 from+180°。返回 nm/s 分量。 */
export function windVector(wind) {
  const from = (Number(wind.fromDeg) || 0) * DEG;
  const kt = Number(wind.kt) || 0;
  return {
    east: -Math.sin(from) * kt * KT_TO_NM_PER_SEC,
    north: -Math.cos(from) * kt * KT_TO_NM_PER_SEC,
  };
}

/** 地面速度分量（kt），用于仪表显示。 */
export function groundVelocity(headingDegValue, airspeedKt, wind) {
  const h = headingRad(headingDegValue);
  const w = windVector(wind);
  const eastKt = airspeedKt * Math.sin(h) + w.east * 3600;
  const northKt = airspeedKt * Math.cos(h) + w.north * 3600;
  return { eastKt, northKt, speedKt: Math.hypot(eastKt, northKt) };
}

/** 默认演练：直飞 → 定时右转 → 南向直飞 → 截获参考线。 */
export function defaultPlan() {
  return [
    { type: 'straight', name: '直飞段', headingDeg: 90, durationSec: 12 },
    { type: 'turn', name: '定时右转', direction: 1, durationSec: 30 },
    { type: 'straight', name: '南向直飞', headingDeg: 180, durationSec: 20 },
    {
      type: 'capture', name: '截获参考线', headingDeg: 180,
      reference: { aheadNm: 1.2, lineHeadingDeg: 90 },
      maxDurationSec: 120,
    },
  ];
}

export const DEFAULT_STEP_SEC = 0.05;
export const STEP_PRESETS = [0.05, 1, 2, 5, 12];

export function defaultConfig() {
  return {
    airspeedKt: 100,
    turnRateDegPerSec: 3,
    wind: { fromDeg: 0, kt: 0 },
    stepSec: DEFAULT_STEP_SEC,
    initialHeadingDeg: 90,
    plan: defaultPlan(),
  };
}

function makeScenario(name, wind, stepSec, plan) {
  return { name, config: { ...defaultConfig(), wind, stepSec, plan } };
}

/** 常用场景配置：无风 / 侧风 / 粗步长一步越线。 */
export function scenarioConfigs() {
  return {
    noWind: makeScenario('无风基准', { fromDeg: 0, kt: 0 }, 1, defaultPlan()),
    crosswind: makeScenario('东向侧风 30 kt（来向 270°）', { fromDeg: 270, kt: 30 }, 1, defaultPlan()),
    coarse: makeScenario('粗步长 12 s，一步跨过参考线', { fromDeg: 0, kt: 0 }, 12, [
      { type: 'straight', name: '直飞段', headingDeg: 90, durationSec: 12 },
      { type: 'turn', name: '定时右转', direction: 1, durationSec: 30 },
      { type: 'capture', name: '短距离截获', headingDeg: 180,
        reference: { aheadNm: 0.4, lineHeadingDeg: 90 }, maxDurationSec: 120 },
    ]),
  };
}

export function normalizeConfig(input = {}) {
  const base = defaultConfig();
  const cfg = {
    airspeedKt: Math.max(1, Number(input.airspeedKt ?? base.airspeedKt)),
    turnRateDegPerSec: Math.max(0.1, Number(input.turnRateDegPerSec ?? base.turnRateDegPerSec)),
    wind: {
      fromDeg: (((Number(input.wind?.fromDeg ?? base.wind.fromDeg) % 360) + 360) % 360),
      kt: Math.max(0, Number(input.wind?.kt ?? base.wind.kt)),
    },
    stepSec: Math.max(0.001, Number(input.stepSec ?? base.stepSec)),
    initialHeadingDeg: Number(input.initialHeadingDeg ?? base.initialHeadingDeg),
    plan: clone(input.plan ?? base.plan),
  };
  if (!Array.isArray(cfg.plan) || cfg.plan.length === 0) throw new SimError('计划至少需要一个段');
  cfg.plan.forEach((seg, i) => {
    if (!['straight', 'turn', 'capture'].includes(seg.type)) {
      throw new SimError(`第 ${i + 1} 段类型未知：${seg.type}`);
    }
    if (seg.type !== 'capture' && !(Number(seg.durationSec) > 0)) {
      throw new SimError(`第 ${i + 1} 段时长必须为正`);
    }
    if (seg.type === 'capture') {
      if (seg.maxDurationSec == null) seg.maxDurationSec = 120;
      if (!(Number(seg.maxDurationSec) > 0)) {
        throw new SimError(`第 ${i + 1} 段最大时长必须为正`);
      }
    }
  });
  return cfg;
}

export function createRun(configInput = {}) {
  const config = normalizeConfig(clone(configInput));
  const firstHeading = config.plan[0].headingDeg ?? config.initialHeadingDeg;
  const run = {
    config,
    plan: config.plan,
    cursor: 0,
    t: 0,
    x: 0,
    y: 0,
    heading: headingRad(firstHeading),
    seg: null,
    segments: [],
    path: [{ t: 0, x: 0, y: 0, heading: headingRad(firstHeading) }],
    markers: [],
    finished: false,
    endReason: null,
    checkpoints: [],
    tickCount: 0,
  };
  beginSegment(run, 0);
  return run;
}

function snapshot(run) {
  const copy = { ...run };
  delete copy.checkpoints;
  return clone(copy);
}

export function createCheckpoint(run) {
  return snapshot(run);
}

/** 由段起点快照恢复一个可继续推进的新 run。checkpoints 前缀由调用方保留。 */
export function restoreRun(checkpoint, checkpoints = []) {
  const run = clone(checkpoint);
  run.checkpoints = checkpoints;
  return run;
}

function beginSegment(run, index) {
  if (index >= run.plan.length) {
    run.seg = null;
    run.finished = true;
    run.endReason = 'complete';
    return;
  }
  const planSeg = run.plan[index];
  const captureHeading = planSeg.headingDeg != null ? headingRad(planSeg.headingDeg) : run.heading;

  const record = {
    index,
    type: planSeg.type,
    name: planSeg.name || `第 ${index + 1} 段`,
    startT: run.t,
    startPose: { t: run.t, x: run.x, y: run.y, heading: run.heading },
    endT: null,
    endPose: null,
    durationSec: null,
    endReason: null,
    reasonText: null,
    crossing: null,
    status: 'active',
    line: null,
    turnAngleDeg: null,
  };
  run.segments[index] = record;

  const seg = {
    index,
    startT: run.t,
    startX: run.x,
    startY: run.y,
    startHeading: run.heading,
    prevRel: null,
    line: null,
  };

  if (planSeg.type === 'turn') {
    seg.direction = planSeg.direction === -1 || planSeg.direction === 'left' ? -1 : 1;
  }
  if (planSeg.type === 'capture') {
    const ahead = Number(planSeg.reference?.aheadNm ?? 0);
    const lineHeading = planSeg.reference?.lineHeadingDeg ?? 90;
    const origin = {
      x: run.x + ahead * Math.sin(captureHeading),
      y: run.y + ahead * Math.cos(captureHeading),
    };
    // 参考线“右法向” = 参考线方位 + 90°
    const normal = { x: Math.cos(lineHeading * DEG), y: -Math.sin(lineHeading * DEG) };
    seg.line = { origin, headingRad: headingRad(lineHeading), normal };
    seg.prevRel = signedOffset(seg.line, run.x, run.y);
    seg.captureHeading = captureHeading;
    record.line = clone(seg.line);
    record.lineHeadingDeg = lineHeading;
    record.aheadNm = ahead;
    record.entryRel = seg.prevRel;
  }

  run.seg = seg;
  record.turnAngleDeg = planSeg.type === 'turn'
    ? seg.direction * run.config.turnRateDegPerSec * Number(planSeg.durationSec)
    : 0;
  run.checkpoints[index] = snapshot(run);
}

function signedOffset(line, x, y) {
  return (x - line.origin.x) * line.normal.x + (y - line.origin.y) * line.normal.y;
}

function segmentRemaining(run) {
  const rec = run.segments[run.cursor];
  const elapsed = run.t - rec.startT;
  const planSeg = run.plan[run.cursor];
  const total = planSeg.type === 'capture'
    ? Number(planSeg.maxDurationSec ?? Infinity)
    : Number(planSeg.durationSec);
  return total - elapsed;
}

/**
 * 一段定常运动在 dt 后的姿态。
 * 转弯用解析圆弧积分（与分块方式无关）；直飞/截获用精确直线积分。
 */
export function integrateCandidate(run, dt) {
  if (!(dt > 0)) {
    return { t: run.t, x: run.x, y: run.y, heading: run.heading };
  }
  const planSeg = run.plan[run.cursor];
  const air = run.config.airspeedKt * KT_TO_NM_PER_SEC;
  const wind = windVector(run.config.wind);
  const windEast = wind.east * dt;
  const windNorth = wind.north * dt;

  if (planSeg.type === 'turn') {
    const omega = run.seg.direction * run.config.turnRateDegPerSec * DEG;
    const h0 = run.heading;
    const h1 = h0 + omega * dt;
    const heading = wrapHeading(h1);
    // 精确圆弧位移（与再分块方式无关）
    const dxAir = (air / omega) * (Math.cos(h0) - Math.cos(h1));
    const dyAir = (air / omega) * (Math.sin(h1) - Math.sin(h0));
    return {
      t: run.t + dt,
      x: run.x + dxAir + windEast,
      y: run.y + dyAir + windNorth,
      heading,
    };
  }

  const target = planSeg.type === 'capture' ? run.seg.captureHeading : headingRad(planSeg.headingDeg);
  return {
    t: run.t + dt,
    x: run.x + (air * Math.sin(target) + wind.east) * dt,
    y: run.y + (air * Math.cos(target) + wind.north) * dt,
    heading: wrapHeading(target),
  };
}

function advance(run, dt) {
  const pose = integrateCandidate(run, dt);
  run.t = pose.t;
  run.x = pose.x;
  run.y = pose.y;
  run.heading = pose.heading;
  run.path.push({ ...pose });
  return pose;
}

function advanceTo(run, pose) {
  run.t = pose.t;
  run.x = pose.x;
  run.y = pose.y;
  run.heading = pose.heading;
  run.path.push({ ...pose });
}

function endSegment(run, pose, endReason, extra = {}) {
  const rec = run.segments[run.cursor];
  rec.endT = pose.t;
  rec.endPose = { ...pose };
  rec.durationSec = pose.t - rec.startT;
  rec.endReason = endReason;
  const planSeg = run.plan[run.cursor];
  rec.reasonText = describeEndReason(endReason, planSeg, rec);
  rec.status = 'ended';
  if (extra.crossing) rec.crossing = { ...extra.crossing };
  run.seg = null;
  run.cursor += 1;
  beginSegment(run, run.cursor);
  return rec;
}

/** 给页面查看的“本段结束的具体原因”。 */
export function describeEndReason(endReason, planSeg, rec) {
  const secs = rec && rec.durationSec != null ? `，空中 ${rec.durationSec.toFixed(2)} s` : '';
  switch (endReason) {
    case 'duration': {
      if (planSeg.type === 'turn') {
        return `定时转弯：按空中时间结束${secs}，共转 ${Number(rec.turnAngleDeg).toFixed(1)}°，`
          + `地速不影响结束时刻`;
      }
      return `直飞：按空中时间 ${Number(planSeg.durationSec).toFixed(2)} s 结束${secs}，`
        + `顺风加快地速也不会缩短`;
    }
    case 'crossed':
      return `截获：参考线跨越事件成立，落点贴线（偏移 ${Number(rec?.crossing?.rel ?? 0).toExponential(2)} nm）`;
    case 'timeout':
      return `截获：到达最大空中时间 ${Number(planSeg.maxDurationSec ?? 0).toFixed(2)} s 仍未跨越参考线`;
    case 'complete':
      return '全部计划段完成';
    default:
      return endReason;
  }
}

/** 捕获段直线运动：线性插值已精确；对浮点残差夹逼，保证落点贴线。 */
function refineCrossing(run, nominalDt) {
  let pose = integrateCandidate(run, nominalDt);
  let rel = signedOffset(run.seg.line, pose.x, pose.y);
  if (Math.abs(rel) <= EPS_CROSS) return pose;
  let loDt = 0;
  let hiDt = nominalDt;
  let loRel = run.seg.prevRel;
  for (let i = 0; i < MAX_CROSSING_REFINEMENTS; i += 1) {
    const midDt = (loDt + hiDt) / 2;
    const p = integrateCandidate(run, midDt);
    const r = signedOffset(run.seg.line, p.x, p.y);
    if ((loRel <= 0 && r >= 0) || (loRel >= 0 && r <= 0)) {
      hiDt = midDt;
      pose = p;
      rel = r;
    } else {
      loDt = midDt;
      loRel = r;
    }
    if (Math.abs(rel) <= EPS_CROSS) break;
  }
  return pose;
}

/**
 * 推进一个固定模拟步长（run.config.stepSec）。一个步内可跨越多个段边界，
 * 但步长本身不随播放倍率改变。捕获段在步内检测符号翻转并细化落点。
 */
export function tick(run) {
  if (run.finished) return run;
  let remaining = run.config.stepSec;
  let safety = 0;

  while (remaining > EPS_T && !run.finished) {
    if (++safety > 10000) throw new SimError('一步内的段切换异常');
    if (!run.seg) beginSegment(run, run.cursor);
    if (run.finished) break;

    const planSeg = run.plan[run.cursor];
    const segRemaining = segmentRemaining(run);

    if (segRemaining <= EPS_T) {
      const pose = { t: run.t, x: run.x, y: run.y, heading: run.heading };
      endSegment(run, pose, planSeg.type === 'capture' ? 'timeout' : 'duration');
      continue;
    }

    const chunk = Math.min(remaining, segRemaining);
    const startT = run.t;

    if (planSeg.type === 'capture') {
      const candidate = integrateCandidate(run, chunk);
      const rel0 = run.seg.prevRel;
      const rel1 = signedOffset(run.seg.line, candidate.x, candidate.y);
      // 正常按符号翻转检测，包含“恰好一步落到线上”的边界。
      // 只有当本段起点恰好贴线（aheadNm=0 之类的边界情况）才改用离开/回到
      // 参考线的位移阈值，避免把贴着参考线飞当成瞬间截获。
      const straddles = (rel0 < 0 && rel1 >= 0) || (rel0 > 0 && rel1 <= 0);
      // 起点恰在参考线上（aheadNm=0）时，出现非零偏移即视为离开参考线；
      // 若始终为零（共线平行飞行），按空中时间超时处理，不算瞬间截获。
      const startedOnLine = Math.abs(rel0) <= EPS_CROSS;
      const crossed = straddles || (startedOnLine && Math.abs(rel1) > EPS_CROSS);
      if (crossed) {
        let frac = rel0 === rel1 ? 1 : rel0 / (rel0 - rel1);
        frac = Math.min(1, Math.max(0, frac));
        const pose = refineCrossing(run, chunk * frac);
        const consumed = pose.t - startT;
        advanceTo(run, pose);
        const crossing = {
          t: pose.t,
          x: pose.x,
          y: pose.y,
          rel: signedOffset(run.seg.line, pose.x, pose.y),
        };
        endSegment(run, pose, 'crossed', { crossing });
        remaining -= consumed; // 同一模拟步的剩余时间继续推进后续段
      } else {
        advance(run, chunk);
        run.seg.prevRel = rel1;
        remaining -= chunk;
        if (chunk >= segRemaining - EPS_T) {
          const pose = { t: run.t, x: run.x, y: run.y, heading: run.heading };
          endSegment(run, pose, 'timeout');
        }
      }
    } else {
      advance(run, chunk);
      remaining -= chunk;
      if (chunk >= segRemaining - EPS_T) {
        const pose = { t: run.t, x: run.x, y: run.y, heading: run.heading };
        endSegment(run, pose, 'duration');
      }
    }
  }

  run.tickCount += 1;
  return run;
}

export function tickMany(run, count) {
  for (let i = 0; i < count && !run.finished; i += 1) tick(run);
  return run;
}

export function runToEnd(run, maxTicks = MAX_TICKS) {
  let n = 0;
  while (!run.finished && n < maxTicks) {
    tick(run);
    n += 1;
  }
  if (!run.finished) throw new SimError('超过最大推进步数');
  run.branchId = run.branchId ?? 1;
  return run;
}

/** 用指定配置一次性跑完，返回 run。测试和导出使用。 */
export function runSimulation(configInput = {}, options = {}) {
  const cfg = clone(configInput);
  if (options.stepSec != null) cfg.stepSec = options.stepSec;
  const run = createRun(cfg);
  runToEnd(run, options.maxTicks ?? MAX_TICKS);
  return run;
}

/**
 * 暂停后改风：只更新后续积分使用的风。返回改风分界标记。
 * 已有的 path / segments 不会被重算。
 */
export function setWind(run, wind, meta = {}) {
  const previous = { ...run.config.wind };
  const next = {
    fromDeg: (((Number(wind.fromDeg) % 360) + 360) % 360),
    kt: Math.max(0, Number(wind.kt)),
  };
  if (previous.fromDeg === next.fromDeg && previous.kt === next.kt) return null;
  run.config.wind = next;
  const marker = {
    t: run.t,
    x: run.x,
    y: run.y,
    from: previous,
    to: { ...next },
    label: meta.label || `改风：${formatWind(previous)} → ${formatWind(next)}`,
    branchId: meta.branchId ?? null,
    pathIndex: run.path.length - 1,
  };
  run.markers.push(marker);
  return marker;
}

export function formatWind(wind) {
  return `来向 ${Math.round(wind.fromDeg)}° / ${Number(wind.kt).toFixed(1)} kt`;
}

/**
 * 播放倍率无关的帧驱动：真实秒数 × 倍率累计为模拟秒，再换算成整数固定 tick。
 * 相同总模拟时间、不同倍率得到完全相同的 tick 序列。
 */
export function createPlaybackDriver(run, speed = 1) {
  let accumulator = 0;
  let currentSpeed = Number(speed);
  return {
    setSpeed(value) { currentSpeed = Number(value); },
    get speed() { return currentSpeed; },
    reset() { accumulator = 0; },
    frame(realSeconds) {
      if (run.finished) return 0;
      accumulator += realSeconds * currentSpeed;
      const stepSec = run.config.stepSec;
      const n = Math.floor(accumulator / stepSec + 1e-9);
      if (n <= 0) return 0;
      // 大倍率/大帧间隔时限制单次 tick 数，避免一个卡顿帧把整段直接跑完；
      // 未执行的部分保留在累加器里，下一次帧继续，序列仍不丢失。
      const budget = Math.min(n, Math.max(4, Math.ceil(0.5 / stepSec) * 8));
      accumulator -= n * stepSec;
      const executed = Math.min(budget, n);
      tickMany(run, executed);
      if (executed < n) {
        const leftover = (n - executed) * stepSec;
        accumulator += leftover;
      }
      return executed;
    },
  };
}

/**
 * 公开样例的纯矢量位移（fixture 以“单位/小时”给速度，位移单位 km）：
 * 输入分量按同一速度单位处理，36 秒后得到 [1, 0.2] km。
 */
export function fixtureDisplacementKm(sample) {
  const hours = sample.durationSeconds / 3600;
  return [
    (sample.airspeed[0] + sample.wind[0]) * hours,
    (sample.airspeed[1] + sample.wind[1]) * hours,
  ];
}

export function pathLengthNm(path) {
  let total = 0;
  for (let i = 1; i < path.length; i += 1) {
    total += Math.hypot(path[i].x - path[i - 1].x, path[i].y - path[i - 1].y);
  }
  return total;
}

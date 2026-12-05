// 采样对齐：把 PointerEvent 主事件与 getCoalescedEvents() 的合并采样、以及
// 时间戳可能不一致的压力/倾角更新，按时间对齐成统一的样本序列。
//
// 关键防线：
// - 所有除法走 safeDivide，重复时间戳（dt === 0）绝不产生 NaN/Infinity；
// - 同一时间戳的多个压力观测先合并（取均值），插值括号端点同时间时退化为取值；
// - 位置样本原样保留（包括同时间戳的多个合并采样），零时长段由渲染/运动统计防御。

export function clamp(v, lo, hi) {
  if (!Number.isFinite(v)) return lo;
  return Math.min(hi, Math.max(lo, v));
}

/** 分母为 0 或数值非法时返回 fallback，绝不抛错或产出 NaN。 */
export function safeDivide(a, b, fallback = 0) {
  if (!Number.isFinite(a) || !Number.isFinite(b) || b === 0) return fallback;
  return a / b;
}

export function lerp(a, b, u) {
  return a + (b - a) * u;
}

/**
 * 把 [{t, v}] 轨道按时间排序，并合并同一时间戳的重复点（取均值）。
 * 压力/倾角轨道经过这里后，相邻点时间差严格为正。
 */
export function buildTrack(observations, key) {
  const byTime = new Map();
  for (const o of observations) {
    const t = o?.t;
    const v = o?.[key];
    if (!Number.isFinite(t) || !Number.isFinite(v)) continue;
    const cur = byTime.get(t);
    if (cur) {
      cur.sum += v;
      cur.count += 1;
    } else {
      byTime.set(t, { t, sum: v, count: 1 });
    }
  }
  return [...byTime.values()]
    .map((g) => ({ t: g.t, v: g.sum / g.count }))
    .sort((a, b) => a.t - b.t);
}

/**
 * 在按时间排序的数值轨道上查询 t 时刻的值。
 * 返回 { value, kind, u }：
 *   exact        命中观测时间戳
 *   interpolated 括号内线性插值（u 为括号内参数）
 *   clamp-start / clamp-end 超出轨道范围，钳到端点
 *   empty        轨道无有效数据
 * 重复时间戳已在 buildTrack 合并；此处仍对同点括号做零除保护。
 */
export function interpolateAt(track, t) {
  if (!Array.isArray(track) || track.length === 0) return { value: null, kind: 'empty', u: 0 };
  if (!Number.isFinite(t)) return { value: track[0].v, kind: 'clamp-start', u: 0 };

  if (t <= track[0].t) {
    return { value: track[0].v, kind: t === track[0].t ? 'exact' : 'clamp-start', u: 0 };
  }
  const last = track[track.length - 1];
  if (t >= last.t) {
    return { value: last.v, kind: t === last.t ? 'exact' : 'clamp-end', u: 1 };
  }

  let lo = 0;
  let hi = track.length - 1;
  while (hi - lo > 1) {
    const mid = (lo + hi) >> 1;
    if (track[mid].t <= t) lo = mid;
    else hi = mid;
  }
  const a = track[lo];
  const b = track[hi];
  if (a.t === b.t) {
    return { value: (a.v + b.v) / 2, kind: 'exact', u: 0 };
  }
  const u = safeDivide(t - a.t, b.t - a.t, 0);
  return { value: lerp(a.v, b.v, clamp(u, 0, 1)), kind: 'interpolated', u };
}

function resolveChannel(track, t) {
  const r = interpolateAt(track, t);
  return { value: r.value, kind: r.kind };
}

/**
 * 对齐一批原始观测。观测形状：
 *   { t, x, y, p?:number|null, tx?:number|null, ty?:number|null, src?:'main'|'coalesced'|... }
 * 输出 { samples, pressureTrack, tiltXTrack, tiltYTrack }：
 * samples 按 t 排序，每条位置观测对应一个样本，缺失的压力/倾角按时间插值补齐，
 * 并带 pKind / txKind / tyKind 标明来源（exact、interpolated、clamp-start、
 * clamp-end、default）。
 */
export function alignObservations(observations) {
  const list = Array.isArray(observations) ? observations : [];
  const pressureTrack = buildTrack(list, 'p');
  const tiltXTrack = buildTrack(list, 'tx');
  const tiltYTrack = buildTrack(list, 'ty');

  const samples = list
    .filter((o) => o && Number.isFinite(o.t) && Number.isFinite(o.x) && Number.isFinite(o.y))
    .map((o) => {
      const p = resolveChannel(pressureTrack, o.t);
      const tx = resolveChannel(tiltXTrack, o.t);
      const ty = resolveChannel(tiltYTrack, o.t);
      return {
        t: o.t,
        x: o.x,
        y: o.y,
        // 完全没有压力轨道时给 0.5 中性值（鼠标固定压力模式会在入库前直接覆写）。
        p: p.value == null ? 0.5 : p.value,
        pKind: p.kind === 'empty' ? 'default' : p.kind,
        pInterpolated: p.kind === 'interpolated',
        tx: tx.value == null ? 0 : tx.value,
        txKind: tx.kind === 'empty' ? 'default' : tx.kind,
        ty: ty.value == null ? 0 : ty.value,
        tyKind: ty.kind === 'empty' ? 'default' : ty.kind,
        src: o.src ?? 'main',
      };
    })
    .sort((a, b) => a.t - b.t);

  return { samples, pressureTrack, tiltXTrack, tiltYTrack };
}

/**
 * 给样本序列附加相邻段的时间差/距离/速度（px/ms），重复时间戳时速度记 0，
 * 供回放检查器展示与性能统计使用。
 */
export function annotateMotion(samples) {
  let prev = null;
  for (const s of samples) {
    if (!prev) {
      s.dt = 0;
      s.dist = 0;
      s.speed = 0;
    } else {
      s.dt = s.t - prev.t;
      s.dist = Math.hypot(s.x - prev.x, s.y - prev.y);
      s.speed = safeDivide(s.dist, s.dt, 0);
    }
    prev = s;
  }
  return samples;
}

function finiteOrNull(v) {
  return Number.isFinite(v) ? v : null;
}

/**
 * 把一个“归一化事件记录”（普通对象，回放脚本与真实事件适配器都产出这种形状）
 * 展开成原始观测列表：主事件一条 + coalesced 合并采样若干条。
 * 记录里的 x/y 已经是 Canvas 局部 CSS 坐标。
 */
export function observationsFromRecord(rec) {
  if (!rec) return [];
  const out = [
    {
      t: Number(rec.t),
      x: Number(rec.x),
      y: Number(rec.y),
      p: finiteOrNull(rec.pressure ?? rec.p),
      tx: finiteOrNull(rec.tiltX ?? rec.tx),
      ty: finiteOrNull(rec.tiltY ?? rec.ty),
      src: 'main',
    },
  ];
  const coalesced = Array.isArray(rec.coalesced) ? rec.coalesced : [];
  for (const c of coalesced) {
    out.push({
      t: Number(c.t),
      x: Number(c.x),
      y: Number(c.y),
      p: finiteOrNull(c.pressure ?? c.p),
      tx: finiteOrNull(c.tiltX ?? c.tx),
      ty: finiteOrNull(c.tiltY ?? c.ty),
      src: 'coalesced',
    });
  }
  return out.filter((o) => Number.isFinite(o.t) && Number.isFinite(o.x) && Number.isFinite(o.y));
}

/**
 * 把真实 PointerEvent 归一化为可序列化/可测试的事件记录。
 * rect 为 canvas.getBoundingClientRect()；坐标换算到 Canvas 局部 CSS 像素。
 * 不支持 getCoalescedEvents 的浏览器（如部分 Safari）安全退化为只有主样本。
 */
export function normalizePointerEvent(e, rect) {
  const left = rect?.left ?? 0;
  const top = rect?.top ?? 0;
  const local = (clientX, clientY) => ({ x: clientX - left, y: clientY - top });
  const main = local(e.clientX, e.clientY);

  let coalesced = [];
  try {
    if (typeof e.getCoalescedEvents === 'function') {
      coalesced = e.getCoalescedEvents().map((c) => {
        const p = local(c.clientX, c.clientY);
        return {
          t: c.timeStamp,
          x: p.x,
          y: p.y,
          pressure: finiteOrNull(c.pressure),
          tiltX: finiteOrNull(c.tiltX),
          tiltY: finiteOrNull(c.tiltY),
        };
      });
    }
  } catch {
    coalesced = [];
  }

  return {
    kind: e.type,
    pointerId: e.pointerId,
    pointerType: e.pointerType,
    t: e.timeStamp,
    x: main.x,
    y: main.y,
    pressure: finiteOrNull(e.pressure),
    tiltX: finiteOrNull(e.tiltX),
    tiltY: finiteOrNull(e.tiltY),
    coalesced,
  };
}

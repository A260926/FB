// src/core.mjs
// 本地接缝配准核心：输入校验、区间约束分配（凸 QP 的水位法）与弧长线性映射。
// 仅使用 Node / 浏览器内置能力；不依赖任何曲线或优化库。
//
// 坐标与缺口 distance 同单位；所有长度均为欧氏弧长，求解全程使用原始浮点值，
// 不做显示精度四舍五入。数值判据：绝对 1e-9 + 相对 1e-9。

export const TOL_ABS = 1e-9;
export const TOL_REL = 1e-9;

/** 依据参与比较的量级构造容差：|a-b| <= 1e-9 + 1e-9 * scale。 */
export function toleranceFor(...values) {
  let scale = 1;
  for (const v of values) {
    if (Number.isFinite(v)) scale = Math.max(scale, Math.abs(v));
  }
  return TOL_ABS + TOL_REL * scale;
}

export function nearEqual(a, b, tol) {
  const t = tol ?? toleranceFor(a, b);
  return Number.isFinite(a) && Number.isFinite(b) && Math.abs(a - b) <= t;
}

export function clamp(x, lo, hi) {
  return x < lo ? lo : x > hi ? hi : x;
}

function finiteNumber(v) {
  return typeof v === 'number' && Number.isFinite(v);
}

function makeError(code, message, extra = {}) {
  return { code, message, ...extra };
}

/** 折线欧氏弧长。 */
export function polylineLength(points) {
  let total = 0;
  if (!Array.isArray(points)) return 0;
  for (let i = 1; i < points.length; i++) {
    const p = points[i - 1];
    const q = points[i];
    if (Array.isArray(p) && Array.isArray(q) && finiteNumber(p[0]) && finiteNumber(p[1]) &&
        finiteNumber(q[0]) && finiteNumber(q[1])) {
      total += Math.hypot(q[0] - p[0], q[1] - p[1]);
    }
  }
  return total;
}

/** 折线上弧长 distance 处的坐标（distance 假定在 [0, 总长]）。 */
export function pointAtDistance(points, distance) {
  const d = finiteNumber(distance) ? distance : 0;
  let remaining = d;
  for (let i = 1; i < points.length; i++) {
    const p0 = points[i - 1];
    const p1 = points[i];
    const segLen = Math.hypot(p1[0] - p0[0], p1[1] - p0[1]);
    if (remaining <= segLen || i === points.length - 1) {
      const t = segLen === 0 ? 0 : clamp(remaining / segLen, 0, 1);
      return {
        x: p0[0] + (p1[0] - p0[0]) * t,
        y: p0[1] + (p1[1] - p0[1]) * t,
        segmentIndex: i - 1,
        t,
      };
    }
    remaining -= segLen;
  }
  const last = points[points.length - 1] || [0, 0];
  return { x: last[0], y: last[1], segmentIndex: Math.max(0, points.length - 2), t: 1 };
}

/** 折线在弧长 [d0,d1] 区间内的子折线点列（端点按弧长插值，不做吸附）。 */
export function slicePolyline(points, d0, d1) {
  let a = d0;
  let b = d1;
  if (b < a) [a, b] = [b, a];
  const start = pointAtDistance(points, a);
  const out = [[start.x, start.y]];
  let acc = 0;
  for (let i = 1; i < points.length; i++) {
    const segLen = Math.hypot(points[i][0] - points[i - 1][0], points[i][1] - points[i - 1][1]);
    const vertexArc = acc; // points[i-1] 的弧长
    if (vertexArc > a + TOL_ABS && vertexArc < b - TOL_ABS) {
      out.push([points[i - 1][0], points[i - 1][1]]);
    }
    acc += segLen;
  }
  const end = pointAtDistance(points, b);
  const last = out[out.length - 1];
  if (!last || Math.hypot(last[0] - end.x, last[1] - end.y) > TOL_ABS) {
    out.push([end.x, end.y]);
  }
  return out;
}

/** 指针/坐标点到折线的最近投影，返回投影点对应的累计弧长（仅用于拾取位置）。 */
export function distanceFromPoint(points, x, y) {
  let bestArc = 0;
  let bestDist2 = Infinity;
  let acc = 0;
  for (let i = 1; i < points.length; i++) {
    const p0 = points[i - 1];
    const p1 = points[i];
    const dx = p1[0] - p0[0];
    const dy = p1[1] - p0[1];
    const len2 = dx * dx + dy * dy;
    let t = len2 === 0 ? 0 : ((x - p0[0]) * dx + (y - p0[1]) * dy) / len2;
    t = clamp(t, 0, 1);
    const px = p0[0] + dx * t;
    const py = p0[1] + dy * t;
    const d2 = (x - px) * (x - px) + (y - py) * (y - py);
    if (d2 < bestDist2) {
      bestDist2 = d2;
      bestArc = acc + t * Math.sqrt(len2);
    }
    acc += Math.sqrt(len2);
  }
  return bestArc;
}

function fmt(v) {
  if (typeof v !== 'number' || !Number.isFinite(v)) return String(v);
  return String(Number(v.toPrecision(12)));
}

/**
 * 校验一条边（a 或 b）的点列与缺口。返回模型或 null（已有错误时仍尽量收集）。
 */
function validateSide(input, key, errors) {
  const side = input?.[key];
  if (!side || typeof side !== 'object' || Array.isArray(side)) {
    errors.push(makeError('MISSING_SIDE', `缺少 ${key} 边定义（需要 { points, notches }）`, { path: key }));
    return null;
  }

  const points = side.points;
  let length = 0;
  if (!Array.isArray(points) || points.length < 2) {
    errors.push(makeError('BAD_POINTS', `${key}.points 必须是至少含 2 个坐标点的数组`, { path: `${key}.points` }));
  } else {
    points.forEach((p, i) => {
      if (!Array.isArray(p) || p.length < 2 || !finiteNumber(p[0]) || !finiteNumber(p[1])) {
        errors.push(makeError('BAD_POINT', `${key}.points[${i}] 坐标必须是两个有限数 (x,y)`, {
          path: `${key}.points[${i}]`, index: i,
        }));
      }
    });
    for (let i = 1; i < points.length; i++) {
      const p = points[i - 1];
      const q = points[i];
      if (Array.isArray(p) && Array.isArray(q) && finiteNumber(p[0]) && finiteNumber(p[1]) &&
          finiteNumber(q[0]) && finiteNumber(q[1])) {
        const segLen = Math.hypot(q[0] - p[0], q[1] - p[1]);
        length += segLen;
        if (segLen === 0) {
          errors.push(makeError('ZERO_LENGTH_SEGMENT',
            `${key}.points[${i - 1}] → ${key}.points[${i}] 是零长折线段（两点重合），位置：${key}.points[${i}]`, {
              path: `${key}.points[${i}]`, segmentPath: `${key}.points[${i - 1}] -> ${key}.points[${i}]`,
              segmentIndex: i - 1, fromIndex: i - 1, toIndex: i,
            }));
        }
      }
    }
  }

  const notches = [];
  const byId = new Map();
  if (!Array.isArray(side.notches)) {
    errors.push(makeError('BAD_NOTCHES', `${key}.notches 必须是数组`, { path: `${key}.notches` }));
  } else {
    side.notches.forEach((n, i) => {
      const path = `${key}.notches[${i}]`;
      if (!n || typeof n !== 'object' || Array.isArray(n)) {
        errors.push(makeError('BAD_NOTCH', `${path} 必须是 { id, distance } 对象`, { path, index: i }));
        return;
      }
      const id = n.id;
      if (typeof id !== 'string' || id.length === 0) {
        errors.push(makeError('BAD_NOTCH_ID', `${path}.id 必须是非空字符串`, { path: `${path}.id`, index: i }));
      } else if (byId.has(id)) {
        const first = byId.get(id);
        errors.push(makeError('DUP_NOTCH_ID',
          `${key} 侧缺口 id "${id}" 重复：${path} 与 ${key}.notches[${first.index}]（稳定 id 必须唯一）`, {
            path: `${path}.id`, notchId: id, firstIndex: first.index, index: i,
          }));
      } else {
        byId.set(id, { id, distance: n.distance, index: i });
      }
      const d = n.distance;
      if (!finiteNumber(d)) {
        errors.push(makeError('BAD_DISTANCE',
          `${path}（id=${JSON.stringify(id)}）的 distance 必须是有限数`, { path: `${path}.distance`, notchId: id, index: i }));
      } else {
        const tol = toleranceFor(d, length);
        if (d < -tol || d > length + tol) {
          errors.push(makeError('NOTCH_OUT_OF_RANGE',
            `${key} 缺口 "${id}"（${path}.distance=${fmt(d)}）越界：${key} 折线欧氏总长=${fmt(length)}，合法弧长区间 [0, ${fmt(length)}]。` +
            `轮廓修改后 distance 按原数值保留，请显式重新绑定该缺口，系统不会猜测它对应哪个角。`, {
              path: `${path}.distance`, notchId: id, index: i, distance: d, length,
              minDistance: 0, maxDistance: length,
            }));
        }
        notches.push({ id: typeof id === 'string' ? id : null, distance: d, index: i });
      }
    });
  }

  return { key, id: side.id ?? null, points: Array.isArray(points) ? points : [], length, notches, byId };
}

/** 校验 B 细分段：连续、无重叠、覆盖 [0, B 总长]，比例/权重合法。 */
function validateSegments(bModel, rawSegments, errors) {
  const segments = [];
  if (!Array.isArray(rawSegments) || rawSegments.length === 0) {
    errors.push(makeError('MISSING_SEGMENTS', 'b.segments 必须是非空数组（连续覆盖整条 B 边的细分段）', { path: 'b.segments' }));
    return segments;
  }

  let expectedFrom = 0;
  rawSegments.forEach((seg, i) => {
    const path = `b.segments[${i}]`;
    if (!seg || typeof seg !== 'object' || Array.isArray(seg)) {
      errors.push(makeError('BAD_SEGMENT', `${path} 必须是对象`, { path, index: i }));
      return;
    }
    const from = seg.from;
    const to = seg.to;
    const minRatio = seg.minRatio;
    const maxRatio = seg.maxRatio;
    const preferredRatio = seg.preferredRatio;
    const weight = seg.weight;

    if (!finiteNumber(from)) errors.push(makeError('BAD_SEGMENT_FROM', `${path}.from 必须是有限数`, { path: `${path}.from`, index: i }));
    if (!finiteNumber(to)) errors.push(makeError('BAD_SEGMENT_TO', `${path}.to 必须是有限数`, { path: `${path}.to`, index: i }));
    if (!finiteNumber(minRatio) || minRatio <= 0) {
      errors.push(makeError('BAD_MIN_RATIO', `${path}.minRatio 必须是 > 0 的有限数（保证最终映射严格单调），收到 ${JSON.stringify(minRatio)}`, {
        path: `${path}.minRatio`, index: i, value: minRatio,
      }));
    }
    if (!finiteNumber(maxRatio) || maxRatio <= 0) {
      errors.push(makeError('BAD_MAX_RATIO', `${path}.maxRatio 必须是 > 0 的有限数，收到 ${JSON.stringify(maxRatio)}`, {
        path: `${path}.maxRatio`, index: i, value: maxRatio,
      }));
    }
    if (finiteNumber(minRatio) && finiteNumber(maxRatio) && minRatio > maxRatio) {
      errors.push(makeError('RATIO_ORDER', `${path} 的 minRatio=${fmt(minRatio)} 大于 maxRatio=${fmt(maxRatio)}`, {
        path, index: i, minRatio, maxRatio,
      }));
    }
    if (!finiteNumber(preferredRatio)) {
      errors.push(makeError('BAD_PREFERRED_RATIO', `${path}.preferredRatio 必须是有限数`, {
        path: `${path}.preferredRatio`, index: i, value: preferredRatio,
      }));
    }
    if (!finiteNumber(weight) || weight <= 0) {
      errors.push(makeError('BAD_WEIGHT', `${path}.weight 必须是正的有限数`, { path: `${path}.weight`, index: i, value: weight }));
    }

    let d = NaN;
    if (finiteNumber(from) && finiteNumber(to)) {
      if (to <= from) {
        errors.push(makeError('ZERO_LENGTH_SEGMENT', `${path} 的 from=${fmt(from)}、to=${fmt(to)} 必须满足 from < to（B 细分段零长）`, {
          path, index: i, from, to,
        }));
      } else {
        d = to - from;
        const tol = toleranceFor(from, to, expectedFrom, bModel.length);
        if (!nearEqual(from, expectedFrom, tol)) {
          errors.push(makeError('SEGMENT_NOT_CONTINUOUS',
            `${path}.from=${fmt(from)} 与前一段边界 ${fmt(expectedFrom)} 不连续：细分段必须连续且无重叠地覆盖 [0, ${fmt(bModel.length)}]（位置：${path}）`, {
              path: `${path}.from`, index: i, from, expectedFrom,
            }));
        }
        expectedFrom = to;
      }
    }

    segments.push({ index: i, from, to, d, minRatio, maxRatio, preferredRatio, weight });
  });

  const first = segments[0];
  const last = segments[segments.length - 1];
  if (first && finiteNumber(first.from) && !nearEqual(first.from, 0, toleranceFor(first.from))) {
    errors.push(makeError('SEGMENT_COVERAGE', `b.segments[0].from=${fmt(first.from)} 必须从 B 起点弧长 0 开始`, {
      path: 'b.segments[0].from', from: first.from,
    }));
  }
  if (last && finiteNumber(last.to) && !nearEqual(last.to, bModel.length, toleranceFor(last.to, bModel.length))) {
    errors.push(makeError('SEGMENT_COVERAGE',
      `b.segments 最后一段 to=${fmt(last.to)} 未覆盖 B 折线总长 ${fmt(bModel.length)}（位置：b.segments[${last.index}].to）`, {
        path: `b.segments[${last.index}].to`, to: last.to, length: bModel.length,
      }));
  }
  return segments;
}

/**
 * 单区间约束分配：
 *   min_j <= r_j <= max_j, l_j = d_j * r_j
 *   sum_j d_j r_j = T
 *   min sum_j w_j (r_j - preferred_j)^2
 * 拉格朗日 + 夹逼水位：r_j(t)=clamp(pref_j - t*d_j/w_j, min_j, max_j)，
 * F(t)=Σ d_j r_j 关于 t 单调不增；二分 + 牛顿细化求根。
 */
function solveInterval(segGroup, target) {
  const n = segGroup.length;
  const d = segGroup.map((s) => s.d);
  const lo = segGroup.map((s) => s.minRatio);
  const hi = segGroup.map((s) => s.maxRatio);
  const pref = segGroup.map((s) => s.preferredRatio);
  const w = segGroup.map((s) => s.weight);

  const minLength = d.reduce((acc, di, i) => acc + di * lo[i], 0);
  const maxLength = d.reduce((acc, di, i) => acc + di * hi[i], 0);
  const eps = toleranceFor(target, minLength, maxLength, ...d);

  if (target < minLength - eps || target > maxLength + eps) {
    return { ok: false, targetLength: target, minLength, maxLength };
  }

  // 数值容差内贴边时，把目标落到可达边界（求解器会得到严格的界上解）。
  let goal = target;
  if (goal < minLength) goal = minLength;
  if (goal > maxLength) goal = maxLength;

  const q = d.map((di, i) => di / w[i]);
  const ratiosAt = (t) => {
    const r = new Array(n);
    for (let i = 0; i < n; i++) r[i] = clamp(pref[i] - t * q[i], lo[i], hi[i]);
    return r;
  };
  const lengthAt = (t) => {
    const r = ratiosAt(t);
    let F = 0;
    for (let i = 0; i < n; i++) F += d[i] * r[i];
    return F;
  };

  // 找包围根的 t 区间：F 单调不增。
  let tLow;
  let tHigh;
  const f0 = lengthAt(0);
  if (f0 >= goal) {
    tLow = 0; // F(tLow) >= goal
    tHigh = 1;
    let guard = 0;
    while (lengthAt(tHigh) > goal && guard++ < 600) tHigh *= 2;
  } else {
    tHigh = 0; // F(tHigh) <= goal
    tLow = -1;
    let guard = 0;
    while (lengthAt(tLow) < goal && guard++ < 600) tLow *= 2;
  }

  for (let k = 0; k < 120; k++) {
    const tm = (tLow + tHigh) / 2;
    if (lengthAt(tm) > goal) tLow = tm;
    else tHigh = tm;
  }
  let t = (tLow + tHigh) / 2;

  // 牛顿细化残差（中心差分求导），把等式残差压到机器精度。
  for (let k = 0; k < 12; k++) {
    const h = 1e-12 * Math.max(1, Math.abs(t));
    const deriv = (lengthAt(t + h) - lengthAt(t - h)) / (2 * h);
    const F = lengthAt(t);
    if (!Number.isFinite(deriv) || Math.abs(deriv) < 1e-300) break;
    const tn = t - (F - goal) / deriv;
    if (!Number.isFinite(tn)) break;
    if (Math.abs(tn - t) <= 1e-15 * Math.max(1, Math.abs(tn))) { t = tn; break; }
    t = tn;
  }

  const ratios = ratiosAt(t);
  const lengths = ratios.map((r, i) => d[i] * r);
  const sumLength = lengths.reduce((a, b) => a + b, 0);
  return { ok: true, ratios, lengths, sumLength, multiplier: t, minLength, maxLength };
}

/**
 * 主入口：校验并求解接缝配准。
 * 成功返回 { segments, knots, errors: [] }；任何错误（含区间不可行）都返回
 * 空 segments/knots 与带具体位置/数值的 errors，绝不返回勉强接齐的近似方案。
 */
export function fitSeam(input) {
  const errors = [];

  if (!input || typeof input !== 'object' || Array.isArray(input)) {
    return {
      segments: [],
      knots: [],
      errors: [makeError('BAD_INPUT', 'fitSeam 需要接缝输入对象（fixtures/seam.json 同构）', { path: '$' })],
    };
  }

  const direction = input.direction;
  if (direction !== 'same' && direction !== 'reverse') {
    errors.push(makeError('BAD_DIRECTION', `direction 必须是 "same" 或 "reverse"，收到 ${JSON.stringify(direction)}`, {
      path: 'direction', direction,
    }));
  }

  const aModel = validateSide(input, 'a', errors);
  const bModel = validateSide(input, 'b', errors);
  const segments = bModel ? validateSegments(bModel, input.b?.segments, errors) : [];

  // ---- 配对校验 ----
  const rawMatches = input.matches;
  const pairs = [];
  if (!Array.isArray(rawMatches)) {
    errors.push(makeError('BAD_MATCHES', 'matches 必须是数组', { path: 'matches' }));
  } else {
    const usedA = new Map();
    const usedB = new Map();
    rawMatches.forEach((m, i) => {
      const path = `matches[${i}]`;
      if (!m || typeof m !== 'object' || Array.isArray(m)) {
        errors.push(makeError('BAD_MATCH', `${path} 必须是 { a, b } 对象`, { path, index: i }));
        return;
      }
      const aId = m.a;
      const bId = m.b;
      if (typeof aId !== 'string' || aId.length === 0) {
        errors.push(makeError('BAD_MATCH_A', `${path}.a 必须是 A 侧缺口 id 字符串`, { path: `${path}.a`, index: i }));
      }
      if (typeof bId !== 'string' || bId.length === 0) {
        errors.push(makeError('BAD_MATCH_B', `${path}.b 必须是 B 侧缺口 id 字符串`, { path: `${path}.b`, index: i }));
      }
      const an = aModel?.byId.get(aId);
      const bn = bModel?.byId.get(bId);
      if (typeof aId === 'string' && aModel && !an) {
        errors.push(makeError('UNKNOWN_NOTCH', `${path}.a 引用了 A 侧不存在的缺口 id ${JSON.stringify(aId)}`, {
          path: `${path}.a`, matchIndex: i, side: 'a', notchId: aId,
          knownIds: [...aModel.byId.keys()],
        }));
      }
      if (typeof bId === 'string' && bModel && !bn) {
        errors.push(makeError('UNKNOWN_NOTCH', `${path}.b 引用了 B 侧不存在的缺口 id ${JSON.stringify(bId)}`, {
          path: `${path}.b`, matchIndex: i, side: 'b', notchId: bId,
          knownIds: [...bModel.byId.keys()],
        }));
      }
      if (typeof aId === 'string' && usedA.has(aId)) {
        errors.push(makeError('DUP_MATCH_A',
          `重复配对：A 缺口 "${aId}" 在 ${path} 与 matches[${usedA.get(aId)}] 中被配对两次`, {
            path, matchIndex: i, notchId: aId, otherMatchIndex: usedA.get(aId), side: 'a',
          }));
      } else if (typeof aId === 'string') {
        usedA.set(aId, i);
      }
      if (typeof bId === 'string' && usedB.has(bId)) {
        errors.push(makeError('DUP_MATCH_B',
          `重复配对：B 缺口 "${bId}" 在 ${path} 与 matches[${usedB.get(bId)}] 中被配对两次`, {
            path, matchIndex: i, notchId: bId, otherMatchIndex: usedB.get(bId), side: 'b',
          }));
      } else if (typeof bId === 'string') {
        usedB.set(bId, i);
      }
      if (an && bn) {
        pairs.push({ matchIndex: i, aId: an.id, bId: bn.id, a: an, b: bn });
      }
    });
  }

  // ---- 端点覆盖：配对必须包含两侧折线的起点/终点缺口 ----
  if (aModel && pairs.length) {
    const hasAStart = pairs.some((p) => nearEqual(p.a.distance, 0, toleranceFor(p.a.distance)));
    const hasAEnd = pairs.some((p) => nearEqual(p.a.distance, aModel.length, toleranceFor(p.a.distance, aModel.length)));
    if (!hasAStart) {
      errors.push(makeError('ENDPOINT_NOT_PAIRED',
        `配对未覆盖 A 边起点端点（a 总长=${fmt(aModel.length)}，需要一个 distance≈0 的已配对缺口）`, {
          path: 'matches', side: 'a', endpoint: 'start', length: aModel.length,
        }));
    }
    if (!hasAEnd) {
      errors.push(makeError('ENDPOINT_NOT_PAIRED',
        `配对未覆盖 A 边终点端点（a 总长=${fmt(aModel.length)}，需要一个 distance≈${fmt(aModel.length)} 的已配对缺口）`, {
          path: 'matches', side: 'a', endpoint: 'end', length: aModel.length,
        }));
    }
  }
  if (bModel && pairs.length) {
    const hasBStart = pairs.some((p) => nearEqual(p.b.distance, 0, toleranceFor(p.b.distance)));
    const hasBEnd = pairs.some((p) => nearEqual(p.b.distance, bModel.length, toleranceFor(p.b.distance, bModel.length)));
    if (!hasBStart) {
      errors.push(makeError('ENDPOINT_NOT_PAIRED',
        `配对未覆盖 B 边起点端点（b 总长=${fmt(bModel.length)}，需要一个 distance≈0 的已配对缺口）`, {
          path: 'matches', side: 'b', endpoint: 'start', length: bModel.length,
        }));
    }
    if (!hasBEnd) {
      errors.push(makeError('ENDPOINT_NOT_PAIRED',
        `配对未覆盖 B 边终点端点（b 总长=${fmt(bModel.length)}，需要一个 distance≈${fmt(bModel.length)} 的已配对缺口）`, {
          path: 'matches', side: 'b', endpoint: 'end', length: bModel.length,
        }));
    }
  }

  // ---- 按 A 弧长递增排序，检查严格单调（same: B 递增；reverse: B 递减）----
  const sorted = [...pairs].sort((p, q) => p.a.distance - q.a.distance || p.matchIndex - q.matchIndex);
  for (let i = 1; i < sorted.length; i++) {
    const prev = sorted[i - 1];
    const cur = sorted[i];
    if (!(cur.a.distance > prev.a.distance)) {
      errors.push(makeError('ORDER_VIOLATION',
        `A 侧配对位置不严格递增：matches[${cur.matchIndex}]（A "${cur.aId}" distance=${fmt(cur.a.distance)}）` +
        ` 不大于 matches[${prev.matchIndex}]（A "${prev.aId}" distance=${fmt(prev.a.distance)}）`, {
          path: `matches[${cur.matchIndex}]`, code2: 'A_ORDER',
          prevMatchIndex: prev.matchIndex, matchIndex: cur.matchIndex,
          prevADistance: prev.a.distance, aDistance: cur.a.distance,
        }));
    }
    if (direction === 'same' && !(cur.b.distance > prev.b.distance)) {
      errors.push(makeError('CROSSING',
        `次序交叉（direction=same）：沿 A 递增，matches[${cur.matchIndex}]（A "${cur.aId}" d=${fmt(cur.a.distance)} → B "${cur.bId}" d=${fmt(cur.b.distance)}）` +
        ` 的 B 距离必须严格大于 matches[${prev.matchIndex}]（A "${prev.aId}" d=${fmt(prev.a.distance)} → B "${prev.bId}" d=${fmt(prev.b.distance)}，B d=${fmt(prev.b.distance)}）。`, {
          path: `matches[${cur.matchIndex}]`,
          prevMatchIndex: prev.matchIndex, matchIndex: cur.matchIndex, direction,
          prevBDistance: prev.b.distance, bDistance: cur.b.distance,
        }));
    }
    if (direction === 'reverse' && !(cur.b.distance < prev.b.distance)) {
      errors.push(makeError('CROSSING',
        `次序交叉（direction=reverse）：沿 A 递增，matches[${cur.matchIndex}]（A "${cur.aId}" d=${fmt(cur.a.distance)} → B "${cur.bId}" d=${fmt(cur.b.distance)}）` +
        ` 的 B 距离必须严格小于 matches[${prev.matchIndex}]（A "${prev.aId}" d=${fmt(prev.a.distance)} → B "${prev.bId}" d=${fmt(prev.b.distance)}，B d=${fmt(prev.b.distance)}）。`, {
          path: `matches[${cur.matchIndex}]`,
          prevMatchIndex: prev.matchIndex, matchIndex: cur.matchIndex, direction,
          prevBDistance: prev.b.distance, bDistance: cur.b.distance,
        }));
    }
  }

  // ---- 每个已配对 B 缺口必须恰好落在某条细分段边界上（不吸附、不改配对）----
  if (bModel && segments.length) {
    const boundaries = [];
    for (const s of segments) {
      if (finiteNumber(s.from)) boundaries.push(s.from);
      if (finiteNumber(s.to)) boundaries.push(s.to);
    }
    for (const p of pairs) {
      const bd = p.b.distance;
      const tol = toleranceFor(bd, bModel.length);
      const onBoundary = boundaries.some((v) => nearEqual(v, bd, tol));
      if (!onBoundary) {
        const inside = segments.find((s) => finiteNumber(s.from) && finiteNumber(s.to) && bd > s.from && bd < s.to);
        errors.push(makeError('NOTCH_NOT_ON_BOUNDARY',
          `B 配对缺口 "${p.bId}"（matches[${p.matchIndex}]，distance=${fmt(bd)}）不是 b.segments 的细分边界；` +
          (inside ? `它落在 b.segments[${inside.index}]（[${fmt(inside.from)}, ${fmt(inside.to)}]）内部。` : '') +
          ` 细分边界必须包含全部已配对 B 缺口，请显式补充边界或调整 segments，不会自动吸附。`, {
            path: `matches[${p.matchIndex}].b`, matchIndex: p.matchIndex, notchId: p.bId,
            distance: bd, insideSegmentIndex: inside?.index ?? null,
            segmentRange: inside ? [inside.from, inside.to] : null,
          }));
      }
    }
  }

  // 结构性错误：不进行求解，直接返回空方案。
  if (errors.length > 0) {
    return { segments: [], knots: [], errors };
  }

  // ---- 区间划分与求解 ----
  const knots = sorted.map((p) => ({
    aDistance: p.a.distance,
    bDistance: p.b.distance,
    aId: p.aId,
    bId: p.bId,
    matchIndex: p.matchIndex,
  }));

  const outputSegments = new Array(segments.length);
  const intervalReports = [];
  let feasible = true;

  for (let i = 0; i < knots.length - 1; i++) {
    const k0 = knots[i];
    const k1 = knots[i + 1];
    const target = k1.aDistance - k0.aDistance;
    const bLo = Math.min(k0.bDistance, k1.bDistance);
    const bHi = Math.max(k0.bDistance, k1.bDistance);
    const btol = toleranceFor(bLo, bHi, bModel.length, target);

    const groupIdx = [];
    segments.forEach((s, si) => {
      if (finiteNumber(s.from) && finiteNumber(s.to) &&
          s.from >= bLo - btol && s.to <= bHi + btol) {
        groupIdx.push(si);
      }
    });

    if (groupIdx.length === 0) {
      feasible = false;
      errors.push(makeError('NO_SEGMENT_FOR_INTERVAL',
        `A 区间 [${fmt(k0.aDistance)}, ${fmt(k1.aDistance)}]（对应 B 弧长 [${fmt(bLo)}, ${fmt(bHi)}]）内没有任何 B 细分段`, {
          intervalIndex: i, aFrom: k0.aDistance, aTo: k1.aDistance, bFrom: bLo, bTo: bHi,
        }));
      continue;
    }

    const group = groupIdx.map((si) => segments[si]);
    const result = solveInterval(group, target);
    intervalReports.push({ intervalIndex: i, target, ...result });

    if (!result.ok) {
      feasible = false;
      errors.push(makeError('INFEASIBLE_INTERVAL',
        `区间 ${i}（A 弧长 [${fmt(k0.aDistance)}, ${fmt(k1.aDistance)}]，目标长度 T=${fmt(target)}；` +
        `对应 B 区间 [${fmt(bLo)}, ${fmt(bHi)}]）在各段 minRatio/maxRatio 约束下不可行：` +
        `可达到的最小总长度=${fmt(result.minLength)}，最大总长度=${fmt(result.maxLength)}。` +
        `请放宽比例界限或调整缺口配对；不会返回勉强接齐的近似结果。`, {
          code: 'INFEASIBLE_INTERVAL',
          intervalIndex: i,
          aFrom: k0.aDistance, aTo: k1.aDistance, targetLength: target,
          bFrom: bLo, bTo: bHi,
          minLength: result.minLength, maxLength: result.maxLength,
          aNotchIds: [k0.aId, k1.aId], bNotchIds: [k0.bId, k1.bId],
        }));
      continue;
    }

    groupIdx.forEach((si, j) => {
      const s = segments[si];
      const ratio = result.ratios[j];
      const targetLength = result.lengths[j];
      outputSegments[si] = {
        index: s.index,
        from: s.from,
        to: s.to,
        originalLength: s.d,
        minRatio: s.minRatio,
        maxRatio: s.maxRatio,
        preferredRatio: s.preferredRatio,
        weight: s.weight,
        ratio,
        targetLength,
        intervalIndex: i,
        atLowerBound: nearEqual(ratio, s.minRatio, toleranceFor(ratio, s.minRatio)),
        atUpperBound: nearEqual(ratio, s.maxRatio, toleranceFor(ratio, s.maxRatio)),
      };
    });
  }

  if (!feasible || errors.length > 0) {
    return { segments: [], knots: [], errors };
  }

  // 完整性兜底：每一段都必须被某个区间接纳。
  if (outputSegments.some((s) => !s)) {
    return {
      segments: [],
      knots: [],
      errors: [makeError('SEGMENT_UNASSIGNED', '存在未分配到任何配对区间的 B 细分段（边界覆盖不完整）', { path: 'b.segments' })],
    };
  }

  return { segments: outputSegments, knots, errors: [] };
}

/**
 * 在已成功生成的 plan 内按弧长线性对应两侧位置。
 * plan 必须是 fitSeam 的成功结果（segments/knots 完整）；映射只对生成它的
 * 曲线与配对版本有效，调用方负责版本一致性，不要把旧 plan 用到新轮廓上。
 *
 * @param {{segments:Array,knots:Array}} plan
 * @param {{side:'a'|'b', distance:number}} query
 * @returns {{otherDistance:number}}
 */
export function mapSeamPosition(plan, { side, distance } = {}) {
  if (!plan || typeof plan !== 'object') {
    throw new Error('mapSeamPosition: 需要 fitSeam 返回的 plan 对象');
  }
  if (side !== 'a' && side !== 'b') {
    throw new Error(`mapSeamPosition: side 只能是 "a" 或 "b"，收到 ${JSON.stringify(side)}`);
  }
  if (!finiteNumber(distance)) {
    throw new Error('mapSeamPosition: distance 必须是有限数');
  }
  const knots = Array.isArray(plan.knots) ? plan.knots : [];
  const segs = Array.isArray(plan.segments) ? plan.segments : [];
  if (knots.length < 2 || segs.length === 0) {
    throw new Error('mapSeamPosition: plan 不含有效 knots/segments（fitSeam 失败时不产生可映射方案）');
  }

  const ks = [...knots].sort((p, q) => p.aDistance - q.aDistance);
  const aMin = ks[0].aDistance;
  const aMax = ks[ks.length - 1].aDistance;

  const chain = [...segs].sort((p, q) => p.from - q.from);
  let cumulative = 0;
  const info = chain.map((s) => {
    const d = s.to - s.from;
    const ratio = finiteNumber(s.ratio) && s.ratio > 0 ? s.ratio : s.targetLength / d;
    const L = finiteNumber(s.targetLength) ? s.targetLength : d * ratio;
    const item = { s, from: s.from, to: s.to, d, ratio, L, c0: cumulative, c1: cumulative + L };
    cumulative += L;
    return item;
  });
  const bMin = chain[0].from;
  const bMax = chain[chain.length - 1].to;

  const lo = side === 'a' ? aMin : bMin;
  const hi = side === 'a' ? aMax : bMax;
  const tol = toleranceFor(distance, lo, hi);
  if (distance < lo - tol || distance > hi + tol) {
    throw new RangeError(`mapSeamPosition: ${side} distance=${fmt(distance)} 超出该侧弧长区间 [${fmt(lo)}, ${fmt(hi)}]`);
  }
  const d = clamp(distance, lo, hi);

  // B 原始弧长 -> B 已分配弧长坐标（沿 B 递增方向）。
  const bToAllocated = (b) => {
    const t = toleranceFor(b, bMin, bMax);
    let hit = info.find((it) => b >= it.from - t && b <= it.to + t);
    if (!hit) hit = b <= bMin ? info[0] : info[info.length - 1];
    const local = clamp(b - hit.from, 0, hit.d);
    return hit.c0 + local * hit.ratio;
  };

  // B 已分配弧长坐标 -> B 原始弧长（段内按 ratio 线性反解）。
  const allocatedToB = (sAlloc) => {
    const t = toleranceFor(sAlloc, 0, cumulative);
    let hit = info.find((it) => sAlloc >= it.c0 - t && sAlloc <= it.c1 + t);
    if (!hit) hit = sAlloc <= 0 ? info[0] : info[info.length - 1];
    const localAlloc = clamp(sAlloc - hit.c0, 0, hit.L);
    return hit.from + localAlloc / hit.ratio;
  };

  const knotAlloc = (bDistance) => bToAllocated(bDistance);
  const spans = [];
  for (let i = 0; i < ks.length - 1; i++) {
    const a0 = ks[i].aDistance;
    const a1 = ks[i + 1].aDistance;
    const s0 = knotAlloc(ks[i].bDistance);
    const s1 = knotAlloc(ks[i + 1].bDistance);
    spans.push({ a0, a1, s0, s1 });
  }

  if (side === 'a') {
    const span = spans.find((sp) => d >= sp.a0 - toleranceFor(d, sp.a0, sp.a1) && d <= sp.a1 + toleranceFor(d, sp.a0, sp.a1))
      ?? spans[spans.length - 1];
    const u = clamp((d - span.a0) / (span.a1 - span.a0), 0, 1);
    const sAlloc = span.s0 + u * (span.s1 - span.s0);
    return { otherDistance: allocatedToB(sAlloc) };
  }

  // side === 'b'
  const sAlloc = bToAllocated(d);
  const span = spans.find((sp) => sAlloc >= Math.min(sp.s0, sp.s1) - toleranceFor(sAlloc, sp.s0, sp.s1) &&
    sAlloc <= Math.max(sp.s0, sp.s1) + toleranceFor(sAlloc, sp.s0, sp.s1))
    ?? spans[spans.length - 1];
  const u = clamp((sAlloc - span.s0) / (span.s1 - span.s0), 0, 1);
  const other = span.a0 + u * (span.a1 - span.a0);
  return { otherDistance: other };
}

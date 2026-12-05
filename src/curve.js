// 折线上的弧长参数化。
// 接缝两侧采样密度可能不同，对位一律走“同一条三维边的弧长”，
// 绝不按顶点序号对齐。所有点按引用读取，不修改输入。

import { clamp, sub, scale, add } from './vec.js';

// 累积弧长表，长度与点数相同，首项为 0。
export function cumulativeLengths(points) {
  const cum = new Array(points.length);
  cum[0] = 0;
  for (let i = 1; i < points.length; i++) {
    const d = sub(points[i], points[i - 1]);
    cum[i] = cum[i - 1] + Math.hypot(d[0], d[1], d[2]);
  }
  return cum;
}

export function totalLength(cum) {
  return cum[cum.length - 1];
}

// 找到弧长 s 落在第几段，返回 [段索引, 段内比例]。
function locate(cum, s) {
  const total = totalLength(cum);
  const target = clamp(s, 0, total);
  if (target >= total) return [cum.length - 2, 1];
  if (target <= 0) return [0, 0];
  // 折线段数很少，顺序查找即可；测试与夹具规模都在百级以内。
  for (let i = 1; i < cum.length; i++) {
    if (cum[i] >= target) {
      const span = cum[i] - cum[i - 1];
      return [i - 1, span > 1e-15 ? (target - cum[i - 1]) / span : 0];
    }
  }
  return [cum.length - 2, 1];
}

// 弧长 -> 折线上的插值三维点。
export function pointAtArcLength(points, cum, s) {
  const [i, u] = locate(cum, s);
  const a = points[i];
  const b = points[i + 1];
  return add(a, scale(sub(b, a), u));
}

// 弧长 -> 归一化参数 t∈[0,1]（按总弧长归一，不是顶点序号）。
export function parameterAtArcLength(cum, s) {
  const total = totalLength(cum);
  if (total <= 1e-15) return 0;
  return clamp(s, 0, total) / total;
}

// 归一化参数 -> 插值点。
export function pointAtParameter(points, cum, t) {
  return pointAtArcLength(points, cum, clamp(t, 0, 1) * totalLength(cum));
}

// 按等弧长间隔重采样为 n 个点（包含两端）。
export function resampleByCount(points, n) {
  if (points.length === 0 || n < 2) return points.map((p) => p.slice());
  const cum = cumulativeLengths(points);
  const total = totalLength(cum);
  const out = [];
  for (let k = 0; k < n; k++) {
    const s = (k / (n - 1)) * total;
    out.push(pointAtArcLength(points, cum, s));
  }
  return out;
}

// 按弧长步长重采样，末端不足一个步长时补上终点。
export function resampleBySpacing(points, step) {
  const cum = cumulativeLengths(points);
  const total = totalLength(cum);
  const out = [];
  for (let s = 0; s < total; s += step) {
    out.push(pointAtArcLength(points, cum, s));
  }
  out.push(points[points.length - 1].slice());
  return out;
}

// 弧长对应：已知曲线 A 上某点的弧长 sA，
// 在曲线 B 上取同一弧长（约定两条折线描述同一条三维边，总长一致），
// 返回 B 上的插值点、归一化参数与弧长。
export function correspondByArcLength(curveA, curveB, sA) {
  const cumB = curveB.cum ?? cumulativeLengths(curveB.points);
  const cumA = curveA.cum ?? cumulativeLengths(curveA.points);
  const totalA = totalLength(cumA);
  const totalB = totalLength(cumB);
  // 同一物理边允许两端因独立采样产生极小数值差，按比例映射而不是直接截断。
  const sB = totalA > 1e-15 ? (clamp(sA, 0, totalA) / totalA) * totalB : 0;
  return {
    point: pointAtArcLength(curveB.points, cumB, sB),
    t: parameterAtArcLength(cumB, sB),
    arc: sB,
  };
}

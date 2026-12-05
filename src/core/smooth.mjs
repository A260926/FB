// 平滑笔迹与笔刷宽度模型。
// 平滑只在“单笔样本序列”内部进行：smoothStroke(stroke) 从不接收两笔的数据，
// 因此抬笔后的下一笔不可能跨段平滑。
// 位置用向心 Catmull-Rom（centripetal，α=0.5）加密，避免尖角过冲/打圈；
// 压力、倾角、时间沿原始相邻样本线性跟随，保证笔锋变化不被平滑掉。

import { clamp, safeDivide, lerp } from './sampling.mjs';
import { tiltVectorScreen } from './transform.mjs';

/** 压力 → 笔宽系数：轻压出细锋（0.22×base），重压出铺毫（1.22×base）。 */
export function pressureWidth(pressure, baseWidth) {
  const p = clamp(Number.isFinite(pressure) ? pressure : 0.5, 0, 1);
  return baseWidth * (0.22 + 1.0 * p);
}

/** 倾角倾侧幅度 0..1（垂直笔 → 0，接近躺笔 → 接近 1）。 */
export function tiltLeanMagnitude(tiltX, tiltY) {
  const v = tiltVectorScreen(tiltX, tiltY);
  return clamp(Math.hypot(v.x, v.y) / Math.SQRT2, 0, 1);
}

/**
 * 单个样本的笔刷宽度（纸面像素）。
 * 压力主导粗细，倾角越大笔锋接触面越宽（侧锋）。
 */
export function brushWidth(sample, baseWidth, opts = {}) {
  const tiltGain = Number.isFinite(opts.tiltWidthGain) ? opts.tiltWidthGain : 0.35;
  const w = pressureWidth(sample?.p, baseWidth);
  const m = tiltLeanMagnitude(sample?.tx ?? 0, sample?.ty ?? 0);
  return clamp(w * (1 + tiltGain * m), baseWidth * 0.15, baseWidth * 2.4);
}

function catmullRom2(p0, p1, p2, p3, u) {
  // 向心参数化的 knots（α=0.5），重合点用最小间隔兜底，杜绝零分母。
  const alpha = 0.5;
  const knotDist = (a, b) => Math.max(Math.hypot(b.x - a.x, b.y - a.y), 1e-6);
  const t0 = 0;
  const t1 = t0 + Math.pow(knotDist(p0, p1), alpha);
  const t2 = t1 + Math.pow(knotDist(p1, p2), alpha);
  const t3 = t2 + Math.pow(knotDist(p2, p3), alpha);
  // u ∈ [0,1] 映射到 [t1, t2]
  const t = lerp(t1, t2, u);

  const w01 = safeDivide(t - t0, t1 - t0, u);
  const w12 = safeDivide(t - t1, t2 - t1, u);
  const w23 = safeDivide(t - t2, t3 - t2, u);
  const w02 = safeDivide(t - t0, t2 - t0, u);
  const w13 = safeDivide(t - t1, t3 - t1, u);
  const w12b = safeDivide(t - t1, t2 - t1, u);

  const a1x = lerp(p0.x, p1.x, clamp(w01, 0, 1));
  const a1y = lerp(p0.y, p1.y, clamp(w01, 0, 1));
  const a2x = lerp(p1.x, p2.x, clamp(w12, 0, 1));
  const a2y = lerp(p1.y, p2.y, clamp(w12, 0, 1));
  const a3x = lerp(p2.x, p3.x, clamp(w23, 0, 1));
  const a3y = lerp(p2.y, p3.y, clamp(w23, 0, 1));

  const b1x = lerp(a1x, a2x, clamp(w02, 0, 1));
  const b1y = lerp(a1y, a2y, clamp(w02, 0, 1));
  const b2x = lerp(a2x, a3x, clamp(w13, 0, 1));
  const b2y = lerp(a2y, a3y, clamp(w13, 0, 1));

  return {
    x: lerp(b1x, b2x, clamp(w12b, 0, 1)),
    y: lerp(b1y, b2y, clamp(w12b, 0, 1)),
  };
}

/**
 * 对单笔样本做平滑加密。
 * @param {object|Array} strokeOrSamples 笔段对象（取 .samples）或样本数组
 * @param {object} opts { steps: 每个原始段的加密点数，默认 8 }
 * @returns 平滑点数组，数量 = (n-1)*steps + 1；首尾与原样本严格一致，
 *          每个平滑点携带线性跟随的 p/tx/ty/t。
 */
export function smoothStroke(strokeOrSamples, opts = {}) {
  const pts = Array.isArray(strokeOrSamples) ? strokeOrSamples : strokeOrSamples?.samples;
  const steps = Math.max(1, Math.min(64, opts.steps ?? 8));
  if (!Array.isArray(pts) || pts.length === 0) return [];
  if (pts.length === 1) return [{ ...pts[0] }];

  const out = [];
  for (let i = 0; i < pts.length - 1; i += 1) {
    const p0 = pts[i - 1] ?? pts[i];
    const p1 = pts[i];
    const p2 = pts[i + 1];
    const p3 = pts[i + 2] ?? p2;
    for (let k = 0; k < steps; k += 1) {
      const u = k / steps;
      const xy = catmullRom2(p0, p1, p2, p3, u);
      out.push({
        x: xy.x,
        y: xy.y,
        p: lerp(p1.p ?? 0.5, p2.p ?? 0.5, u),
        tx: lerp(p1.tx ?? 0, p2.tx ?? 0, u),
        ty: lerp(p1.ty ?? 0, p2.ty ?? 0, u),
        t: lerp(p1.t ?? 0, p2.t ?? 0, u),
        smoothed: true,
      });
    }
  }
  const last = pts[pts.length - 1];
  out.push({ ...last, smoothed: true });
  return out;
}

/** 计算一组点的包围盒。 */
export function boundsOf(points) {
  if (!points || points.length === 0) return null;
  let minX = Infinity;
  let minY = Infinity;
  let maxX = -Infinity;
  let maxY = -Infinity;
  for (const p of points) {
    if (p.x < minX) minX = p.x;
    if (p.y < minY) minY = p.y;
    if (p.x > maxX) maxX = p.x;
    if (p.y > maxY) maxY = p.y;
  }
  return { minX, minY, maxX, maxY, w: maxX - minX, h: maxY - minY };
}

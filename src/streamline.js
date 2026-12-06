// 可选流线：少量确定性布种的双向积分轨迹，叠加在 LIC 纹理之上。
// 布种使用与噪声同源思路的锁定 PRNG，同一场与同一种子产生完全一致的布点。

import { mulberry32 } from './noise.js';
import { traceStreamline } from './integrator.js';

/**
 * 在域内生成带轻微抖动的规则布种（场坐标，范围 [0,nx-1]×[0,ny-1]）。
 * @returns {Array<{x:number,y:number}>}
 */
export function generateSeeds(nx, ny, rows, cols, seed = 7) {
  const rand = mulberry32(seed);
  const seeds = [];
  const spanX = nx - 1;
  const spanY = ny - 1;
  for (let r = 0; r < rows; r++) {
    for (let c = 0; c < cols; c++) {
      const u = (c + 0.5) / cols + (rand() - 0.5) * 0.35 / cols;
      const v = (r + 0.5) / rows + (rand() - 0.5) * 0.35 / rows;
      seeds.push({
        x: Math.max(0.02, Math.min(spanX - 0.02, u * spanX)),
        y: Math.max(0.02, Math.min(spanY - 0.02, v * spanY)),
      });
    }
  }
  return seeds;
}

/** 对一批布种追踪流线；退化起点会被标记而不是强行画线。 */
export function computeStreamlines(field, seeds, opts) {
  return seeds.map((seed) => {
    const trace = traceStreamline(field, seed.x, seed.y, opts);
    return { ...trace, seed };
  });
}

/**
 * 选点查看：在候选布种中找像素距离最近的一个。
 * @param {number} px 点击的像素 x
 * @param {number} py 点击的像素 y
 * @param {Array} seeds 布种（场坐标）
 * @param {{scaleX:number,scaleY:number}} transform 场坐标→像素的比例
 * @param {number} [tolerance=14] 像素容差
 */
export function pickSeed(px, py, seeds, transform, tolerance = 14) {
  let best = -1;
  let bestD = tolerance;
  for (let i = 0; i < seeds.length; i++) {
    const dx = seeds[i].x * transform.scaleX - px;
    const dy = seeds[i].y * transform.scaleY - py;
    const d = Math.hypot(dx, dy);
    if (d < bestD) {
      bestD = d;
      best = i;
    }
  }
  return best;
}

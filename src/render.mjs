// 纯几何渲染描述：把模型空间的镶嵌经视点 Möbius 变换后，输出圆盘坐标下的帧数据。
// 本模块不接触 DOM/Canvas，不做任何坐标夹取——Möbius 变换保证像仍严格落在开圆盘内，
// 靠近边界时只按投影尺寸裁剪展开，绝不把点硬夹回圆内。

import { cabs2, cabs } from './complex.mjs';
import { apply, scaleAt, viewTransform } from './mobius.mjs';
import { applyIsometry } from './geometry.mjs';
import { faceCenter } from './tiling.mjs';

// 基底面的双曲外接半径与欧氏外接半径（模型空间）
export function baseRadii(p, q) {
  const coshRv = 1 / Math.tan(Math.PI / p) / Math.tan(Math.PI / q);
  const Rh = Math.acosh(coshRv);
  const rvEuclid = Math.tanh(Rh / 2);
  return { Rh, rvEuclid };
}

// 估算面在视点变换后的投影欧氏半径（圆盘坐标）。
// 共形映射下局部缩放为 scaleAt；模型面自身的欧氏尺寸随 |m| 增大而收缩：
// 双曲等距把中心 0 映到 m，面外接半径近似 tanh(R/2)·(1-|m|²)。
function estimateViewedRadius(g, modelCenter, Rh) {
  const m2 = cabs2(modelCenter);
  const modelEuclid = Math.tanh(Rh / 2) * (1 - m2);
  return scaleAt(g, modelCenter) * modelEuclid;
}

// 构建一帧。
// 每个已生成面独立按“投影屏幕尺寸”决定是否保留：BFS 树上的父子在模型空间并不单调
// 远离原点，因此不能因为父面小就剪掉整棵子树。
// options:
//   minScreenPx  面投影半径低于该像素值时不绘制（默认 7px）
//   maxFaces     本帧保留面数硬上限
//   radiusPx     圆盘在画布上的像素半径
export function buildFrame(tiling, view, options = {}) {
  const { radiusPx = 300, minScreenPx = 7, maxFaces = 3000 } = options;
  // view.g 为完整 SU(1,1) 视图等距（模型坐标 -> 圆盘坐标）；
  // 否则由视点与朝向构造。两者都是保持圆盘的 Möbius 变换，不做像素平移。
  const g = view.g ?? viewTransform(view.viewpoint ?? [0, 0], view.heading ?? 0);
  const { Rh } = baseRadii(tiling.p, tiling.q);

  const included = new Set();
  const screenPxByKey = new Map();
  let depthMin = Infinity;
  let depthMax = 0;
  let sizeCulled = 0;

  // 第一遍：独立判定每个面的投影尺寸
  for (const key of tiling.order) {
    const face = tiling.faces.get(key);
    const modelCenter = faceCenter(face);
    const screenPx = estimateViewedRadius(g, modelCenter, Rh) * radiusPx;
    screenPxByKey.set(key, screenPx);
    const keep = face.depth === 0 || screenPx >= minScreenPx;
    if (keep) {
      included.add(key);
      depthMin = Math.min(depthMin, face.depth);
      depthMax = Math.max(depthMax, face.depth);
    } else {
      sizeCulled += 1;
    }
  }

  // 第二遍：为保留面生成视点后的顶点，并标出细化前沿
  const visible = [];
  let prunedFrontier = 0;
  for (const key of tiling.order) {
    if (!included.has(key)) continue;
    const face = tiling.faces.get(key);
    const verts = tiling.base.map((v) => apply(g, applyIsometry(face.iso, v)));
    const center = apply(g, faceCenter(face));
    const children = tiling.childMap.get(key) ?? [];
    const childExcluded = children.some((k) => !included.has(k));
    const frontier = childExcluded || face.frontier || children.length === 0;
    if (childExcluded || (face.frontier && children.length === 0)) prunedFrontier += 1;
    visible.push({
      key,
      seq: face.seq,
      depth: face.depth,
      word: face.word,
      center,
      verts,
      screenPx: screenPxByKey.get(key),
      frontier,
    });
    if (visible.length >= maxFaces) break;
  }

  const dedupCount = tiling.dedupLog.reduce((n, e) => n + (e.duplicateOf !== null ? 1 : 0), 0);

  return {
    view,
    faces: visible,
    included,
    stats: {
      generated: tiling.faces.size,
      visible: visible.length,
      sizeCulled,
      dedupCount,
      dedupTotal: tiling.dedupLog.length,
      depthRange: [depthMin === Infinity ? 0 : depthMin, depthMax],
      prunedFrontier,
      minScreenPx,
    },
  };
}

// 画布像素坐标 -> 圆盘坐标（在圆盘外返回 null，不做夹取）
export function screenToDisk(px, py, cx, cy, radiusPx) {
  const x = (px - cx) / radiusPx;
  const y = (py - cy) / radiusPx;
  if (x * x + y * y >= 1) return null;
  return [x, y];
}

export { cabs };

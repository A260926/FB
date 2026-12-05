// 裁片与接缝模型。
// 接缝 = 两个裁片共用的一条三维边；两侧各自保存自己的边界折线，
// 对位按弧长进行（见 curve.js），与顶点序号、采样密度无关。

import { cumulativeLengths, totalLength, pointAtArcLength, resampleByCount } from './curve.js';
import { boundaryLoops, edgeKey } from './mesh.js';

// 从裁片边界环中挑出包含网格边 (u,v) 的环，并整理成从 u 走到 v 的有序顶点列。
function loopAlongEdge(mesh, triSet, u, v) {
  const loops = boundaryLoops(mesh, triSet);
  for (const loop of loops) {
    const hasU = loop.includes(u);
    const hasV = loop.includes(v);
    if (!hasU || !hasV) continue;
    const n = loop.length;
    const iu = loop.indexOf(u);
    // 环有两个走向，选第一个遇到 v 的方向。
    const forward = [];
    for (let k = 0; k <= n; k++) forward.push(loop[(iu + k) % n]);
    const hitF = forward.indexOf(v);
    const backward = [];
    for (let k = 0; k <= n; k++) backward.push(loop[(iu - k + n * 2) % n]);
    const hitB = backward.indexOf(v);
    return hitF !== -1 && (hitB === -1 || hitF <= hitB) ? forward.slice(0, hitF + 1) : backward.slice(0, hitB + 1);
  }
  return null;
}

// 构造一条接缝。panelA/panelB 为裁片对象 {id, name, triangles}。
// 两侧共用边以网格顶点端点 [u, v] 标识；各自的边界折线按弧长独立采样。
export function buildSeam(mesh, panelA, panelB, edgeEndpoints) {
  const [u, v] = edgeEndpoints;
  const setA = new Set(panelA.triangles);
  const setB = new Set(panelB.triangles);
  const pathA = loopAlongEdge(mesh, setA, u, v);
  const pathB = loopAlongEdge(mesh, setB, u, v);
  if (!pathA || !pathB) {
    throw new Error('接缝端点 ' + edgeKey(u, v) + ' 在某一侧裁片边界上未找到');
  }
  return makeSeamFromPaths(mesh, panelA.id, panelB.id, pathA, pathB);
}

// 也允许直接给两侧的顶点路径（夹具与测试用）。
export function makeSeamFromPaths(mesh, idA, idB, pathA, pathB) {
  const pointsA = pathA.map((vid) => mesh.vertices[vid]);
  const pointsB = pathB.map((vid) => mesh.vertices[vid]);
  const cumA = cumulativeLengths(pointsA);
  const cumB = cumulativeLengths(pointsB);
  return {
    id: idA + '|' + idB,
    panelA: idA,
    panelB: idB,
    pathA,
    pathB,
    pointsA,
    pointsB,
    cumA,
    cumB,
    lengthA: totalLength(cumA),
    lengthB: totalLength(cumB),
  };
}

// 接缝上的弧长对应点：给定 A 侧弧长 s，返回两侧的三维点与 B 侧归一化参数。
export function seamCorrespondence(seam, sA) {
  const totalA = seam.lengthA;
  const totalB = seam.lengthB;
  const t = totalA > 1e-15 ? Math.min(1, Math.max(0, sA / totalA)) : 0;
  const sB = t * totalB;
  return {
    t,
    sA,
    sB,
    pointA: pointAtArcLength(seam.pointsA, seam.cumA, sA),
    pointB: pointAtArcLength(seam.pointsB, seam.cumB, sB),
  };
}

// 把两侧边界重采样成相同数量的等弧长点，用于画差异连线与统计。
// 重采样只用于显示/比对，不改变锚点身份与展开结果。
export function resampleSeam(seam, n = 24) {
  return {
    n,
    pointsA: resampleByCount(seam.pointsA, n),
    pointsB: resampleByCount(seam.pointsB, n),
    params: Array.from({ length: n }, (_, k) => k / (n - 1)),
  };
}

// 给定两个裁片的二维展开位置，计算接缝在平面上的逐点偏差（按弧长配对）。
// 返回每个对应点对的二维距离与统计量；单位与二维坐标一致。
export function seamGap2D(seam, positionsA, positionsB, n = 24) {
  const rs = resampleSeam(seam, n);
  const gaps = rs.params.map((t, k) => {
    // 二维位置仍按各自裁片的边界顶点路径做弧长插值。
    const pa = interpolatePanelPath2D(seam.pathA, seam.cumA, positionsA, t * seam.lengthA);
    const pb = interpolatePanelPath2D(seam.pathB, seam.cumB, positionsB, t * seam.lengthB);
    const d = Math.hypot(pb[0] - pa[0], pb[1] - pa[1]);
    return { t, point3A: rs.pointsA[k], point3B: rs.pointsB[k], point2A: pa, point2B: pb, gap: d };
  });
  const max = Math.max(...gaps.map((g) => g.gap));
  const mean = gaps.reduce((s, g) => s + g.gap, 0) / gaps.length;
  return { gaps, max, mean, count: n };
}

// 沿裁片边界顶点路径，用二维展开坐标做弧长插值。
function interpolatePanelPath2D(path, cum3, positions2, s3) {
  const total = cum3[cum3.length - 1];
  const target = Math.min(total, Math.max(0, s3));
  let i = 0;
  while (i < cum3.length - 2 && cum3[i + 1] < target) i++;
  const span = cum3[i + 1] - cum3[i];
  const u = span > 1e-15 ? (target - cum3[i]) / span : 0;
  const pa = positions2.get(path[i]);
  const pb = positions2.get(path[i + 1]);
  return [pa[0] + (pb[0] - pa[0]) * u, pa[1] + (pb[1] - pa[1]) * u];
}

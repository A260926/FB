// 三角裁片的二维展开。
//
// 设计原则：
// 1. 展开是“内在”的——只依赖三维边长与两个锚点顶点（决定生长起点与朝向），
//    拖动锚点位置只做刚体摆放（平移+旋转，不缩放），不会偷偷改变边长或方向。
// 2. 逐三角形 front growth：新顶点由两条已知边的圆交决定，
//    选哪一侧由三维局部折角符号决定，方向信息全程保留。
// 3. 同一顶点若经第二条路径再次到达（曲率导致的闭合冲突），保留首次位置，
//    相关三角形记为 conflict；其带符号面积可能为负——翻转就这样暴露出来，
//    任何地方都不会对负面积取绝对值。

import { sub, cross, dot, signedTriArea, distance } from './vec.js';

const EPS = 1e-9;

function dist3(mesh, a, b) {
  return distance(mesh.vertices[a], mesh.vertices[b]);
}

// 圆交：已知两点 u、v 的二维坐标及到新点 w 的边长，返回两个候选位置。
function circleIntersections(pu, pv, luw, lvw) {
  const dx = pv[0] - pu[0];
  const dy = pv[1] - pu[1];
  const d = Math.hypot(dx, dy);
  if (d < EPS) return null;
  // 数值夹紧：边长组合退化时退化为单点。
  const a = (luw * luw - lvw * lvw + d * d) / (2 * d);
  const h2 = luw * luw - a * a;
  const h = Math.sqrt(Math.max(0, h2));
  const mx = pu[0] + (a * dx) / d;
  const my = pu[1] + (a * dy) / d;
  const px = (-dy / d) * h;
  const py = (dx / d) * h;
  return [
    [mx + px, my + py],
    [mx - px, my - py],
  ];
}

function sideSign2(lineA, lineB, p) {
  const vx = lineB[0] - lineA[0];
  const vy = lineB[1] - lineA[1];
  const crossVal = vx * (p[1] - lineA[1]) - vy * (p[0] - lineA[0]);
  return crossVal > EPS ? 1 : crossVal < -EPS ? -1 : 0;
}

// 三维中 w 与 w' 分别在有向边 u->v 的哪一侧：
// 用两条 (边, 顶点) 叉积的夹角符号判断局部折叠方向。
function sideRelation3(mesh, u, v, w, wPrime) {
  const e = sub(mesh.vertices[v], mesh.vertices[u]);
  const nw = cross(e, sub(mesh.vertices[w], mesh.vertices[u]));
  const np = cross(e, sub(mesh.vertices[wPrime], mesh.vertices[u]));
  const s = dot(nw, np);
  return s > EPS ? 1 : s < -EPS ? -1 : 0; // 1=同侧, -1=异侧（常见流形情形）
}

function triArea3(mesh, tri) {
  const [a, b, c] = tri.map((v) => mesh.vertices[v]);
  return 0.5 * cross(sub(b, a), sub(c, a)).reduce((s, x) => s + x * x, 0) ** 0.5;
}

// 内在展开（锚点姿态前的规范坐标）。
// anchorVertices: [idA, idB]（裁片内两个全局顶点 id）。
export function flattenIntrinsic(mesh, triIndices, anchorVertices) {
  const [idA, idB] = anchorVertices;
  const triSet = new Set(triIndices);
  // 顶点归属三角形表。
  const vertTris = new Map();
  triIndices.forEach((t, li) => {
    for (const v of mesh.triangles[t]) {
      if (!vertTris.has(v)) vertTris.set(v, []);
      vertTris.get(v).push(t);
    }
  });
  if (!vertTris.has(idA) || !vertTris.has(idB)) {
    throw new Error('锚点顶点不在裁片内');
  }
  // 种子三角形：包含锚点 A；优先同时包含 B 的三角形。
  let seed = vertTris.get(idA).find((t) => mesh.triangles[t].includes(idB));
  if (seed === undefined) seed = vertTris.get(idA)[0];

  const pos2 = new Map(); // 全局顶点 id -> 二维坐标
  const placed = new Set();
  const conflictTris = new Set();
  const degenerateTris = new Set();

  // 放置种子三角形：A 在原点，A->B 方向（或三角形第二顶点）朝 +x。
  const seedTri = mesh.triangles[seed];
  const s0 = idA;
  const s1 = seedTri.find((v) => v !== s0);
  const s2 = seedTri.find((v) => v !== s0 && v !== s1);
  pos2.set(s0, [0, 0]);
  pos2.set(s1, [dist3(mesh, s0, s1), 0]);
  {
    const cands = circleIntersections(pos2.get(s0), pos2.get(s1), dist3(mesh, s0, s2), dist3(mesh, s1, s2));
    // 选 +y 侧，固定种子手性。
    pos2.set(s2, cands && cands[0][1] >= 0 ? cands[0] : cands[1]);
  }
  placed.add(s0);
  placed.add(s1);
  placed.add(s2);

  // 三角形队列生长：任一已放置三角形，把邻接且有两个顶点已知的三角形展开。
  const queue = [seed];
  const doneTris = new Set([seed]);
  while (queue.length) {
    const t = queue.shift();
    const tri = mesh.triangles[t];
    for (const nt of mesh.neighbors[t]) {
      if (nt === -1 || !triSet.has(nt) || doneTris.has(nt)) continue;
      const ntri = mesh.triangles[nt];
      const shared = ntri.filter((v) => placed.has(v));
      if (shared.length < 2) {
        queue.push(t); // 邻片条件不足，稍后随其他邻居再试
        continue;
      }
      doneTris.add(nt);
      const [u, v] = shared;
      const w = ntri.find((x) => x !== u && x !== v);
      // 三维中旧三角形在边 uv 上的第三顶点，用于判定新顶点该落哪一侧。
      const wOld = tri.find((x) => x !== u && x !== v);
      if (placed.has(w)) {
        // 闭合冲突：w 已由另一条路径放置，保留原位置并记录。
        conflictTris.add(nt);
      } else {
        const cands = circleIntersections(pos2.get(u), pos2.get(v), dist3(mesh, u, w), dist3(mesh, v, w));
        if (!cands) {
          degenerateTris.add(nt);
          pos2.set(w, [(pos2.get(u)[0] + pos2.get(v)[0]) / 2, (pos2.get(u)[1] + pos2.get(v)[1]) / 2]);
        } else {
          const rel = wOld === undefined ? -1 : sideRelation3(mesh, u, v, wOld, w);
          const oldSide = wOld === undefined ? 0 : sideSign2(pos2.get(u), pos2.get(v), pos2.get(wOld));
          let pick;
          if (rel === 0 || oldSide === 0) {
            pick = cands[0];
          } else if (rel < 0) {
            pick = sideSign2(pos2.get(u), pos2.get(v), cands[0]) === -oldSide ? cands[0] : cands[1];
          } else {
            pick = sideSign2(pos2.get(u), pos2.get(v), cands[0]) === oldSide ? cands[0] : cands[1];
          }
          pos2.set(w, pick);
        }
        placed.add(w);
      }
      queue.push(nt);
    }
  }

  if (placed.size !== vertTris.size) {
    // 理论上裁片连通就不会发生；显式报错而不是静默丢三角形。
    throw new Error('展开未能覆盖裁片全部顶点，裁片可能不连通');
  }

  // 逐三角形带符号面积与状态。面积永远带符号，绝不取绝对值。
  const triReport = triIndices.map((t) => {
    const tri = mesh.triangles[t];
    const p0 = pos2.get(tri[0]);
    const p1 = pos2.get(tri[1]);
    const p2 = pos2.get(tri[2]);
    const area2 = signedTriArea(p0, p1, p2);
    const area3 = triArea3(mesh, tri);
    const flip = area2 < -EPS;
    const degenerate = Math.abs(area2) <= EPS || degenerateTris.has(t);
    return {
      triIndex: t,
      signedArea2: area2,
      area3,
      // 带符号的面积比：翻转时为负，直接暴露方向问题。
      signedAreaRatio: area3 > EPS ? area2 / area3 : 0,
      flip,
      conflict: conflictTris.has(t),
      degenerate,
    };
  });

  return {
    positions: pos2,
    triReport,
    seedTri: seed,
    anchors: anchorVertices,
  };
}

// 二维刚体姿态：把规范坐标摆到锚点目标位置。
// 只平移+旋转，不缩放；目标锚点距与三维边长不符时按三维边长落位并报告误差。
export function applyAnchorPose(intrinsic, targetA, targetB) {
  const [idA, idB] = intrinsic.anchors;
  const q0 = intrinsic.positions.get(idA);
  const q1 = intrinsic.positions.get(idB);
  const angleQ = Math.atan2(q1[1] - q0[1], q1[0] - q0[0]);
  const lenQ = Math.hypot(q1[0] - q0[0], q1[1] - q0[1]);
  const angleT = Math.atan2(targetB[1] - targetA[1], targetB[0] - targetA[0]);
  const rot = angleT - angleQ;
  const cos = Math.cos(rot);
  const sin = Math.sin(rot);
  const posed = new Map();
  for (const [id, p] of intrinsic.positions) {
    const rx = cos * p[0] - sin * p[1];
    const ry = sin * p[0] + cos * p[1];
    posed.set(id, [rx + targetA[0], ry + targetA[1]]);
  }
  const actualB = posed.get(idB);
  const wantedLen = Math.hypot(targetB[0] - targetA[0], targetB[1] - targetA[1]);
  return {
    positions: posed,
    rotation: rot,
    anchorLength3: lenQ,
    anchorLengthError: Math.abs(wantedLen - lenQ),
    actualB,
  };
}

// 翻片：把展开后的纸样沿锚点连线镜像（反射）。
// 反射改变手性，所有带符号面积同时变号；调用方必须同步把材料标记切到反面，
// 不允许“只镜像、不标记”。
export function reflectAcrossAnchorLine(positions, targetA, targetB) {
  const dx = targetB[0] - targetA[0];
  const dy = targetB[1] - targetA[1];
  const len = Math.hypot(dx, dy);
  if (len < EPS) return new Map(positions);
  const ux = dx / len;
  const uy = dy / len;
  const out = new Map();
  for (const [id, p] of positions) {
    const vx = p[0] - targetA[0];
    const vy = p[1] - targetA[1];
    const proj = vx * ux + vy * uy; // 沿锚点线分量（保留）
    const perp = -vx * uy + vy * ux; // 垂直分量（反射取反）
    // v = u*proj + u_perp*perp；反射后 = u*proj - u_perp*perp，u_perp=(-uy,ux)
    out.set(id, [targetA[0] + ux * proj + uy * perp, targetA[1] + uy * proj - ux * perp]);
  }
  return out;
}

// 边长统计：每条三角形边的三维长、二维长与比值（含边界边）。
export function edgeLengthReport(mesh, triIndices, positions2) {
  const seen = new Set();
  const rows = [];
  const key = (a, b) => (a < b ? a + ':' + b : b + ':' + a);
  for (const t of triIndices) {
    const tri = mesh.triangles[t];
    for (let k = 0; k < 3; k++) {
      const a = tri[k];
      const b = tri[(k + 1) % 3];
      const kk = key(a, b);
      if (seen.has(kk)) continue;
      seen.add(kk);
      const pa = positions2.get(a);
      const pb = positions2.get(b);
      const len2 = Math.hypot(pb[0] - pa[0], pb[1] - pa[1]);
      const len3 = dist3(mesh, a, b);
      rows.push({
        a,
        b,
        len3,
        len2,
        ratio: len3 > EPS ? len2 / len3 : 1,
        boundary: mesh.edgeToTris.get(kk).length === 1,
      });
    }
  }
  return rows;
}

// 便于测试：直接给锚点目标位置的一站式展开。
export function flattenPanel(mesh, triIndices, anchorVertices, targetA = [0, 0], targetB = null) {
  const intrinsic = flattenIntrinsic(mesh, triIndices, anchorVertices);
  const q1 = intrinsic.positions.get(anchorVertices[1]);
  const tB = targetB ?? [Math.hypot(q1[0], q1[1]), 0];
  const pose = applyAnchorPose(intrinsic, targetA, tB);
  return { intrinsic, pose, edges: edgeLengthReport(mesh, triIndices, pose.positions) };
}

// geometry.mjs — 平面线段相交检测（仅用于发现“拖动产生的新交叉”）。
// 交叉的上下关系不属于几何：检测到的点先成为待确认点，由老师显式裁决。

export function vsub(a, b) {
  return { x: a.x - b.x, y: a.y - b.y };
}

function cross2(a, b) {
  return a.x * b.y - a.y * b.x;
}

// 线段 p1->p2 与 p3->p4 的规范交点；无交点或共线时返回 null。
// 端点相接（T 接/重合端点）不算穿越交叉，返回 null。
export function segmentIntersection(p1, p2, p3, p4) {
  const r = vsub(p2, p1);
  const s = vsub(p4, p3);
  const rxs = cross2(r, s);
  if (Math.abs(rxs) < 1e-9) return null; // 平行或共线
  const qp = vsub(p3, p1);
  const t = cross2(qp, s) / rxs;
  const u = cross2(qp, r) / rxs;
  const eps = 1e-7;
  if (t <= eps || t >= 1 - eps || u <= eps || u >= 1 - eps) return null;
  return {
    x: p1.x + t * r.x,
    y: p1.y + t * r.y,
    t,
    u,
  };
}

// 同一折线相邻边在公共顶点处相接，不算交叉。
export function shareVertex(edgeA, edgeB) {
  return (
    edgeA.i === edgeB.i ||
    edgeA.i === edgeB.j ||
    edgeA.j === edgeB.i ||
    edgeA.j === edgeB.j
  );
}

// 计算两条边之间的穿越点（若存在）。edge 形如 { ropeId, i, j, a, b }。
export function edgesIntersection(edgeA, edgeB) {
  if (edgeA.ropeId === edgeB.ropeId && shareVertex(edgeA, edgeB)) return null;
  const hit = segmentIntersection(edgeA.a, edgeA.b, edgeB.a, edgeB.b);
  if (!hit) return null;
  return {
    x: hit.x,
    y: hit.y,
    t: hit.t,
    u: hit.u,
    a: edgeA,
    b: edgeB,
  };
}

// 三角网格拓扑：边表、邻接三角形、裁片边界环。
// 顶点与三角形均以索引表示；本模块不做坐标计算之外的假设。

export function edgeKey(a, b) {
  return a < b ? a + ':' + b : b + ':' + a;
}

// 建立全网格拓扑。
// neighbors[t][k]：三角形 t 第 k 条对边（顶点 k 对面的边，即另两个顶点组成的边）
// 相邻的三角形索引，边界处为 -1。
export function buildMesh(vertices, triangles) {
  const edgeToTris = new Map();
  const neighbors = triangles.map(() => [-1, -1, -1]);
  // 每条边在所属三角形中的局部边号：局部边 k 连接顶点 (k+1)%3 与 (k+2)%3。
  const edgeLocal = [
    [1, 2],
    [2, 0],
    [0, 1],
  ];
  for (let t = 0; t < triangles.length; t++) {
    const tri = triangles[t];
    for (let k = 0; k < 3; k++) {
      const [u, v] = [tri[edgeLocal[k][0]], tri[edgeLocal[k][1]]];
      const key = edgeKey(u, v);
      const rec = edgeToTris.get(key);
      if (!rec) {
        edgeToTris.set(key, [{ t, k }]);
      } else {
        rec.push({ t, k });
        const other = rec[0];
        neighbors[t][k] = other.t;
        neighbors[other.t][other.k] = t;
      }
    }
  }
  return { vertices, triangles, neighbors, edgeToTris };
}

// 裁片（三角形索引集合）的有向边界半边。
// 返回若干条边界环，每环为按行走顺序排列的顶点 id 列表（首尾不重复）。
export function boundaryLoops(mesh, triSet) {
  const inPanel = (t) => triSet.has(t);
  // 收集边界半边：边的另一侧不在裁片内（含网格外边界 -1）。
  const halfEdges = [];
  const outgoing = new Map(); // 起点顶点 -> 半边索引列表
  for (const t of triSet) {
    const tri = mesh.triangles[t];
    for (let k = 0; k < 3; k++) {
      const nt = mesh.neighbors[t][k];
      if (nt === -1 || !inPanel(nt)) {
        const a = tri[(k + 1) % 3];
        const b = tri[(k + 2) % 3];
        const idx = halfEdges.length;
        halfEdges.push([a, b]);
        if (!outgoing.has(a)) outgoing.set(a, []);
        outgoing.get(a).push(idx);
      }
    }
  }
  const used = new Set();
  const loops = [];
  for (let start = 0; start < halfEdges.length; start++) {
    if (used.has(start)) continue;
    const loop = [];
    let cur = start;
    while (!used.has(cur)) {
      used.add(cur);
      const [a, b] = halfEdges[cur];
      loop.push(a);
      const nexts = outgoing.get(b) || [];
      // 流形边界每个顶点只有一条出边；非流形时取第一条未用边。
      const next = nexts.find((h) => !used.has(h));
      if (next === undefined) break;
      cur = next;
    }
    loops.push(loop);
  }
  return loops;
}

// 裁片内部的边（两侧三角形都在裁片内），用于展开时逐三角形生长。
export function interiorEdges(mesh, triSet) {
  const edges = [];
  const seen = new Set();
  for (const t of triSet) {
    const tri = mesh.triangles[t];
    for (let k = 0; k < 3; k++) {
      const nt = mesh.neighbors[t][k];
      if (nt !== -1 && triSet.has(nt)) {
        const a = tri[(k + 1) % 3];
        const b = tri[(k + 2) % 3];
        const key = edgeKey(a, b);
        if (!seen.has(key)) {
          seen.add(key);
          edges.push([a, b, t, nt]);
        }
      }
    }
  }
  return edges;
}

// 提取裁片子网格的局部顶点/三角形（局部索引从 0 开始）。
export function submesh(mesh, triIndices) {
  const usedV = new Set();
  for (const t of triIndices) {
    for (const v of mesh.triangles[t]) usedV.add(v);
  }
  const remap = new Map();
  const vertices = [];
  for (const v of usedV) {
    remap.set(v, vertices.length);
    vertices.push(mesh.vertices[v]);
  }
  const triangles = triIndices.map((t) => mesh.triangles[t].map((v) => remap.get(v)));
  return { vertices, triangles, globalVertex: [...usedV], remap };
}

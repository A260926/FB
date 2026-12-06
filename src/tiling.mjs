// 规则双曲镶嵌 {p,q} 的反射群生成。
// 基底面是以原点为中心、内角 2π/q 的正 p 边形；对每条边的测地线反射生成整个群。
// BFS 展开时按“基底中心 0 的轨道点”去重——反射群含基底面稳定子，不同反射词会映到同一块砖，
// 面身份就是该轨道点的规范键，与反射词的选取和视点变换都无关。

import {
  ZERO, csub, cabs2, cabs, cross,
} from './complex.mjs';
import {
  geodesicCircle, reflectionMatrix, applyIsometry,
  composeIsometry, identityIsometry,
} from './geometry.mjs';

// 几何类别判定：1/p + 1/q 与 1/2 比较
export function classify(p, q) {
  if (!Number.isInteger(p) || !Number.isInteger(q) || p < 3 || q < 3) {
    return {
      kind: 'invalid',
      s: null,
      title: '参数无效',
      detail: '正多边形至少 3 条边、每个顶点至少 3 个多边形相接，需要整数 p ≥ 3 且 q ≥ 3。',
    };
  }
  const s = 1 / p + 1 / q;
  if (s < 0.5 - 1e-12) {
    return {
      kind: 'hyperbolic',
      s,
      title: '双曲几何（罗巴切夫斯基几何）',
      detail: `1/${p} + 1/${q} = ${s.toFixed(4)} < 1/2，顶点处角度亏空为正，内角和小于欧氏值；`
        + `存在无限的 ${q} 正 ${p} 边形镶嵌于庞加莱圆盘。`,
    };
  }
  if (Math.abs(s - 0.5) <= 1e-12) {
    return {
      kind: 'euclidean',
      s,
      title: '欧氏几何（平面）',
      detail: `1/${p} + 1/${q} = 1/2，内角恰好铺满 2π：{4,4} 方格、{3,6} 三角格、{6,3} 蜂窝格，`
        + '是平面周期镶嵌，圆盘内的双曲反射构造不适用。',
    };
  }
  const platonic = new Set(['3,3', '3,4', '4,3', '3,5', '5,3']);
  if (platonic.has(`${p},${q}`)) {
    return {
      kind: 'spherical',
      s,
      title: '球面几何（椭圆几何）',
      detail: `1/${p} + 1/${q} = ${s.toFixed(4)} > 1/2，角度盈余为正；对应正多面体 {${p},${q}}，`
        + '反射群有限，镶嵌在球面上而非圆盘内。',
    };
  }
  return {
    kind: 'spherical-impossible',
    s,
    title: '球面情形但无法构成正多面体',
    detail: `1/${p} + 1/${q} = ${s.toFixed(4)} > 1/2 属于球面角盈余，但 {${p},${q}} 不满足任何正多面体的组合约束，`
      + '不存在处处正则的无重叠铺砌。',
  };
}

// 基底面顶点（模型空间，单位圆盘内）
export function basePolygon(p, q) {
  // 双曲直角三角形 (π/2, π/p, π/q)：外接双曲半径满足 cosh R = cot(π/p)·cot(π/q)
  const coshRv = 1 / Math.tan(Math.PI / p) / Math.tan(Math.PI / q);
  const Rh = Math.acosh(coshRv);
  // 双曲距离 R 在圆盘模型中的欧氏半径是 tanh(R/2)，不是 tanh R
  const rv = Math.tanh(Rh / 2);
  const verts = [];
  for (let k = 0; k < p; k++) {
    const theta = (2 * k + 1) * Math.PI / p;
    verts.push([rv * Math.cos(theta), rv * Math.sin(theta)]);
  }
  return verts;
}

// 基底面的 p 条边测地线与反射等距
export function baseReflections(verts) {
  const p = verts.length;
  const edges = [];
  for (let k = 0; k < p; k++) {
    const u = verts[k];
    const v = verts[(k + 1) % p];
    const geo = geodesicCircle(u, v);
    edges.push({ geo, reflection: reflectionMatrix(geo), u, v });
  }
  return edges;
}

const ROUND = 1e9; // 规范键保留 9 位小数

function roundReal(x) {
  return Math.round(x * ROUND) / ROUND;
}

// 面身份键：反射群包含基底面的二面体稳定子（绕其中心的旋转、边反射的复合），
// 不同群元素会把基底面映到同一块砖。由轨道—稳定子定理，砖与基底中心 0 的轨道点一一对应，
// 因此用 iso(0)（即面中心）的量化坐标作为面身份，与反射词、视点变换均无关。
export function canonicalKey(iso) {
  const c = applyIsometry(iso, ZERO);
  return `${roundReal(c[0])}|${roundReal(c[1])}`;
}

// 反射群 BFS。
// options:
//   maxFaces      面数硬上限（性能保护）
//   maxDepth      群词长度上限
//   keepFace(iso) 返回 false 时不再展开该面（用于投影尺寸限制），该面标记为前沿
// 返回 { faces: Map(key, face), order: [key...], dedupLog, base, edges }
export function generateTiling(p, q, options = {}) {
  const maxFaces = options.maxFaces ?? 4000;
  const maxDepth = options.maxDepth ?? 40;
  const keepFace = options.keepFace ?? (() => true);

  const base = basePolygon(p, q);
  const edges = baseReflections(base);
  const idIso = identityIsometry();
  const idKey = canonicalKey(idIso);

  const faces = new Map();
  const order = [];
  const childMap = new Map(); // key -> [子面 key]，供渲染层按投影尺寸剪枝
  const dedupLog = []; // { word, key, duplicateOf }

  const root = { key: idKey, iso: idIso, word: [], depth: 0, parent: null, seq: 0, frontier: false };
  faces.set(idKey, root);
  order.push(idKey);
  childMap.set(idKey, []);
  dedupLog.push({ word: [], key: idKey, duplicateOf: null });

  const queue = [root];
  while (queue.length > 0) {
    const face = queue.shift();
    if (face.depth >= maxDepth || faces.size >= maxFaces || !keepFace(face.iso)) {
      face.frontier = true;
      continue;
    }
    for (let k = 0; k < p; k++) {
      const neighborIso = composeIsometry(face.iso, edges[k].reflection);
      const key = canonicalKey(neighborIso);
      const word = [...face.word, k];
      const existing = faces.get(key);
      if (existing) {
        // 不同反射路径到达同一面：记录重复消除关系
        dedupLog.push({ word, key, duplicateOf: existing.key });
        continue;
      }
      const neighbor = {
        key, iso: neighborIso, word, depth: face.depth + 1, parent: face.key,
        seq: order.length, frontier: false,
      };
      faces.set(key, neighbor);
      order.push(key);
      childMap.set(key, []);
      childMap.get(face.key).push(key);
      dedupLog.push({ word, key, duplicateOf: null });
      queue.push(neighbor);
    }
  }
  return { faces, order, childMap, dedupLog, base, edges, p, q };
}

// 面在模型空间的顶点
export function faceVertices(face, base) {
  return base.map((v) => applyIsometry(face.iso, v));
}

// 面的双曲中心（基底中心 0 的像）
export function faceCenter(face) {
  return applyIsometry(face.iso, ZERO);
}

// 点 z 是否在曲面面内：对每条边所在测地线，z 必须与面中心在同一侧。
// 不做任何边界夹取；z 与全部顶点都应严格位于开圆盘内。
export function pointInFace(z, verts, center) {
  const p = verts.length;
  for (let k = 0; k < p; k++) {
    const u = verts[k];
    const v = verts[(k + 1) % p];
    const geo = geodesicCircle(u, v);
    const side = (w) => {
      if (geo.center === null) {
        return cross(geo.direction, w);
      }
      return cabs2(csub(w, geo.center)) - geo.radius * geo.radius;
    };
    if (side(z) * side(center) <= 0) return false;
  }
  return true;
}

// 在一组面中点选：返回命中面的 key，否则 null。vertsOf(key) 给出该面当前顶点。
export function pickFace(z, faces, order, vertsOf, centers) {
  for (const key of order) {
    if (pointInFace(z, vertsOf(key), centers.get(key))) return key;
  }
  return null;
}

// 反射词的人类可读形式
export function formatWord(word) {
  if (word.length === 0) return 'ε（基底面）';
  return word.map((k) => `r${k}`).join(' · ');
}

// 核心化学模型（纯函数，无 DOM 依赖，浏览器与 Node 通用）。
// 固定课堂模型：R1: A + B ⇌ C（平衡常数 K1），R2: A + C ⇌ D（平衡常数 K2）。
// 只用无量纲理想课堂模型：浓度一律以 c° = 1 mol/L 为标准态，K、Q 均无量纲。

export const SPECIES = ['A', 'B', 'C', 'D'];

// 计量系数 nu[物种][反应]：R1 消耗 A、B 生成 C；R2 消耗 A、C 生成 D。
export const NU = {
  A: [-1, -1],
  B: [-1, 0],
  C: [1, -1],
  D: [0, 1],
};

// 由锚点摩尔数 anchor（mol）与反应程度 xi=[ξ1, ξ2]（mol）计算当前各物种摩尔数。
// 两个反应程度共同决定 A 的剩余量：n_A = a0 − ξ1 − ξ2（A 只有一份，被两个反应争用）。
export function amountsFromExtents(anchor, xi) {
  return {
    A: anchor.A - xi[0] - xi[1],
    B: anchor.B - xi[0],
    C: anchor.C + xi[0] - xi[1],
    D: anchor.D + xi[1],
  };
}

// 两条反应的守恒量（左零空间基）：
//   T1 = n_A + n_C + 2 n_D   （含 A 骨架守恒）
//   T2 = n_B + n_C + n_D     （含 B 骨架守恒）
// 拖动反应程度、求解平衡都不改变 T1、T2；只有补料/稀释中的补料会改变它们。
export function invariants(n) {
  return { T1: n.A + n.C + 2 * n.D, T2: n.B + n.C + n.D };
}

// 无量纲反应商：Q1 = [C]/([A][B])，Q2 = [D]/([A][C])，浓度 = n/V（相对 1 mol/L 标准态）。
export function reactionQuotients(n, V) {
  return { Q1: (n.C * V) / (n.A * n.B), Q2: (n.D * V) / (n.A * n.C) };
}

// 正浓度的对数残差 f_i = ln(Q_i / K_i)。任一浓度非正时抛错——
// 绝不把负数或零"截成零"来掩盖守恒错误，调用方必须保证处在可行域内部。
export function logResiduals(n, V, K1, K2) {
  for (const s of SPECIES) {
    if (!(n[s] > 0)) {
      throw new Error(`logResiduals 要求严格正浓度，物种 ${s} 的量为 ${n[s]}`);
    }
  }
  if (!(V > 0) || !(K1 > 0) || !(K2 > 0)) {
    throw new Error(`logResiduals 要求 V、K1、K2 均为正，得到 V=${V}, K1=${K1}, K2=${K2}`);
  }
  const { Q1, Q2 } = reactionQuotients(n, V);
  return [Math.log(Q1 / K1), Math.log(Q2 / K2)];
}

// 可行性检查：任一物种为负则不可行。tol 允许浮点毛刺（默认 0，即严格）。
export function feasibility(n, tol = 0) {
  const violations = SPECIES.filter((s) => n[s] < -tol);
  let minSpecies = null;
  let minValue = Infinity;
  for (const s of SPECIES) {
    if (n[s] < minValue) { minValue = n[s]; minSpecies = s; }
  }
  return { feasible: violations.length === 0, violations, minSpecies, minValue };
}

// 可行域的四条约束直线（ξ 平面）：
//   B=0: ξ1 = b0            A=0: ξ1 + ξ2 = a0
//   C=0: ξ2 − ξ1 = c0       D=0: ξ2 = −d0
// 可行域是它们的半平面交（凸多边形，任一物种为负的区域被排除在外）。
export function constraintLines(anchor) {
  return [
    { species: 'B', kind: 'x', value: anchor.B },          // ξ1 = b0
    { species: 'A', kind: 'diag-down', value: anchor.A },  // ξ1 + ξ2 = a0
    { species: 'C', kind: 'diag-up', value: anchor.C },    // ξ2 − ξ1 = c0
    { species: 'D', kind: 'y', value: -anchor.D },         // ξ2 = −d0
  ];
}

function satisfiesAll(x, y, anchor, eps) {
  return (
    x <= anchor.B + eps &&
    x + y <= anchor.A + eps &&
    y - x <= anchor.C + eps &&
    y >= -anchor.D - eps
  );
}

// 可行域多边形顶点（逆时针排序）。内部为空（退化情形）时 vertices 少于 3 个。
export function feasiblePolygon(anchor) {
  const lines = constraintLines(anchor);
  const scale = Math.max(1, anchor.A, anchor.B, anchor.C, anchor.D);
  const eps = 1e-12 * scale;
  const pts = [];
  // 直线求交：先把每条线写成 u·ξ1 + v·ξ2 = w。
  const coeffs = lines.map((L) => {
    switch (L.kind) {
      case 'x': return { u: 1, v: 0, w: L.value };
      case 'y': return { u: 0, v: 1, w: L.value };
      case 'diag-down': return { u: 1, v: 1, w: L.value };
      case 'diag-up': return { u: -1, v: 1, w: L.value };
      default: throw new Error('未知约束类型 ' + L.kind);
    }
  });
  for (let i = 0; i < coeffs.length; i++) {
    for (let j = i + 1; j < coeffs.length; j++) {
      const { u: u1, v: v1, w: w1 } = coeffs[i];
      const { u: u2, v: v2, w: w2 } = coeffs[j];
      const det = u1 * v2 - u2 * v1;
      if (Math.abs(det) < 1e-300) continue; // 平行
      const x = (w1 * v2 - w2 * v1) / det;
      const y = (u1 * w2 - u2 * w1) / det;
      if (satisfiesAll(x, y, anchor, eps)) pts.push([x, y]);
    }
  }
  // 去重
  const uniq = [];
  for (const p of pts) {
    if (!uniq.some((q) => Math.abs(q[0] - p[0]) <= eps && Math.abs(q[1] - p[1]) <= eps)) uniq.push(p);
  }
  // 逆时针排序
  const cx = uniq.reduce((s, p) => s + p[0], 0) / Math.max(1, uniq.length);
  const cy = uniq.reduce((s, p) => s + p[1], 0) / Math.max(1, uniq.length);
  uniq.sort((p, q) => Math.atan2(p[1] - cy, p[0] - cx) - Math.atan2(q[1] - cy, q[0] - cx));
  return { vertices: uniq, hasInterior: uniq.length >= 3 };
}

// 滑杆联动限制：两个反应程度共用同一份 A（以及共享 C/D 的守恒约束），
// 给定其中一个程度，另一个的合法区间由"所有物种非负"唯一确定。
export function sliderLimits(anchor) {
  const { A, B, C, D } = anchor;
  return {
    // ξ2 固定为 y 时，ξ1 ∈ [y − c0, min(b0, a0 − y)]
    xi1GivenXi2(y) { return [y - C, Math.min(B, A - y)]; },
    // ξ1 固定为 x 时，ξ2 ∈ [−d0, min(x + c0, a0 − x)]
    xi2GivenXi1(x) { return [-D, Math.min(x + C, A - x)]; },
    // 全局包围盒（用于滑杆 min/max 初值）
    xi1Range: [-(C + D), Math.min(B, A + D)],
    xi2Range: [-D, Math.min(B + C, (A + C) / 2)],
  };
}

// 把任意点夹取到可行域内（用于画布点击）：先夹 ξ2 到全局范围，再按 ξ2 夹 ξ1。
export function clampToFeasible(anchor, xi) {
  const lim = sliderLimits(anchor);
  let y = Math.min(Math.max(xi[1], lim.xi2Range[0]), lim.xi2Range[1]);
  const [lo, hi] = lim.xi1GivenXi2(y);
  let x = Math.min(Math.max(xi[0], lo), hi);
  // 数值毛刺兜底：若仍不可行则退回原点邻域
  const n = amountsFromExtents(anchor, [x, y]);
  if (!feasibility(n, 1e-12).feasible) return [0, 0];
  return [x, y];
}

// 距离边界的度量：最小物种量及其相对规模。
export function boundaryInfo(n) {
  const { T1, T2 } = invariants(n);
  const scale = Math.max(1, T1, T2);
  const { minSpecies, minValue } = feasibility(n);
  return { minSpecies, minValue, scale, ratio: minValue / scale };
}

// 零等值线（供联动图绘制与测试）。
// ln(Q1/K1)=0 ⟺ (c0+ξ1−ξ2)·V = K1·(a0−ξ1−ξ2)(b0−ξ1)，解出 ξ2 的有理式；
// 分母为零处是渐近线（返回 NaN，绘制时断笔）。
export function nullclineR1(anchor, V, K1, x) {
  const den = K1 * (anchor.B - x) - V;
  return (K1 * (anchor.A - x) * (anchor.B - x) - V * (anchor.C + x)) / den;
}

// ln(Q2/K2)=0 ⟺ K2(a0−ξ1−ξ2)(c0+ξ1−ξ2) = V(d0+ξ2)，关于 ξ2 的二次方程，返回 0 或 2 个实根。
export function nullclineR2(anchor, V, K2, x) {
  const alpha = anchor.A - x, beta = anchor.C + x, g = V / K2;
  const disc = (alpha + beta + g) ** 2 - 4 * (alpha * beta - g * anchor.D);
  if (disc < 0) return [];
  const s = Math.sqrt(disc);
  return [(alpha + beta + g + s) / 2, (alpha + beta + g - s) / 2];
}

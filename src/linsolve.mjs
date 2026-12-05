// 精确有理数线性代数：高斯-若尔当消元求仿射解族，
// 再把线性不等式约束交成区间 / 线段 / 凸多边形（全部用 Rat 精确判定）。
import { Rat, R } from './rat.mjs';

/**
 * 求解 M x = b（Rat 矩阵）。
 * 返回 RREF 信息：
 *  - consistent: 是否有解
 *  - x0: 特解（自由变量取 0），长度 n
 *  - basis: 零空间基向量数组，每个长度 n；通解 x = x0 + Σ t_k basis[k]
 *  - pivotCols / freeCols
 */
export function solveLinear(M, b) {
  const m = M.length;
  const n = M.length === 0 ? 0 : M[0].length;
  const a = M.map((row, i) => [...row, b[i]]);

  let row = 0;
  const pivotCols = [];
  for (let col = 0; col < n && row < m; col++) {
    let pivot = -1;
    for (let r = row; r < m; r++) {
      if (!a[r][col].isZero()) {
        pivot = r;
        break;
      }
    }
    if (pivot === -1) continue;
    [a[row], a[pivot]] = [a[pivot], a[row]];

    const pv = a[row][col];
    for (let j = col; j <= n; j++) a[row][j] = a[row][j].div(pv);

    for (let r = 0; r < m; r++) {
      if (r === row) continue;
      const factor = a[r][col];
      if (factor.isZero()) continue;
      for (let j = col; j <= n; j++) {
        a[r][j] = a[r][j].sub(factor.mul(a[row][j]));
      }
    }
    pivotCols.push(col);
    row++;
  }

  // 矛盾行：系数全 0，右端非 0。
  for (let r = 0; r < m; r++) {
    let coeffZero = true;
    for (let c = 0; c < n; c++) {
      if (!a[r][c].isZero()) {
        coeffZero = false;
        break;
      }
    }
    if (coeffZero && !a[r][n].isZero()) {
      return {
        consistent: false,
        contradictionRhs: a[r][n],
        contradictionRow: a[r],
        rref: a,
        rank: pivotCols.length,
        pivotCols,
        freeCols: [],
        x0: null,
        basis: [],
      };
    }
  }

  const freeCols = [];
  for (let c = 0; c < n; c++) {
    if (!pivotCols.includes(c)) freeCols.push(c);
  }

  const x0 = Array.from({ length: n }, () => R(0));
  pivotCols.forEach((c, idx) => {
    x0[c] = a[idx][n];
  });

  const basis = freeCols.map((fc) => {
    const v = Array.from({ length: n }, () => R(0));
    v[fc] = R(1);
    pivotCols.forEach((pc, idx) => {
      // RREF 中 pivot 行形如 x_pc + Σ a[idx][f] x_f = rhs
      v[pc] = a[idx][fc].neg();
    });
    return v;
  });

  return { consistent: true, x0, basis, pivotCols, freeCols, rref: a, rank: pivotCols.length };
}

/** 把参数 t 映射回原变量空间：x = x0 + Σ t_k v_k。 */
export function mapParamsToX(x0, basis, t) {
  const x = x0.slice();
  for (let k = 0; k < basis.length; k++) {
    for (let i = 0; i < x.length; i++) {
      x[i] = x[i].add(basis[k][i].mul(t[k]));
    }
  }
  return x;
}

function ratVecKey(v) {
  return v.map((r) => r.toString()).join('|');
}

function dedupeRatPoints(points) {
  const seen = new Set();
  const out = [];
  for (const p of points) {
    const key = ratVecKey(p);
    if (!seen.has(key)) {
      seen.add(key);
      out.push(p);
    }
  }
  return out;
}

/** 精确二维凸包（单调链），返回按边界顺序排列的点；共线中间点被去掉。 */
export function convexHull2D(points) {
  const pts = dedupeRatPoints(points).slice().sort((p, q) => p[0].cmp(q[0]) || p[1].cmp(q[1]));
  if (pts.length <= 1) return pts;
  const cross = (o, a, b) =>
    a[0].sub(o[0]).mul(b[1].sub(o[1])).sub(a[1].sub(o[1])).mul(b[0].sub(o[0]));
  const lower = [];
  for (const p of pts) {
    while (lower.length >= 2 && cross(lower[lower.length - 2], lower[lower.length - 1], p).sign() <= 0) {
      lower.pop();
    }
    lower.push(p);
  }
  const upper = [];
  for (let i = pts.length - 1; i >= 0; i--) {
    const p = pts[i];
    while (upper.length >= 2 && cross(upper[upper.length - 2], upper[upper.length - 1], p).sign() <= 0) {
      upper.pop();
    }
    upper.push(p);
  }
  lower.pop();
  upper.pop();
  return lower.concat(upper);
}

/**
 * 求仿射参数空间中满足不等式组的可行域。
 * @param {number} d 自由参数个数
 * @param {Array<{f0:Rat, f:Rat[], label?:string, id?:string}>} inequalities
 *        每条表示 f0 + Σ f_k t_k >= 0
 * @returns {{type:'empty'|'point'|'segment'|'polygon',
 *            tPoints?:Rat[][], tEndpoints?:Rat[][], hull?:Rat[][],
 *            lo?:Rat, hi?:Rat, loConstraint?:number, hiConstraint?:number,
 *            violated?:Array, critical?:number[]}}
 */
export function feasibleRegion(d, inequalities) {
  const ics = inequalities;

  if (d === 0) {
    const violated = [];
    ics.forEach((ic, idx) => {
      if (ic.f0.sign() < 0) violated.push({ index: idx, value: ic.f0 });
    });
    if (violated.length) return { type: 'empty', violated };
    return { type: 'point', tPoints: [[]] };
  }

  if (d === 1) {
    let lo = null; // { value: Rat, index }
    let hi = null;
    let impossible = null;
    ics.forEach((ic, idx) => {
      const f = ic.f[0];
      if (f.isZero()) {
        // 与 t 无关的常数约束：f0 >= 0 必须恒成立。
        if (ic.f0.sign() < 0) impossible = { index: idx };
        return;
      }
      const root = ic.f0.neg().div(f); // f0 + f t = 0 的根
      if (f.sign() > 0) {
        // f0 + f t >= 0  ⇒  t >= root
        if (lo === null || root.gt(lo.value)) lo = { value: root, index: idx };
      } else {
        // f < 0  ⇒  t <= root
        if (hi === null || root.lt(hi.value)) hi = { value: root, index: idx };
      }
    });
    if (impossible) return { type: 'empty', violated: [{ index: impossible.index, value: null }] };
    if (lo && hi && lo.value.cmp(hi.value) > 0) {
      return { type: 'empty', intervalConflict: { lo, hi } };
    }
    if (lo && hi && lo.value.eq(hi.value)) {
      return { type: 'point', tPoints: [[lo.value]], atConstraint: [lo.index, hi.index] };
    }
    // 本项目因子都含归一化方程与全部概率非负约束：非零自由方向必同时有
    // 正、负分量，上下界必然同时存在。保留无界兜底供通用调用。
    const loVal = lo ? lo.value : null;
    const hiVal = hi ? hi.value : null;
    if (!loVal || !hiVal) {
      return {
        type: 'segment',
        tEndpoints: [[loVal ?? R(0)], [hiVal ?? R(1)]],
        lo: loVal,
        hi: hiVal,
        loConstraint: lo?.index ?? null,
        hiConstraint: hi?.index ?? null,
        unbounded: true,
      };
    }
    return {
      type: 'segment',
      tEndpoints: [[loVal], [hiVal]],
      lo: loVal,
      hi: hiVal,
      loConstraint: lo.index,
      hiConstraint: hi.index,
    };
  }

  // d === 2：枚举所有边界直线两两交点，保留满足全部不等式者，再求凸包。
  const lines = ics.map((ic) => ({ a: ic.f[0], b: ic.f[1], c: ic.f0, index: ic.index }));
  const candidates = [];
  for (let x = 0; x < lines.length; x++) {
    for (let y = x + 1; y < lines.length; y++) {
      const L1 = lines[x];
      const L2 = lines[y];
      const det = L1.a.mul(L2.b).sub(L1.b.mul(L2.a));
      if (det.isZero()) continue;
      // a1 tx + b1 ty = -c1 ; a2 tx + b2 ty = -c2
      const tx = L1.b.mul(L2.c).sub(L1.c.mul(L2.b)).div(det);
      const ty = L1.c.mul(L2.a).sub(L1.a.mul(L2.c)).div(det);
      const t = [tx, ty];
      const ok = ics.every((ic) =>
        ic.f0.add(ic.f[0].mul(tx)).add(ic.f[1].mul(ty)).ge(R(0)),
      );
      if (ok) candidates.push(t);
    }
  }
  const pts = dedupeRatPoints(candidates);
  if (pts.length === 0) {
    return { type: 'empty', violated: [] };
  }
  const hull = convexHull2D(pts);
  if (hull.length === 1) return { type: 'point', tPoints: hull };
  if (hull.length === 2) return { type: 'segment', tEndpoints: hull, hull };
  return { type: 'polygon', hull, tPoints: hull };
}

/**
 * 对空可行域做小规模“冲突约束”诊断：贪心删除能使区域恢复可行的约束，
 * 返回一个不可行约束子集的下标（教学上即“失效约束”）。
 */
export function diagnoseInfeasible(d, inequalities) {
  if (d === 0) {
    return inequalities
      .map((ic, index) => ({ index, bad: ic.f0.sign() < 0 }))
      .filter((x) => x.bad)
      .map((x) => x.index);
  }
  const remain = inequalities.map((_, i) => i);
  const isFeasible = (indices) =>
    feasibleRegion(d, indices.map((i) => inequalities[i])).type !== 'empty';

  // 若全部约束本身可行（不应在 empty 时发生），直接返回空。
  if (isFeasible(remain)) return [];
  const kept = remain.slice();
  for (let k = 0; k < kept.length; k++) {
    const trial = kept.filter((_, pos) => pos !== k);
    if (trial.length === 0) continue;
    if (isFeasible(trial)) {
      kept.splice(k, 1);
      k--;
    }
  }
  return kept;
}

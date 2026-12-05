// 平衡求解器：在正浓度域内用对数残差 f_i = ln(Q_i / K_i) 做牛顿迭代，
// 线搜索保证所有物种严格为正；接近零时明确区分"边界平衡"与"未收敛"，
// 绝不把负浓度截成零来掩盖守恒错误。

import {
  SPECIES,
  amountsFromExtents,
  invariants,
  logResiduals,
  feasiblePolygon,
  boundaryInfo,
} from './chemistry.js';

export const DEFAULT_OPTS = {
  resTol: 1e-11,        // 收敛判据：max|f_i| ≤ resTol
  noiseTol: 1e-9,       // 噪声底：残差低于此值但因浮点抵消无法继续下降时，仍判收敛并如实标注
  maxIter: 100,         // 牛顿迭代上限
  stepTol: 1e-14,       // 步长过小视为停滞
  boundaryRatio: 1e-9,  // 收敛后最小物种量占比低于此值 → 标注"接近边界"
  classifyRatio: 1e-6,  // 未收敛时最小物种量占比低于此值 → 判为"边界"而非"未收敛"
};

// 残差对 ξ 的雅可比（对称）：
//   f1 = ln(nC·V) − ln(nA) − ln(nB) − ln K1
//   f2 = ln(nD·V) − ln(nA) − ln(nC) − ln K2
function jacobian(n) {
  const a = 1 / n.A, b = 1 / n.B, c = 1 / n.C, d = 1 / n.D;
  return [
    [a + b + c, a - c],
    [a - c, a + c + d],
  ];
}

function solve2x2(J, f) {
  const det = J[0][0] * J[1][1] - J[0][1] * J[1][0];
  if (!Number.isFinite(det) || Math.abs(det) < 1e-300) return null;
  return [
    (-f[0] * J[1][1] + f[1] * J[0][1]) / det,
    (-J[0][0] * f[1] + J[1][0] * f[0]) / det,
  ];
}

const normInf = (v) => Math.max(Math.abs(v[0]), Math.abs(v[1]));

// 可行域顶点的质心：保证是严格内点（多边形有内部时），用作牛顿法的安全起点。
function interiorStart(anchor) {
  const { vertices, hasInterior } = feasiblePolygon(anchor);
  if (!hasInterior) return null;
  const cx = vertices.reduce((s, p) => s + p[0], 0) / vertices.length;
  const cy = vertices.reduce((s, p) => s + p[1], 0) / vertices.length;
  return [cx, cy];
}

/**
 * 求解平衡。
 * @param anchor 锚点摩尔数 {A,B,C,D}（均 ≥ 0）
 * @param V 容积（L，> 0）
 * @param K1,K2 无量纲平衡常数（> 0）
 * @param opts { startXi?, ...DEFAULT_OPTS }
 * @returns {status, xi, n, residuals, iterations, steps, message, nearBoundary}
 *   status: 'converged' | 'boundary' | 'failed' | 'degenerate'
 */
export function solveEquilibrium(anchor, V, K1, K2, opts = {}) {
  const o = { ...DEFAULT_OPTS, ...opts };
  for (const s of SPECIES) {
    if (!(anchor[s] >= 0)) {
      throw new Error(`锚点出现负的物质的量（${s}=${anchor[s]}）：这是守恒错误，拒绝求解而不是截断为零`);
    }
  }
  if (!(V > 0) || !(K1 > 0) || !(K2 > 0)) {
    throw new Error(`求解要求 V、K1、K2 均为正，得到 V=${V}, K1=${K1}, K2=${K2}`);
  }

  const totals = invariants(anchor);
  const steps = [];
  const base = { totals, iterations: 0, steps, atNoiseFloor: false };

  // 退化情形：守恒量之一为零 ⇔ 可行域没有内部，任何反应都无法发生，ξ 被钉在 (0,0)。
  if (!(totals.T1 > 0) || !(totals.T2 > 0)) {
    const which = !(totals.T1 > 0) ? 'T1 = n_A + n_C + 2n_D = 0（体系中没有含 A 骨架的物种）'
                                   : 'T2 = n_B + n_C + n_D = 0（体系中没有含 B 骨架的物种）';
    return {
      ...base,
      status: 'degenerate',
      xi: [0, 0],
      n: { ...anchor },
      residuals: null,
      nearBoundary: null,
      message: `退化体系：${which}，可行域退化为一点，反应程度恒为 0，反应商无定义。`,
    };
  }

  // 起点：优先用调用方给的严格内点，否则用可行域质心。
  let xi = null;
  if (opts.startXi) {
    const n0 = amountsFromExtents(anchor, opts.startXi);
    if (SPECIES.every((s) => n0[s] > 0)) xi = [...opts.startXi];
  }
  let startNote = '给定内点起点';
  if (!xi) {
    xi = interiorStart(anchor);
    startNote = '可行域质心起点';
  }
  if (!xi) {
    return {
      ...base,
      status: 'degenerate',
      xi: [0, 0],
      n: { ...anchor },
      residuals: null,
      nearBoundary: null,
      message: '退化体系：可行域没有内部，无法求解。',
    };
  }

  let n = amountsFromExtents(anchor, xi);
  let f = logResiduals(n, V, K1, K2);
  let normF = normInf(f);
  steps.push({ k: 0, xi: [...xi], n: { ...n }, f: [...f], normF, lambda: null, note: `起点（${startNote}）` });

  let converged = normF <= o.resTol;
  let stalled = false;
  let k = 0;
  while (!converged && k < o.maxIter) {
    const d = solve2x2(jacobian(n), f);
    if (!d) { stalled = true; steps.push({ k: k + 1, xi: [...xi], n: { ...n }, f: [...f], normF, lambda: 0, note: '雅可比奇异，无法继续' }); break; }
    // 线搜索：保持所有物种严格为正，并要求残差无穷范数下降。
    let lambda = 1;
    let accepted = null;
    for (let halvings = 0; halvings < 60; halvings++) {
      const cand = [xi[0] + lambda * d[0], xi[1] + lambda * d[1]];
      const nc = amountsFromExtents(anchor, cand);
      if (SPECIES.every((s) => nc[s] > 0)) {
        const fc = logResiduals(nc, V, K1, K2);
        if (normInf(fc) < normF) { accepted = { cand, nc, fc }; break; }
      }
      lambda /= 2;
    }
    if (!accepted) {
      stalled = true;
      steps.push({ k: k + 1, xi: [...xi], n: { ...n }, f: [...f], normF, lambda: 0, note: '线搜索失败：找不到既保持正浓度又降低残差的步长' });
      break;
    }
    xi = accepted.cand;
    n = accepted.nc;
    f = accepted.fc;
    const newNorm = normInf(f);
    k += 1;
    steps.push({
      k, xi: [...xi], n: { ...n }, f: [...f], normF: newNorm, lambda,
      note: lambda < 1 ? `牛顿步长回退到 λ=${lambda.toPrecision(3)} 以留在可行域内` : '完整牛顿步',
    });
    normF = newNorm;
    converged = normF <= o.resTol;
    if (Math.abs(lambda * d[0]) + Math.abs(lambda * d[1]) < o.stepTol && !converged) {
      stalled = true;
      break;
    }
  }

  const info = boundaryInfo(n);
  const residuals = [...f];
  const common = { xi, n, residuals, iterations: k, steps, totals };

  // 收敛：干净地达到容差；或因 n = 锚点 − ξ 的灾难性抵消达到浮点噪声底（仍远优于课堂所需精度）。
  const atNoiseFloor = !converged && normF <= o.noiseTol;
  if (converged || atNoiseFloor) {
    const nearBoundary = info.ratio < o.boundaryRatio ? info.minSpecies : null;
    const noiseNote = atNoiseFloor
      ? `残差 max|ln(Q/K)| = ${normF.toExponential(2)} 高于容差 ${o.resTol} 但已抵浮点噪声底（接近边界时"锚点 − 反应程度"的减法抵消所致），迭代无法继续下降，按收敛处理并如实标注。`
      : `已收敛（max|ln(Q/K)| ≤ ${o.resTol}）。`;
    const boundaryNote = nearBoundary
      ? `注意：物种 ${nearBoundary} 的量仅为守恒总量的 ${info.ratio.toExponential(2)}，平衡接近可行域边界，但所有浓度仍严格为正。`
      : '所有物种为正，守恒量保持不变。';
    return {
      ...common,
      status: 'converged',
      atNoiseFloor,
      nearBoundary,
      message: noiseNote + boundaryNote,
    };
  }

  // 未收敛：明确区分"平衡落在边界上"与"真的没收敛"，两者都如实报告残差，不截断。
  if (info.ratio < o.classifyRatio) {
    return {
      ...common,
      status: 'boundary',
      atNoiseFloor: false,
      nearBoundary: info.minSpecies,
      message: `平衡位于可行域边界：物种 ${info.minSpecies} 的量降至守恒总量的 ${info.ratio.toExponential(2)} 以下，` +
        `残差 max|ln(Q/K)| = ${normF.toExponential(2)} 仍大于容差 ${o.resTol}。` +
        '给出的组成保持所有物种严格为正、守恒量精确，未做任何截断；请把该物种视为"近乎耗尽"。',
    };
  }
  return {
    ...common,
    status: 'failed',
    atNoiseFloor: false,
    nearBoundary: null,
    message: `未收敛：${k} 次迭代后残差 max|ln(Q/K)| = ${normF.toExponential(2)} 仍大于容差 ${o.resTol}` +
      (stalled ? '，且迭代停滞（线搜索或雅可比失败）' : '') +
      '。当前组成未被接受为平衡，请调整参数或增大迭代上限。',
  };
}

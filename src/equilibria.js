/**
 * Equilibrium discovery for the two built-in systems.
 *
 * The general solve/refine path uses Newton with a least-squares fallback.
 * For the fixed systems the closed-form equilibria are also known and are
 * used to seed branches; Newton only refines them.
 */

import { solveLinear, solveLeastSquares, maxAbs } from './linalg.js';
import { classifyEigenvalues } from './stability.js';

export function residual(system, state, mu) {
  const [fx, fy] = system.f(x, y, mu);
  return [fx, fy];
}

export function newtonState(system, state, mu, options = {}) {
  const tolerance = options.tolerance ?? 1e-11;
  const maxIterations = options.maxIterations ?? 40;
  const damping = options.damping ?? 1e-12;
  let x = state.x;
  let y = state.y;

  for (let iteration = 0; iteration < maxIterations; iteration += 1) {
    const [fx, fy] = system.f(x, y, mu);
    const fNorm = Math.max(Math.abs(fx), Math.abs(fy));
    if (!Number.isFinite(fNorm)) {
      return { converged: false, reason: '数值溢出', iterations: iteration };
    }
    if (fNorm <= tolerance) {
      return {
        converged: true,
        x,
        y,
        mu,
        residual: fNorm,
        iterations: iteration,
        jacobian: system.jacobian(x, y, mu),
      };
    }
    const J = system.jacobian(x, y, mu);
    const delta = solveLinear(J, [-fx, -fy], { tolerance: 1e-14 })
      ?? solveLeastSquares(J, [-fx, -fy], { damping });
    if (!delta || !delta.every(Number.isFinite)) {
      return { converged: false, reason: 'Jacobian 奇异且最小二乘失败', iterations: iteration };
    }
    x += delta[0];
    y += delta[1];
  }

  const [fx, fy] = system.f(x, y, mu);
  return {
    converged: false,
    x,
    y,
    mu,
    residual: Math.max(Math.abs(fx), Math.abs(fy)),
    reason: '达到最大迭代次数',
  };
}

export function refineEquilibrium(system, state, mu, options = {}) {
  const result = newtonState(system, state, mu, options);
  if (!result.converged) {
    return {
      ...result,
      ok: false,
      reason: result.reason ?? '牛顿迭代未收敛',
    };
  }
  const eigenvalues = eigenvaluesOf(system, result.x, result.y, mu);
  if (!eigenvalues) {
    return { ...result, ok: false, reason: '特征值计算失败' };
  }
  return { ...result, ok: true, eigenvalues };
}

function eigenvaluesOf(system, x, y, mu) {
  const J = system.jacobian(x, y, mu);
  const [[a, b], [c, d]] = J;
  const trace = a + d;
  const det = a * d - b * c;
  if (![a, b, c, d].every(Number.isFinite)) return null;
  const discriminant = trace * trace - 4 * det;
  if (discriminant >= 0) {
    const root = Math.sqrt(discriminant);
    return [
      { re: (trace + root) / 2, im: 0 },
      { re: (trace - root) / 2, im: 0 },
    ];
  }
  const root = Math.sqrt(-discriminant);
  return [
    { re: trace / 2, im: root / 2 },
    { re: trace / 2, im: -root / 2 },
  ];
}

/**
 * Closed-form equilibria for the built-ins, refined by Newton.
 * Returns [{ x, y, mu, label, residual, eigenvalues, converged }].
 */
export function findEquilibria(system, mu) {
  const seeds = system.equilibria(mu);
  return seeds.map((seed) => {
    const refined = refineEquilibrium(system, seed, mu);
    const eigenvalues = refined.eigenvalues
      ?? eigenvaluesOf(system, refined.x ?? seed.x, refined.y ?? seed.y, mu);
    const stability = refined.ok || eigenvalues
      ? classifyEigenvalues(eigenvalues, { criticalTolerance: 1e-7 })
      : null;
    return {
      ...seed,
      ...refined,
      stability,
      residual: refined.residual ?? maxAbs(residual(system, refined, mu)),
    };
  });
}

/**
 * Coordinate along the branch for branch tables and slider readouts.
 */
export function branchCoordinateValue(system, equilibrium) {
  if (system.branchCoordinate === 'x') return equilibrium.x;
  if (system.branchCoordinate === 'y') return equilibrium.y;
  return equilibrium.x;
}

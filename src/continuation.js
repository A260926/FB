/**
 * Pseudo-arclength continuation of an equilibrium branch.
 *
 * The system F(u) = (x′, y′) depends on u = (x, y, μ).  A branch is a curve
 * of solutions F(u) = 0.  Instead of using μ as a parameter (which fails at a
 * fold, where dμ/ds = 0 and the Jacobian with respect to the state becomes
 * singular), the corrector is augmented with
 *
 *     tᵀ (u − u_prev) − ds = 0,
 *
 * where t is the unit tangent to the branch.  This remains well posed through
 * folds and allows the branch to turn back in μ.
 */

import { solveLinear, maxAbs, norm, eigen2x2 } from './linalg.js';
import { refineEquilibrium } from './equilibria.js';
import { classifyEigenvalues } from './stability.js';

const DEFAULTS = Object.freeze({
  direction: -1,          // +1: continue toward larger μ, -1: toward smaller μ
  ds: 0.05,
  minDs: 1e-4,
  maxDs: 0.25,
  stepGrowth: 1.25,
  maxPoints: 200,
  residualTolerance: 1e-10,
  correctionTolerance: 1e-9,
  maxIterations: 14,
  maxAttempts: 10,
  shrinkFactor: 0.5,
  criticalTolerance: 1e-7,
});

function cross(a, b) {
  return [
    a[1] * b[2] - a[2] * b[1],
    a[2] * b[0] - a[0] * b[2],
    a[0] * b[1] - a[1] * b[0],
  ];
}

function detJxy(system, x, y, mu) {
  const [[a, b], [c, d]] = system.jacobian(x, y, mu);
  return a * d - b * c;
}

function stateResidual(system, point) {
  const [fx, fy] = system.f(point.x, point.y, point.mu);
  return { x: fx, y: fy, max: Math.max(Math.abs(fx), Math.abs(fy)) };
}

/** Unit tangent to F=0 obtained from the nullspace of the 2×3 Jacobian. */
export function branchTangent(system, point) {
  const J = system.jacobianU(point.x, point.y, point.mu);
  const normal = cross(J[0], J[1]);
  const length = norm(normal);
  const scale = Math.max(1, norm(J[0]), norm(J[1]));
  if (!Number.isFinite(length) || length <= 1e-12 * scale) {
    return { ok: false, reason: '切向量退化：Jacobian 秩不足，无法确定分支方向' };
  }
  return { ok: true, tangent: normal.map((value) => value / length), length };
}

function orientTangent(tangent, previous, direction) {
  if (previous) {
    const dot = tangent[0] * previous[0] + tangent[1] * previous[1] + tangent[2] * previous[2];
    if (dot < 0) return tangent.map((value) => -value);
    if (dot > 0) return tangent;
    // Exactly perpendicular (tangent component reversal at a fold): keep the
    // sign that follows the state-coordinate direction of travel.
    return tangent;
  }
  // Starting tangent: orient by the requested μ direction when available.
  // Starting exactly on a fold, dμ/ds = 0, so pick the state direction: the
  // two fold arms are reached by requesting either direction.
  const muComponent = tangent[2];
  if (Math.abs(muComponent) > 1e-12) {
    const sign = muComponent >= 0 ? 1 : -1;
    const wanted = direction >= 0 ? 1 : -1;
    return sign === wanted ? tangent : tangent.map((value) => -value);
  }
  const sign = direction >= 0 ? 1 : -1;
  return tangent.map((value) => (value[0] >= 0 ? sign : -sign) * value);
}

function corrector(system, previousPoint, tangent, predicted, ds, options) {
  const u = [predicted.x, predicted.y, predicted.mu];
  let lastResidual = Infinity;
  let lastConstraint = Infinity;
  let iterations = 0;

  for (iterations = 1; iterations <= options.maxIterations; iterations += 1) {
    const [fx, fy] = system.f(u[0], u[1], u[2]);
    const constraint =
      tangent[0] * (u[0] - previousPoint.x) +
      tangent[1] * (u[1] - previousPoint.y) +
      tangent[2] * (u[2] - previousPoint.mu) -
      ds;
    const residual = Math.max(Math.abs(fx), Math.abs(fy));
    lastResidual = residual;
    lastConstraint = Math.abs(constraint);
    if (!Number.isFinite(residual) || !Number.isFinite(constraint)) {
      return { ok: false, reason: '误差非有限', residual, constraint, iterations };
    }

    const J = system.jacobianU(u[0], u[1], u[2]);
    const augmented = [
      [J[0][0], J[0][1], J[0][2]],
      [J[1][0], J[1][1], J[1][2]],
      [tangent[0], tangent[1], tangent[2]],
    ];
    const rhs = [-fx, -fy, -constraint];
    const delta = solveLinear(augmented, rhs, { tolerance: 1e-15 });
    if (!delta || !delta.every(Number.isFinite)) {
      return {
        ok: false,
        reason: '伪弧长修正方程奇异',
        residual,
        constraint: Math.abs(constraint),
        iterations,
      };
    }

    u[0] += delta[0];
    u[1] += delta[1];
    u[2] += delta[2];
    const correction = norm(delta);

    const [nfx, nfy] = system.f(u[0], u[1], u[2]);
    const nextResidual = Math.max(Math.abs(nfx), Math.abs(nfy));
    const nextConstraint = Math.abs(
      tangent[0] * (u[0] - previousPoint.x) +
      tangent[1] * (u[1] - previousPoint.y) +
      tangent[2] * (u[2] - previousPoint.mu) -
      ds,
    );
    lastResidual = nextResidual;
    lastConstraint = nextConstraint;

    if (
      nextResidual <= options.residualTolerance &&
      nextConstraint <= 1e-11 &&
      correction <= options.correctionTolerance
    ) {
      return {
        ok: true,
        point: { x: u[0], y: u[1], mu: u[2] },
        residual: nextResidual,
        constraint: nextConstraint,
        correction,
        iterations,
      };
    }
    if (correction <= 1e-14 && nextResidual * 1e3 <= options.residualTolerance) {
      // Round-off floor: accept when the state is stationary to machine level.
      return {
        ok: true,
        point: { x: u[0], y: u[1], mu: u[2] },
        residual: nextResidual,
        constraint: nextConstraint,
        correction,
        iterations,
      };
    }
  }

  return {
    ok: false,
    reason: '修正迭代达到上限仍未满足残差容差',
    residual: lastResidual,
    constraint: lastConstraint,
    iterations: options.maxIterations,
  };
}

/**
 * Refine a detected fold by solving F(u)=0 together with det(J_xy)=0.
 * A fold of the equilibrium branch is exactly where the state Jacobian has a
 * zero eigenvalue, so the branch tangent has no μ component.
 */
export function refineFold(system, guess, options = {}) {
  const tolerance = options.tolerance ?? 1e-10;
  const maxIterations = options.maxIterations ?? 30;
  let u = [guess.x, guess.y, guess.mu];

  for (let iteration = 1; iteration <= maxIterations; iteration += 1) {
    const [fx, fy] = system.f(u[0], u[1], u[2]);
    const det = detJxy(system, u[0], u[1], u[2]);
    const residual = Math.max(Math.abs(fx), Math.abs(fy), Math.abs(det));
    if (!Number.isFinite(residual)) {
      return { ok: false, reason: '折叠点细化出现非有限值' };
    }
    if (residual <= tolerance) {
      const eigenvalues = eigen2x2(system.jacobian(u[0], u[1], u[2]));
      return {
        ok: true,
        point: { x: u[0], y: u[1], mu: u[2] },
        residual,
        detJxy: det,
        eigenvalues,
        iterations: iteration,
      };
    }

    const h = 1e-6 * Math.max(1, Math.abs(u[0]), Math.abs(u[1]), Math.abs(u[2]));
    const G = [fx, fy, det];
    const J = [[], [], []];
    const columns = [];
    for (let col = 0; col < 3; col += 1) {
      const plus = [...u];
      const minus = [...u];
      plus[col] += h;
      minus[col] -= h;
      const [fpx, fpy] = system.f(plus[0], plus[1], plus[2]);
      const [fmx, fmy] = system.f(minus[0], minus[1], minus[2]);
      const dplus = detJxy(system, plus[0], plus[1], plus[2]);
      const dminus = detJxy(system, minus[0], minus[1], minus[2]);
      columns.push([
        (fpx - fmx) / (2 * h),
        (fpy - fmy) / (2 * h),
        (dplus - dminus) / (2 * h),
      ]);
    }
    for (let row = 0; row < 3; row += 1) {
      for (let col = 0; col < 3; col += 1) J[row][col] = columns[col][row];
    }
    const delta = solveLinear(J, [-G[0], -G[1], -G[2]], { tolerance: 1e-14 });
    if (!delta || !delta.every(Number.isFinite)) {
      return { ok: false, reason: '折叠点细化方程奇异', approximate: { x: u[0], y: u[1], mu: u[2] } };
    }
    const correction = norm(delta);
    if (correction > 1) {
      const factor = 1 / correction;
      for (let i = 0; i < 3; i += 1) u[i] += factor * delta[i];
    } else {
      for (let i = 0; i < 3; i += 1) u[i] += delta[i];
    }
  }
  return {
    ok: false,
    reason: '折叠点细化未收敛',
    approximate: { x: u[0], y: u[1], mu: u[2] },
  };
}

function isComplexPair(eigenvalues) {
  return eigenvalues.length === 2 && eigenvalues.every((value) => Math.abs(value.im) > 1e-9);
}

export class ContinuationRun {
  constructor(system, start, options = {}) {
    this.system = system;
    this.options = { ...DEFAULTS, ...options };
    const refined = refineEquilibrium(system, start, start.mu, {
      tolerance: options.residualTolerance ?? DEFAULTS.residualTolerance,
    });
    if (!refined.ok) {
      throw new Error(`起点不是已收敛的平衡点：${refined.reason}`);
    }
    const point = {
      x: refined.x,
      y: refined.y,
      mu: refined.mu,
      arclength: 0,
      residual: refined.residual,
      iterations: refined.iterations,
      stability: classifyEigenvalues(refined.eigenvalues, {
        criticalTolerance: this.options.criticalTolerance,
      }),
      eigenvalues: refined.eigenvalues,
    };
    const tangentResult = branchTangent(system, point, {
      directionPositive: this.options.direction >= 0,
    });
    if (!tangentResult.ok) throw new Error(tangentResult.reason);
    const tangent = orientTangent(tangentResult.tangent, null, this.options.direction);
    this.entries = [{ point, tangent, dsUsed: 0, residual: point.residual }];
    this.ds = this.options.ds;
    this.folds = [];
    this.hopfPoints = [];
    this.lastFailure = null;
    this.lastStepInfo = null;
  }

  get current() {
    return this.entries[this.entries.length - 1];
  }

  get points() {
    return this.entries.map((entry) => entry.point);
  }

  get length() {
    return this.entries.length;
  }

  /** Attempt one pseudo-arclength step with adaptive step-size retries. */
  step() {
    if (this.entries.length >= this.options.maxPoints) {
      this.lastFailure = {
        reason: `已达到最大点数 ${this.options.maxPoints}`,
        lastConvergedIndex: this.entries.length - 1,
        lastConvergedPoint: this.current.point,
      };
      return {
        ok: false,
        failure: this.lastFailure,
        lastConvergedPoint: this.current.point,
      };
    }

    const previous = this.current;
    const attempted = [];
    let ds = this.ds;
    let lastError = null;

    for (let attempt = 0; attempt < this.options.maxAttempts; attempt += 1) {
      if (ds < this.options.minDs) break;
      const tangent = previous.tangent;
      const predicted = {
        x: previous.point.x + ds * tangent[0],
        y: previous.point.y + ds * tangent[1],
        mu: previous.point.mu + ds * tangent[2],
      };
      const corrected = corrector(
        this.system,
        previous.point,
        tangent,
        predicted,
        ds,
        this.options,
      );

      if (corrected.ok) {
        const point = {
          ...corrected.point,
          arclength: previous.point.arclength + ds,
          residual: corrected.residual,
          iterations: corrected.iterations,
        };
        const tangentResult = branchTangent(this.system, point, {
          directionPositive: this.options.direction >= 0,
        });
        if (!tangentResult.ok) {
          lastError = {
            reason: tangentResult.reason,
            residual: corrected.residual,
            ds,
          };
          attempted.push({ ds, reason: tangentResult.reason });
          ds *= this.options.shrinkFactor;
          continue;
        }

        const eigenvalues = eigen2x2(this.system.jacobian(point.x, point.y, point.mu));
        point.eigenvalues = eigenvalues;
        point.stability = classifyEigenvalues(eigenvalues, {
          criticalTolerance: this.options.criticalTolerance,
        });

        const oriented = orientTangent(tangentResult.tangent, tangent, this.options.direction);
        const fold = this.detectFold(previous, point, oriented);
        const hopf = this.detectHopf(previous, point);
        this.entries.push({ point, tangent: oriented, dsUsed: ds, residual: corrected.residual });

        if (fold) this.folds.push(fold);
        if (hopf) this.hopfPoints.push(hopf);

        const acceptedOnFirstTry = attempted.length === 0;
        if (acceptedOnFirstTry) {
          this.ds = Math.min(this.options.maxDs, ds * this.options.stepGrowth);
        } else {
          this.ds = ds;
        }
        this.lastFailure = null;
        this.lastStepInfo = {
          ok: true,
          ds,
          attempted,
          residual: corrected.residual,
          constraint: corrected.constraint,
          iterations: corrected.iterations,
          fold,
          hopf,
          point,
        };
        return {
          ok: true,
          point,
          ds,
          attempted,
          residual: corrected.residual,
          constraint: corrected.constraint,
          iterations: corrected.iterations,
          fold,
          lastConvergedPoint: point,
        };
      }

      attempted.push({ ds, reason: corrected.reason, residual: corrected.residual });
      lastError = { ...corrected, ds };
      ds *= this.options.shrinkFactor;
    }

    this.lastFailure = {
      reason: lastError?.reason ?? '步长已缩减到下限仍无法收敛',
      residual: lastError?.residual ?? Infinity,
      constraint: lastError?.constraint ?? Infinity,
      iterations: lastError?.iterations ?? 0,
      attempted,
      lastConvergedIndex: this.entries.length - 1,
      lastConvergedPoint: previous.point,
      minDs: this.options.minDs,
      maxAttempts: this.options.maxAttempts,
    };
    this.ds = this.options.minDs;
    this.lastStepInfo = { ok: false, failure: this.lastFailure };
    return {
      ok: false,
      failure: this.lastFailure,
      lastConvergedPoint: previous.point,
      attempted,
    };
  }

  /**
   * A Hopf point on an equilibrium branch is where the stability index (the
   * number of eigenvalues with positive real part) changes while the
   * eigenvalues are a complex pair with Re λ crossing zero.  Plain folds also
   * change the index, so require a genuine crossing of the real part of a
   * complex pair rather than a simple real eigenvalue sign change.
   */
  detectHopf(previousEntry, newPoint) {
    const before = previousEntry.point.eigenvalues;
    const after = newPoint.eigenvalues;
    if (!before || !after) return null;
    if (!isComplexPair(before) || !isComplexPair(after)) return null;
    const beforeRe = before[0].re;
    const afterRe = after[0].re;
    if (beforeRe * afterRe >= 0) return null;
    if (this.folds.some((fold) => Math.abs(fold.mu - newPoint.mu) < 1e-8)) return null;
    const denom = beforeRe - afterRe;
    const fraction = Math.abs(denom) > 0 ? beforeRe / denom : 0.5;
    const mu = previousEntry.point.mu + fraction * (newPoint.mu - previousEntry.point.mu);
    const x = previousEntry.point.x + fraction * (newPoint.x - previousEntry.point.x);
    const y = previousEntry.point.y + fraction * (newPoint.y - previousEntry.point.y);
    const eigenvalues = eigen2x2(this.system.jacobian(x, y, mu));
    return {
      type: 'hopf',
      x,
      y,
      mu,
      arclength:
        previousEntry.point.arclength +
        fraction * (newPoint.arclength - previousEntry.point.arclength),
      eigenvalues,
      stability: classifyEigenvalues(eigenvalues, {
        criticalTolerance: this.options.criticalTolerance,
      }),
      beforeIndex: classifyEigenvalues(before, {
        criticalTolerance: this.options.criticalTolerance,
      }).index,
      afterIndex: newPoint.stability?.index ?? null,
      between: [
        { x: previousEntry.point.x, y: previousEntry.point.y, mu: previousEntry.point.mu },
        { x: newPoint.x, y: newPoint.y, mu: newPoint.mu },
      ],
    };
  }

  detectFold(previousEntry, newPoint, newTangent) {
    const before = previousEntry.tangent[2];
    const after = newTangent[2];
    if (before * after >= 0) return null;
    // When a sample lands essentially on the fold, the tangent μ-component is
    // at the round-off floor and consecutive crossings chatter.  Require a
    // numerically meaningful change of sign on both sides.
    if (Math.abs(before) < 1e-7 || Math.abs(after) < 1e-7) {
      const foldNearby = this.folds.some(
        (fold) => Math.hypot(fold.mu - newPoint.mu, fold.x - newPoint.x) < 1e-6,
      );
      if (foldNearby) return null;
      if (Math.abs(before) < 1e-9 && Math.abs(after) < 1e-9) return null;
    }

    const fraction = before / (before - after);
    const guess = {
      x: previousEntry.point.x + fraction * (newPoint.x - previousEntry.point.x),
      y: previousEntry.point.y + fraction * (newPoint.y - previousEntry.point.y),
      mu: previousEntry.point.mu + fraction * (newPoint.mu - previousEntry.point.mu),
    };

    // Skip a fold if it is actually a turn in the state direction only; a
    // fold of the μ-branch is where dμ/ds changes sign, which is the criterion
    // above.  Refine with det(J_xy)=0 to pin the location.
    const refined = refineFold(this.system, guess, {
      tolerance: 1e-11,
      maxIterations: 40,
    });
    const approximateMu = guess.mu;
    if (refined.ok) {
      const eigenvalues = eigen2x2(
        this.system.jacobian(refined.point.x, refined.point.y, refined.point.mu),
      );
      return {
        type: 'fold',
        x: refined.point.x,
        y: refined.point.y,
        mu: refined.point.mu,
        arclength: previousEntry.point.arclength + fraction * (newPoint.arclength - previousEntry.point.arclength),
        residual: refined.residual,
        detJxy: refined.detJxy,
        eigenvalues,
        stability: classifyEigenvalues(eigenvalues, {
          criticalTolerance: this.options.criticalTolerance,
        }),
        between: [
          { x: previousEntry.point.x, y: previousEntry.point.y, mu: previousEntry.point.mu },
          { x: newPoint.x, y: newPoint.y, mu: newPoint.mu },
        ],
        refined: true,
      };
    }
    return {
      type: 'fold',
      x: guess.x,
      y: guess.y,
      mu: approximateMu,
      arclength: previousEntry.point.arclength + fraction * (newPoint.arclength - previousEntry.point.arclength),
      residual: stateResidual(this.system, guess).max,
      detJxy: detJxy(this.system, guess.x, guess.y, guess.mu),
      refined: false,
      reason: refined.reason,
      stability: classifyEigenvalues(
        eigen2x2(this.system.jacobian(guess.x, guess.y, guess.mu)),
        { criticalTolerance: this.options.criticalTolerance },
      ),
      between: [
        { x: previousEntry.point.x, y: previousEntry.point.y, mu: previousEntry.point.mu },
        { x: newPoint.x, y: newPoint.y, mu: newPoint.mu },
      ],
    };
  }

  /** Roll back one converged point (never below the initial point). */
  undo() {
    if (this.entries.length <= 1) {
      this.lastFailure = {
        reason: '已经回到起点，无法继续回退',
        lastConvergedIndex: 0,
        lastConvergedPoint: this.current.point,
      };
      return { ok: false, failure: this.lastFailure, lastConvergedPoint: this.current.point };
    }
    this.entries.pop();
    this.ds = this.current.dsUsed || this.options.ds;
    this.lastFailure = null;
    this.lastStepInfo = { ok: true, undo: true, point: this.current.point };
    // Drop special points that belong to the removed segment.
    this.folds = this.folds.filter((fold) => fold.arclength <= this.current.point.arclength + 1e-12);
    this.hopfPoints = this.hopfPoints.filter(
      (hopf) => hopf.arclength <= this.current.point.arclength + 1e-12,
    );
    return { ok: true, point: this.current.point, ds: this.ds, lastConvergedPoint: this.current.point };
  }

  /** Continue until a predicate is true, a failure occurs, or maxSteps. */
  advance(count = 1) {
    const results = [];
    for (let i = 0; i < count; i += 1) {
      const result = this.step();
      results.push(result);
      if (!result.ok) break;
    }
    return results;
  }

  summary() {
    const points = this.points;
    const residuals = points.map((point) => point.residual);
    const maxResidual = residuals.length ? Math.max(...residuals) : 0;
    const muMin = Math.min(...points.map((point) => point.mu));
    const muMax = Math.max(...points.map((point) => point.mu));
    return {
      points: points.length,
      maxResidual,
      lastResidual: residuals.length ? residuals[residuals.length - 1] : Infinity,
      muMin,
      muMax,
      folds: this.folds.length,
      hopfPoints: this.hopfPoints.length,
      lastFailure: this.lastFailure,
    };
  }
}

export { DEFAULTS as CONTINUATION_DEFAULTS };
export { maxAbs };

import test from 'node:test';
import assert from 'node:assert/strict';
import { getSystem } from '../src/systems.js';
import { findEquilibria, refineEquilibrium } from '../src/equilibria.js';
import { classifyEigenvalues } from '../src/stability.js';
import { ContinuationRun } from '../src/continuation.js';
import { integrateTrajectory } from '../src/trajectory.js';

const SN = getSystem('saddleNode');

test('saddle-node equilibria and fixture reference values', () => {
  const equilibria = findEquilibria(SN, 1);
  assert.equal(equilibria.length, 2);
  const xValues = equilibria.map((equilibrium) => equilibrium.x).sort((a, b) => a - b);
  assert.deepEqual(xValues.map((x) => +x.toFixed(12)), [-1, 1]);
  for (const equilibrium of equilibria) {
    assert.ok(equilibrium.residual < 1e-10);
    assert.equal(equilibrium.y, 0);
  }
  const stable = equilibria.find((equilibrium) => equilibrium.x > 0);
  const saddle = equilibria.find((equilibrium) => equilibrium.x < 0);
  assert.equal(stable.stability.kind, 'stable');
  assert.equal(saddle.stability.kind, 'saddle');
});

test('saddle-node: no equilibria below the fold and a critical point at mu=0', () => {
  assert.equal(findEquilibria(SN, -1).length, 0);
  const fold = findEquilibria(SN, 0);
  assert.equal(fold.length, 1);
  assert.equal(fold[0].stability.kind, 'critical');
  assert.equal(fold[0].stability.critical, true);
});

test('saddle-node: Jacobian eigenvalues at fixture equilibria', () => {
  const atPlus = SN.jacobian(1, 0, 1);
  const eigenvalues = [atPlus[0][0], atPlus[1][1]];
  assert.deepEqual(eigenvalues, [-2, -1]);
  const atMinus = SN.jacobian(-1, 0, 1);
  assert.deepEqual([atMinus[0][0], atMinus[1][1]], [2, -1]);
});

test('continuation crosses the fold at mu=0 and follows the rejoining branch', () => {
  const run = new ContinuationRun(SN, { x: 1, y: 0, mu: 1 }, { ds: 0.2, direction: -1 });
  for (let i = 0; i < 40; i += 1) run.step();
  assert.ok(run.folds.length >= 1, 'fold must be detected');
  const fold = run.folds[0];
  assert.equal(fold.refined, true);
  assert.ok(Math.abs(fold.mu) < 1e-6, `fold mu=${fold.mu}`);
  assert.ok(Math.abs(fold.x) < 1e-6, `fold x=${fold.x}`);
  assert.ok(fold.detJxy < 1e-6);

  // Both sides of the fold are represented: x>0 before and x<0 after, and
  // μ genuinely turns around (it decreases to ~0 then increases again).
  const before = run.points.filter((point) => point.x > 0.1);
  const after = run.points.filter((point) => point.x < -0.1);
  assert.ok(before.length > 0);
  assert.ok(after.length > 0, 'branch beyond the fold must be reached');
  assert.ok(run.points.some((point) => point.x < -1.5));
  const minimumMu = Math.min(...run.points.map((point) => point.mu));
  assert.ok(Math.abs(minimumMu) < 1e-2, `minimum μ on branch = ${minimumMu}`);
});

test('continuation residuals stay small on both branches', () => {
  const run = new ContinuationRun(SN, { x: -1, y: 0, mu: 1 }, { ds: 0.15, direction: 1 });
  for (let i = 0; i < 20; i += 1) run.step();
  for (const point of run.points) {
    assert.ok(point.residual < 1e-9, `residual=${point.residual}`);
    assert.ok(Number.isFinite(point.mu));
  }
});

test('stability classification is deterministic near zero real part', () => {
  const below = classifyEigenvalues([{ re: -1e-3, im: 2 }, { re: -1e-3, im: -2 }]);
  assert.equal(below.kind, 'stable');
  const above = classifyEigenvalues([{ re: 1e-3, im: 2 }, { re: 1e-3, im: -2 }]);
  assert.equal(above.kind, 'unstable');
  const inside = classifyEigenvalues([{ re: 5e-9, im: 1 }, { re: 5e-9, im: -1 }]);
  assert.equal(inside.kind, 'critical');
  assert.equal(inside.critical, true);
  const exactlyZero = classifyEigenvalues([{ re: 0, im: 0 }, { re: -1, im: 0 }]);
  assert.equal(exactlyZero.kind, 'critical');
  assert.equal(exactlyZero.shortLabel, '临界');
  const bad = classifyEigenvalues([{ re: NaN, im: 0 }, { re: -1, im: 0 }]);
  assert.equal(bad.kind, 'undetermined');
});

test('classifyEigenvalues with a wider tolerance reports critical instead of stable', () => {
  const wide = classifyEigenvalues(
    [{ re: -2e-4, im: 0 }, { re: -1, im: 0 }],
    { criticalTolerance: 1e-3 },
  );
  assert.equal(wide.kind, 'critical');
  assert.equal(wide.tolerance, 1e-3);
});

test('invalid start is rejected with a reason', () => {
  // (0,0) at μ=1 has a singular Jacobian and no descent direction, so the
  // Newton refinement cannot reach an equilibrium: the run must refuse it.
  assert.throws(
    () => new ContinuationRun(SN, { x: 0, y: 0, mu: 1 }, { ds: 0.1 }),
    /起点不是已收敛的平衡点/,
  );
});

test('continuation model uses the augmented pseudo-arclength system', () => {
  // For x²=μ the solution set is a parabola: μ decreases to 0 at the fold,
  // then increases again while x continues through zero.  μ-as-parameter
  // Newton cannot do this; pseudo-arclength must turn the corner.
  const run = new ContinuationRun(SN, { x: 1, y: 0, mu: 1 }, { ds: 0.2, direction: -1 });
  for (let i = 0; i < 60; i += 1) run.step();
  const points = run.points;
  const foldMu = Math.min(...points.map((point) => point.mu));
  const beforeFold = points.filter((point) => point.x > 0.1);
  const afterFold = points.filter((point) => point.x < -0.1);
  assert.ok(beforeFold.length > 0 && afterFold.length > 0);
  assert.ok(foldMu < 1e-2, `fold mu=${foldMu}`);
  // On the far side the branch has come back up in μ.
  assert.ok(Math.max(...afterFold.map((point) => point.mu)) > 1);
  const arclengths = points.map((point) => point.arclength);
  for (let i = 1; i < arclengths.length; i += 1) {
    assert.ok(arclengths[i] > arclengths[i - 1]);
  }
  for (const point of points) {
    assert.ok(Math.abs(point.mu - point.x * point.x) < 1e-8);
  }
});

test('Hopf system: equilibria and Hopf point at mu=0', () => {
  const hopf = getSystem('hopf');
  const equilibria = findEquilibria(hopf, 0.5);
  assert.equal(equilibria.length, 1);
  assert.equal(equilibria[0].x, 0);
  assert.equal(equilibria[0].y, 0);
  assert.equal(equilibria[0].stability.kind, 'unstable');
  const below = findEquilibria(hopf, -0.5)[0];
  assert.equal(below.stability.kind, 'stable');
  assert.ok(below.stability.eigenvalues.every((value) => Math.abs(value.im) > 0));
  const run = new ContinuationRun(hopf, { x: 0, y: 0, mu: 0.5 }, { ds: 0.2, direction: -1 });
  for (let i = 0; i < 8; i += 1) run.step();
  assert.equal(run.hopfPoints.length, 1);
  assert.ok(Math.abs(run.hopfPoints[0].mu) < 1e-9);
  const hopfPoint = run.hopfPoints[0];
  assert.ok(Math.abs(hopfPoint.eigenvalues[0].re) < 1e-9);
  assert.ok(Math.abs(hopfPoint.eigenvalues[0].im) > 0.9);
  assert.equal(hopfPoint.stability.kind, 'critical');
  assert.equal(hopfPoint.stability.critical, true);
});

test('Hopf: stable focus inside the cycle and a limit cycle outside', () => {
  const hopf = getSystem('hopf');
  const inside = integrateTrajectory(hopf, { x: 1.1, y: 0.2 }, 0.5, {
    forwardTime: 30,
    h: 0.005,
    bounds: hopf.view,
  });
  assert.equal(inside.convergesTo?.type, 'cycle');
  // Supercritical Hopf: r → √μ.
  assert.ok(Math.abs(inside.convergesTo.radius - Math.sqrt(0.5)) < 0.01);
  const stable = integrateTrajectory(hopf, { x: 0.5, y: 0 }, -0.5, {
    forwardTime: 30,
    h: 0.01,
    bounds: hopf.view,
  });
  assert.equal(stable.convergesTo?.type, 'equilibrium');
  assert.equal(stable.convergesTo.x, 0);
  assert.equal(stable.convergesTo.y, 0);
});

test('refining an invalid state returns a failure reason', () => {
  const refined = refineEquilibrium(SN, { x: 100, y: 0 }, 1, { maxIterations: 5 });
  assert.equal(refined.ok, false);
  assert.ok(refined.reason);
});

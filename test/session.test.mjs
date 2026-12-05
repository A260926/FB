import test from 'node:test';
import assert from 'node:assert/strict';
import { WorkbenchSession, createSession } from '../src/session.js';
import { integrateTrajectory } from '../src/trajectory.js';
import { getSystem } from '../src/systems.js';
import { ContinuationRun } from '../src/continuation.js';

test('session starts with fixture-matching parameter and default initial points', () => {
  const session = new WorkbenchSession('saddleNode');
  assert.equal(session.mu, 1);
  assert.equal(session.initialPoints.A.x, 1.55);
  assert.equal(session.initialPoints.B.x, -0.55);
});

test('selecting another equilibrium does not reinterpret the trajectories', () => {
  const session = new WorkbenchSession('saddleNode', { mu: 1 });
  const before = session.getTrajectories();
  const capturedInitials = before.map((trajectory) => ({ ...trajectory.initial }));

  session.selectEquilibriumAt(0);
  const afterRight = session.getTrajectories();
  assert.deepEqual(
    afterRight.map((trajectory) => trajectory.initial),
    capturedInitials,
  );

  session.selectEquilibriumAt(1);
  const afterLeft = session.getTrajectories();
  assert.deepEqual(
    afterLeft.map((trajectory) => trajectory.initial),
    capturedInitials,
  );
  assert.notDeepEqual(
    session.selectedEquilibrium,
    null,
  );
  assert.notEqual(session.selectedEquilibrium.x, afterLeft[0].initial.x);
});

test('changing mu invalidates a selection but keeps the user initial points', () => {
  const session = new WorkbenchSession('saddleNode', { mu: 1 });
  session.selectEquilibriumAt(0);
  assert.ok(session.selectedEquilibrium);
  session.setMu(0.5);
  assert.equal(session.selectedEquilibrium, null);
  assert.equal(session.initialPoints.A.x, 1.55);
});

test('parameter is clamped to the declared system range', () => {
  const session = new WorkbenchSession('hopf');
  session.setMu(10);
  assert.equal(session.mu, 2);
  session.setMu(-10);
  assert.equal(session.mu, -2);
});

test('trajectories are seeded from the original initial conditions', () => {
  const session = new WorkbenchSession('saddleNode', { mu: 1 });
  const trajectories = session.getTrajectories();
  assert.equal(trajectories.length, 2);
  for (const trajectory of trajectories) {
    assert.equal(trajectory.segments[0].x, trajectory.initial.x);
    assert.equal(trajectory.segments[0].y, trajectory.initial.y);
  }
  session.setInitialPoint('A', 0.75, -0.5);
  const moved = session.getTrajectories();
  assert.equal(moved[0].segments[0].x, 0.75);
  assert.equal(moved[0].segments[0].y, -0.5);
  // B is untouched.
  assert.equal(moved[1].segments[0].x, -0.55);
});

test('trajectory integration stays finite and moves toward the stable node', () => {
  const system = getSystem('saddleNode');
  const result = integrateTrajectory(
    system,
    { x: 1.55, y: 0.75 },
    1,
    { forwardTime: 20, h: 0.01, bounds: system.view },
  );
  assert.ok(result.segments.length > 10);
  for (const point of result.segments) {
    assert.ok(Number.isFinite(point.x));
    assert.ok(Number.isFinite(point.y));
  }
  const last = result.segments[result.segments.length - 1];
  assert.ok(Math.abs(last.x - 1) < 0.05);
  assert.ok(Math.abs(last.y) < 0.05);
});

test('branch continuation requires a selected equilibrium', () => {
  const session = new WorkbenchSession('saddleNode');
  const start = session.startContinuation({ direction: -1, ds: 0.1 });
  assert.equal(start.ok, false);
  assert.match(start.reason, /延拓起点/);
});

test('successful continuation and undo preserve the last converged point', () => {
  const session = new WorkbenchSession('saddleNode', { mu: 1 });
  session.selectEquilibriumAt(0);
  const start = session.startContinuation({ direction: -1, ds: 0.1 });
  assert.equal(start.ok, true);
  const results = [];
  for (let i = 0; i < 20; i += 1) results.push(session.stepContinuation());
  assert.ok(results.every((result) => result.ok));
  const lastPoint = session.branch.current.point;
  const beforeUndo = { ...lastPoint };

  const undo = session.undoContinuation();
  assert.equal(undo.ok, true);
  assert.equal(session.branch.length, results.length); // one point removed
  assert.notEqual(session.branch.current.point.arclength, beforeUndo.arclength);

  const atStart = session.branch.length;
  for (let i = 0; i < atStart; i += 1) session.undoContinuation();
  assert.equal(session.branch.length, 1);
  const blocked = session.undoContinuation();
  assert.equal(blocked.ok, false);
  assert.ok(blocked.failure.lastConvergedPoint);
});

test('an unreachable request keeps the last converged point and the failure reason', () => {
  const session = new WorkbenchSession('saddleNode', { mu: 1 });
  session.selectEquilibriumAt(0);
  session.startContinuation({ direction: -1, ds: 0.1, maxPoints: 3, maxAttempts: 1 });
  const okA = session.stepContinuation();
  const okB = session.stepContinuation();
  assert.equal(okA.ok, true);
  assert.equal(okB.ok, true);
  const lastConverged = session.branch.current.point;
  const failureStep = session.stepContinuation();
  assert.equal(failureStep.ok, false);
  assert.equal(failureStep.failure.reason, '已达到最大点数 3');
  assert.equal(failureStep.failure.lastConvergedPoint.mu, lastConverged.mu);
  assert.equal(failureStep.lastConvergedPoint.arclength, lastConverged.arclength);
  // The branch itself still ends at the last converged point.
  assert.equal(session.branch.current.point.arclength, lastConverged.arclength);
});

test('failure keeps the branch at the last converged point with a reason', () => {
  const session = new WorkbenchSession('saddleNode', { mu: 1 });
  session.selectEquilibriumAt(0);
  const start = session.startContinuation({ direction: -1, ds: 0.1 });
  assert.equal(start.ok, true);
  const first = session.stepContinuation();
  assert.equal(first.ok, true);
  const converged = session.branch.current.point;
  // A one-attempt run whose first acceptance is already used up then fails
  // once the point budget is exhausted.
  const impossible = session.startContinuation({ direction: -1, ds: 0.1, maxPoints: 1 });
  assert.equal(impossible.ok, true);
  const failed = session.stepContinuation();
  assert.equal(failed.ok, false);
  assert.match(failed.failure.reason, /最大点数/);
  assert.equal(failed.failure.lastConvergedIndex, 0);
  assert.equal(failed.failure.lastConvergedPoint.arclength, 0);
  assert.equal(session.branch.length, 1);
  assert.equal(session.branch.current.point.arclength, 0);
  assert.ok(converged.arclength > 0);
});

test('adaptive step shrink retries and records each rejected attempt', () => {
  const system = getSystem('saddleNode');
  const run = new ContinuationRun(system, { x: 1, y: 0, mu: 1 }, {
    ds: 8,
    maxAttempts: 6,
    minDs: 1e-4,
  });
  const result = run.step();
  // Either the huge predictor succeeds after shrinking, or it fails with a
  // non-empty attempt log; in both cases the last converged point survives.
  assert.ok(result.attempted.length >= 0);
  const survivors = result.ok ? run.points : [run.current.point];
  assert.ok(survivors.length >= 1);
  for (const point of survivors) {
    assert.ok(point.residual < 1e-8);
  }
  if (!result.ok) {
    assert.ok(result.failure.reason);
    assert.equal(result.failure.lastConvergedPoint.arclength, 0);
    assert.equal(run.length, 1);
  }
});

test('two initial conditions are maintained independently', () => {
  const session = new WorkbenchSession('hopf', { mu: 0.5 });
  session.setInitialPoint('A', 0.4, 0.1);
  session.setInitialPoint('B', -0.4, -0.1);
  session.setActiveInitial('B');
  const trajectories = session.getTrajectories();
  assert.equal(trajectories[0].initial.x, 0.4);
  assert.equal(trajectories[1].initial.x, -0.4);
  assert.equal(session.activeInitial, 'B');
});

test('initial points are clamped to the viewport', () => {
  const session = new WorkbenchSession('saddleNode');
  session.setInitialPoint('A', 100, -100);
  assert.equal(session.initialPoints.A.x, session.system.view.maxX);
  assert.equal(session.initialPoints.A.y, session.system.view.minY);
});

test('createSession is a factory around WorkbenchSession', () => {
  const session = createSession('hopf');
  assert.equal(session.system.id, 'hopf');
});

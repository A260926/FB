/**
 * Workbench state, independent of the DOM.
 *
 * Two identities are kept deliberately separate:
 *   - initialPoints A/B are the only seeds ever used for time trajectories;
 *   - selectedEquilibrium is only a seed for branch continuation.
 * Selecting another equilibrium can therefore never reinterpret an already
 * integrated trajectory.
 */

import { getSystem } from './systems.js';
import { findEquilibria } from './equilibria.js';
import { ContinuationRun } from './continuation.js';
import { integrateTrajectory, TRAJECTORY_COLORS } from './trajectory.js';

export const INITIAL_IDS = ['A', 'B'];

function clampToView(system, value, axis) {
  const min = axis === 'x' ? system.view.minX : system.view.minY;
  const max = axis === 'x' ? system.view.maxX : system.view.maxY;
  return Math.min(max, Math.max(min, value));
}

export class WorkbenchSession {
  constructor(systemId = 'saddleNode', options = {}) {
    this.system = getSystem(systemId);
    this.systemId = systemId;
    this.mu = options.mu ?? this.system.defaultMu;
    const defaults = this.system.defaultInitialPoints;
    this.initialPoints = {
      A: { id: 'A', x: defaults[0].x, y: defaults[0].y, color: TRAJECTORY_COLORS[0] },
      B: { id: 'B', x: defaults[1].x, y: defaults[1].y, color: TRAJECTORY_COLORS[1] },
    };
    // Clamp a caller-provided μ into the system's declared parameter window so
    // a misconfigured initial state cannot start outside the UI range.
    const range = this.system.parameterRange;
    this.mu = Math.min(range.max, Math.max(range.min, this.mu));
    this.activeInitial = 'A';
    this.selectedEquilibrium = null;
    this.branch = null;
    this.branchDirection = -1;
    this.branchDs = 0.1;
    this.branchRunning = false;
    this.lastBranchFailure = null;
    this.lastStep = null;
    this.trajectoryOptions = {
      forwardTime: options.forwardTime ?? 30,
      backwardTime: options.backwardTime ?? 4,
      h: options.integrationStep ?? 0.01,
    };
    this.trajectories = null;
    this.trajectoryVersion = 0;
  }

  setSystem(systemId) {
    const system = getSystem(systemId);
    if (system.id === this.systemId) return;
    this.system = system;
    this.systemId = systemId;
    this.mu = system.defaultMu;
    const defaults = system.defaultInitialPoints;
    this.initialPoints = {
      A: { id: 'A', x: defaults[0].x, y: defaults[0].y, color: TRAJECTORY_COLORS[0] },
      B: { id: 'B', x: defaults[1].x, y: defaults[1].y, color: TRAJECTORY_COLORS[1] },
    };
    this.activeInitial = 'A';
    this.selectedEquilibrium = null;
    this.branch = null;
    this.branchRunning = false;
    this.lastBranchFailure = null;
    this.lastStep = null;
    this.trajectoryVersion += 1;
    this.trajectories = null;
  }

  setMu(mu) {
    const finite = Number(mu);
    if (!Number.isFinite(finite)) return false;
    const range = this.system.parameterRange;
    return this.setMuUnclamped(Math.min(range.max, Math.max(range.min, finite)));
  }

  /**
   * Set μ without the slider-range clamp.  Continuation may legitimately leave
   * the nominal parameter window (the saddle-node branch climbs past it);
   * clicking such a branch point should land on its exact μ.
   */
  setMuUnclamped(mu) {
    const finite = Number(mu);
    if (!Number.isFinite(finite)) return false;
    if (finite === this.mu) return true;
    this.mu = finite;
    // A selection is tied to the parameter value it was made at.  Keeping it
    // after a parameter change would silently move the continuation seed.
    if (this.selectedEquilibrium && Math.abs(this.selectedEquilibrium.mu - finite) > 1e-12) {
      this.selectedEquilibrium = null;
    }
    this.trajectoryVersion += 1;
    this.trajectories = null;
    return true;
  }

  setInitialPoint(id, x, y) {
    const point = this.initialPoints[id];
    if (!point) return false;
    if (!Number.isFinite(x) || !Number.isFinite(y)) return false;
    point.x = clampToView(this.system, x, 'x');
    point.y = clampToView(this.system, y, 'y');
    this.trajectoryVersion += 1;
    this.trajectories = null;
    return true;
  }

  setActiveInitial(id) {
    if (this.initialPoints[id]) this.activeInitial = id;
  }

  resetInitialPoints() {
    const defaults = this.system.defaultInitialPoints;
    for (const id of INITIAL_IDS) {
      this.initialPoints[id].x = defaults[INITIAL_IDS.indexOf(id)].x;
      this.initialPoints[id].y = defaults[INITIAL_IDS.indexOf(id)].y;
    }
    this.trajectoryVersion += 1;
    this.trajectories = null;
  }

  equilibria() {
    return findEquilibria(this.system, this.mu);
  }

  /**
   * Select an equilibrium for continuation.  Does not touch initialPoints or
   * trajectories; this is the identity separation required by the brief.
   */
  selectEquilibrium(equilibrium) {
    if (!equilibrium) {
      this.selectedEquilibrium = null;
      return;
    }
    this.selectedEquilibrium = {
      x: equilibrium.x,
      y: equilibrium.y,
      mu: this.mu,
      label: equilibrium.label ?? '平衡点',
      seedLabel: equilibrium.label,
      stability: equilibrium.stability ?? null,
    };
  }

  selectEquilibriumAt(id) {
    const equilibria = this.equilibria();
    const equilibrium = equilibria[id];
    if (equilibrium) this.selectEquilibrium(equilibrium);
  }

  getSelectedEquilibriumIndex() {
    if (!this.selectedEquilibrium) return null;
    const equilibria = this.equilibria();
    return equilibria.findIndex(
      (equilibrium) =>
        Math.abs(equilibrium.x - this.selectedEquilibrium.x) < 1e-8 &&
        Math.abs(equilibrium.y - this.selectedEquilibrium.y) < 1e-8,
    );
  }

  trajectoriesNow() {
    return INITIAL_IDS.map((id) => {
      const initial = this.initialPoints[id];
      const result = integrateTrajectory(this.system, initial, this.mu, {
        ...this.trajectoryOptions,
        bounds: this.system.view,
      });
      return {
        ...result,
        id,
        color: initial.color,
        // Bind the record to the *original* initial value it was seeded from.
        initial: { x: initial.x, y: initial.y },
        label: `初值 ${id}`,
      };
    });
  }

  getTrajectories() {
    if (!this.trajectories) this.trajectories = this.trajectoriesNow();
    return this.trajectories;
  }

  startContinuation(options = {}) {
    if (!this.selectedEquilibrium) {
      return { ok: false, reason: '请先从平衡点表中选择一个延拓起点' };
    }
    try {
      this.branch = new ContinuationRun(
        this.system,
        {
          x: this.selectedEquilibrium.x,
          y: this.selectedEquilibrium.y,
          mu: this.selectedEquilibrium.mu,
        },
        {
          direction: options.direction ?? this.branchDirection,
          ds: options.ds ?? this.branchDs,
          residualTolerance: options.residualTolerance ?? 1e-10,
          maxPoints: options.maxPoints ?? 400,
          maxAttempts: options.maxAttempts ?? 10,
          maxIterations: options.maxIterations ?? 14,
          minDs: options.minDs ?? 1e-4,
          maxDs: options.maxDs ?? 0.25,
        },
      );
    } catch (error) {
      return { ok: false, reason: error.message };
    }
    this.branchDirection = options.direction ?? this.branchDirection;
    this.lastBranchFailure = null;
    this.lastStep = { ok: true, initialized: true, point: this.branch.current.point };
    return { ok: true, branch: this.branch };
  }

  stepContinuation() {
    if (!this.branch) return { ok: false, reason: '尚未初始化延拓分支' };
    const result = this.branch.step();
    this.lastStep = result;
    if (!result.ok) {
      // The run may keep its last converged point and stay resumable after the
      // student reduces the step size; it is stopped but not destroyed.
      this.branchRunning = false;
      this.lastBranchFailure = result.failure;
    } else {
      this.lastBranchFailure = null;
    }
    return result;
  }

  undoContinuation() {
    if (!this.branch) return { ok: false, reason: '尚未初始化延拓分支' };
    const result = this.branch.undo();
    this.lastStep = result;
    return result;
  }

  clearContinuation() {
    this.branch = null;
    this.branchRunning = false;
    this.lastBranchFailure = null;
    this.lastStep = null;
  }

  setBranchRunning(running) {
    this.branchRunning = Boolean(running) && this.branch !== null;
    return this.branchRunning;
  }
}

export function createSession(systemId, options) {
  return new WorkbenchSession(systemId, options);
}

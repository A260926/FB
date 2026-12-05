/**
 * Integrators and invariant-curve helpers for the phase portrait.
 *
 * Trajectories are always seeded from the initial point supplied for the
 * analysis.  Selecting an equilibrium for branch continuation never changes
 * what a trajectory means: the trajectory carries its own initial condition.
 */

export const TRAJECTORY_COLORS = Object.freeze(['#2f9e44', '#e8590c']);

/** One classical RK4 step. */
export function rk4Step(system, state, mu, h) {
  const [x, y] = state;
  const [k1x, k1y] = system.f(x, y, mu);
  const [k2x, k2y] = system.f(x + 0.5 * h * k1x, y + 0.5 * h * k1y, mu);
  const [k3x, k3y] = system.f(x + 0.5 * h * k2x, y + 0.5 * h * k2y, mu);
  const [k4x, k4y] = system.f(x + h * k3x, y + h * k3y, mu);
  return [
    x + (h / 6) * (k1x + 2 * k2x + 2 * k3x + k4x),
    y + (h / 6) * (k1y + 2 * k2y + 2 * k3y + k4y),
  ];
}

/**
 * Integrate forward (and optionally backward) from an initial condition.
 * Returns sampled polyline segments, not a global path, so a trajectory can
 * leave the viewport and come back.
 */
export function integrateTrajectory(system, initial, mu, options = {}) {
  const h = options.h ?? 0.01;
  const forwardTime = options.forwardTime ?? 24;
  const backwardTime = options.backwardTime ?? 4;
  const sampleEvery = options.sampleEvery ?? 2;
  const maxSamples = options.maxSamples ?? 4000;
  const bounds = options.bounds ?? { minX: -20, maxX: 20, minY: -20, maxY: 20 };

  const segments = [];
  let state = [initial.x, initial.y];
  let outside = 0;

  const sample = (s, k) => {
    const limitX = Math.max(bounds.maxX - bounds.minX, 1) * 4;
    const limitY = Math.max(bounds.maxY - bounds.minY, 1) * 4;
    const x = clampNumber(s[0], -limitX, limitX);
    const y = clampNumber(s[1], -limitY, limitY);
    segments.push({ t: k * sampleEvery * h, x, y });
  };

  sample(state, 0);
  for (let k = 1; k <= Math.ceil(forwardTime / h); k += 1) {
    try {
      state = rk4Step(system, state, mu, h);
    } catch {
      break;
    }
    const [x, y] = state;
    if (!Number.isFinite(x) || !Number.isFinite(y)) break;
    const inside =
      x >= bounds.minX && x <= bounds.maxX && y >= bounds.minY && y <= bounds.maxY;
    outside = inside ? 0 : outside + 1;
    if (outside > Math.ceil((forwardTime / h) * 0.4) || segments.length >= maxSamples) break;
    if (k % sampleEvery === 0) sample(state, k);
  }

  const backwardSamples = [];
  state = [initial.x, initial.y];
  for (let k = 1; k <= Math.ceil(backwardTime / h); k += 1) {
    try {
      state = rk4Step(system, state, mu, -h);
    } catch {
      break;
    }
    const [x, y] = state;
    if (!Number.isFinite(x) || !Number.isFinite(y)) break;
    if (k % sampleEvery === 0) backwardSamples.push({ t: -k * sampleEvery * h, x, y });
  }

  return {
    initial: { x: initial.x, y: initial.y },
    mu,
    segments,
    backwardSegments: backwardSamples.reverse(),
    forwardTime,
    backwardTime,
    stepSize: h,
    // Steady state / periodic orbit reached by the trajectory, if any.
    convergesTo: detectLimit(system, mu, segments, segments.length ? segments[segments.length - 1] : initial),
  };
}

function detectLimit(system, mu, segments, tail) {
  if (!segments.length || !tail) return null;
  const tailCount = Math.min(segments.length, 260);
  const recent = segments.slice(-tailCount);

  // Fixed point: the last part of the path has stopped moving.
  const anchor = recent[Math.max(0, recent.length - 120)];
  const drift = Math.hypot(tail.x - anchor.x, tail.y - anchor.y);
  if (drift < 1e-3) {
    for (const equilibrium of system.equilibria(mu)) {
      if (Math.hypot(tail.x - equilibrium.x, tail.y - equilibrium.y) < 2e-2) {
        return { type: 'equilibrium', x: equilibrium.x, y: equilibrium.y, label: equilibrium.label };
      }
    }
  }

  // Periodic orbit: radius over the recent tail is constant even though the
  // phase point keeps moving around the cycle.
  if (recent.length >= 120) {
    const radii = recent.map((point) => Math.hypot(point.x, point.y));
    const mean = radii.reduce((sum, radius) => sum + radius, 0) / radii.length;
    const spread = Math.max(...radii) - Math.min(...radii);
    if (mean > 1e-3 && spread / mean < 0.02) {
      return {
        type: 'cycle',
        radius: mean,
        label: `半径约 ${mean.toFixed(3)} 的闭轨`,
      };
    }
  }

  return null;
}

function clampNumber(value, low, high) {
  return Math.min(high, Math.max(low, value));
}

/** Numerical Jacobian for arbitrary map functions (used by tests). */
export function numericalJacobian(fn, state, parameter, h = 1e-6) {
  const [x, y] = state;
  const plusX = fn(x + h, y, parameter);
  const minusX = fn(x - h, y, parameter);
  const plusY = fn(x, y + h, parameter);
  const minusY = fn(x, y - h, parameter);
  return [
    [(plusX[0] - minusX[0]) / (2 * h), (plusY[0] - minusY[0]) / (2 * h)],
    [(plusX[1] - minusX[1]) / (2 * h), (plusY[1] - minusY[1]) / (2 * h)],
  ];
}

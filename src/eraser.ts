import { Bezier } from './bezier.ts';

export interface EraserPoint {
  x: number;
  y: number;
}

export interface CurveCut {
  t0: number;
  t1: number;
}

export interface CurveCutResult {
  intersects: boolean;
  pieces: CurveCut[];
}

const MIN_SLIVER_LENGTH = 1e-3;

function distanceToSegment(
  px: number,
  py: number,
  ax: number,
  ay: number,
  bx: number,
  by: number,
): number {
  const dx = bx - ax;
  const dy = by - ay;
  const lengthSquared = dx * dx + dy * dy;
  let t = 0;

  if (lengthSquared > 0) {
    t = ((px - ax) * dx + (py - ay) * dy) / lengthSquared;
    t = Math.max(0, Math.min(1, t));
  }

  const x = ax + t * dx;
  const y = ay + t * dy;

  return Math.sqrt((px - x) * (px - x) + (py - y) * (py - y));
}

/** Shortest distance from a point to the capsule spine (the eraser polyline). */
export function distanceToEraserPath(
  x: number,
  y: number,
  path: EraserPoint[],
): number {
  if (path.length === 0) {
    return Infinity;
  }
  if (path.length === 1) {
    return Math.sqrt((x - path[0].x) ** 2 + (y - path[0].y) ** 2);
  }

  let distance = Infinity;
  for (let i = 1; i < path.length; i += 1) {
    distance = Math.min(
      distance,
      distanceToSegment(
        x,
        y,
        path[i - 1].x,
        path[i - 1].y,
        path[i].x,
        path[i].y,
      ),
    );
  }

  return distance;
}

function sampleCount(curve: Bezier): number {
  const length = curve.length();

  return Math.max(64, Math.min(4096, Math.ceil(length * 3) + 1));
}

function arcLength(
  curve: Bezier,
  t0: number,
  t1: number,
  steps = 12,
): number {
  let length = 0;
  let px = curve.pointAt(t0).x;
  let py = curve.pointAt(t0).y;

  for (let i = 1; i <= steps; i += 1) {
    const t = t0 + (t1 - t0) * (i / steps);
    const point = curve.pointAt(t);
    length += Math.sqrt((point.x - px) ** 2 + (point.y - py) ** 2);
    px = point.x;
    py = point.y;
  }

  return length;
}

/**
 * Finds the parameter ranges of `curve` that survive an eraser gesture.
 *
 * The eraser sweeps the closed set of points within `radius` of the polyline
 * `path`. The curve is sampled, transitions between erased and remaining
 * regions are refined with a binary search, and the complement of the erased
 * set is returned. Touching a curve at a single tangent point erases nothing.
 */
export function cutCurveByEraser(
  curve: Bezier,
  path: EraserPoint[],
  radius: number,
): CurveCutResult {
  const steps = sampleCount(curve);
  const inside = new Array<boolean>(steps + 1);
  let insideCount = 0;

  const isInside = (t: number): boolean => {
    const point = curve.pointAt(t);

    return distanceToEraserPath(point.x, point.y, path) <= radius;
  };

  for (let i = 0; i <= steps; i += 1) {
    inside[i] = isInside(i / steps);
    if (inside[i]) {
      insideCount += 1;
    }
  }

  if (insideCount === 0) {
    return { intersects: false, pieces: [{ t0: 0, t1: 1 }] };
  }
  if (insideCount === steps + 1) {
    return { intersects: true, pieces: [] };
  }

  const findFirstNotInside = (lo: number, hi: number): number => {
    // Assumes isInside(lo) and !isInside(hi).
    for (let i = 0; i < 40; i += 1) {
      const mid = (lo + hi) / 2;
      if (isInside(mid)) {
        lo = mid;
      } else {
        hi = mid;
      }
    }

    return hi;
  };

  const findFirstInside = (lo: number, hi: number): number => {
    // Assumes !isInside(lo) and isInside(hi).
    for (let i = 0; i < 40; i += 1) {
      const mid = (lo + hi) / 2;
      if (isInside(mid)) {
        hi = mid;
      } else {
        lo = mid;
      }
    }

    return hi;
  };

  const runs: CurveCut[] = [];
  let runStart: number | null = null;

  for (let i = 0; i <= steps; i += 1) {
    const t = i / steps;

    if (!inside[i] && runStart === null) {
      runStart = i === 0 ? 0 : findFirstNotInside((i - 1) / steps, t);
    } else if (inside[i] && runStart !== null) {
      const end = findFirstInside((i - 1) / steps, t);
      runs.push({ t0: runStart, t1: end });
      runStart = null;
    }
  }

  if (runStart !== null) {
    runs.push({ t0: runStart, t1: 1 });
  }

  // A single-point tangency produces an "erased" gap with (numerically) zero
  // length. Merge such neighbours so touching a curve does not split it.
  for (let i = runs.length - 2; i >= 0; i -= 1) {
    const gap = arcLength(curve, runs[i].t1, runs[i + 1].t0);

    if (gap <= MIN_SLIVER_LENGTH) {
      runs[i] = { t0: runs[i].t0, t1: runs[i + 1].t1 };
      runs.splice(i + 1, 1);
    }
  }

  const pieces = runs.filter(
    (run) => arcLength(curve, run.t0, run.t1) > MIN_SLIVER_LENGTH,
  );

  return { intersects: true, pieces };
}

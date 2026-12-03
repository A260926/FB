import { Point, type BasicPoint } from './point.ts';

export interface CurvePoint {
  x: number;
  y: number;
  pressure?: number;
  time?: number;
}

/**
 * Plain, serialisable description of one cubic Bézier span.
 *
 * `startWidth` and `endWidth` are the widths used at the span boundaries. The
 * optional `width*` fields describe how this span relates to the original
 * stroke it belongs to. When a span is cut out of a longer curve, the metadata
 * is re-based so the width/velocity relation of the original stroke is kept
 * instead of being recalculated as if the remaining piece were a new stroke.
 */
export interface CurveSegmentData {
  startPoint: CurvePoint;
  control1: CurvePoint;
  control2: CurvePoint;
  endPoint: CurvePoint;
  startWidth: number;
  endWidth: number;
  widthTStart?: number;
  widthTEnd?: number;
  widthBaseStart?: number;
  widthBaseEnd?: number;
  /** Identity of this rendered span. Stable for the same piece across redraw/undo/redo. */
  id?: string;
  /** Identity of the curve this piece was cut from, when the span is a remainder. */
  sourceId?: string;
  /** Parameter range of this piece inside `sourceId`'s curve. */
  sourceTStart?: number;
  sourceTEnd?: number;
  /** How the span is rendered; untouched curves use 'curve'. */
  kind?: 'curve' | 'line' | 'dot';
}

function copyPoint(point: CurvePoint): CurvePoint {
  const copy: CurvePoint = { x: point.x, y: point.y };
  if (typeof point.pressure === 'number') {
    copy.pressure = point.pressure;
  }
  if (typeof point.time === 'number') {
    copy.time = point.time;
  }

  return copy;
}

function interpolatePoint(
  a: CurvePoint,
  b: CurvePoint,
  t: number,
): CurvePoint {
  const point: CurvePoint = {
    x: a.x + (b.x - a.x) * t,
    y: a.y + (b.y - a.y) * t,
  };

  if (typeof a.pressure === 'number' || typeof b.pressure === 'number') {
    point.pressure =
      (a.pressure ?? 0) + ((b.pressure ?? 0) - (a.pressure ?? 0)) * t;
  }
  if (typeof a.time === 'number' || typeof b.time === 'number') {
    point.time = (a.time ?? 0) + ((b.time ?? 0) - (a.time ?? 0)) * t;
  }

  return point;
}

/** Fills in the required BasicPoint fields a trimmed span may have lost. */
export function toBasicPoint(point: CurvePoint): BasicPoint {
  return {
    x: point.x,
    y: point.y,
    pressure: point.pressure ?? 0,
    time: point.time ?? 0,
  };
}

/** Geometry-only interpolation used by de Casteljau subdivision. */
function lerp(a: CurvePoint, b: CurvePoint, t: number): CurvePoint {
  return {
    x: a.x + (b.x - a.x) * t,
    y: a.y + (b.y - a.y) * t,
  };
}

export class Bezier {
  public static fromPoints(
    points: Point[],
    widths: { start: number; end: number },
  ): Bezier {
    const c2 = this.calculateControlPoints(points[0], points[1], points[2]).c2;
    const c3 = this.calculateControlPoints(points[1], points[2], points[3]).c1;

    return new Bezier(points[1], c2, c3, points[2], widths.start, widths.end);
  }

  public static fromData(data: CurveSegmentData): Bezier {
    return new Bezier(
      data.startPoint,
      data.control2,
      data.control1,
      data.endPoint,
      data.startWidth,
      data.endWidth,
      data.widthTStart ?? 0,
      data.widthTEnd ?? 1,
      data.widthBaseStart ?? data.startWidth,
      data.widthBaseEnd ?? data.endWidth,
    );
  }

  private static calculateControlPoints(
    s1: BasicPoint,
    s2: BasicPoint,
    s3: BasicPoint,
  ): {
    c1: CurvePoint;
    c2: CurvePoint;
  } {
    const dx1 = s1.x - s2.x;
    const dy1 = s1.y - s2.y;
    const dx2 = s2.x - s3.x;
    const dy2 = s2.y - s3.y;

    const m1 = { x: (s1.x + s2.x) / 2.0, y: (s1.y + s2.y) / 2.0 };
    const m2 = { x: (s2.x + s3.x) / 2.0, y: (s2.y + s3.y) / 2.0 };

    const l1 = Math.sqrt(dx1 * dx1 + dy1 * dy1);
    const l2 = Math.sqrt(dx2 * dx2 + dy2 * dy2);

    const dxm = m1.x - m2.x;
    const dym = m1.y - m2.y;

    const k = l1 + l2 == 0 ? 0 : l2 / (l1 + l2);
    const cm = { x: m2.x + dxm * k, y: m2.y + dym * k };

    const tx = s2.x - cm.x;
    const ty = s2.y - cm.y;

    return {
      c1: new Point(m1.x + tx, m1.y + ty),
      c2: new Point(m2.x + tx, m2.y + ty),
    };
  }

  public startPoint: CurvePoint;
  public control2: CurvePoint;
  public control1: CurvePoint;
  public endPoint: CurvePoint;
  public startWidth: number;
  public endWidth: number;
  public widthTStart: number;
  public widthTEnd: number;
  public widthBaseStart: number;
  public widthBaseEnd: number;

  constructor(
    startPoint: CurvePoint,
    control2: CurvePoint,
    control1: CurvePoint,
    endPoint: CurvePoint,
    startWidth: number,
    endWidth: number,
    widthTStart = 0,
    widthTEnd = 1,
    widthBaseStart = startWidth,
    widthBaseEnd = endWidth,
  ) {
    this.startPoint = startPoint;
    this.control2 = control2;
    this.control1 = control1;
    this.endPoint = endPoint;
    this.startWidth = startWidth;
    this.endWidth = endWidth;
    this.widthTStart = widthTStart;
    this.widthTEnd = widthTEnd;
    this.widthBaseStart = widthBaseStart;
    this.widthBaseEnd = widthBaseEnd;
  }

  /** Width of the original stroke at a parameter t local to this span. */
  public widthAt(t: number): number {
    const originalT = this.widthTStart + (this.widthTEnd - this.widthTStart) * t;
    const originalTt = originalT * originalT;
    const originalTtt = originalTt * originalT;

    return (
      this.widthBaseStart +
      originalTtt * (this.widthBaseEnd - this.widthBaseStart)
    );
  }

  public pointAt(t: number): CurvePoint {
    const tt = t * t;
    const ttt = tt * t;
    const u = 1 - t;
    const uu = u * u;
    const uuu = uu * u;

    return {
      x:
        uuu * this.startPoint.x +
        3 * uu * t * this.control1.x +
        3 * u * tt * this.control2.x +
        ttt * this.endPoint.x,
      y:
        uuu * this.startPoint.y +
        3 * uu * t * this.control1.y +
        3 * u * tt * this.control2.y +
        ttt * this.endPoint.y,
    };
  }

  /**
   * Returns the part of this curve between t0 and t1. Width metadata is
   * re-based so widthAt() on the returned curve still matches the original
   * stroke's width at the corresponding original parameter.
   */
  public split(t0: number, t1: number): Bezier | null {
    if (t1 <= t0) {
      return null;
    }

    const splitAt = (
      a: CurvePoint,
      b: CurvePoint,
      c: CurvePoint,
      d: CurvePoint,
      t: number,
    ) => {
      const ab = lerp(a, b, t);
      const bc = lerp(b, c, t);
      const cd = lerp(c, d, t);
      const abc = lerp(ab, bc, t);
      const bcd = lerp(bc, cd, t);
      const abcd = lerp(abc, bcd, t);

      return {
        left: [a, ab, abc, abcd] as const,
        right: [abcd, bcd, cd, d] as const,
      };
    };

    const p0 = this.startPoint;
    const p1 = this.control1;
    const p2 = this.control2;
    const p3 = this.endPoint;

    let sub: readonly [CurvePoint, CurvePoint, CurvePoint, CurvePoint];
    if (t1 >= 1) {
      sub = [p0, p1, p2, p3];
    } else {
      sub = splitAt(p0, p1, p2, p3, t1).left;
    }

    if (t0 > 0) {
      const u = t0 / t1;
      const splitLeft = splitAt(sub[0], sub[1], sub[2], sub[3], u);
      sub = splitLeft.right;
    }

    // Keep the exact de Casteljau geometry; only carry the interpolated
    // pressure/time metadata for the new endpoints.
    const startMeta = interpolatePoint(p0, p3, t0);
    const endMeta = interpolatePoint(p0, p3, t1);
    const startPoint: CurvePoint = { x: sub[0].x, y: sub[0].y };
    const endPoint: CurvePoint = { x: sub[3].x, y: sub[3].y };
    if (typeof startMeta.pressure === 'number') {
      startPoint.pressure = startMeta.pressure;
    }
    if (typeof startMeta.time === 'number') {
      startPoint.time = startMeta.time;
    }
    if (typeof endMeta.pressure === 'number') {
      endPoint.pressure = endMeta.pressure;
    }
    if (typeof endMeta.time === 'number') {
      endPoint.time = endMeta.time;
    }
    const mapT = (t: number) =>
      this.widthTStart + (this.widthTEnd - this.widthTStart) * t;

    return new Bezier(
      startPoint,
      sub[2],
      sub[1],
      endPoint,
      this.widthAt(t0),
      this.widthAt(t1),
      mapT(t0),
      mapT(t1),
      this.widthBaseStart,
      this.widthBaseEnd,
    );
  }

  public toData(): CurveSegmentData {
    return {
      startPoint: copyPoint(this.startPoint),
      control1: copyPoint(this.control1),
      control2: copyPoint(this.control2),
      endPoint: copyPoint(this.endPoint),
      startWidth: this.startWidth,
      endWidth: this.endWidth,
      widthTStart: this.widthTStart,
      widthTEnd: this.widthTEnd,
      widthBaseStart: this.widthBaseStart,
      widthBaseEnd: this.widthBaseEnd,
    };
  }

  // Returns approximated length. Code taken from https://www.lemoda.net/maths/bezier-length/index.html.
  public length(): number {
    const steps = 10;
    let length = 0;
    let px;
    let py;

    for (let i = 0; i <= steps; i += 1) {
      const t = i / steps;
      const point = this.pointAt(t);

      if (i > 0) {
        const xdiff = point.x - (px as number);
        const ydiff = point.y - (py as number);

        length += Math.sqrt(xdiff * xdiff + ydiff * ydiff);
      }

      px = point.x;
      py = point.y;
    }

    return length;
  }
}

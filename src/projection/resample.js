import {cartesian, spherical} from "../cartesian.js";
import {
  abs,
  acos,
  asin,
  atan2,
  cos,
  epsilon,
  epsilon2,
  radians,
  sin,
  sqrt
} from "../math.js";
import {transformer} from "../transform.js";

var maxDepth = 16, // maximum depth of subdivision
    cosMinDistance = cos(30 * radians); // cos(minimum angular distance)

// Arc-length fractions at which a candidate chord's great-circle arc is sampled
// when the pixel-space metric is enabled. The half-way sample is the split
// vertex; the quarter samples catch curvature that a midpoint-only test misses.
var arcFractions = [0.25, 0.5, 0.75];

export default function resample(project, delta2, options) {
  // Also accept resample(project, options) with the options object (or the
  // transform itself) in the second argument position.
  if (delta2 != null && typeof delta2 !== "number") {
    options = delta2;
    delta2 = undefined;
  }
  // No opts: preserve the historical projection-plane behaviour and event
  // sequence exactly.
  if (options === undefined || options === null) {
    return +delta2 ? resampleLegacy(project, delta2) : resampleNone(project);
  }
  // Allow an options value that is itself the transform (matrix or function).
  if (Array.isArray(options) || typeof options === "function") {
    options = {transform: options};
  }
  return resamplePixel(project, delta2, options || {});
}

function resampleNone(project) {
  return transformer({
    point: function(x, y) {
      x = project(x, y);
      this.stream.point(x[0], x[1]);
    }
  });
}

// ---------------------------------------------------------------------------
// Legacy metric: subdivision driven by squared distance in projection space.
// Kept verbatim so the default signature and the no-opts event sequence are
// fully backward compatible.
// ---------------------------------------------------------------------------

function resampleLegacy(project, delta2) {

  function resampleLineTo(x0, y0, lambda0, a0, b0, c0, x1, y1, lambda1, a1, b1, c1, depth, stream) {
    var dx = x1 - x0,
        dy = y1 - y0,
        d2 = dx * dx + dy * dy;
    if (d2 > 4 * delta2 && depth--) {
      var a = a0 + a1,
          b = b0 + b1,
          c = c0 + c1,
          m = sqrt(a * a + b * b + c * c),
          phi2 = asin(c /= m),
          lambda2 = abs(abs(c) - 1) < epsilon || abs(lambda0 - lambda1) < epsilon ? (lambda0 + lambda1) / 2 : atan2(b, a),
          p = project(lambda2, phi2),
          x2 = p[0],
          y2 = p[1],
          dx2 = x2 - x0,
          dy2 = y2 - y0,
          dz = dy * dx2 - dx * dy2;
      if (dz * dz / d2 > delta2 // perpendicular projected distance
          || abs((dx * dx2 + dy * dy2) / d2 - 0.5) > 0.3 // midpoint close to an end
          || a0 * a1 + b0 * b1 + c0 * c1 < cosMinDistance) { // angular distance
        resampleLineTo(x0, y0, lambda0, a0, b0, c0, x2, y2, lambda2, a /= m, b /= m, c, depth, stream);
        stream.point(x2, y2);
        resampleLineTo(x2, y2, lambda2, a, b, c, x1, y1, lambda1, a1, b1, c1, depth, stream);
      }
    }
  }
  return function(stream) {
    var lambda00, x00, y00, a00, b00, c00, // first point
        lambda0, x0, y0, a0, b0, c0; // previous point

    var resampleStream = {
      point: point,
      lineStart: lineStart,
      lineEnd: lineEnd,
      polygonStart: function() { stream.polygonStart(); resampleStream.lineStart = ringStart; },
      polygonEnd: function() { stream.polygonEnd(); resampleStream.lineStart = lineStart; }
    };

    function point(x, y) {
      x = project(x, y);
      stream.point(x[0], x[1]);
    }

    function lineStart() {
      x0 = NaN;
      resampleStream.point = linePoint;
      stream.lineStart();
    }

    function linePoint(lambda, phi) {
      var c = cartesian([lambda, phi]), p = project(lambda, phi);
      resampleLineTo(x0, y0, lambda0, a0, b0, c0, x0 = p[0], y0 = p[1], lambda0 = lambda, a0 = c[0], b0 = c[1], c0 = c[2], maxDepth, stream);
      stream.point(x0, y0);
    }

    function lineEnd() {
      resampleStream.point = point;
      stream.lineEnd();
    }

    function ringStart() {
      lineStart();
      resampleStream.point = ringPoint;
      resampleStream.lineEnd = ringEnd;
    }

    function ringPoint(lambda, phi) {
      linePoint(lambda00 = lambda, phi), x00 = x0, y00 = y0, a00 = a0, b00 = b0, c00 = c0;
      resampleStream.point = linePoint;
    }

    function ringEnd() {
      resampleLineTo(x0, y0, lambda0, a0, b0, c0, x00, y00, lambda00, a00, b00, c00, maxDepth, stream);
      resampleStream.lineEnd = lineEnd;
      lineEnd();
    }

    return resampleStream;
  };
}

// ---------------------------------------------------------------------------
// Optional pixel-space metric.
//
// options:
//   transform   2x2 real linear map from projection increments (dx, dy) to
//               output-pixel increments. Accepted as a flat row-major array
//               [a, b, c, d] (M = [[a, b], [c, d]]), a nested matrix
//               [[a, b], [c, d]], an object {a, b, c, d} (or {matrix}), or a
//               function (dx, dy) => [px, py]. Rotation, shear and unequal
//               axis scales are all supported. The transform only drives the
//               subdivision decision; emitted coordinates stay the original
//               projection coordinates.
//   tolerance   maximum allowed arc-vs-chord deviation in transformed pixel
//               units (linear). Defaults to sqrt(delta2), i.e. the legacy
//               delta2 squared threshold measured in transformed space.
//   maxLength   maximum transformed chord length in pixel units; longer
//               candidate chords are subdivided.
//   maxPoints   per-polygon (or per-line) output vertex budget. When it is
//               exhausted the whole geometry is rejected and reported instead
//               of emitting a partial ring downstream.
//   onReport    optional callback receiving a failure report object. Reports
//               are also collected on the returned stream's `reports` array.
// ---------------------------------------------------------------------------

function resamplePixel(project, delta2, options) {
  var applyTransform = normalizeTransform(options.transform);
  var tolerance = resolveTolerance(options, delta2);
  var tolerance2 = tolerance * tolerance;
  var maxLength = options.maxLength != null ? +options.maxLength
      : options.maxSegmentLength != null ? +options.maxSegmentLength
      : options.maxPixelLength != null ? +options.maxPixelLength
      : options.maxSegmentPixelLength != null ? +options.maxSegmentPixelLength
      : null;
  var maxLength2 = maxLength == null ? null : maxLength * maxLength;
  var maxPoints = options.maxPoints != null ? +options.maxPoints
      : options.maxVertices != null ? +options.maxVertices
      : options.vertexBudget != null ? +options.vertexBudget
      : options.pointBudget != null ? +options.pointBudget
      : options.budget != null ? +options.budget
      : Infinity;
  var onReport = options.onReport || options.onBudgetExceeded || options.onFailure
      || options.onError || options.handleReport || null;

  return function(stream) {
    var reports = [];

    var resampleStream = {
      point: point,
      lineStart: lineStart,
      lineEnd: lineEnd,
      polygonStart: polygonStart,
      polygonEnd: polygonEnd,
      reports: reports
    };

    var inPolygon = false;
    var geometry = null; // buffered geometry currently being collected
    var ring = null; // current ring's emitted [x, y] points
    var ringIndex = -1;
    var edgeContext = {ring: -1, edge: "segment"};

    // Previous point of the current ring.
    var x0, y0, lambda0, a0, b0, c0;
    // First point of the current ring, used as the closing-edge anchor.
    var x00, y00, lambda00, a00, b00, c00;
    var hasFirst = false;

    function emitReport(report) {
      reports.push(report);
      if (onReport) onReport(report);
    }

    function beginGeometry(kind) {
      geometry = {kind: kind, rings: [], count: 0, failed: null};
      ring = null;
    }

    function beginRing() {
      ring = [];
      geometry.rings.push(ring);
      ringIndex = geometry.rings.length - 1;
      edgeContext.ring = ringIndex;
      edgeContext.edge = "segment";
      hasFirst = false;
      x0 = y0 = NaN;
    }

    function emitPoint(x, y) {
      ring.push([x, y]);
      geometry.count++;
      if (geometry.failed === null && geometry.count > maxPoints) {
        geometry.failed = {
          code: "budget-exceeded",
          budget: maxPoints,
          points: geometry.count,
          ringIndex: ringIndex,
          edge: edgeContext.edge,
          message: "resample: vertex budget " + maxPoints + " exhausted while " +
              (edgeContext.edge === "closing" ? "closing" : "resampling") +
              " ring " + ringIndex + " of " + geometry.kind + " (produced " +
              geometry.count + " vertices)"
        };
      }
    }

    // Atomically forward a completed geometry, or report and drop it whole.
    function flushGeometry() {
      var g = geometry;
      geometry = null;
      ring = null;
      if (!g) return;

      if (g.failed) {
        emitReport({
          code: g.failed.code,
          message: g.failed.message,
          budget: g.failed.budget,
          points: g.failed.points,
          ringIndex: g.failed.ringIndex,
          edge: g.failed.edge,
          kind: g.kind,
          ringCount: g.rings.length
        });
        return;
      }

      if (g.kind === "polygon") stream.polygonStart();
      for (var i = 0; i < g.rings.length; i++) {
        var r = g.rings[i];
        stream.lineStart();
        for (var j = 0; j < r.length; j++) stream.point(r[j][0], r[j][1]);
        stream.lineEnd();
      }
      if (g.kind === "polygon") stream.polygonEnd();
    }

    function polygonStart() {
      inPolygon = true;
      beginGeometry("polygon");
    }

    function polygonEnd() {
      flushGeometry();
      inPolygon = false;
      ringIndex = -1;
    }

    function lineStart() {
      if (!geometry) beginGeometry(inPolygon ? "polygon" : "line");
      beginRing();
    }

    function lineEnd() {
      // Every line inside a polygon is a closed ring: add the closing edge
      // back to the first point. Standalone lines stay open.
      if (inPolygon && hasFirst) {
        edgeContext.edge = "closing";
        resamplePixelLine(project, applyTransform, tolerance2, maxLength2,
            x0, y0, lambda0, a0, b0, c0,
            x00, y00, lambda00, a00, b00, c00,
            maxDepth, emitPoint);
        edgeContext.edge = "segment";
      }
      if (inPolygon) {
        ring = null;
      } else {
        flushGeometry();
      }
    }

    function point(lambda, phi) {
      var c = cartesian([lambda, phi]);
      var p = project(lambda, phi);
      var x = p[0], y = p[1];

      if (!hasFirst) {
        x00 = x0 = x;
        y00 = y0 = y;
        lambda00 = lambda;
        lambda0 = lambda;
        a00 = a0 = c[0];
        b00 = b0 = c[1];
        c00 = c0 = c[2];
        hasFirst = true;
        emitPoint(x, y);
        return;
      }

      resamplePixelLine(project, applyTransform, tolerance2, maxLength2,
          x0, y0, lambda0, a0, b0, c0,
          x, y, lambda, c[0], c[1], c[2],
          maxDepth, emitPoint);
      emitPoint(x, y);

      x0 = x;
      y0 = y;
      lambda0 = lambda;
      a0 = c[0];
      b0 = c[1];
      c0 = c[2];
    }

    return resampleStream;
  };
}

// Recursive binary subdivision with the pixel-space three-sample metric.
function resamplePixelLine(project, applyTransform, tolerance2, maxLength2,
    x0, y0, lambda0, a0, b0, c0,
    x1, y1, lambda1, a1, b1, c1, depth, emit) {
  if (depth <= 0) return;

  var dx = x1 - x0,
      dy = y1 - y0,
      chordPixel = applyTransform(dx, dy),
      ux = chordPixel[0],
      uy = chordPixel[1],
      u2 = ux * ux + uy * uy;

  var split = maxLength2 !== null && u2 > maxLength2;

  // Arc-length 1/4 and 3/4 samples via spherical interpolation (slerp).
  var q1 = arcProjectedPoint(project, a0, b0, c0, a1, b1, c1, arcFractions[0]);
  var q3 = arcProjectedPoint(project, a0, b0, c0, a1, b1, c1, arcFractions[2]);

  // Arc-length 1/2 sample: the same spherical midpoint construction as the
  // legacy resampler (including pole / equal-longitude handling); this is the
  // vertex emitted as the split point.
  var a = a0 + a1,
      b = b0 + b1,
      c = c0 + c1,
      m = sqrt(a * a + b * b + c * c),
      cn = c / m,
      phi2 = asin(cn),
      lambda2 = abs(abs(cn) - 1) < epsilon || abs(lambda0 - lambda1) < epsilon
          ? (lambda0 + lambda1) / 2
          : atan2(b, a),
      pm = project(lambda2, phi2),
      x2 = pm[0],
      y2 = pm[1];

  var samples = [q1, {x: x2, y: y2}, q3];
  for (var i = 0; i < samples.length; i++) {
    var s = samples[i];
    var offsetPixel = applyTransform(s.x - x0, s.y - y0);
    var vx = offsetPixel[0],
        vy = offsetPixel[1],
        error2;
    if (u2 > epsilon2) {
      // Squared perpendicular distance from the transformed arc sample to
      // the transformed candidate chord: |u x v|^2 / |u|^2.
      var cross = ux * vy - uy * vx;
      error2 = cross * cross / u2;
    } else {
      // Singular transform / zero-length transformed chord: measure from the
      // chord start as a point.
      error2 = vx * vx + vy * vy;
    }
    if (error2 > tolerance2) split = true;
  }

  if (!split) return;

  var am = a / m,
      bm = b / m,
      cm = cn;

  resamplePixelLine(project, applyTransform, tolerance2, maxLength2,
      x0, y0, lambda0, a0, b0, c0,
      x2, y2, lambda2, am, bm, cm, depth - 1, emit);
  emit(x2, y2);
  resamplePixelLine(project, applyTransform, tolerance2, maxLength2,
      x2, y2, lambda2, am, bm, cm,
      x1, y1, lambda1, a1, b1, c1, depth - 1, emit);
}

function arcProjectedPoint(project, a0, b0, c0, a1, b1, c1, t) {
  var c = slerpCartesian(a0, b0, c0, a1, b1, c1, t);
  var ll = spherical(c);
  var p = project(ll[0], ll[1]);
  return {x: p[0], y: p[1]};
}

// Great-circle interpolation at arc-length fraction t (t in [0, 1]).
function slerpCartesian(a0, b0, c0, a1, b1, c1, t) {
  var dot = a0 * a1 + b0 * b1 + c0 * c1;
  if (dot > 1) dot = 1;
  else if (dot < -1) dot = -1;
  var theta = acos(dot);
  if (theta < epsilon) {
    var x = a0 + (a1 - a0) * t,
        y = b0 + (b1 - b0) * t,
        z = c0 + (c1 - c0) * t,
        m = sqrt(x * x + y * y + z * z) || 1;
    return [x / m, y / m, z / m];
  }
  var s = sin(theta),
      w0 = sin((1 - t) * theta) / s,
      w1 = sin(t * theta) / s;
  return [
    w0 * a0 + w1 * a1,
    w0 * b0 + w1 * b1,
    w0 * c0 + w1 * c1
  ];
}

function normalizeTransform(transform) {
  if (transform == null) return identityApply;
  if (typeof transform === "function") return transform;

  var m;
  if (Array.isArray(transform)) {
    if (transform.length === 4 && typeof transform[0] === "number") {
      // Flat row-major: [a, b, c, d] <=> [[a, b], [c, d]].
      m = transform;
    } else if (transform.length === 2 && Array.isArray(transform[0]) && transform[0].length === 2) {
      m = [+transform[0][0], +transform[0][1], +transform[1][0], +transform[1][1]];
    } else {
      throw new TypeError("resample: transform must be a 2x2 matrix [a,b,c,d] or [[a,b],[c,d]], or a function (dx, dy) => [px, py]");
    }
  } else if (typeof transform === "object") {
    if (Array.isArray(transform.transform)) return normalizeTransform(transform.transform);
    if (Array.isArray(transform.matrix)) return normalizeTransform(transform.matrix);
    if (transform.a != null) {
      m = [+transform.a, transform.b == null ? 0 : +transform.b,
          transform.c == null ? 0 : +transform.c,
          transform.d == null ? 1 : +transform.d];
    } else {
      throw new TypeError("resample: transform object must be {a, b, c, d} or {transform|matrix: [...]}");
    }
  } else {
    throw new TypeError("resample: invalid transform: " + transform);
  }

  var a = m[0], b = m[1], c = m[2], d = m[3];
  return function(dx, dy) {
    return [a * dx + b * dy, c * dx + d * dy];
  };
}

function identityApply(dx, dy) {
  return [dx, dy];
}

function resolveTolerance(options, delta2) {
  var t;
  if (options.tolerance != null) t = options.tolerance;
  else if (options.pixelTolerance != null) t = options.pixelTolerance;
  else if (options.maxError != null) t = options.maxError;
  else if (options.error != null) t = options.error;
  else if (options.epsilon != null) t = options.epsilon;
  else if (options.delta != null) t = options.delta;
  else if (options.delta2 != null) t = sqrt(+options.delta2);
  else if (+delta2 > 0) t = sqrt(+delta2);
  else t = 1; // one output pixel when no threshold was supplied
  return +t;
}

// Pure inspection helper: measure the transformed arc-vs-chord deviation at
// the arc-length 1/4, 1/2 and 3/4 samples for a candidate chord. Useful for
// tests and for callers that want to audit a subdivision decision.
export function measureArc(project, lambda0, phi0, lambda1, phi1, transform) {
  var applyTransform = normalizeTransform(transform);
  var c0 = cartesian([lambda0, phi0]);
  var c1 = cartesian([lambda1, phi1]);
  var p0 = project(lambda0, phi0);
  var p1 = project(lambda1, phi1);

  var dx = p1[0] - p0[0],
      dy = p1[1] - p0[1],
      chordPixel = applyTransform(dx, dy),
      ux = chordPixel[0],
      uy = chordPixel[1],
      u2 = ux * ux + uy * uy;

  var samples = arcFractions.map(function(t) {
    var c = slerpCartesian(c0[0], c0[1], c0[2], c1[0], c1[1], c1[2], t);
    var ll = spherical(c);
    var p = project(ll[0], ll[1]);
    var offsetPixel = applyTransform(p[0] - p0[0], p[1] - p0[1]);
    var vx = offsetPixel[0],
        vy = offsetPixel[1],
        deviation2;
    if (u2 > epsilon2) {
      var cross = ux * vy - uy * vx;
      deviation2 = cross * cross / u2;
    } else {
      deviation2 = vx * vx + vy * vy;
    }
    return {
      t: t,
      lambda: ll[0],
      phi: ll[1],
      x: p[0],
      y: p[1],
      deviation: sqrt(deviation2)
    };
  });

  var maxDeviation = 0, midDeviation = 0;
  samples.forEach(function(s) {
    if (s.deviation > maxDeviation) maxDeviation = s.deviation;
    if (s.t === 0.5) midDeviation = s.deviation;
  });

  return {
    chord: {x0: p0[0], y0: p0[1], x1: p1[0], y1: p1[1], pixelLength: sqrt(u2)},
    samples: samples,
    maxDeviation: maxDeviation,
    midDeviation: midDeviation
  };
}

'use strict';

//
// Fairing plan: an immutable reference snapshot, the analytical energy
// operator and hard point constraints.
//
// Construction assembles the displacement energy matrix once and factorizes
// the fixed constraint system once:
//
//   A = L L^T                    (Cholesky of the SPD energy matrix)
//   Y = L^-1 B^T                 (constraint image, N x M)
//   Y = U Sigma V^T              (one-sided Jacobi SVD)
//
// The minimum-energy constrained displacement is
//
//   x = L^-T Y (Y^T Y)^+ r = L^-T U Sigma^-1 V^T r
//   mu = -(Y^T Y)^+ r
//
// with r the constraint right-hand side (one per environment coordinate).
// Every solve only rebuilds r from the targets and reuses L, U, Sigma, V.
// `assemblyCount` and `factorizationCount` therefore stay at 1 for the whole
// lifetime of the plan.
//
// Going through Y rather than the normal-equations Schur complement
// S = B A^-1 B^T keeps the condition number at sqrt(cond(S)), so the hard
// constraints are satisfied to (near) machine precision instead of being
// limited by a squared condition number.
//
// The reference surface, the anchor parameters, the weights and the knots are
// deep copied at construction time. Neither later mutation of the source
// spline nor any downstream transformation of a returned surface can affect
// the plan. Every returned surface is a brand new object produced by the
// original nurbs constructor from a fresh copy of the snapshot.
//

var linalg = require('./linalg');
var surfaceOperator = require('./surface-operator');

var RESIDUAL_TOLERANCE = 1e-8;
var RANK_RELATIVE_CUTOFF = 1e-10;

function isNdarrayLike (x) {
  return x && (typeof x.get === 'function' || (x.data !== undefined && x.shape !== undefined));
}

function snapshotSpline (spline) {
  if (!spline) throw new RangeError('createFairingPlan requires a spline');
  if (isNdarrayLike(spline.points)) throw new RangeError('createFairingPlan only supports nested-array control points');
  if (isNdarrayLike(spline.weights)) throw new RangeError('createFairingPlan only supports nested-array weights');
  if (isNdarrayLike(spline.knots)) throw new RangeError('createFairingPlan only supports nested-array explicit knots');

  var splineDimension = spline.splineDimension;
  if (splineDimension !== 2) throw new RangeError('createFairingPlan only supports two-parameter surfaces; got splineDimension ' + splineDimension);
  if (spline.dimension !== 3) throw new RangeError('createFairingPlan only supports three-dimensional control points; got dimension ' + spline.dimension);

  var degree = spline.degree;
  if (!degree || degree.length !== 2) throw new RangeError('createFairingPlan requires two spline degrees');
  for (var d = 0; d < 2; d++) {
    if (degree[d] !== 2 && degree[d] !== 3) throw new RangeError('createFairingPlan only supports degrees 2 or 3; got ' + degree[d] + ' in dimension ' + (d + 1));
  }

  var boundary = spline.boundary;
  if (!boundary || boundary.length !== 2) throw new RangeError('createFairingPlan requires two boundary modes');
  for (d = 0; d < 2; d++) {
    if (boundary[d] !== 'clamped') throw new RangeError('createFairingPlan only supports explicitly clamped open boundaries; got ' + boundary[d] + ' in dimension ' + (d + 1));
  }

  var points = spline.points;
  var weights = spline.weights;
  var knots = spline.knots;
  if (!Array.isArray(points) || points.length === 0) throw new RangeError('createFairingPlan requires nested-array control points');
  if (!Array.isArray(weights) || weights.length === 0) throw new RangeError('createFairingPlan requires an explicit nested weight array');
  if (!Array.isArray(knots) || knots.length !== 2) throw new RangeError('createFairingPlan requires explicit knots for both directions');

  var nU = points.length;
  var nV = Array.isArray(points[0]) ? points[0].length : 0;
  if (nU < degree[0] + 1 || nV < degree[1] + 1) throw new RangeError('createFairingPlan requires at least degree + 1 control points per direction');
  if (nU * nV > 128) throw new RangeError('createFairingPlan supports at most 128 control points; got ' + (nU * nV));
  if (weights.length !== nU) throw new RangeError('createFairingPlan requires a weight array matching the control net');
  if (!Array.isArray(weights[0]) || weights[0].length !== nV) throw new RangeError('createFairingPlan requires a weight array matching the control net');

  var snapshotPoints = [];
  var snapshotWeights = [];
  for (var i = 0; i < nU; i++) {
    if (!Array.isArray(points[i]) || points[i].length !== nV) throw new RangeError('createFairingPlan requires a rectangular control net');
    snapshotPoints[i] = [];
    snapshotWeights[i] = [];
    for (var j = 0; j < nV; j++) {
      var pt = points[i][j];
      if (!pt || pt.length !== 3) throw new RangeError('createFairingPlan requires three-dimensional control points');
      for (var c = 0; c < 3; c++) {
        if (!isFinite(pt[c])) throw new RangeError('createFairingPlan control point coordinate is not finite');
        if (Math.abs(pt[c]) > 10) throw new RangeError('createFairingPlan control point coordinate ' + pt[c] + ' exceeds 10 in absolute value');
      }
      var w = weights[i][j];
      if (!isFinite(w)) throw new RangeError('createFairingPlan weight is not finite');
      if (!(w >= 0.1) || !(w <= 10)) throw new RangeError('createFairingPlan weight ' + w + ' is outside [0.1, 10]');
      snapshotPoints[i][j] = [pt[0], pt[1], pt[2]];
      snapshotWeights[i][j] = w;
    }
  }

  var snapshotKnots = [];
  for (d = 0; d < 2; d++) {
    var k = knots[d];
    if (!Array.isArray(k)) throw new RangeError('createFairingPlan requires explicit knots in both directions');
    var size = d === 0 ? nU : nV;
    var expected = degree[d] + size + 1;
    if (k.length !== expected) throw new RangeError('createFairingPlan expected ' + expected + ' knots in dimension ' + (d + 1) + ' but got ' + k.length);
    snapshotKnots[d] = [];
    for (i = 0; i < k.length; i++) {
      if (!isFinite(k[i])) throw new RangeError('createFairingPlan knot value is not finite');
      if (Math.abs(k[i]) > 10) throw new RangeError('createFairingPlan knot value ' + k[i] + ' exceeds 10 in absolute value');
      snapshotKnots[d][i] = k[i];
    }
    for (i = 1; i <= degree[d]; i++) {
      if (snapshotKnots[d][i] !== snapshotKnots[d][0]) throw new RangeError('createFairingPlan requires a clamped start in dimension ' + (d + 1));
      if (snapshotKnots[d][k.length - 1 - i] !== snapshotKnots[d][k.length - 1]) throw new RangeError('createFairingPlan requires a clamped end in dimension ' + (d + 1));
    }
    var lo = snapshotKnots[d][degree[d]];
    var hi = snapshotKnots[d][size];
    if (!(hi > lo)) throw new RangeError('createFairingPlan requires a nonempty parameter domain in dimension ' + (d + 1));
    // Knots must be nondecreasing and the full support must be clamped.
    for (i = 1; i < k.length; i++) {
      if (snapshotKnots[d][i] < snapshotKnots[d][i - 1]) throw new RangeError('createFairingPlan requires nondecreasing knots in dimension ' + (d + 1));
    }
    // The requirement is about the nonzero knot spans of the reference domain.
    // Knot repeats at the clamped ends are not intervals and are allowed.
    for (i = 0; i + 1 < k.length; i++) {
      if (snapshotKnots[d][i] === snapshotKnots[d][i + 1]) continue;
      if (snapshotKnots[d][i] >= lo && snapshotKnots[d][i + 1] <= hi) {
        if (!(snapshotKnots[d][i + 1] - snapshotKnots[d][i] >= 1e-3)) {
          throw new RangeError('createFairingPlan requires knot intervals of at least 1e-3 in dimension ' + (d + 1));
        }
      }
    }
    for (i = degree[d] + 1; i < size; i++) {
      if (snapshotKnots[d][i] === snapshotKnots[d][i - 1]) throw new RangeError('createFairingPlan requires locally single interior knots in dimension ' + (d + 1));
    }
  }

  return {
    points: snapshotPoints,
    weights: snapshotWeights,
    knots: snapshotKnots,
    degree: [degree[0], degree[1]],
    size: [nU, nV],
    boundary: ['clamped', 'clamped'],
    domain: [
      [snapshotKnots[0][degree[0]], snapshotKnots[0][nU]],
      [snapshotKnots[1][degree[1]], snapshotKnots[1][nV]]
    ]
  };
}

function validateAnchors (anchors, domain) {
  if (!Array.isArray(anchors)) throw new RangeError('createFairingPlan requires an anchors array');
  if (anchors.length < 1 || anchors.length > 32) throw new RangeError('createFairingPlan requires between 1 and 32 anchors; got ' + anchors.length);
  var out = [];
  for (var i = 0; i < anchors.length; i++) {
    var a = anchors[i];
    if (!a || a.length !== 2) throw new RangeError('createFairingPlan anchor ' + i + ' must be a [u, v] pair');
    for (var d = 0; d < 2; d++) {
      var t = a[d];
      if (!isFinite(t)) throw new RangeError('createFairingPlan anchor ' + i + ' parameter is not finite');
      if (Math.abs(t) > 10) throw new RangeError('createFairingPlan anchor ' + i + ' parameter ' + t + ' exceeds 10 in absolute value');
      if (t < domain[d][0] || t > domain[d][1]) throw new RangeError('createFairingPlan anchor ' + i + ' parameter ' + t + ' is outside the reference domain [' + domain[d][0] + ', ' + domain[d][1] + ']');
    }
    out.push([a[0], a[1]]);
  }
  return out;
}

function createFairingPlan (sourceSpline, options) {
  if (!options || typeof options !== 'object') throw new RangeError('createFairingPlan requires an options object');

  var snapshot = snapshotSpline(sourceSpline);
  var anchors = validateAnchors(options.anchors, snapshot.domain);

  var lambda = options.lambda;
  if (lambda === undefined || lambda === null) throw new RangeError('createFairingPlan requires an explicit lambda');
  if (!isFinite(lambda) || !(lambda >= 1e-5) || !(lambda <= 1)) throw new RangeError('createFairingPlan lambda ' + lambda + ' is outside [1e-5, 1]');
  snapshot.lambda = lambda;

  var operator;
  try {
    operator = surfaceOperator.createSurfaceOperator(snapshot);
  } catch (e) {
    if (e instanceof RangeError) throw e;
    throw new RangeError('createFairingPlan could not assemble the reference operator: ' + (e && e.message ? e.message : e));
  }

  var N = operator.controlCount;
  var M = anchors.length;
  var A = operator.energyMatrix;

  // --- one-time factorization (assemblyCount = factorizationCount = 1) ---
  // The energy matrix is symmetric positive definite for a regular reference
  // surface; a numerical breakdown here is reported per-solve as
  // `numerical_failure`, not thrown, so the fixed plan object is always usable.
  var L = null;
  var Y = null;
  var svd = null;
  var retained = [];
  var factorOK = false;
  var B = null;
  var BT = null;
  try {
    L = linalg.choleskyFactor(A, N);

    // Constraint matrix B (M x N): reference rational basis coefficients at
    // each anchor. Duplicate and linearly dependent rows are accepted.
    B = new Float64Array(M * N);
    BT = new Float64Array(N * M);
    for (var i = 0; i < M; i++) {
      var row = operator.evaluateBasisRow(anchors[i][0], anchors[i][1]);
      var norm = 0;
      for (var j = 0; j < N; j++) {
        var bv = row[j];
        B[i * N + j] = bv;
        BT[j * M + i] = bv;
        norm = Math.max(norm, Math.abs(bv));
      }
      if (!(norm > 1e-14)) throw new RangeError('createFairingPlan contains a zero constraint row');
    }

    // Y = L^-1 B^T (N x M), then its one-sided Jacobi SVD.
    Y = linalg.forwardSolve(L, N, BT, M);
    svd = linalg.jacobiSVD(Y, N, M);

    var svdCount = svd.sigma.length;
    var sigmaMax = 0;
    for (i = 0; i < svdCount; i++) sigmaMax = Math.max(sigmaMax, svd.sigma[i]);
    var cutoff = sigmaMax > 0 ? sigmaMax * RANK_RELATIVE_CUTOFF : Infinity;
    retained = [];
    for (i = 0; i < svdCount; i++) if (svd.sigma[i] > cutoff) retained.push(i);

    factorOK = sigmaMax > 0;
    for (i = 0; i < N * N; i++) if (!isFinite(L[i])) factorOK = false;
    for (i = 0; i < N * M; i++) if (!isFinite(Y[i])) factorOK = false;
  } catch (e) {
    if (e instanceof RangeError) throw e;
    factorOK = false;
  }

  var factorizationCount = 1;

  function buildSurface (displacement) {
    var nurbs = require('../../nurbs');
    var points = [];
    var weightsN = [];
    var nU = snapshot.size[0];
    var nV = snapshot.size[1];
    for (var a = 0; a < nU; a++) {
      points[a] = [];
      weightsN[a] = [];
      for (var b = 0; b < nV; b++) {
        var idx = a * nV + b;
        var p0 = snapshot.points[a][b];
        points[a][b] = [
          p0[0] + displacement[idx * 3],
          p0[1] + displacement[idx * 3 + 1],
          p0[2] + displacement[idx * 3 + 2]
        ];
        weightsN[a][b] = snapshot.weights[a][b];
      }
    }
    return nurbs({
      points: points,
      weights: weightsN,
      degree: [snapshot.degree[0], snapshot.degree[1]],
      knots: [snapshot.knots[0].slice(), snapshot.knots[1].slice()],
      boundary: ['clamped', 'clamped']
    });
  }

  // Solve the M x M singular system Y^T Y mu = -r through the retained SVD
  // directions. Returns {x: N, mu: M}. `r` is mutated by nothing.
  function solveCoordinate (r) {
    var x = new Float64Array(N);
    var mu = new Float64Array(M);
    var w = new Float64Array(N);
    var p, j, i, t;
    for (var e = 0; e < retained.length; e++) {
      j = retained[e];
      var vj = svd.V[j];
      t = 0;
      for (i = 0; i < M; i++) t += vj[i] * r[i];
      var alpha = t / svd.sigma[j];
      var uj = svd.Ucolumns[j];
      for (p = 0; p < N; p++) w[p] += alpha * uj[p];
      var beta = -t / (svd.sigma[j] * svd.sigma[j]);
      for (i = 0; i < M; i++) mu[i] += beta * vj[i];
    }
    // x = L^-T w
    var X = linalg.backSolveTranspose(L, N, w, 1);
    for (i = 0; i < N; i++) x[i] = X[i];
    return { x: x, mu: mu };
  }

  function solve (targets) {
    if (!Array.isArray(targets)) throw new RangeError('solve expects targets as an array of [x, y, z]');
    if (targets.length !== M) throw new RangeError('solve expected ' + M + ' target rows; got ' + targets.length);

    var r = new Float64Array(M * 3);
    for (var i = 0; i < M; i++) {
      var target = targets[i];
      if (!target || target.length !== 3) throw new RangeError('target row ' + i + ' must have three coordinates');
      for (var c = 0; c < 3; c++) {
        var value = target[c];
        if (!isFinite(value)) throw new RangeError('target row ' + i + ' coordinate is not finite');
        if (Math.abs(value) > 10) throw new RangeError('target row ' + i + ' coordinate ' + value + ' exceeds 10 in absolute value');
      }
      var ref = operator.evaluateReference(anchors[i][0], anchors[i][1]);
      r[i * 3] = target[0] - ref[0];
      r[i * 3 + 1] = target[1] - ref[1];
      r[i * 3 + 2] = target[2] - ref[2];
    }

    var x = [];
    var mu = [];
    var finite = factorOK;
    for (c = 0; c < 3; c++) {
      var rc = new Float64Array(M);
      for (i = 0; i < M; i++) rc[i] = r[i * 3 + c];
      var sol = solveCoordinate(rc);
      x.push(sol.x);
      mu.push(sol.mu);
      for (i = 0; i < N; i++) if (!isFinite(sol.x[i])) finite = false;
      for (i = 0; i < M; i++) if (!isFinite(sol.mu[i])) finite = false;
    }
    if (!finite) {
      return failure('numerical_failure');
    }

    var displacement = new Float64Array(N * 3);
    for (i = 0; i < N; i++) {
      displacement[i * 3] = x[0][i];
      displacement[i * 3 + 1] = x[1][i];
      displacement[i * 3 + 2] = x[2][i];
    }

    // Actual position residual at each anchor, evaluated from B x - r (not a
    // scaled or otherwise reported quantity).
    var constraintResidual = 0;
    for (i = 0; i < M; i++) {
      for (c = 0; c < 3; c++) {
        var bx = 0;
        for (j = 0; j < N; j++) bx += B[i * N + j] * x[c][j];
        var res = Math.abs(bx - r[i * 3 + c]);
        if (res > constraintResidual) constraintResidual = res;
      }
    }

    // Stationarity residual ||A x + B^T mu||_inf / max(1, ||A x||_inf, ||B^T mu||_inf)
    var Ax = new Float64Array(N * 3);
    var Btmu = new Float64Array(N * 3);
    for (c = 0; c < 3; c++) {
      for (i = 0; i < N; i++) {
        var acc = 0;
        for (j = 0; j < N; j++) acc += A[i * N + j] * x[c][j];
        Ax[i * 3 + c] = acc;
        acc = 0;
        for (j = 0; j < M; j++) acc += B[j * N + i] * mu[c][j];
        Btmu[i * 3 + c] = acc;
      }
    }
    var stationarityResidual = 0;
    var scaleAx = 0;
    var scaleBt = 0;
    for (i = 0; i < N * 3; i++) {
      var delta = Math.abs(Ax[i] + Btmu[i]);
      if (delta > stationarityResidual) stationarityResidual = delta;
      scaleAx = Math.max(scaleAx, Math.abs(Ax[i]));
      scaleBt = Math.max(scaleBt, Math.abs(Btmu[i]));
    }
    stationarityResidual /= Math.max(1, scaleAx, scaleBt);

    var energy = 0;
    for (c = 0; c < 3; c++) {
      for (i = 0; i < N; i++) energy += x[c][i] * Ax[i * 3 + c];
    }
    if (!isFinite(energy)) energy = null;

    if (!(constraintResidual <= RESIDUAL_TOLERANCE)) {
      return {
        status: 'inconsistent',
        surface: null,
        energy: null,
        constraintResidual: constraintResidual,
        stationarityResidual: stationarityResidual
      };
    }
    if (!(stationarityResidual <= RESIDUAL_TOLERANCE)) {
      // Never report success on a stagnated / non-convergent solution.
      return {
        status: 'numerical_failure',
        surface: null,
        energy: energy,
        constraintResidual: constraintResidual,
        stationarityResidual: stationarityResidual
      };
    }

    return {
      status: 'ok',
      surface: buildSurface(displacement),
      energy: energy,
      constraintResidual: constraintResidual,
      stationarityResidual: stationarityResidual
    };
  }

  function failure (status) {
    return {
      status: status,
      surface: null,
      energy: null,
      constraintResidual: null,
      stationarityResidual: null
    };
  }

  var plan = {
    solve: solve
  };
  Object.defineProperty(plan, 'assemblyCount', { get: function () { return 1; }, enumerable: true });
  Object.defineProperty(plan, 'factorizationCount', { get: function () { return factorizationCount; }, enumerable: true });
  return plan;
}

module.exports = {
  createFairingPlan: createFairingPlan
};

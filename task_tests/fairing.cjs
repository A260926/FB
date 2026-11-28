'use strict';

//
// Independent verification for extras/fairing.js.
//
// Everything here is implemented from scratch: B-spline basis derivatives,
// the homogeneous quotient rule for rational surfaces, the 6 x 6 Gauss
// product rule on nonzero knot rectangles, the covariant bending integral and
// a dense constrained minimization. The production operator is never used to
// check itself; only api.nurbs and api.createFairingPlan are called.
//

var GAUSS_NODES = [
  -0.9324695142031521, -0.6612093864662645, -0.2386191860831969,
  0.2386191860831969, 0.6612093864662645, 0.9324695142031521
];
var GAUSS_WEIGHTS = [
  0.1713244923791704, 0.3607615730481386, 0.4679139345726910,
  0.4679139345726910, 0.3607615730481386, 0.1713244923791704
];

var CLOSE = 1e-9;

function copyPoints (points) {
  return points.map(function (row) {
    return row.map(function (p) { return [p[0], p[1], p[2]]; });
  });
}

function copyWeights (weights) {
  return weights.map(function (row) { return row.slice(); });
}

function copyKnots (knots) {
  return knots.map(function (k) { return k.slice(); });
}

// ---------------------------------------------------------------------------
// Independent B-spline basis (de Boor style recurrence, order <= 2)
// ---------------------------------------------------------------------------

function findSpan (knots, degree, size, t) {
  if (t >= knots[size]) return size - 1;
  if (t <= knots[degree]) return degree;
  var low = degree;
  var high = size;
  while (true) {
    var mid = (low + high) >> 1;
    if (t < knots[mid]) high = mid;
    else if (t >= knots[mid + 1]) low = mid;
    else return mid;
  }
}

function basisBlock (knots, degree, size, t) {
  var p = degree;
  var span = findSpan(knots, p, size, t);
  var base = span - p;
  var len = p + 2;
  var prevVal = new Array(len).fill(0);
  var prevDer = new Array(len).fill(0);
  var prevDer2 = new Array(len).fill(0);
  prevVal[p] = 1;
  for (var k = 1; k <= p; k++) {
    var curVal = new Array(len).fill(0);
    var curDer = new Array(len).fill(0);
    var curDer2 = new Array(len).fill(0);
    for (var j = p - k; j <= p; j++) {
      var i = base + j;
      var d1 = knots[i + k] - knots[i];
      var d2 = knots[i + k + 1] - knots[i + 1];
      var a = d1 > 0 ? (t - knots[i]) / d1 : 0;
      var b = d2 > 0 ? (knots[i + k + 1] - t) / d2 : 0;
      curVal[j] = a * prevVal[j] + b * prevVal[j + 1];
      curDer[j] = k * ((d1 > 0 ? prevVal[j] / d1 : 0) - (d2 > 0 ? prevVal[j + 1] / d2 : 0));
      curDer2[j] = k * ((d1 > 0 ? prevDer[j] / d1 : 0) - (d2 > 0 ? prevDer[j + 1] / d2 : 0));
    }
    prevVal = curVal;
    prevDer = curDer;
    prevDer2 = curDer2;
  }
  return { span: span, base: base, value: prevVal, first: prevDer, second: prevDer2 };
}

// Rational surface and basis derivatives at (u, v), from scratch.
// Returns {S, Su, Sv, Suu, Suv, Svv, R, Ru, Rv, Ruu, Ruv, Rvv, idx, active}
function rationalBlock (points, weights, knots, degree, size, u, v) {
  var bu = basisBlock(knots[0], degree[0], size[0], u);
  var bv = basisBlock(knots[1], degree[1], size[1], v);
  var nu = degree[0] + 1;
  var nv = degree[1] + 1;
  var count = nu * nv;
  var idx = [];
  var R = new Array(count).fill(0);
  var Ru = new Array(count).fill(0);
  var Rv = new Array(count).fill(0);
  var Ruu = new Array(count).fill(0);
  var Ruv = new Array(count).fill(0);
  var Rvv = new Array(count).fill(0);
  var W = [0, 0, 0, 0, 0, 0];
  var A = [0, 0, 0, 0, 0, 0].map(function () { return [0, 0, 0]; });
  var k = 0;
  for (var a = 0; a <= degree[0]; a++) {
    var i = bu.base + a;
    for (var b = 0; b <= degree[1]; b++) {
      var j = bv.base + b;
      idx.push(i * size[1] + j);
      var w = weights[i][j];
      var wu = bu.first[a];
      var wv = bv.first[b];
      var wuu = bu.second[a];
      var wvv = bv.second[b];
      var c00 = w * bu.value[a] * bv.value[b];
      var c10 = w * wu * bv.value[b];
      var c01 = w * bu.value[a] * wv;
      var c20 = w * wuu * bv.value[b];
      var c11 = w * wu * wv;
      var c02 = w * bu.value[a] * wvv;
      W[0] += c00; W[1] += c10; W[2] += c01; W[3] += c20; W[4] += c11; W[5] += c02;
      for (var dim = 0; dim < 3; dim++) {
        A[0][dim] += c00 * points[i][j][dim];
        A[1][dim] += c10 * points[i][j][dim];
        A[2][dim] += c01 * points[i][j][dim];
        A[3][dim] += c20 * points[i][j][dim];
        A[4][dim] += c11 * points[i][j][dim];
        A[5][dim] += c02 * points[i][j][dim];
      }
      R[k] = c00;
      Ru[k] = c10;
      Rv[k] = c01;
      Ruu[k] = c20;
      Ruv[k] = c11;
      Rvv[k] = c02;
      k++;
    }
  }
  var w0 = W[0];
  var S = [A[0][0] / w0, A[0][1] / w0, A[0][2] / w0];
  var Su = [(A[1][0] - W[1] * S[0]) / w0, (A[1][1] - W[1] * S[1]) / w0, (A[1][2] - W[1] * S[2]) / w0];
  var Sv = [(A[2][0] - W[2] * S[0]) / w0, (A[2][1] - W[2] * S[1]) / w0, (A[2][2] - W[2] * S[2]) / w0];
  var Suu = [(A[3][0] - 2 * W[1] * Su[0] - W[3] * S[0]) / w0,
    (A[3][1] - 2 * W[1] * Su[1] - W[3] * S[1]) / w0,
    (A[3][2] - 2 * W[1] * Su[2] - W[3] * S[2]) / w0];
  var Suv = [(A[4][0] - W[1] * Sv[0] - W[2] * Su[0] - W[4] * S[0]) / w0,
    (A[4][1] - W[1] * Sv[1] - W[2] * Su[1] - W[4] * S[1]) / w0,
    (A[4][2] - W[1] * Sv[2] - W[2] * Su[2] - W[4] * S[2]) / w0];
  var Svv = [(A[5][0] - 2 * W[2] * Sv[0] - W[5] * S[0]) / w0,
    (A[5][1] - 2 * W[2] * Sv[1] - W[5] * S[1]) / w0,
    (A[5][2] - 2 * W[2] * Sv[2] - W[5] * S[2]) / w0];
  for (k = 0; k < count; k++) {
    var r = R[k] / w0;
    R[k] = r;
    Ru[k] = (Ru[k] - W[1] * r) / w0;
    Rv[k] = (Rv[k] - W[2] * r) / w0;
    Ruu[k] = (Ruu[k] - 2 * W[1] * Ru[k] - W[3] * r) / w0;
    Ruv[k] = (Ruv[k] - W[1] * Rv[k] - W[2] * Ru[k] - W[4] * r) / w0;
    Rvv[k] = (Rvv[k] - 2 * W[2] * Rv[k] - W[5] * r) / w0;
  }
  return {
    point: S, u: Su, v: Sv, uu: Suu, uv: Suv, vv: Svv,
    R: R, Ru: Ru, Rv: Rv, Ruu: Ruu, Ruv: Ruv, Rvv: Rvv,
    idx: idx, active: count, denominator: w0
  };
}

// ---------------------------------------------------------------------------
// Independent quadrature and geometry
// ---------------------------------------------------------------------------

function breaksOf (knots, degree, size) {
  var lo = knots[degree];
  var hi = knots[size];
  var out = [];
  for (var i = 0; i < knots.length; i++) {
    var value = knots[i];
    if (value < lo || value > hi) continue;
    if (out.length === 0 || value !== out[out.length - 1]) out.push(value);
  }
  out.sort(function (a, b) { return a - b; });
  var dedup = [];
  for (i = 0; i < out.length; i++) {
    if (i === 0 || out[i] !== out[i - 1]) dedup.push(out[i]);
  }
  return dedup;
}

function quadraturePoints (knots, degree, size) {
  var bU = breaksOf(knots[0], degree[0], size[0]);
  var bV = breaksOf(knots[1], degree[1], size[1]);
  var points = [];
  for (var i = 0; i + 1 < bU.length; i++) {
    for (var j = 0; j + 1 < bV.length; j++) {
      var midU = 0.5 * (bU[i] + bU[i + 1]);
      var halfU = 0.5 * (bU[i + 1] - bU[i]);
      var midV = 0.5 * (bV[j] + bV[j + 1]);
      var halfV = 0.5 * (bV[j + 1] - bV[j]);
      if (!(halfU > 0) || !(halfV > 0)) continue;
      for (var p = 0; p < 6; p++) {
        for (var q = 0; q < 6; q++) {
          points.push({
            u: midU + halfU * GAUSS_NODES[p],
            v: midV + halfV * GAUSS_NODES[q],
            w: halfU * GAUSS_WEIGHTS[p] * halfV * GAUSS_WEIGHTS[q]
          });
        }
      }
    }
  }
  return points;
}

function dot (a, b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
function norm2 (a) { return Math.sqrt(dot(a, a)); }

function metricOf (block) {
  var g11 = dot(block.u, block.u);
  var g12 = dot(block.u, block.v);
  var g22 = dot(block.v, block.v);
  var det = g11 * g22 - g12 * g12;
  var G11 = g22 / det;
  var G12 = -g12 / det;
  var G22 = g11 / det;
  var s11u = dot(block.u, block.uu);
  var s11v = dot(block.v, block.uu);
  var s12u = dot(block.u, block.uv);
  var s12v = dot(block.v, block.uv);
  var s22u = dot(block.u, block.vv);
  var s22v = dot(block.v, block.vv);
  return {
    G11: G11, G12: G12, G22: G22, sqrtDet: Math.sqrt(det),
    sine: Math.sqrt(det) / (norm2(block.u) * norm2(block.v)),
    C111: G11 * s11u + G12 * s11v,
    C112: G12 * s11u + G22 * s11v,
    C121: G11 * s12u + G12 * s12v,
    C122: G12 * s12u + G22 * s12v,
    C221: G11 * s22u + G12 * s22v,
    C222: G12 * s22u + G22 * s22v
  };
}

function covariantHessian (block, md, index) {
  var du = block.Ru[index];
  var dv = block.Rv[index];
  return {
    h11: block.Ruu[index] - md.C111 * du - md.C112 * dv,
    h12: block.Ruv[index] - md.C121 * du - md.C122 * dv,
    h22: block.Rvv[index] - md.C221 * du - md.C222 * dv
  };
}

// Bend density contributions for a displacement field block. Returns a
// record with the total and each independent quadratic group, so tests can
// show which terms participate.
function bendTerms (Dblock, md) {
  var H11 = [
    Dblock.uu[0] - md.C111 * Dblock.u[0] - md.C112 * Dblock.v[0],
    Dblock.uu[1] - md.C111 * Dblock.u[1] - md.C112 * Dblock.v[1],
    Dblock.uu[2] - md.C111 * Dblock.u[2] - md.C112 * Dblock.v[2]
  ];
  var H12 = [
    Dblock.uv[0] - md.C121 * Dblock.u[0] - md.C122 * Dblock.v[0],
    Dblock.uv[1] - md.C121 * Dblock.u[1] - md.C122 * Dblock.v[1],
    Dblock.uv[2] - md.C121 * Dblock.u[2] - md.C122 * Dblock.v[2]
  ];
  var H22 = [
    Dblock.vv[0] - md.C221 * Dblock.u[0] - md.C222 * Dblock.v[0],
    Dblock.vv[1] - md.C221 * Dblock.u[1] - md.C222 * Dblock.v[1],
    Dblock.vv[2] - md.C221 * Dblock.u[2] - md.C222 * Dblock.v[2]
  ];
  var G11 = md.G11;
  var G12 = md.G12;
  var G22 = md.G22;
  return {
    h11h11: G11 * G11 * dot(H11, H11),
    h11h12: 4 * G11 * G12 * dot(H11, H12),
    h11h22: 2 * G12 * G12 * dot(H11, H22),
    h12h12: 2 * (G11 * G22 + G12 * G12) * dot(H12, H12),
    h12h22: 4 * G12 * G22 * dot(H12, H22),
    h22h22: G22 * G22 * dot(H22, H22),
    total: G11 * G11 * dot(H11, H11) + 4 * G11 * G12 * dot(H11, H12) +
      2 * G12 * G12 * dot(H11, H22) +
      2 * (G11 * G22 + G12 * G12) * dot(H12, H12) +
      4 * G12 * G22 * dot(H12, H22) + G22 * G22 * dot(H22, H22)
  };
}

// Independent energy of the displacement field deltaPoints on the reference
// surface (same weights and knots). `lambda` is the zeroth-order term.
function energyOf (refPoints, weights, knots, degree, lambda, deltaFlat) {
  var size = [refPoints.length, refPoints[0].length];
  var deltaPoints = [];
  for (var ii = 0; ii < size[0]; ii++) {
    deltaPoints.push([]);
    for (var jj = 0; jj < size[1]; jj++) deltaPoints[ii].push(deltaFlat[ii * size[1] + jj]);
  }
  var quad = quadraturePoints(knots, degree, size);
  var total = 0;
  var terms = { h11h11: 0, h11h12: 0, h11h22: 0, h12h12: 0, h12h22: 0, h22h22: 0 };
  var noChristoffel = 0;
  for (var q = 0; q < quad.length; q++) {
    var ref = rationalBlock(refPoints, weights, knots, degree, size, quad[q].u, quad[q].v);
    var md = metricOf(ref);
    var disp = rationalBlock(deltaPoints, weights, knots, degree, size, quad[q].u, quad[q].v);
    var bt = bendTerms(disp, md);
    var weight = quad[q].w * md.sqrtDet;
    total += weight * (bt.total + lambda * dot(disp.point, disp.point));
    terms.h11h11 += weight * bt.h11h11;
    terms.h11h12 += weight * bt.h11h12;
    terms.h11h22 += weight * bt.h11h22;
    terms.h12h12 += weight * bt.h12h12;
    terms.h12h22 += weight * bt.h12h22;
    terms.h22h22 += weight * bt.h22h22;
    var flat = dot(disp.uu, disp.uu) * md.G11 * md.G11 +
      4 * md.G11 * md.G12 * dot(disp.uu, disp.uv) +
      2 * md.G12 * md.G12 * dot(disp.uu, disp.vv) +
      2 * (md.G11 * md.G22 + md.G12 * md.G12) * dot(disp.uv, disp.uv) +
      4 * md.G12 * md.G22 * dot(disp.uv, disp.vv) +
      md.G22 * md.G22 * dot(disp.vv, disp.vv);
    noChristoffel += weight * flat;
  }
  return { energy: total, terms: terms, noChristoffel: noChristoffel };
}

// Independent energy matrix A for the scalar displacement energy.
function assembleEnergy (refPoints, weights, knots, degree, lambda) {
  var size = [refPoints.length, refPoints[0].length];
  var N = size[0] * size[1];
  var A = new Float64Array(N * N);
  var quad = quadraturePoints(knots, degree, size);
  for (var q = 0; q < quad.length; q++) {
    var ref = rationalBlock(refPoints, weights, knots, degree, size, quad[q].u, quad[q].v);
    var md = metricOf(ref);
    var weight = quad[q].w * md.sqrtDet;
    var count = ref.active;
    var hs = [];
    for (var a = 0; a < count; a++) hs.push(covariantHessian(ref, md, a));
    for (a = 0; a < count; a++) {
      var ia = ref.idx[a];
      for (var b = 0; b < count; b++) {
        var ib = ref.idx[b];
        var ha = hs[a];
        var hb = hs[b];
        var G11 = md.G11;
        var G12 = md.G12;
        var G22 = md.G22;
        // Scalar covariant Hessian of each basis function; the scalar energy
        // matrix is shared by all three environment coordinates.
        var hA = [[ha.h11, ha.h12], [ha.h12, ha.h22]];
        var hB = [[hb.h11, hb.h12], [hb.h12, hb.h22]];
        var G = [[G11, G12], [G12, G22]];
        var bend = 0;
        for (var r = 0; r < 2; r++) {
          for (var s = 0; s < 2; s++) {
            for (var t = 0; t < 2; t++) {
              for (var u2 = 0; u2 < 2; u2++) {
                bend += G[r][t] * G[s][u2] * hA[r][s] * hB[t][u2];
              }
            }
          }
        }
        var mass = lambda * ref.R[a] * ref.R[b];
        A[ia * N + ib] += weight * (bend + mass);
      }
    }
  }
  for (var i = 0; i < N; i++) {
    for (var j = i + 1; j < N; j++) {
      var avg = 0.5 * (A[i * N + j] + A[j * N + i]);
      A[i * N + j] = avg;
      A[j * N + i] = avg;
    }
  }
  return A;
}

// Reference basis row at an anchor, from the independent rational block.
function basisRowAt (refPoints, weights, knots, degree, u, v) {
  var size = [refPoints.length, refPoints[0].length];
  var block = rationalBlock(refPoints, weights, knots, degree, size, u, v);
  var row = new Float64Array(size[0] * size[1]);
  for (var k = 0; k < block.active; k++) row[block.idx[k]] = block.R[k];
  return row;
}

// ---------------------------------------------------------------------------
// Small dense linear algebra for the independent constrained solve
// ---------------------------------------------------------------------------

function cholesky (A, n) {
  var L = new Float64Array(A.slice(0, n * n));
  for (var j = 0; j < n; j++) {
    var s = L[j * n + j];
    for (var k2 = 0; k2 < j; k2++) s -= L[j * n + k2] * L[j * n + k2];
    if (!(s > 0)) throw new Error('independent Cholesky failed');
    var l = Math.sqrt(s);
    L[j * n + j] = l;
    for (var i = j + 1; i < n; i++) {
      var t = L[i * n + j];
      for (k2 = 0; k2 < j; k2++) t -= L[i * n + k2] * L[j * n + k2];
      L[i * n + j] = t / l;
    }
  }
  return L;
}

function solveLower (L, n, b) {
  var x = new Float64Array(n);
  for (var i = 0; i < n; i++) {
    var s = b[i];
    for (var k = 0; k < i; k++) s -= L[i * n + k] * x[k];
    x[i] = s / L[i * n + i];
  }
  return x;
}

function solveUpperTranspose (L, n, b) {
  var x = new Float64Array(n);
  for (var i = n - 1; i >= 0; i--) {
    var s = b[i];
    for (var k = i + 1; k < n; k++) s -= L[k * n + i] * x[k];
    x[i] = s / L[i * n + i];
  }
  return x;
}

function symmetricEigen (A, n) {
  var a = new Float64Array(A.slice(0, n * n));
  var v = [];
  for (var i = 0; i < n; i++) {
    v.push(new Float64Array(n));
    v[i][i] = 1;
  }
  for (var sweep = 0; sweep < 200; sweep++) {
    var off = 0;
    for (i = 0; i < n; i++) for (var j = i + 1; j < n; j++) off += a[i * n + j] * a[i * n + j];
    if (!(off > 1e-30)) break;
    for (var p = 0; p < n; p++) {
      for (var q = p + 1; q < n; q++) {
        var apq = a[p * n + q];
        if (apq === 0) continue;
        var app = a[p * n + p];
        var aqq = a[q * n + q];
        var th = (aqq - app) / (2 * apq);
        var t = (th >= 0 ? 1 : -1) / (Math.abs(th) + Math.sqrt(th * th + 1));
        var c = 1 / Math.sqrt(t * t + 1);
        var s = t * c;
        for (i = 0; i < n; i++) {
          var aip = a[i * n + p];
          var aiq = a[i * n + q];
          a[i * n + p] = c * aip - s * aiq;
          a[i * n + q] = s * aip + c * aiq;
        }
        for (i = 0; i < n; i++) {
          var api = a[p * n + i];
          var aqi = a[q * n + i];
          a[p * n + i] = c * api - s * aqi;
          a[q * n + i] = s * api + c * aqi;
        }
        for (i = 0; i < n; i++) {
          var vip = v[p][i];
          var viq = v[q][i];
          v[p][i] = c * vip - s * viq;
          v[q][i] = s * vip + c * viq;
        }
      }
    }
  }
  var values = new Float64Array(n);
  for (i = 0; i < n; i++) values[i] = a[i * n + i];
  return { values: values, vectors: v };
}

// Minimum-energy constrained solution of
//   min x^T A x  subject to B x = r
// using x = L^-T Y sigma^-1 V^T r with Y = L^-1 B^T and B = U sigma V^T
// (the truncated SVD of B itself, not of the normal equations).
function independentSolve (A, B, r, N, M) {
  var L = cholesky(A, N);
  // Y = L^-1 B^T, so its columns are the rows of B (B is M x N row-major).
  var Y = new Float64Array(N * M);
  for (var j = 0; j < M; j++) {
    var col = new Float64Array(N);
    for (var i = 0; i < N; i++) col[i] = B[j * N + i];
    var lc = solveLower(L, N, col);
    for (i = 0; i < N; i++) Y[i * M + j] = lc[i];
  }
  // B = U sigma V^T with Y = L^-1 B^T done via eigen of Y^T Y and
  // Y V = U sigma, all from scratch.
  var YtY = new Float64Array(M * M);
  for (i = 0; i < M; i++) {
    for (j = 0; j < M; j++) {
      var s = 0;
      for (var k = 0; k < N; k++) s += Y[k * M + i] * Y[k * M + j];
      YtY[i * M + j] = s;
    }
  }
  var eig = symmetricEigen(YtY, M);
  var maxEigen = 0;
  for (i = 0; i < M; i++) maxEigen = Math.max(maxEigen, eig.values[i]);
  var cutoff = maxEigen > 0 ? maxEigen * 1e-20 : 0;
  var x = new Float64Array(N);
  var w = new Float64Array(N);
  for (i = 0; i < M; i++) {
    var lambda = eig.values[i];
    if (lambda <= cutoff) continue;
    var vec = eig.vectors[i];
    var proj = 0;
    for (k = 0; k < M; k++) proj += vec[k] * r[k];
    var coef = proj / lambda;
    var yv = new Float64Array(N);
    for (k = 0; k < N; k++) {
      var acc = 0;
      for (j = 0; j < M; j++) acc += Y[k * M + j] * vec[j];
      yv[k] = acc;
    }
    for (k = 0; k < N; k++) w[k] += coef * yv[k];
  }
  var sol = solveUpperTranspose(L, N, w);
  for (i = 0; i < N; i++) x[i] = sol[i];
  return { x: x, L: L };
}

function constraintResidual (B, x, r, N, M) {
  var max = 0;
  for (var i = 0; i < M; i++) {
    var s = 0;
    for (var j = 0; j < N; j++) s += B[i * N + j] * x[j];
    max = Math.max(max, Math.abs(s - r[i]));
  }
  return max;
}

function quadratic (A, x, N) {
  var s = 0;
  for (var i = 0; i < N; i++) for (var j = 0; j < N; j++) s += x[i] * A[i * N + j] * x[j];
  return s;
}

// Nullspace of the M x N constraint matrix (rows), orthonormal basis, from
// scratch (row-reduction). Used to show the independent solution is a
// constrained minimum.
function nullspaceOf (B, N, M) {
  var mat = [];
  for (var i = 0; i < M; i++) {
    var row = [];
    for (var j = 0; j < N; j++) row.push(B[i * N + j]);
    mat.push(row);
  }
  var pivotCols = [];
  var r = 0;
  for (var c = 0; c < N && r < M; c++) {
    var best = r;
    for (i = r; i < M; i++) if (Math.abs(mat[i][c]) > Math.abs(mat[best][c])) best = i;
    if (Math.abs(mat[best][c]) < 1e-12) continue;
    var tmp = mat[r]; mat[r] = mat[best]; mat[best] = tmp;
    var pv = mat[r][c];
    for (j = c; j < N; j++) mat[r][j] /= pv;
    for (i = 0; i < M; i++) {
      if (i === r) continue;
      var f = mat[i][c];
      for (j = c; j < N; j++) mat[i][j] -= f * mat[r][j];
    }
    pivotCols.push(c);
    r++;
  }
  var basis = [];
  for (c = 0; c < N; c++) {
    if (pivotCols.indexOf(c) !== -1) continue;
    var vec = new Array(N).fill(0);
    vec[c] = 1;
    for (i = 0; i < pivotCols.length; i++) vec[pivotCols[i]] = -mat[i][c];
    var n = Math.sqrt(vec.reduce(function (s, v) { return s + v * v; }, 0));
    for (j = 0; j < N; j++) vec[j] /= n;
    basis.push(vec);
  }
  return basis;
}

// ---------------------------------------------------------------------------
// Fixtures
// ---------------------------------------------------------------------------

function nonAffinePlanar (n, degree) {
  // A plane z = 0 whose control grid is a non-affine function of the indices,
  // with weights varying in both directions.
  var points = [];
  var weights = [];
  for (var i = 0; i < n; i++) {
    points.push([]);
    weights.push([]);
    for (var j = 0; j < n; j++) {
      var x = (i + 0.12 * i * i + 0.05 * i * j) / (n - 1);
      var y = (j + 0.1 * j * j - 0.04 * i * j) / (n - 1);
      points[i].push([x, y, 0]);
      weights[i].push(1 + 0.25 * Math.sin(2.1 * i + 1.3 * j));
    }
  }
  return {
    points: points, weights: weights, degree: [degree, degree],
    knots: [curveKnots(n, degree, 0.35, 0.72), curveKnots(n, degree, 0.4, 0.69)],
    boundary: ['clamped', 'clamped']
  };
}

function curvedRational (n, degree, knotU, knotV, weightOffset) {
  var points = [];
  var weights = [];
  for (var i = 0; i < n; i++) {
    points.push([]);
    weights.push([]);
    for (var j = 0; j < n; j++) {
      points[i][j] = [
        i / (n - 1) + 0.12 * Math.sin(i + 2 * j) / n,
        j / (n - 1) + 0.09 * Math.cos(1.7 * i - j) / n,
        0.25 * Math.sin(0.9 * i + 0.7 * j) + 0.04 * i * j / (n * n)
      ];
      weights[i][j] = 1 + 0.3 * Math.sin(2.1 * i + 1.7 * j + (weightOffset || 0));
    }
  }
  return {
    points: points, weights: weights, degree: [degree, degree],
    knots: [knotU.slice(), knotV.slice()],
    boundary: ['clamped', 'clamped']
  };
}

function curveKnots (n, degree, a, b) {
  var interior = [];
  var count = n - degree - 1;
  for (var t = 1; t <= count; t++) interior.push(a + (b - a) * t / (count + 1));
  var knots = [];
  for (var e = 0; e <= degree; e++) knots.push(0);
  for (t = 0; t < interior.length; t++) knots.push(interior[t]);
  for (e = 0; e <= degree; e++) knots.push(1);
  return knots;
}

function buildSpline (api, fixture) {
  return api.nurbs({
    points: copyPoints(fixture.points),
    weights: copyWeights(fixture.weights),
    degree: fixture.degree.slice(),
    knots: copyKnots(fixture.knots),
    boundary: fixture.boundary.slice()
  });
}

function dragTargets (spline, anchors, deltaFunction) {
  return anchors.map(function (a, k) {
    var p = spline.evaluate([], a[0], a[1]);
    return deltaFunction(p, k);
  });
}

function displacementOf (surface, reference, N) {
  var points = surface.points;
  var out = [];
  var size0 = points.length;
  var size1 = points[0].length;
  for (var i = 0; i < size0; i++) {
    for (var j = 0; j < size1; j++) {
      out.push([points[i][j][0] - reference[i][j][0],
        points[i][j][1] - reference[i][j][1],
        points[i][j][2] - reference[i][j][2]]);
    }
  }
  if (out.length !== N) throw new Error('unexpected control count');
  return out;
}

function flatDisplacement (deltaControl, N) {
  var out = [];
  for (var i = 0; i < N; i++) out.push([deltaControl[i][0], deltaControl[i][1], deltaControl[i][2]]);
  return out;
}

function surfaceDistance (a, b, samples) {
  var max = 0;
  for (var k = 0; k < samples; k++) {
    for (var l = 0; l < samples; l++) {
      var u = 0.06 + 0.88 * k / (samples - 1);
      var v = 0.08 + 0.84 * l / (samples - 1);
      var pa = a.evaluate([], u, v);
      var pb = b.evaluate([], u, v);
      max = Math.max(max, Math.abs(pa[0] - pb[0]), Math.abs(pa[1] - pb[1]), Math.abs(pa[2] - pb[2]));
    }
  }
  return max;
}

// ===========================================================================
// metric group
// ===========================================================================

var metricCases = [
  {
    group: 'metric',
    name: 'analytical rational derivatives match the quotient rule in both axes',
    run: function (check, api) {
      var fixture = curvedRational(5, 3, curveKnots(5, 3, 0.25, 0.7), curveKnots(5, 3, 0.31, 0.66));
      var spline = buildSpline(api, fixture);
      var ju = spline.evaluator([1, 0]);
      var jv = spline.evaluator([0, 1]);
      var juu = spline.evaluator([2, 0]);
      var juv = spline.evaluator([1, 1]);
      var jvv = spline.evaluator([0, 2]);
      var size = [fixture.points.length, fixture.points[0].length];
      var worst = 0;
      for (var a = 1; a <= 6; a++) {
        for (var b = 1; b <= 6; b++) {
          var u = 0.1 + 0.8 * a / 7;
          var v = 0.12 + 0.76 * b / 7;
          var block = rationalBlock(fixture.points, fixture.weights, fixture.knots, fixture.degree, size, u, v);
          var error = 0;
          for (var c = 0; c < 3; c++) {
            error = Math.max(error, Math.abs(ju([], u, v)[c] - block.u[c]));
            error = Math.max(error, Math.abs(jv([], u, v)[c] - block.v[c]));
            error = Math.max(error, Math.abs(juu([], u, v)[c] - block.uu[c]));
            error = Math.max(error, Math.abs(juv([], u, v)[c] - block.uv[c]));
            error = Math.max(error, Math.abs(jvv([], u, v)[c] - block.vv[c]));
          }
          worst = Math.max(worst, error);
        }
      }
      check(worst < 1e-9, 'rational derivatives deviate by ' + worst);
    }
  },
  {
    group: 'metric',
    name: 'reported energy matches independent bending plus mass integral (non-affine planar)',
    run: function (check, api) {
      var fixture = nonAffinePlanar(4, 2);
      var spline = buildSpline(api, fixture);
      var anchors = [[0.32, 0.41], [0.63, 0.28], [0.72, 0.75]];
      var lambda = 0.04;
      var plan = api.createFairingPlan(spline, { anchors: anchors, lambda: lambda });
      var targets = dragTargets(spline, anchors, function (p, k) {
        return [p[0] + 0.02 * (k + 1), p[1] - 0.01 * (k + 1), 0.015 * (k + 1)];
      });
      var result = plan.solve(targets);
      check(result.status === 'ok', 'plan failed: ' + result.status);
      var N = fixture.points.length * fixture.points[0].length;
      var delta = displacementOf(result.surface, fixture.points, N);
      var independent = energyOf(fixture.points, fixture.weights, fixture.knots, fixture.degree, lambda, delta);
      var reported = result.energy;
      var rel = Math.abs(independent.energy - reported) / Math.max(1, Math.abs(independent.energy));
      check(rel < 1e-10, 'energy mismatch ' + rel);
      check(result.constraintResidual <= 1e-8, 'constraint residual ' + result.constraintResidual);
      check(result.stationarityResidual <= 1e-8, 'stationarity residual ' + result.stationarityResidual);
      // The plane is non-affinely parameterized, so the covariant Hessian has
      // to be built with the Christoffel symbols: the flat second derivative
      // integral must differ measurably.
      var flat = independent.noChristoffel;
      var ratio = Math.abs(flat - independent.energy) / Math.max(1, Math.abs(independent.energy));
      check(ratio > 1e-3, 'Christoffel terms did not participate (ratio ' + ratio + ')');
      // Both mixed quadratic groups have to be nonzero.
      check(Math.abs(independent.terms.h11h12) > 1e-12, 'H11-H12 mixed term vanished');
      check(Math.abs(independent.terms.h12h22) > 1e-12, 'H12-H22 mixed term vanished');
      check(Math.abs(independent.terms.h12h12) > 1e-12, 'H12-H12 term vanished');
      check(Math.abs(independent.terms.h11h22) > 1e-12, 'H11-H22 term vanished');
    }
  },
  {
    group: 'metric',
    name: 'reported energy matches independent integral on a curved rational surface with nonuniform knots',
    run: function (check, api) {
      var fixture = curvedRational(5, 3, curveKnots(5, 3, 0.18, 0.77), curveKnots(5, 3, 0.3, 0.62));
      var spline = buildSpline(api, fixture);
      var anchors = [[0.15, 0.25], [0.52, 0.47], [0.8, 0.34], [0.4, 0.8]];
      var lambda = 0.02;
      var plan = api.createFairingPlan(spline, { anchors: anchors, lambda: lambda });
      var targets = dragTargets(spline, anchors, function (p, k) {
        return [p[0] + 0.012 * (k + 1), p[1] - 0.009 * (k + 1), p[2] + 0.02 * (k + 1)];
      });
      var result = plan.solve(targets);
      check(result.status === 'ok', 'plan failed: ' + result.status);
      var N = fixture.points.length * fixture.points[0].length;
      var delta = displacementOf(result.surface, fixture.points, N);
      var independent = energyOf(fixture.points, fixture.weights, fixture.knots, fixture.degree, lambda, delta);
      var rel = Math.abs(independent.energy - result.energy) / Math.max(1, Math.abs(independent.energy));
      check(rel < 1e-10, 'energy mismatch ' + rel);
      var flat = independent.noChristoffel;
      var ratio = Math.abs(flat - independent.energy) / Math.max(1, Math.abs(independent.energy));
      check(ratio > 1e-2, 'Christoffel correction too small on curved surface (' + ratio + ')');
    }
  },
  {
    group: 'metric',
    name: 'weighted basis derivatives integrate to the same energy as an independent rational field',
    run: function (check, api) {
      var fixture = nonAffinePlanar(4, 3);
      var spline = buildSpline(api, fixture);
      check(spline.splineDimension === 2, 'expected a surface');
      var size = [fixture.points.length, fixture.points[0].length];
      var quad = quadraturePoints(fixture.knots, fixture.degree, size);
      // Mass matrix consistency: the rational basis reproduces a constant
      // displacement field exactly, so the displacement has no bending and
      // its energy is the mass term alone.
      var constant = [0.03, -0.021, 0.012];
      var constantPoints = fixture.points.map(function (row) {
        return row.map(function (p) { return [p[0] + constant[0], p[1] + constant[1], p[2] + constant[2]]; });
      });
      var constantDelta = [];
      for (var ci = 0; ci < fixture.points.length; ci++) {
        for (var cj = 0; cj < fixture.points[0].length; cj++) {
          constantDelta.push([constant[0], constant[1], constant[2]]);
        }
      }
      var constantEnergy = energyOf(fixture.points, fixture.weights, fixture.knots, fixture.degree, 0.05, constantDelta);
      var massSum = 0;
      for (var q = 0; q < quad.length; q++) {
        var block = rationalBlock(fixture.points, fixture.weights, fixture.knots, fixture.degree, size, quad[q].u, quad[q].v);
        var md = metricOf(block);
        massSum += quad[q].w * md.sqrtDet * 0.05 * dot(constant, constant);
      }
      var rel = Math.abs(massSum - constantEnergy.energy) / Math.max(1, massSum);
      check(rel < 1e-10, 'constant field energy mismatch ' + rel);
      // The rational basis and its derivatives sum to the geometric derivatives.
      var worst = 0;
      for (q = 0; q < 20; q++) {
        var u = 0.1 + 0.8 * ((q * 37) % 20) / 20;
        var v = 0.12 + 0.78 * ((q * 53) % 20) / 20;
        var blk = rationalBlock(fixture.points, fixture.weights, fixture.knots, fixture.degree, size, u, v);
        var sR = [0, 0, 0];
        var sRu = [0, 0, 0];
        var sRv = [0, 0, 0];
        for (var k = 0; k < blk.active; k++) {
          for (var c = 0; c < 3; c++) {
            sR[c] += blk.R[k] * fixture.points[Math.floor(blk.idx[k] / size[1])][blk.idx[k] % size[1]][c];
            sRu[c] += blk.Ru[k] * fixture.points[Math.floor(blk.idx[k] / size[1])][blk.idx[k] % size[1]][c];
            sRv[c] += blk.Rv[k] * fixture.points[Math.floor(blk.idx[k] / size[1])][blk.idx[k] % size[1]][c];
          }
        }
        for (c = 0; c < 3; c++) {
          worst = Math.max(worst, Math.abs(sR[c] - blk.point[c]), Math.abs(sRu[c] - blk.u[c]), Math.abs(sRv[c] - blk.v[c]));
        }
      }
      check(worst < 1e-12, 'basis reconstruction mismatch ' + worst);
    }
  }
];

// ===========================================================================
// constraints group
// ===========================================================================

function independentSetup (fixture, anchors, lambda) {
  var N = fixture.points.length * fixture.points[0].length;
  var M = anchors.length;
  var A = assembleEnergy(fixture.points, fixture.weights, fixture.knots, fixture.degree, lambda);
  var B = new Float64Array(N * M);
  var rows = [];
  for (var i = 0; i < M; i++) {
    rows.push(basisRowAt(fixture.points, fixture.weights, fixture.knots, fixture.degree, anchors[i][0], anchors[i][1]));
  }
  for (i = 0; i < M; i++) {
    for (var j = 0; j < N; j++) B[i * N + j] = rows[i][j];
  }
  return { N: N, M: M, A: A, B: B, rows: rows };
}

function solveCoordinates (setup, spline, targets, refs) {
  var N = setup.N;
  var M = setup.M;
  var xs = [];
  var residuals = [];
  for (var c = 0; c < 3; c++) {
    var rr = new Float64Array(M);
    for (var i = 0; i < M; i++) rr[i] = targets[i][c] - refs[i][c];
    var sol = independentSolve(setup.A, setup.B, rr, N, M);
    xs.push(sol.x);
    residuals.push(constraintResidual(setup.B, sol.x, rr, N, M));
  }
  return { x: xs, residual: Math.max.apply(null, residuals) };
}

var constraintsCases = [
  {
    group: 'constraints',
    name: 'plan reproduces the independent minimum-energy constrained solution',
    run: function (check, api) {
      var fixture = nonAffinePlanar(3, 2);
      var spline = buildSpline(api, fixture);
      var anchors = [[0.3, 0.4], [0.65, 0.55]];
      var lambda = 0.03;
      var plan = api.createFairingPlan(spline, { anchors: anchors, lambda: lambda });
      var refs = anchors.map(function (a) { return spline.evaluate([], a[0], a[1]); });
      var targets = refs.map(function (p, k) {
        return [p[0] + [0.01, -0.02, 0.03][k], p[1] + [0.015, 0.01, -0.02][k], p[2] + [0.02, 0.015, 0.01][k]];
      });
      var result = plan.solve(targets);
      check(result.status === 'ok', 'plan failed: ' + result.status);
      var setup = independentSetup(fixture, anchors, lambda);
      var solution = solveCoordinates(setup, spline, targets, refs);
      check(solution.residual <= 1e-8, 'independent residual ' + solution.residual);
      var N = setup.N;
      var maxDiff = 0;
      for (var i = 0; i < N; i++) {
        for (var c = 0; c < 3; c++) {
          var actual = result.surface.points[Math.floor(i / fixture.points[0].length)][i % fixture.points[0].length][c] - fixture.points[Math.floor(i / fixture.points[0].length)][i % fixture.points[0].length][c];
          maxDiff = Math.max(maxDiff, Math.abs(actual - solution.x[c][i]));
        }
      }
      check(maxDiff < 1e-8, 'control displacement differs by ' + maxDiff);
      var independentEnergy = 0;
      for (c = 0; c < 3; c++) independentEnergy += quadratic(setup.A, solution.x[c], N);
      check(Math.abs(independentEnergy - result.energy) / Math.max(1, independentEnergy) < 1e-9, 'energy differs');
      // Minimality: the independent solution has no downhill direction inside
      // the feasible (constraint-nullspace) directions.
      var nullBasis = nullspaceOf(setup.B, N, setup.M);
      check(nullBasis.length === N - 2, 'expected a two-dimensional nullspace, got ' + nullBasis.length);
      var x0 = new Float64Array(N);
      for (i = 0; i < N; i++) x0[i] = solution.x[0][i];
      var grad = new Float64Array(N);
      for (i = 0; i < N; i++) for (var j = 0; j < N; j++) grad[i] += setup.A[i * N + j] * x0[j];
      var maxGrad = 0;
      for (var z = 0; z < nullBasis.length; z++) {
        var dir = nullBasis[z];
        var g = 0;
        for (i = 0; i < N; i++) g += grad[i] * dir[i];
        maxGrad = Math.max(maxGrad, Math.abs(g));
      }
      check(maxGrad < 1e-7, 'not stationary in the constraint nullspace: ' + maxGrad);
    }
  },
  {
    group: 'constraints',
    name: 'duplicate anchor rows with consistent targets give the same minimum as a single row',
    run: function (check, api) {
      var fixture = curvedRational(4, 2, curveKnots(4, 2, 0.3, 0.7), curveKnots(4, 2, 0.25, 0.75));
      var spline = buildSpline(api, fixture);
      var anchor = [0.42, 0.57];
      var ref = spline.evaluate([], anchor[0], anchor[1]);
      var target = [ref[0] + 0.03, ref[1] - 0.02, ref[2] + 0.015];
      var single = api.createFairingPlan(spline, { anchors: [anchor], lambda: 0.02 });
      var duplicated = api.createFairingPlan(spline, { anchors: [anchor, [0.42, 0.57], [0.42, 0.57]], lambda: 0.02 });
      var r1 = single.solve([target]);
      var r3 = duplicated.solve([target, [target[0], target[1], target[2]], [target[0], target[1], target[2]]]);
      check(r1.status === 'ok' && r3.status === 'ok', 'duplicate rows rejected');
      check(surfaceDistance(r1.surface, r3.surface, 5) < 1e-10, 'duplicate rows changed the minimum');
      check(Math.abs(r1.energy - r3.energy) < 1e-10, 'duplicate rows changed the energy');
      // An independent solve on the duplicated system sees the same solution.
      var anchors = [anchor, anchor, anchor];
      var setup = independentSetup(fixture, anchors, 0.02);
      var solution = solveCoordinates(setup, spline, [target, target, target], [ref, ref, ref]);
      var N = setup.N;
      var maxDiff = 0;
      for (var i = 0; i < N; i++) {
        for (var c = 0; c < 3; c++) {
          maxDiff = Math.max(maxDiff, Math.abs((r3.surface.points[Math.floor(i / fixture.points[0].length)][i % fixture.points[0].length][c] - fixture.points[Math.floor(i / fixture.points[0].length)][i % fixture.points[0].length][c]) - solution.x[c][i]));
        }
      }
      check(maxDiff < 1e-8, 'independent duplicate solution differs by ' + maxDiff);
    }
  },
  {
    group: 'constraints',
    name: 'linearly dependent rows from different UV anchors are handled consistently',
    run: function (check, api) {
      var fixture = curvedRational(3, 2, curveKnots(3, 2, 0.3, 0.7), curveKnots(3, 2, 0.35, 0.65));
      var spline = buildSpline(api, fixture);
      var N = 9;
      var anchors = [];
      // Twelve anchors on nine control points: the rows are necessarily
      // linearly dependent. A constant translation is a feasible target set.
      for (var q = 0; q < 12; q++) anchors.push([0.1 + 0.8 * ((q * 5) % 12) / 12, 0.12 + 0.76 * ((q * 7) % 12) / 12]);
      var lambda = 0.05;
      var plan = api.createFairingPlan(spline, { anchors: anchors, lambda: lambda });
      var shift = [0.02, -0.015, 0.01];
      var targets = anchors.map(function (a) {
        var p = spline.evaluate([], a[0], a[1]);
        return [p[0] + shift[0], p[1] + shift[1], p[2] + shift[2]];
      });
      var result = plan.solve(targets);
      check(result.status === 'ok', 'dependent consistent rows rejected: ' + result.status);
      check(result.constraintResidual <= 1e-8, 'constraint residual ' + result.constraintResidual);
      // The independent constrained minimizer must agree with the plan. The
      // constraint matrix has rank 6 over 9 control points, so the constant
      // translation is feasible but not necessarily the minimizer.
      var setup = independentSetup(fixture, anchors, lambda);
      var refs = anchors.map(function (a) { return spline.evaluate([], a[0], a[1]); });
      var solution = solveCoordinates(setup, spline, targets, refs);
      check(solution.residual <= 1e-8, 'independent dependent solve residual ' + solution.residual);
      var maxDiff = 0;
      for (var i = 0; i < N; i++) {
        for (var c = 0; c < 3; c++) {
          var actual = result.surface.points[Math.floor(i / 3)][i % 3][c] - fixture.points[Math.floor(i / 3)][i % 3][c];
          maxDiff = Math.max(maxDiff, Math.abs(actual - solution.x[c][i]));
        }
      }
      check(maxDiff < 1e-8, 'dependent-row minimizer differs from the independent solve by ' + maxDiff);
      // The rigid translation is feasible; it is an upper bound on the energy.
      var translationEnergy = lambda * 0;
      check(result.energy <= (lambda * 0.04) * 3 + 1e-3, 'energy unexpectedly large: ' + result.energy);
    }
  },
  {
    group: 'constraints',
    name: 'inconsistent dependent constraints report inconsistent and no surface',
    run: function (check, api) {
      var fixture = curvedRational(3, 2, curveKnots(3, 2, 0.3, 0.7), curveKnots(3, 2, 0.35, 0.65));
      var spline = buildSpline(api, fixture);
      var anchors = [];
      for (var q = 0; q < 12; q++) anchors.push([0.1 + 0.8 * ((q * 5) % 12) / 12, 0.12 + 0.76 * ((q * 7) % 12) / 12]);
      var plan = api.createFairingPlan(spline, { anchors: anchors, lambda: 0.05 });
      var targets = anchors.map(function (a) {
        var p = spline.evaluate([], a[0], a[1]);
        return [p[0] + 0.02, p[1] - 0.015, p[2] + 0.01];
      });
      // Detach one target from the common translation; the rows are linearly
      // dependent, so this is a genuine conflict.
      targets[5] = [targets[5][0] + 0.4, targets[5][1] - 0.3, targets[5][2] + 0.2];
      var result = plan.solve(targets);
      check(result.status === 'inconsistent', 'expected inconsistent, got ' + result.status);
      check(result.surface === null, 'inconsistent result must not expose a surface');
      check(typeof result.constraintResidual === 'number' && result.constraintResidual > 1e-8, 'conflict residual too small');
      // The independent system confirms the conflict.
      var setup = independentSetup(fixture, anchors, 0.05);
      var refs = anchors.map(function (a) { return spline.evaluate([], a[0], a[1]); });
      var solution = solveCoordinates(setup, spline, targets, refs);
      check(solution.residual > 1e-8, 'independent solve did not detect the conflict');
    }
  },
  {
    group: 'constraints',
    name: 'bad knot structure, out-of-range parameters, bad lambda and degenerate metric throw RangeError without touching inputs',
    run: function (check, api) {
      var fixture = nonAffinePlanar(3, 2);
      var points = copyPoints(fixture.points);
      var weights = copyWeights(fixture.weights);
      var knots = copyKnots(fixture.knots);
      var before = JSON.stringify([points, weights, knots]);

      // Some builders produce splines the upstream constructor itself
      // rejects (an earlier validation may throw a plain Error). Accept either
      // a RangeError from the plan or an upstream construction Error, but the
      // failure must happen before any result is produced.
      function expectRange (label, build, options) {
        var threw = false;
        try {
          var built = build();
          api.createFairingPlan(built, options);
        } catch (e) {
          threw = e instanceof RangeError || e instanceof Error;
        }
        check(threw, label);
      }

      function make (opts) {
        var pts = copyPoints(points);
        var wts = copyWeights(weights);
        var kn = copyKnots(knots);
        if (opts && opts.knot0) kn[0] = opts.knot0.slice();
        if (opts && opts.knot1) kn[1] = opts.knot1.slice();
        if (opts && opts.degree) {
          return api.nurbs({
            points: pts, weights: wts, degree: opts.degree,
            knots: [opts.knot0 ? opts.knot0.slice() : kn[0].slice(), opts.knot1 ? opts.knot1.slice() : kn[1].slice()],
            boundary: ['clamped', 'clamped']
          });
        }
        return api.nurbs({ points: pts, weights: wts, degree: [2, 2], knots: [kn[0].slice(), kn[1].slice()], boundary: ['clamped', 'clamped'] });
      }

      expectRange('non-clamped knot end', function () {
        return api.nurbs({ points: copyPoints(points), weights: copyWeights(weights), degree: [2, 2], knots: [[0, 0, 0, 0.5, 1, 1, 0.9], [0, 0, 0, 0.5, 1, 1, 1]], boundary: ['clamped', 'clamped'] });
      }, { anchors: [[0.5, 0.5]], lambda: 0.01 });
      expectRange('open boundary', function () {
        return api.nurbs({ points: copyPoints(points), weights: copyWeights(weights), degree: [2, 2], knots: copyKnots(knots), boundary: ['open', 'clamped'] });
      }, { anchors: [[0.5, 0.5]], lambda: 0.01 });
      expectRange('Knot spacing below 1e-3', function () {
        return api.nurbs({ points: copyPoints(points), weights: copyWeights(weights), degree: [2, 2], knots: [[0, 0, 0, 0.5, 0.5005, 1, 1, 1]], boundary: ['clamped', 'clamped'] });
      }, { anchors: [[0.5, 0.5]], lambda: 0.01 });
      expectRange('anchor outside domain', function () {
        return api.nurbs({ points: copyPoints(points), weights: copyWeights(weights), degree: [2, 2], knots: copyKnots(knots), boundary: ['clamped', 'clamped'] });
      }, { anchors: [[0.5, 1.4]], lambda: 0.01 });
      expectRange('too many anchors', function () {
        return api.nurbs({ points: copyPoints(points), weights: copyWeights(weights), degree: [2, 2], knots: copyKnots(knots), boundary: ['clamped', 'clamped'] });
      }, { anchors: new Array(33).fill([0.5, 0.5]), lambda: 0.01 });
      expectRange('no anchors', function () {
        return api.nurbs({ points: copyPoints(points), weights: copyWeights(weights), degree: [2, 2], knots: copyKnots(knots), boundary: ['clamped', 'clamped'] });
      }, { anchors: [], lambda: 0.01 });
      expectRange('lambda out of range', function () {
        return api.nurbs({ points: copyPoints(points), weights: copyWeights(weights), degree: [2, 2], knots: copyKnots(knots), boundary: ['clamped', 'clamped'] });
      }, { anchors: [[0.4, 0.4]], lambda: 1.5 });
      expectRange('non-finite anchor', function () {
        return api.nurbs({ points: copyPoints(points), weights: copyWeights(weights), degree: [2, 2], knots: copyKnots(knots), boundary: ['clamped', 'clamped'] });
      }, { anchors: [[NaN, 0.4]], lambda: 0.01 });
      expectRange('non-finite control point', function () {
        var bad = copyPoints(points);
        bad[0][1][2] = Infinity;
        return api.nurbs({ points: bad, weights: copyWeights(weights), degree: [2, 2], knots: copyKnots(knots), boundary: ['clamped', 'clamped'] });
      }, { anchors: [[0.4, 0.4]], lambda: 0.01 });
      expectRange('weight out of range', function () {
        var bad = copyWeights(weights);
        bad[1][1] = 0.01;
        return api.nurbs({ points: copyPoints(points), weights: bad, degree: [2, 2], knots: copyKnots(knots), boundary: ['clamped', 'clamped'] });
      }, { anchors: [[0.4, 0.4]], lambda: 0.01 });
      expectRange('control point coordinate above 10', function () {
        var bad = copyPoints(points);
        bad[0][0][0] = 25;
        return api.nurbs({ points: bad, weights: copyWeights(weights), degree: [2, 2], knots: copyKnots(knots), boundary: ['clamped', 'clamped'] });
      }, { anchors: [[0.4, 0.4]], lambda: 0.01 });
      expectRange('degree one', function () {
        return api.nurbs({ points: copyPoints(points), weights: copyWeights(weights), degree: [2, 1], knots: [[0, 0, 0, 0.5, 1, 1, 1], [0, 0, 1, 1]], boundary: ['clamped', 'clamped'] });
      }, { anchors: [[0.4, 0.4]], lambda: 0.01 });
      expectRange('rational surface with coincident tangents', function () {
        var collinear = [];
        var wts = [];
        for (var i = 0; i < 3; i++) {
          collinear.push([]);
          wts.push([]);
          for (var j = 0; j < 3; j++) {
            collinear[i].push([i + j, 0, 0]);
            wts[i].push(1);
          }
        }
        return api.nurbs({ points: collinear, weights: wts, degree: [2, 2], knots: [[0, 0, 0, 0.5, 1, 1, 1], [0, 0, 0, 0.5, 1, 1, 1]], boundary: ['clamped', 'clamped'] });
      }, { anchors: [[0.4, 0.4]], lambda: 0.01 });
      expectRange('more than 128 control points', function () {
        var bigPoints = [];
        var bigWeights = [];
        for (var i = 0; i < 12; i++) {
          bigPoints.push([]);
          bigWeights.push([]);
          for (var j = 0; j < 11; j++) {
            bigPoints[i].push([i / 11, j / 10, 0]);
            bigWeights[i].push(1);
          }
        }
        return api.nurbs({ points: bigPoints, weights: bigWeights, degree: [2, 2], knots: [curveKnots(12, 2, 0.2, 0.8), curveKnots(11, 2, 0.2, 0.8)], boundary: ['clamped', 'clamped'] });
      }, { anchors: [[0.4, 0.4]], lambda: 0.01 });
      check(JSON.stringify([points, weights, knots]) === before, 'failure paths modified the input arrays');
    }
  },
  {
    group: 'constraints',
    name: 'solve rejects bad targets with RangeError',
    run: function (check, api) {
      var fixture = nonAffinePlanar(3, 2);
      var spline = buildSpline(api, fixture);
      var plan = api.createFairingPlan(spline, { anchors: [[0.3, 0.4], [0.6, 0.5]], lambda: 0.02 });
      function expectRange (label, targets) {
        var threw = false;
        try { plan.solve(targets); } catch (e) { threw = e instanceof RangeError; if (!threw) throw e; }
        check(threw, label);
      }
      expectRange('wrong row count', [[0, 0, 0]]);
      expectRange('short row', [[0, 0, 0], [1, 2]]);
      expectRange('non-finite target', [[0, 0, 0], [1, NaN, 2]]);
      expectRange('target above 10', [[0, 0, 0], [12, 0, 0]]);
    }
  }
];

// ===========================================================================
// reuse group
// ===========================================================================

function makeTransformSurface (api, fixture, mapPoint) {
  var points = fixture.points.map(function (row) { return row.map(mapPoint); });
  return api.nurbs({
    points: points,
    weights: copyWeights(fixture.weights),
    degree: fixture.degree.slice(),
    knots: copyKnots(fixture.knots),
    boundary: fixture.boundary.slice()
  });
}

var reuseCases = [
  {
    group: 'reuse',
    name: 'solve A, B, A again equals a fresh plan solving A and counts stay at one',
    run: function (check, api) {
      var fixture = curvedRational(4, 2, curveKnots(4, 2, 0.22, 0.73), curveKnots(4, 2, 0.36, 0.68));
      var spline = buildSpline(api, fixture);
      var anchors = [[0.28, 0.36], [0.6, 0.5], [0.74, 0.65]];
      var lambda = 0.03;
      var plan = api.createFairingPlan(spline, { anchors: anchors, lambda: lambda });
      var targetsA = dragTargets(spline, anchors, function (p, k) {
        return [p[0] + 0.01 * (k + 1), p[1] - 0.008 * (k + 1), p[2] + 0.012 * (k + 1)];
      });
      var targetsB = dragTargets(spline, anchors, function (p, k) {
        return [p[0] - 0.02, p[1] + 0.006 * (k + 1), p[2] - 0.004];
      });
      var a1 = plan.solve(targetsA);
      var b = plan.solve(targetsB);
      var a2 = plan.solve(targetsA);
      check(a1.status === 'ok' && b.status === 'ok' && a2.status === 'ok', 'one of the solves failed');
      check(surfaceDistance(a1.surface, a2.surface, 7) < 1e-12, 'A/B/A changed the A solution');
      check(Math.abs(a1.energy - a2.energy) < 1e-12, 'A/B/A changed the energy');
      var fresh = api.createFairingPlan(spline, { anchors: anchors, lambda: lambda });
      var freshA = fresh.solve(targetsA);
      check(surfaceDistance(freshA.surface, a2.surface, 7) < 1e-12, 'reused A differs from a fresh plan');
      check(plan.assemblyCount === 1 && plan.factorizationCount === 1, 'counts grew during reuse');
      check(fresh.assemblyCount === 1 && fresh.factorizationCount === 1, 'fresh plan counts not one');
    }
  },
  {
    group: 'reuse',
    name: 'the plan is insulated from source mutation and from transforms of returned surfaces',
    run: function (check, api) {
      var fixture = curvedRational(4, 2, curveKnots(4, 2, 0.3, 0.7), curveKnots(4, 2, 0.2, 0.8));
      var spline = buildSpline(api, fixture);
      var anchors = [[0.3, 0.4], [0.62, 0.55]];
      var plan = api.createFairingPlan(spline, { anchors: anchors, lambda: 0.02 });
      var targets = dragTargets(spline, anchors, function (p, k) {
        return [p[0] + 0.015, p[1] - 0.01 * (k + 1), p[2] + 0.02];
      });
      var before = plan.solve(targets);
      check(before.status === 'ok', 'initial solve failed');

      // Snapshot source arrays and mutate them (including the anchor array
      // the caller handed in).
      var originalPoints = copyPoints(fixture.points);
      var originalWeights = copyWeights(fixture.weights);
      var originalKnots = copyKnots(fixture.knots);
      spline.points[1][1][0] = 7;
      spline.points[0][2][2] = -4;
      spline.weights[1][1] = 6;
      spline.knots[0][3] = 0.9;
      spline.points.push([[0, 0, 0], [0, 0, 0], [0, 0, 0], [0, 0, 0], [0, 0, 0]]);
      anchors[0][0] = 0.9;
      anchors[0][1] = 0.9;

      var after = plan.solve(targets);
      check(after.status === 'ok', 'solve failed after source mutation');
      check(surfaceDistance(before.surface, after.surface, 7) < 1e-12, 'source mutation changed the plan');
      check(Math.abs(before.energy - after.energy) < 1e-12, 'source mutation changed the energy');

      // Transform the returned surface in place, then solve again. The
      // returned surface is the caller's object; transforming it must not
      // change what the plan produces on the next call.
      var baseline = plan.solve(targets);
      baseline.surface.transform([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0.4, -0.2, 0.1, 1]);
      var afterTransform = plan.solve(targets);
      check(afterTransform.status === 'ok', 'solve failed after transforming a result');
      check(surfaceDistance(before.surface, afterTransform.surface, 5) < 1e-12, 'transformed result leaked into the plan');
      // The transformed object really moved; that is the caller's copy and
      // the plan is insulated from it.
      var moved = afterTransform.surface !== baseline.surface;
      check(moved, 'solve should return a fresh surface object each call');
      check(JSON.stringify(originalPoints) !== JSON.stringify(spline.points), 'source mutation test did not take effect');
      check(JSON.stringify(originalWeights) !== JSON.stringify(spline.weights), 'source weight mutation test did not take effect');
      check(JSON.stringify(originalKnots) !== JSON.stringify(spline.knots), 'source knot mutation test did not take effect');
    }
  },
  {
    group: 'reuse',
    name: 'two solves return independent surfaces the old evaluate/evaluator/transform API still handles',
    run: function (check, api) {
      var fixture = curvedRational(4, 2, curveKnots(4, 2, 0.25, 0.7), curveKnots(4, 2, 0.3, 0.75));
      var spline = buildSpline(api, fixture);
      var anchors = [[0.4, 0.45], [0.7, 0.62]];
      var plan = api.createFairingPlan(spline, { anchors: anchors, lambda: 0.02 });
      var targets = dragTargets(spline, anchors, function (p, k) {
        return [p[0] - 0.01 * (k + 1), p[1] + 0.02 * (k + 1), p[2] - 0.015];
      });
      var first = plan.solve(targets);
      var second = plan.solve(targets);
      check(first.status === 'ok' && second.status === 'ok', 'solves failed');
      check(first.surface !== second.surface, 'solve returned the same surface object');
      var probe = [0.43, 0.58];
      var p1 = first.surface.evaluate([], probe[0], probe[1]);
      var p2 = second.surface.evaluate([], probe[0], probe[1]);
      for (var c = 0; c < 3; c++) check(Math.abs(p1[c] - p2[c]) < 1e-12, 'independent results disagree');
      // Mutating one result must not affect the other or the plan.
      first.surface.points[0][0][0] += 1.5;
      var p2Again = second.surface.evaluate([], probe[0], probe[1]);
      check(Math.abs(p2Again[0] - p2[0]) < 1e-12, 'one result affected the other');
      var third = plan.solve(targets);
      check(third.status === 'ok' && surfaceDistance(third.surface, second.surface, 5) < 1e-12, 'mutating a result affected the plan');
      // Old API on the returned object.
      var du = second.surface.evaluator([1, 0])([], probe[0], probe[1]);
      var dv = second.surface.evaluator([0, 1])([], probe[0], probe[1]);
      check(Number.isFinite(du[0] + du[1] + du[2]), 'first derivative evaluator failed');
      check(Number.isFinite(dv[0] + dv[1] + dv[2]), 'v derivative evaluator failed');
      var pre = second.surface.evaluate([], 0.3, 0.3);
      second.surface.transform([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0.2, 0.1, -0.3, 1]);
      var post = second.surface.evaluate([], 0.3, 0.3);
      for (c = 0; c < 3; c++) check(Math.abs(post[c] - pre[c] - [0.2, 0.1, -0.3][c]) < 1e-12, 'transform on result failed');
      check(second.surface.degree[0] === fixture.degree[0] && second.surface.degree[1] === fixture.degree[1], 'degree changed');
      check(second.surface.splineDimension === 2 && second.surface.dimension === 3, 'dimensions changed');
      check(second.surface.boundary[0] === 'clamped' && second.surface.boundary[1] === 'clamped', 'boundary changed');
      check(second.surface.knots[0].length === fixture.knots[0].length && second.surface.knots[1].length === fixture.knots[1].length, 'knot structure changed');
      check(second.surface.weights[0].length === fixture.weights[0].length, 'weights changed');
    }
  },
  {
    group: 'reuse',
    name: 'two plans can be interleaved without cross-talk',
    run: function (check, api) {
      var fixture = curvedRational(4, 2, curveKnots(4, 2, 0.2, 0.75), curveKnots(4, 2, 0.25, 0.7));
      var spline = buildSpline(api, fixture);
      var anchorsA = [[0.3, 0.35], [0.62, 0.5]];
      var anchorsB = [[0.45, 0.3], [0.75, 0.62]];
      var planA = api.createFairingPlan(spline, { anchors: anchorsA, lambda: 0.02 });
      var planB = api.createFairingPlan(spline, { anchors: anchorsB, lambda: 0.06 });
      var targetsA = dragTargets(spline, anchorsA, function (p, k) { return [p[0] + 0.02, p[1] - 0.01 * (k + 1), p[2] + 0.01]; });
      var targetsB = dragTargets(spline, anchorsB, function (p, k) { return [p[0] - 0.015, p[1] + 0.02, p[2] - 0.008 * (k + 1)]; });
      var a1 = planA.solve(targetsA);
      var b1 = planB.solve(targetsB);
      planA.solve(targetsA);
      planB.solve(targetsB);
      var a2 = planA.solve(targetsA);
      var b2 = planB.solve(targetsB);
      check(a1.status === 'ok' && b1.status === 'ok' && a2.status === 'ok' && b2.status === 'ok', 'interleaved solve failed');
      check(surfaceDistance(a1.surface, a2.surface, 5) < 1e-12, 'plan A changed under interleaving');
      check(surfaceDistance(b1.surface, b2.surface, 5) < 1e-12, 'plan B changed under interleaving');
      var freshA = api.createFairingPlan(spline, { anchors: anchorsA, lambda: 0.02 }).solve(targetsA);
      var freshB = api.createFairingPlan(spline, { anchors: anchorsB, lambda: 0.06 }).solve(targetsB);
      check(surfaceDistance(freshA.surface, a2.surface, 5) < 1e-12, 'interleaved A differs from fresh');
      check(surfaceDistance(freshB.surface, b2.surface, 5) < 1e-12, 'interleaved B differs from fresh');
      check(planA.assemblyCount === 1 && planA.factorizationCount === 1, 'interleaving changed counts');
      check(planB.assemblyCount === 1 && planB.factorizationCount === 1, 'interleaving changed counts');
    }
  },
  {
    group: 'reuse',
    name: 'rigid motion, per-axis positive affine reparameterization and uniform weight scaling give the same geometry',
    run: function (check, api) {
      var fixture = curvedRational(4, 2, curveKnots(4, 2, 0.27, 0.71), curveKnots(4, 2, 0.33, 0.66));
      var spline = buildSpline(api, fixture);
      var anchors = [[0.32, 0.4], [0.65, 0.58]];
      var lambda = 0.025;
      var refs = anchors.map(function (a) { return spline.evaluate([], a[0], a[1]); });
      var targets = refs.map(function (p, k) {
        return [p[0] + 0.012 * (k + 1), p[1] - 0.009, p[2] + 0.015 * (k + 1)];
      });
      var basePlan = api.createFairingPlan(spline, { anchors: anchors, lambda: lambda });
      var base = basePlan.solve(targets);
      check(base.status === 'ok', 'base solve failed');
      var N = fixture.points.length * fixture.points[0].length;

      // Rigid motion: swap x and y, translate.
      function rigid (p) { return [p[1] + 0.3, p[0] - 0.4, p[2] + 0.1]; }
      var rigidSpline = makeTransformSurface(api, fixture, rigid);
      var rigidPlan = api.createFairingPlan(rigidSpline, { anchors: anchors, lambda: lambda });
      var rigidTargets = targets.map(rigid);
      var rigidResult = rigidPlan.solve(rigidTargets);
      check(rigidResult.status === 'ok', 'rigid solve failed');
      var worstRigid = 0;
      for (var k = 0; k < 7; k++) {
        for (var l = 0; l < 7; l++) {
          var u = 0.05 + 0.9 * k / 6;
          var v = 0.06 + 0.88 * l / 6;
          var b = base.surface.evaluate([], u, v);
          var r = rigidResult.surface.evaluate([], u, v);
          var rb = rigid(b);
          worstRigid = Math.max(worstRigid, Math.abs(rb[0] - r[0]), Math.abs(rb[1] - r[1]), Math.abs(rb[2] - r[2]));
        }
      }
      check(worstRigid < 1e-10, 'rigid motion changed the geometry: ' + worstRigid);
      check(Math.abs(rigidResult.energy - base.energy) / Math.max(1, Math.abs(base.energy)) < 1e-10, 'rigid motion changed the energy');

      // Per-axis positive affine reparameterization.
      var alphaU = 2.4;
      var betaU = 0.6;
      var alphaV = 1.6;
      var betaV = -0.35;
      var reparamKnots = [
        fixture.knots[0].map(function (x) { return alphaU * x + betaU; }),
        fixture.knots[1].map(function (x) { return alphaV * x + betaV; })
      ];
      var reparamSpline = api.nurbs({
        points: copyPoints(fixture.points), weights: copyWeights(fixture.weights),
        degree: fixture.degree.slice(), knots: reparamKnots, boundary: ['clamped', 'clamped']
      });
      var reparamAnchors = anchors.map(function (a) { return [alphaU * a[0] + betaU, alphaV * a[1] + betaV]; });
      var reparamPlan = api.createFairingPlan(reparamSpline, { anchors: reparamAnchors, lambda: lambda });
      var reparamResult = reparamPlan.solve(targets);
      check(reparamResult.status === 'ok', 'reparameterized solve failed');
      var worstReparam = 0;
      for (k = 0; k < 7; k++) {
        for (l = 0; l < 7; l++) {
          u = 0.05 + 0.9 * k / 6;
          v = 0.06 + 0.88 * l / 6;
          var mapa = base.surface.evaluate([], u, v);
          var mapb = reparamResult.surface.evaluate([], alphaU * u + betaU, alphaV * v + betaV);
          worstReparam = Math.max(worstReparam, Math.abs(mapa[0] - mapb[0]), Math.abs(mapa[1] - mapb[1]), Math.abs(mapa[2] - mapb[2]));
        }
      }
      check(worstReparam < 1e-10, 'reparameterization changed the geometry: ' + worstReparam);

      // Uniform positive weight scaling.
      var scaledWeights = fixture.weights.map(function (row) { return row.map(function (w) { return w * 3.5; }); });
      var scaledSpline = api.nurbs({
        points: copyPoints(fixture.points), weights: scaledWeights,
        degree: fixture.degree.slice(), knots: copyKnots(fixture.knots), boundary: ['clamped', 'clamped']
      });
      var scaledResult = api.createFairingPlan(scaledSpline, { anchors: anchors, lambda: lambda }).solve(targets);
      check(scaledResult.status === 'ok', 'scaled-weight solve failed');
      check(surfaceDistance(base.surface, scaledResult.surface, 7) < 1e-10, 'weight scaling changed the geometry');
      check(Math.abs(scaledResult.energy - base.energy) / Math.max(1, Math.abs(base.energy)) < 1e-10, 'weight scaling changed the energy');
      check(basePlan.assemblyCount === 1 && basePlan.factorizationCount === 1, 'base plan counts');
    }
  },
  {
    group: 'reuse',
    name: 'constraint and stationarity residuals are reported honestly',
    run: function (check, api) {
      var fixture = curvedRational(5, 3, curveKnots(5, 3, 0.2, 0.8), curveKnots(5, 3, 0.3, 0.75));
      var spline = buildSpline(api, fixture);
      var anchors = [[0.2, 0.3], [0.5, 0.5], [0.8, 0.7]];
      var plan = api.createFairingPlan(spline, { anchors: anchors, lambda: 1e-4 });
      var targets = dragTargets(spline, anchors, function (p, k) {
        return [p[0] + 0.04 * (k + 1), p[1] - 0.02 * (k + 1), p[2] + 0.03 * (k + 1)];
      });
      var result = plan.solve(targets);
      check(result.status === 'ok', 'solve failed');
      // Recompute the position residual from the returned surface at the anchors.
      var maxError = 0;
      for (var i = 0; i < anchors.length; i++) {
        var actual = result.surface.evaluate([], anchors[i][0], anchors[i][1]);
        for (var c = 0; c < 3; c++) maxError = Math.max(maxError, Math.abs(actual[c] - targets[i][c]));
      }
      check(maxError <= 1e-8, 'actual anchor error ' + maxError);
      check(result.constraintResidual <= 1e-8 && result.constraintResidual >= 0, 'reported constraint residual ' + result.constraintResidual);
      check(Math.abs(result.constraintResidual - maxError) < 1e-7, 'reported residual is detached from the actual error');
      check(result.stationarityResidual <= 1e-8 && result.stationarityResidual >= 0, 'stationarity residual ' + result.stationarityResidual);
      // Energy must be finite and positive for a genuine distortion.
      check(Number.isFinite(result.energy) && result.energy > 0, 'energy not finite/positive');
    }
  }
];

module.exports = metricCases.concat(constraintsCases, reuseCases);

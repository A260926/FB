'use strict';

//
// Reference metric and variational operator assembly for C^1 parametric
// surfaces. The operator discretizes
//
//   E = integral [ g^ac g^bd H_ab(D) . H_cd(D) + lambda D . D ] sqrt(det g) du dv
//
// with H_ab(D) = D_ab - sum_c Gamma^c_ab D_c, Gamma^c_ab = sum_d g^cd S_d . S_ab,
// and g_ab = S_a . S_b taken from the reference surface. Every environment
// coordinate uses this scalar covariant Hessian; this is not a shell model.
//
// The integral is evaluated with an explicit 6 x 6 Gauss-Legendre product rule
// on every nonzero knot rectangle. Assembly is fully analytical (no finite
// differences). The displacement field uses the same rational basis as the
// reference surface, with control point displacements as coefficients.
//

var basis = require('../utils/bspline-basis');

var GAUSS_NODES = [
  -0.9324695142031521, -0.6612093864662645, -0.2386191860831969,
  0.2386191860831969, 0.6612093864662645, 0.9324695142031521
];
var GAUSS_WEIGHTS = [
  0.1713244923791704, 0.3607615730481386, 0.4679139345726910,
  0.4679139345726910, 0.3607615730481386, 0.1713244923791704
];

function dot3 (a, b) {
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

function uniqueSpanKnots (knots, degree, size) {
  var lo = knots[degree];
  var hi = knots[size];
  var values = [];
  for (var i = 0; i < knots.length; i++) {
    var k = knots[i];
    if (k < lo || k > hi) continue;
    if (values.length && values[values.length - 1] === k) continue;
    values.push(k);
  }
  // Rebuild the sorted distinct list explicitly so gaps are well defined even
  // if the input knots were supplied in a slightly unusual order.
  values.sort(function (a, b) { return a - b; });
  var out = [];
  for (i = 0; i < values.length; i++) {
    if (i === 0 || values[i] !== values[i - 1]) out.push(values[i]);
  }
  return out;
}

function makeQuadrature (knotU, degreeU, sizeU, knotV, degreeV, sizeV) {
  var breaksU = uniqueSpanKnots(knotU, degreeU, sizeU);
  var breaksV = uniqueSpanKnots(knotV, degreeV, sizeV);
  var points = [];
  for (var i = 0; i + 1 < breaksU.length; i++) {
    var a = breaksU[i];
    var b = breaksU[i + 1];
    if (!(b - a >= 1e-3)) continue;
    var midU = 0.5 * (a + b);
    var halfU = 0.5 * (b - a);
    for (var j = 0; j + 1 < breaksV.length; j++) {
      var c = breaksV[j];
      var d = breaksV[j + 1];
      if (!(d - c >= 1e-3)) continue;
      var midV = 0.5 * (c + d);
      var halfV = 0.5 * (d - c);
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

// Active basis data and rational reference values at one parameter point.
function nodeData (snapshot, u, v) {
  var pU = snapshot.degree[0];
  var pV = snapshot.degree[1];
  var nU = snapshot.size[0];
  var nV = snapshot.size[1];
  var knotU = snapshot.knots[0];
  var knotV = snapshot.knots[1];

  var bu = basis.derivatives(knotU, pU, nU, u);
  var bv = basis.derivatives(knotV, pV, nV, v);
  var nu = pU + 1;
  var nv = pV + 1;
  var count = nu * nv;
  var R = new Float64Array(count);
  var Ru = new Float64Array(count);
  var Rv = new Float64Array(count);
  var Ruu = new Float64Array(count);
  var Ruv = new Float64Array(count);
  var Rvv = new Float64Array(count);
  var idx = new Int32Array(count);
  var P = new Float64Array(count * 3);

  var W0 = 0; var Wu = 0; var Wv = 0; var Wuu = 0; var Wuv = 0; var Wvv = 0;
  var A0 = [0, 0, 0]; var Au = [0, 0, 0]; var Av = [0, 0, 0];
  var Auu = [0, 0, 0]; var Auv = [0, 0, 0]; var Avv = [0, 0, 0];
  var weights = new Float64Array(count);
  var basisU = new Float64Array(count * 3);
  var basisV = new Float64Array(count * 3);
  var a, b, c, k, i, j, w, bu0, bu1, bu2, bv0, bv1, bv2;

  for (a = 0; a < nu; a++) {
    i = bu.base + a;
    bu0 = bu.values[a]; bu1 = bu.first[a]; bu2 = bu.second[a];
    for (b = 0; b < nv; b++) {
      j = bv.base + b;
      k = a * nv + b;
      bv0 = bv.values[b]; bv1 = bv.first[b]; bv2 = bv.second[b];
      w = snapshot.weights[i][j];
      var pt = snapshot.points[i][j];
      idx[k] = i * nV + j;
      weights[k] = w;
      basisU[k * 3] = bu0; basisU[k * 3 + 1] = bu1; basisU[k * 3 + 2] = bu2;
      basisV[k * 3] = bv0; basisV[k * 3 + 1] = bv1; basisV[k * 3 + 2] = bv2;
      P[k * 3] = pt[0]; P[k * 3 + 1] = pt[1]; P[k * 3 + 2] = pt[2];
      var n00 = w * bu0 * bv0;
      var n10 = w * bu1 * bv0;
      var n01 = w * bu0 * bv1;
      var n20 = w * bu2 * bv0;
      var n11 = w * bu1 * bv1;
      var n02 = w * bu0 * bv2;
      W0 += n00; Wu += n10; Wv += n01; Wuu += n20; Wuv += n11; Wvv += n02;
      for (c = 0; c < 3; c++) {
        A0[c] += n00 * pt[c];
        Au[c] += n10 * pt[c];
        Av[c] += n01 * pt[c];
        Auu[c] += n20 * pt[c];
        Auv[c] += n11 * pt[c];
        Avv[c] += n02 * pt[c];
      }
    }
  }

  if (!(W0 > 0) || !isFinite(W0)) throw new RangeError('Degenerate rational denominator at (' + u + ', ' + v + ')');

  var S = [A0[0] / W0, A0[1] / W0, A0[2] / W0];
  var Su = [
    (Au[0] - Wu * S[0]) / W0,
    (Au[1] - Wu * S[1]) / W0,
    (Au[2] - Wu * S[2]) / W0
  ];
  var Sv = [
    (Av[0] - Wv * S[0]) / W0,
    (Av[1] - Wv * S[1]) / W0,
    (Av[2] - Wv * S[2]) / W0
  ];
  var Suu = [
    (Auu[0] - 2 * Wu * Su[0] - Wuu * S[0]) / W0,
    (Auu[1] - 2 * Wu * Su[1] - Wuu * S[1]) / W0,
    (Auu[2] - 2 * Wu * Su[2] - Wuu * S[2]) / W0
  ];
  var Suv = [
    (Auv[0] - Wu * Sv[0] - Wv * Su[0] - Wuv * S[0]) / W0,
    (Auv[1] - Wu * Sv[1] - Wv * Su[1] - Wuv * S[1]) / W0,
    (Auv[2] - Wu * Sv[2] - Wv * Su[2] - Wuv * S[2]) / W0
  ];
  var Svvc = [
    (Avv[0] - 2 * Wv * Sv[0] - Wvv * S[0]) / W0,
    (Avv[1] - 2 * Wv * Sv[1] - Wvv * S[1]) / W0,
    (Avv[2] - 2 * Wv * Sv[2] - Wvv * S[2]) / W0
  ];

  // Rational basis values and first/second derivatives (homogeneous quotient
  // rule; the denominator and its derivatives are shared by every basis function).
  for (k = 0; k < count; k++) {
    w = weights[k];
    bu0 = basisU[k * 3]; bu1 = basisU[k * 3 + 1]; bu2 = basisU[k * 3 + 2];
    bv0 = basisV[k * 3]; bv1 = basisV[k * 3 + 1]; bv2 = basisV[k * 3 + 2];
    var r = w * bu0 * bv0 / W0;
    R[k] = r;
    Ru[k] = (w * bu1 * bv0 - Wu * r) / W0;
    Rv[k] = (w * bu0 * bv1 - Wv * r) / W0;
    Ruu[k] = (w * bu2 * bv0 - 2 * Wu * Ru[k] - Wuu * r) / W0;
    Ruv[k] = (w * bu1 * bv1 - Wu * Rv[k] - Wv * Ru[k] - Wuv * r) / W0;
    Rvv[k] = (w * bu0 * bv2 - 2 * Wv * Rv[k] - Wvv * r) / W0;
  }

  return {
    u: u, v: v,
    R: R, Ru: Ru, Rv: Rv, Ruu: Ruu, Ruv: Ruv, Rvv: Rvv,
    idx: idx,
    point: S, Su: Su, Sv: Sv, Suu: Suu, Suv: Suv, Svv: Svvc,
    W0: W0, Wu: Wu, Wv: Wv, Wuu: Wuu, Wuv: Wuv, Wvv: Wvv,
    active: count
  };
}

// Reference tangents / metric / Christoffel symbols at a node.
function metricData (nd) {
  var g11 = dot3(nd.Su, nd.Su);
  var g12 = dot3(nd.Su, nd.Sv);
  var g22 = dot3(nd.Sv, nd.Sv);
  var det = g11 * g22 - g12 * g12;
  var lenU = Math.sqrt(g11);
  var lenV = Math.sqrt(g22);
  if (!(det > 0) || !isFinite(det) || !isFinite(lenU) || !isFinite(lenV)) {
    throw new RangeError('Degenerate integration point: singular reference metric');
  }
  var sine = Math.sqrt(det) / (lenU * lenV);
  if (!(sine >= 1e-6)) {
    throw new RangeError('Degenerate integration point: tangent sine ' + sine + ' is below 1e-6');
  }
  var sqrtDet = Math.sqrt(det);
  var G11 = g22 / det;
  var G12 = -g12 / det;
  var G22 = g11 / det;

  var s11u = dot3(nd.Su, nd.Suu);
  var s11v = dot3(nd.Sv, nd.Suu);
  var s12u = dot3(nd.Su, nd.Suv);
  var s12v = dot3(nd.Sv, nd.Suv);
  var s22u = dot3(nd.Su, nd.Svv);
  var s22v = dot3(nd.Sv, nd.Svv);

  var C111 = G11 * s11u + G12 * s11v;
  var C112 = G12 * s11u + G22 * s11v;
  var C121 = G11 * s12u + G12 * s12v;
  var C122 = G12 * s12u + G22 * s12v;
  var C221 = G11 * s22u + G12 * s22v;
  var C222 = G12 * s22u + G22 * s22v;

  return {
    G11: G11, G12: G12, G22: G22, sqrtDet: sqrtDet, sine: sine,
    C111: C111, C112: C112, C121: C121, C122: C122, C221: C221, C222: C222
  };
}

// Build the scalar energy matrix A (size Ncp x Ncp) shared by all three
// environment coordinates.
function assembleEnergyMatrix (snapshot, quadrature) {
  var nU = snapshot.size[0];
  var nV = snapshot.size[1];
  var N = nU * nV;
  var A = new Float64Array(N * N);
  var lambda = snapshot.lambda;
  var maxSine = Infinity;
  var minSine = Infinity;

  for (var qp = 0; qp < quadrature.length; qp++) {
    var q = quadrature[qp];
    var nd = nodeData(snapshot, q.u, q.v);
    var md = metricData(nd);
    minSine = Math.min(minSine, md.sine);
    maxSine = Math.max(maxSine, md.sine);

    var G = [md.G11, md.G12, md.G12, md.G22];
    var count = nd.active;
    var mk = new Float64Array(count * 3); // [H11, H12, H22] for each active basis fn
    var h11, h12, h22;
    for (var kk = 0; kk < count; kk++) {
      h11 = nd.Ruu[kk] - md.C111 * nd.Ru[kk] - md.C112 * nd.Rv[kk];
      h12 = nd.Ruv[kk] - md.C121 * nd.Ru[kk] - md.C122 * nd.Rv[kk];
      h22 = nd.Rvv[kk] - md.C221 * nd.Ru[kk] - md.C222 * nd.Rv[kk];
      mk[kk * 3] = h11;
      mk[kk * 3 + 1] = h12;
      mk[kk * 3 + 2] = h22;
    }

    var qw = q.w * md.sqrtDet;
    for (var a = 0; a < count; a++) {
      // S_a = G M_a G, stored as a 2x2 symmetric matrix (s00, s01, s11).
      var m00 = mk[a * 3];
      var m01 = mk[a * 3 + 1];
      var m11 = mk[a * 3 + 2];
      var gm00 = G[0] * m00 + G[1] * m01;
      var gm01 = G[0] * m01 + G[1] * m11;
      var gm10 = G[2] * m00 + G[3] * m01;
      var gm11 = G[2] * m01 + G[3] * m11;
      var s00 = gm00 * G[0] + gm01 * G[2];
      var s01 = gm00 * G[1] + gm01 * G[3];
      var s10 = gm10 * G[0] + gm11 * G[2];
      var s11 = gm10 * G[1] + gm11 * G[3];
      var ia = nd.idx[a];
      var ra = nd.R[a];
      for (var b = 0; b < count; b++) {
        var mb00 = mk[b * 3];
        var mb01 = mk[b * 3 + 1];
        var mb11 = mk[b * 3 + 2];
        var bend = s00 * mb00 + s01 * mb01 + s10 * mb01 + s11 * mb11;
        var mass = lambda * ra * nd.R[b];
        var val = qw * (bend + mass);
        var ib = nd.idx[b];
        A[ia * N + ib] += val;
      }
    }
  }

  // The bilinear form is symmetric; symmetrize to remove accumulated roundoff.
  for (var i = 0; i < N; i++) {
    for (var j = i + 1; j < N; j++) {
      var avg = 0.5 * (A[i * N + j] + A[j * N + i]);
      A[i * N + j] = avg;
      A[j * N + i] = avg;
    }
  }

  return { matrix: A, size: N, minSine: minSine, maxSine: maxSine };
}

function evaluateReference (snapshot, u, v) {
  var nd = nodeData(snapshot, u, v);
  return [nd.point[0], nd.point[1], nd.point[2]];
}

function evaluateBasisRow (snapshot, u, v) {
  var nd = nodeData(snapshot, u, v);
  var nU = snapshot.size[0];
  var nV = snapshot.size[1];
  var row = new Float64Array(nU * nV);
  for (var k = 0; k < nd.active; k++) row[nd.idx[k]] = nd.R[k];
  return row;
}

function createSurfaceOperator (snapshot) {
  if (!snapshot || snapshot.degree.length !== 2 || snapshot.size.length !== 2) {
    throw new RangeError('Surface operator requires a two-parameter surface');
  }
  var quadrature = makeQuadrature(
    snapshot.knots[0], snapshot.degree[0], snapshot.size[0],
    snapshot.knots[1], snapshot.degree[1], snapshot.size[1]
  );
  if (quadrature.length === 0) throw new RangeError('No nonzero knot rectangle available for integration');

  var assembled = assembleEnergyMatrix(snapshot, quadrature);
  return {
    size: snapshot.size.slice(),
    degree: snapshot.degree.slice(),
    controlCount: assembled.size,
    energyMatrix: assembled.matrix,
    quadratureCount: quadrature.length,
    minTangentSine: assembled.minSine,
    maxTangentSine: assembled.maxSine,
    evaluateReference: function (u, v) { return evaluateReference(snapshot, u, v); },
    evaluateBasisRow: function (u, v) { return evaluateBasisRow(snapshot, u, v); }
  };
}

module.exports = {
  createSurfaceOperator: createSurfaceOperator,
  makeQuadrature: makeQuadrature,
  nodeData: nodeData,
  metricData: metricData,
  assembleEnergyMatrix: assembleEnergyMatrix
};

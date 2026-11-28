'use strict';

//
// Analytical rational derivative evaluation for total derivative order <= 2.
// This is the homogeneous quotient rule: with A = w * P (the homogeneous
// numerator) and W the accumulated weight, the rational point is P = A / W and
//
//   D^a P = (D^a A - sum_{0 < b <= a} C(a,b) D^b W D^(a-b) P) / W
//
// where the multinomial coefficient C(a,b) is written out per partial order.
// Both parameter directions may have varying weights; no finite differences
// are used. src/evaluate.js keeps the generated evaluator for points and
// non-rational derivatives, and routes 3D rational surface derivatives and
// any rational second derivative through this evaluator so that all three
// storage types agree.
//

var basis = require('./bspline-basis');

function uniformKnots (size, degree, boundary) {
  var out = new Array(size + degree + 1);
  for (var i = 0; i <= size + degree; i++) {
    if (boundary === 'open') out[i] = i;
    else out[i] = Math.max(degree, Math.min(size, i));
  }
  return out;
}

function readNdarrayScalar (data, idx, isGeneric) {
  if (isGeneric) return data.get.apply(data, idx);
  var offset = data.offset || 0;
  var s = offset;
  for (var i = 0; i < idx.length; i++) s += (data.stride[i] || 0) * idx[i];
  return data.data[s];
}

function isNdarrayLike (x) {
  return x && (typeof x.get === 'function' || (x.data !== undefined && x.shape !== undefined));
}

function makeReaders (nurbs, dimension) {
  var points = nurbs.points;
  var weights = nurbs.weights;
  var ptsNd = isNdarrayLike(points);
  var wtsNd = isNdarrayLike(weights);
  var capacity = dimension == null ? nurbs.dimension : dimension;

  return {
    // scalar coordinate accessor, idx has splineDimension + 1 entries
    point: function (idx) {
      return ptsNd ? readNdarrayScalar(points, idx, typeof points.get === 'function') : readArrayOfArrays(points, idx);
    },
    // full point vector
    vector: function (idx) {
      var vec = new Array(capacity);
      for (var c = 0; c < capacity; c++) {
        var idxc = idx.slice();
        idxc[idx.length - 1] = c;
        vec[c] = ptsNd ? readNdarrayScalar(points, idxc, typeof points.get === 'function') : readArrayOfArrays(points, idxc);
      }
      return vec;
    },
    weight: function (idx) {
      return wtsNd ? readNdarrayScalar(weights, idx, typeof weights.get === 'function') : readArrayOfArrays(weights, idx);
    }
  };
}

function readArrayOfArrays (data, idx) {
  var ptr = data;
  for (var i = 0; i < idx.length; i++) ptr = ptr[idx[i]];
  return ptr;
}

function knotsFor (nurbs, d) {
  if (nurbs.knots && nurbs.knots[d]) return nurbs.knots[d];
  return uniformKnots(nurbs.size[d], nurbs.degree[d], nurbs.boundary[d]);
}

function domainOf (nurbs, d) {
  var k = knotsFor(nurbs, d);
  var p = nurbs.degree[d];
  var n = nurbs.size[d];
  return [k[p], k[n]];
}

// Partial derivatives of the homogeneous numerator and weight at (u, v).
// Returns vectors A[(a,b)] and scalars W[(a,b)] for a + b <= 2.
function homogeneous (nurbs, readers, u, v) {
  var pU = nurbs.degree[0];
  var pV = nurbs.degree[1];
  var nU = nurbs.size[0];
  var nV = nurbs.size[1];
  var kU = knotsFor(nurbs, 0);
  var kV = knotsFor(nurbs, 1);
  var bu = basis.derivatives(kU, pU, nU, u);
  var bv = basis.derivatives(kV, pV, nV, v);
  var i, j, a, b, w, c;
  var dim = nurbs.dimension;
  var num = {}; var den = {};
  var orders = [[0, 0], [1, 0], [0, 1], [2, 0], [1, 1], [0, 2]];

  for (var o = 0; o < orders.length; o++) {
    num[orders[o][0] + ',' + orders[o][1]] = new Float64Array(dim);
    den[orders[o][0] + ',' + orders[o][1]] = 0;
  }

  for (a = 0; a <= pU; a++) {
    var row = bu.base + a;
    for (b = 0; b <= pV; b++) {
      var col = bv.base + b;
      w = readers.weight([row, col]);
      var vec = readers.vector([row, col, 0]);
      var bu0 = bu.values[a]; var bu1 = bu.first[a]; var bu2 = bu.second[a];
      var bv0 = bv.values[b]; var bv1 = bv.first[b]; var bv2 = bv.second[b];
      var n00 = w * bu0 * bv0;
      den['0,0'] += n00;
      den['1,0'] += w * bu1 * bv0;
      den['0,1'] += w * bu0 * bv1;
      den['2,0'] += w * bu2 * bv0;
      den['1,1'] += w * bu1 * bv1;
      den['0,2'] += w * bu0 * bv2;
      for (c = 0; c < dim; c++) {
        var xc = vec[c];
        num['0,0'][c] += n00 * xc;
        num['1,0'][c] += w * bu1 * bv0 * xc;
        num['0,1'][c] += w * bu0 * bv1 * xc;
        num['2,0'][c] += w * bu2 * bv0 * xc;
        num['1,1'][c] += w * bu1 * bv1 * xc;
        num['0,2'][c] += w * bu0 * bv2 * xc;
      }
    }
  }
  return { num: num, den: den };
}

function quotient (nurbs, readers, u, v) {
  var h = homogeneous(nurbs, readers, u, v);
  var A = h.num; var W = h.den;
  var out = {};
  var w0 = W['0,0'];

  var dim = A['0,0'].length;
  var S = new Array(dim);
  var c;
  for (c = 0; c < dim; c++) S[c] = A['0,0'][c] / w0;
  out.point = S;
  out.u = new Array(dim);
  out.v = new Array(dim);
  out.uu = new Array(dim);
  out.uv = new Array(dim);
  out.vv = new Array(dim);
  for (c = 0; c < dim; c++) {
    out.u[c] = (A['1,0'][c] - W['1,0'] * S[c]) / w0;
    out.v[c] = (A['0,1'][c] - W['0,1'] * S[c]) / w0;
  }
  for (c = 0; c < dim; c++) {
    out.uu[c] = (A['2,0'][c] - 2 * W['1,0'] * out.u[c] - W['2,0'] * S[c]) / w0;
    out.uv[c] = (A['1,1'][c] - W['1,0'] * out.v[c] - W['0,1'] * out.u[c] - W['1,1'] * S[c]) / w0;
    out.vv[c] = (A['0,2'][c] - 2 * W['0,1'] * out.v[c] - W['0,2'] * S[c]) / w0;
  }
  out.weight = w0;
  return out;
}

// One-parameter rational derivatives by the same quotient rule.
function curveQuotient (nurbs, readers, t) {
  var p = nurbs.degree[0];
  var n = nurbs.size[0];
  var knot = knotsFor(nurbs, 0);
  var b = basis.derivatives(knot, p, n, t);
  var k, w;
  var W = [0, 0, 0];
  var A = [[0, 0, 0], [0, 0, 0], [0, 0, 0]];
  for (k = 0; k <= p; k++) {
    var idx = b.base + k;
    w = readers.weight([idx]);
    var vec = readers.vector([idx, 0]);
    var b0 = b.values[k]; var b1 = b.first[k]; var b2 = b.second[k];
    W[0] += w * b0;
    W[1] += w * b1;
    W[2] += w * b2;
    var c;
    for (c = 0; c < A[0].length; c++) {
      A[0][c] += w * b0 * vec[c];
      A[1][c] += w * b1 * vec[c];
      A[2][c] += w * b2 * vec[c];
    }
  }
  var w0 = W[0];
  var out = {};
  out.point = A[0].map(function (v) { return v / w0; });
  var S = out.point;
  out.first = A[1].map(function (v, c) { return (v - W[1] * S[c]) / w0; });
  out.second = [];
  for (var c2 = 0; c2 < S.length; c2++) {
    out.second[c2] = (A[2][c2] - 2 * W[1] * out.first[c2] - W[2] * S[c2]) / w0;
  }
  return out;
}

function createEvaluator (nurbs, derivative) {
  var readers = makeReaders(nurbs);
  var sd = nurbs.splineDimension;
  if (sd === 1) {
    var order1 = derivative[0];
    var dim1 = nurbs.dimension;
    return function (out, t) {
      var r = curveQuotient(nurbs, readers, t);
      if (!out) out = [];
      var c, src;
      if (order1 === 0) src = r.point;
      else if (order1 === 1) src = r.first;
      else if (order1 === 2) src = r.second;
      else throw new Error('Unsupported rational curve derivative order ' + order1);
      for (c = 0; c < dim1; c++) out[c] = src[c];
      return out;
    };
  }
  if (sd !== 2) {
    throw new Error('Rational second derivatives are only implemented for curves and surfaces.');
  }
  var du = derivative[0];
  var dv = derivative[1];
  return function (out, u, v) {
    var r = quotient(nurbs, readers, u, v);
    if (!out) out = [];
    var src;
    if (du === 0 && dv === 0) src = r.point;
    else if (du === 1 && dv === 0) src = r.u;
    else if (du === 0 && dv === 1) src = r.v;
    else if (du === 2 && dv === 0) src = r.uu;
    else if (du === 1 && dv === 1) src = r.uv;
    else if (du === 0 && dv === 2) src = r.vv;
    else throw new Error('Unsupported derivative order [' + du + ', ' + dv + ']');
    for (var c = 0; c < nurbs.dimension; c++) out[c] = src[c];
    return out;
  };
}

module.exports = {
  createEvaluator: createEvaluator,
  quotient: quotient,
  makeReaders: makeReaders,
  uniformKnots: uniformKnots,
  domainOf: domainOf,
  knotsFor: knotsFor
};

'use strict';

//
// B-spline basis values and derivatives up to order 2 for one parameter
// direction. Works with explicit (possibly repeated) knot vectors and is used
// both by the rational second-derivative evaluator and by the variational
// operators. All values are returned for the p + 1 active control indices
// base .. base + p.
//

function findSpan (knots, degree, size, t) {
  // knots must have length size + degree + 1
  if (t >= knots[size]) return size - 1;
  if (t <= knots[degree]) return degree;
  var low = degree;
  var high = size;
  var mid = (low + high) >> 1;
  while (t < knots[mid] || t >= knots[mid + 1]) {
    if (t < knots[mid]) high = mid;
    else low = mid;
    mid = (low + high) >> 1;
  }
  return mid;
}

function derivatives (knots, degree, size, t) {
  var p = degree;
  var span = findSpan(knots, p, size, t);
  var base = span - p;
  var len = p + 2;
  var prevVal = new Float64Array(len);
  var prevDer = new Float64Array(len);
  var prevDer2 = new Float64Array(len);
  var curVal = new Float64Array(len);
  var curDer = new Float64Array(len);
  var curDer2 = new Float64Array(len);
  var j, k, i, d1, d2, t1, t2;

  prevVal[p] = 1;

  for (k = 1; k <= p; k++) {
    curVal.fill(0);
    curDer.fill(0);
    curDer2.fill(0);
    for (j = p - k; j <= p; j++) {
      i = base + j;
      d1 = knots[i + k] - knots[i];
      d2 = knots[i + k + 1] - knots[i + 1];
      t1 = d1 > 0 ? (t - knots[i]) / d1 : 0;
      t2 = d2 > 0 ? (knots[i + k + 1] - t) / d2 : 0;
      curVal[j] = t1 * prevVal[j] + t2 * prevVal[j + 1];
      curDer[j] = k * (
        (d1 > 0 ? prevVal[j] / d1 : 0) -
        (d2 > 0 ? prevVal[j + 1] / d2 : 0)
      );
      curDer2[j] = k * (
        (d1 > 0 ? prevDer[j] / d1 : 0) -
        (d2 > 0 ? prevDer[j + 1] / d2 : 0)
      );
    }
    var tmp = prevVal; prevVal = curVal; curVal = tmp;
    tmp = prevDer; prevDer = curDer; curDer = tmp;
    tmp = prevDer2; prevDer2 = curDer2; curDer2 = tmp;
  }

  return {
    span: span,
    base: base,
    values: prevVal,
    first: prevDer,
    second: prevDer2
  };
}

module.exports = {
  findSpan: findSpan,
  derivatives: derivatives
};

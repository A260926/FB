// Effect-size confidence intervals and power for one-sample t tests,
// computed from the noncentral t distribution.
//
//   make jstat.js && node examples/effect_size_ci.js
//
var jStat = require('../dist/jstat.js');
var nct = jStat.noncentralt;

function fmt(v) {
  return (typeof v === 'number') ? v.toPrecision(6) : String(v);
}

// Find ncp such that P(T <= t; df, ncp) = target by bisection
// (the cdf should be decreasing in ncp).
function solveNcp(t, df, target) {
  var lo = t - 40, hi = t + 40;
  for (var i = 0; i < 200; i++) {
    var mid = (lo + hi) / 2;
    if (nct.cdf(t, df, mid) > target) lo = mid; else hi = mid;
  }
  return (lo + hi) / 2;
}

var studies = [
  { n: 20,   t: 2.5 },
  { n: 60,   t: 6.1 },
  { n: 400,  t: 18.3 },
  { n: 1500, t: 41.0 },
  { n: 5000, t: 72.4 }
];

console.log('95% CI for Cohen\'s d (one-sample t)');
console.log('n\tt\td_hat\tlower\tupper\tcdf(t; ncp=t)');
studies.forEach(function(s) {
  var df = s.n - 1, rn = Math.sqrt(s.n);
  var lower = solveNcp(s.t, df, 0.975) / rn;
  var upper = solveNcp(s.t, df, 0.025) / rn;
  console.log([s.n, s.t, fmt(s.t / rn), fmt(lower), fmt(upper),
               fmt(nct.cdf(s.t, df, s.t))].join('\t'));
});

console.log('\ncdf(t; df, ncp) while ncp increases (t = ncp + 1)');
console.log('df\tncp\tcdf');
[[30, 5], [30, 25], [30, 35], [30, 40], [300, 60], [3000, 120]].forEach(function(r) {
  console.log([r[0], r[1], fmt(nct.cdf(r[1] + 1, r[0], r[1]))].join('\t'));
});

console.log('\npower of a two-sided 5% test, d = 0.5');
console.log('n\tpower');
[10, 40, 100, 400, 3000, 8000].forEach(function(n) {
  var df = n - 1, ncp = 0.5 * Math.sqrt(n);
  var tc = jStat.studentt.inv(0.975, df);
  var power = 1 - nct.cdf(tc, df, ncp) + nct.cdf(-tc, df, ncp);
  console.log([n, fmt(power)].join('\t'));
});

var t0 = process.hrtime();
var calls = 0;
for (var df = 5; df <= 2000; df *= 2) {
  for (var ncp = -20; ncp <= 60; ncp += 2.5) {
    nct.cdf(ncp + 1.5, df, ncp);
    calls++;
  }
}
var dt = process.hrtime(t0);
console.log('\n' + calls + ' cdf calls: ' + (dt[0] * 1e3 + dt[1] / 1e6).toFixed(1) + ' ms');

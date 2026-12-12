import tape from 'tape';
import * as vega from '../index.js';

const loess = vega.regressionLoess;

// Deterministic LCG (same generator used by examples/loess_report.mjs).
function lcg(seed) {
  let s = seed >>> 0;
  return () => ((s = (Math.imul(s, 1664525) + 1013904223) >>> 0) / 4294967296);
}

// Satisfaction-style table: x in 1..7 with hundreds of rows per value.
function survey(n, seed) {
  const r = lcg(seed), rows = [];
  for (let i = 0; i < n; ++i) {
    const score = 1 + Math.floor(r() * 7);
    const minutes = 30 - 2.5 * score + (r() - 0.5) * 12 + (r() < 0.03 ? 90 * r() : 0);
    rows.push({id: i, score, minutes});
  }
  return rows;
}

// Max relative coordinate gap between two equal-length curves.
function relativeGap(a, b) {
  if (a.length !== b.length) return Infinity;
  let gap = 0, scale = 1;
  for (let i = 0; i < a.length; ++i) {
    gap = Math.max(gap, Math.abs(a[i][0] - b[i][0]), Math.abs(a[i][1] - b[i][1]));
    scale = Math.max(scale, Math.abs(a[i][0]), Math.abs(a[i][1]));
  }
  return gap / scale;
}

const X = d => d.score;
const Y = d => d.minutes;

tape('regressionLoess is invariant to row order with repeated x', t => {
  const rows = survey(3000, 42);
  const bw = 0.1;
  const base = loess(rows, X, Y, bw);

  t.equal(base.length, 7, 'one point per distinct score');
  t.ok(base.every(p => Number.isFinite(p[1])), 'all y values finite');

  const byMinutes = rows.slice().sort((a, b) => a.minutes - b.minutes);
  const reversed = rows.slice().reverse();

  t.ok(relativeGap(base, loess(byMinutes, X, Y, bw)) <= 1e-9,
    'sorting by another column does not change the curve');
  t.ok(relativeGap(base, loess(reversed, X, Y, bw)) <= 1e-9,
    'reversing row order does not change the curve');

  const r = lcg(7);
  let worst = 0;
  for (let p = 0; p < 10; ++p) {
    const perm = rows.slice();
    for (let i = perm.length - 1; i > 0; --i) {
      const j = Math.floor(r() * (i + 1));
      [perm[i], perm[j]] = [perm[j], perm[i]];
    }
    worst = Math.max(worst, relativeGap(base, loess(perm, X, Y, bw)));
  }
  t.ok(worst <= 1e-9, `10 random permutations stable (worst relative gap ${worst})`);

  t.end();
});

tape('regressionLoess is invariant when the table is duplicated with the same bandwidth fraction', t => {
  const rows = survey(3000, 42);
  const bw = 0.1; // n=3000 -> 300 neighbors; duplicated n=6000 -> 600
  const base = loess(rows, X, Y, bw);
  const doubled = loess(rows.concat(rows), X, Y, bw);

  t.equal(doubled.length, base.length);
  t.ok(relativeGap(base, doubled) <= 1e-9,
    `duplicated table matches (relative gap ${relativeGap(base, doubled)})`);
  t.end();
});

tape('regressionLoess ignores empty, non-numeric and infinite x/y rows', t => {
  const rows = survey(3000, 42);
  const clean = loess(rows, X, Y, 0.1);

  const contaminated = rows.slice();
  contaminated.splice(100, 0, {id: -1, score: '', minutes: 12});
  contaminated.splice(200, 0, {id: -2, score: 4, minutes: Infinity});
  contaminated.push(
    {id: -3, score: null, minutes: 5},
    {id: -4, score: 5, minutes: null},
    {id: -5, score: 'not-a-number', minutes: 5},
    {id: -6, score: -Infinity, minutes: 5},
    {id: -7, score: 6, minutes: -Infinity},
    {id: -8, score: '   ', minutes: 5}
  );

  const curve = loess(contaminated, X, Y, 0.1);
  t.equal(curve.length, clean.length, 'bad rows add no output points');
  t.ok(curve.every(p => Number.isFinite(p[0]) && Number.isFinite(p[1])), 'output is fully finite');
  t.ok(!curve.some(p => p[0] === 0), 'empty-string x does not become a spurious x=0 point');
  t.ok(relativeGap(clean, curve) <= 1e-12, 'curve equals the clean-table result');

  t.deepEqual(loess([], X, Y, 0.3), [], 'empty data returns an empty array');
  t.deepEqual(
    loess([{score: '', minutes: 1}, {score: 2, minutes: Infinity}], X, Y, 0.3),
    [],
    'all-invalid data returns an empty array'
  );

  t.end();
});

tape('regressionLoess reproduces an exact linear trend for distinct x', t => {
  // All x distinct -> historical row-wise path; an exactly linear series is
  // recovered by the local linear fits up to floating-point rounding.
  const data = [];
  for (let i = 0; i < 40; ++i) data.push({x: i, y: 2 + 3 * i});

  const curve = loess(data, d => d.x, d => d.y, 0.5);
  t.equal(curve.length, 40);
  let maxErr = 0;
  for (const [x, y] of curve) maxErr = Math.max(maxErr, Math.abs(y - (2 + 3 * x)));
  t.ok(maxErr < 1e-9, `linear trend recovered (max error ${maxErr})`);
  t.end();
});

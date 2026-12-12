import ols from './ols.js';
import {Epsilon} from '../constants.js';
import {finiteNumber} from './valid.js';

const maxiters = 2;

// Deterministic, order-independent LOESS for data with repeated x values.
//
// The historical row-wise implementation slides a fixed-size window of
// `bw = floor(bandwidth * n)` rows over a stably sorted array; when many
// rows share an x value the window cuts through tie blocks and the tie
// breaking depends on the incoming row order, so permuting the same table
// moves the curve substantially. This engine instead canonicalizes the
// valid rows by x (and y within an x group) and fits one local regression
// per unique x. Every row still counts: groups carry their row multiplicity
// in the weighted moments, and the robust bisquare weights are still
// computed per row from its residual against its x-group fit, with the same
// three passes / median / 6*median / Epsilon floor as the original.
//
// Because every quantity is a function of the multiset of valid rows,
// reordering the input leaves the result unchanged, and replicating every
// row (with the bandwidth row count doubling with n) scales all weighted
// sums and medians together, leaving the normalized fits unchanged up to
// floating-point rounding.

// Standard tricube kernel. The arithmetic matches the original one-liner
// `(x = 1 - x*x*x) * x*x`, which evaluates to `(1 - z^3)^3` for z >= 0.
function tricube(z) {
  const u = 1 - z * z * z;
  return u * u * u;
}

// Median of residuals, using the same middle-value (or mean of the two
// middle values) convention as d3-array's median used by the legacy path.
function medianResiduals(residuals) {
  const sorted = Float64Array.from(residuals).sort();
  const n = sorted.length;
  if (n === 0) return 0;
  const mid = n >> 1;
  return (n & 1) ? sorted[mid] : (sorted[mid - 1] + sorted[mid]) * 0.5;
}

export default function loessGrouped(data, x, y, bandwidth) {
  // Group the valid rows by their coerced x value.
  const groups = new Map();
  let n = 0;
  for (let i = 0; i < data.length; ++i) {
    const d = data[i];
    const xv = finiteNumber(x(d));
    if (xv === null) continue;
    const yv = finiteNumber(y(d));
    if (yv === null) continue;

    let ys = groups.get(xv);
    if (ys === undefined) {
      ys = [];
      groups.set(xv, ys);
    }
    ys.push(yv);
    ++n;
  }

  if (n === 0) return [];

  // Bandwidth keeps the historical meaning: bw is the number of valid rows
  // participating in each fit, i.e. the bandwidth fraction of n.
  let fraction = Number(bandwidth);
  if (!Number.isFinite(fraction)) fraction = 0; // undefined/NaN -> bw = 2
  const bw = Math.max(2, Math.trunc(fraction * n));

  // Canonical group order and canonical within-group y order.
  const gx = Array.from(groups.keys()).sort((a, b) => a - b);
  const U = gx.length;
  const gStart = new Int32Array(U);
  const gCount = new Int32Array(U);
  const sy = new Float64Array(n);

  // Mean-center with the same online formulation as points().
  let ux = 0, uy = 0, pos = 0;
  for (let j = 0; j < U; ++j) {
    const ys = groups.get(gx[j]);
    ys.sort((a, b) => a - b);
    const c = ys.length;
    gStart[j] = pos;
    gCount[j] = c;
    const xj = gx[j];
    for (let k = 0; k < c; ++k) {
      const yv = ys[k];
      sy[pos] = yv;
      uy += (yv - uy) / (pos + 1);
      ux += (xj - ux) / (pos + 1);
      ++pos;
    }
  }

  const Xc = new Float64Array(U);
  for (let j = 0; j < U; ++j) Xc[j] = gx[j] - ux;
  const Yc = new Float64Array(n);
  for (let i = 0; i < n; ++i) Yc[i] = sy[i] - uy;

  // For each unique x, choose the contiguous range of x-groups covering the
  // bw nearest rows (expand the nearer side first; ties favour the left).
  // The kernel scale is the distance to the farther window edge, mirroring
  // the legacy edge/denom rule, with its zero-distance singularity guard.
  const winL = new Int32Array(U);
  const winR = new Int32Array(U);
  const invEdge = new Float64Array(U);
  for (let j = 0; j < U; ++j) {
    let l = j, r = j, have = gCount[j];

    while (have < bw) {
      const canLeft = l > 0;
      const canRight = r + 1 < U;
      if (!canLeft && !canRight) break;
      const dl = canLeft ? gx[j] - gx[l - 1] : Infinity;
      const dr = canRight ? gx[r + 1] - gx[j] : Infinity;
      if (dl <= dr) {
        --l;
        have += gCount[l];
      } else {
        ++r;
        have += gCount[r];
      }
    }

    winL[j] = l;
    winR[j] = r;
    const edge = Math.max(gx[j] - gx[l], gx[r] - gx[j]);
    invEdge[j] = edge === 0 ? 1 : 1 / edge;
  }

  // Per-row robust weights; every repeated row keeps its own weight.
  const robustWeights = new Float64Array(n).fill(1);
  const yhat = new Float64Array(U);
  const residuals = new Float64Array(n);
  const groupW = new Float64Array(U); // sum of robust weights in a group
  const groupY = new Float64Array(U); // sum of centered y * robust weight

  for (let iter = 0; iter <= maxiters; ++iter) {
    // Aggregate the per-row robust moments into per-x-group moments. The
    // tricube weight only depends on the group's x, so a group contributes
    // t * (sum of row robust weights) to W/X/X2 and t * (sum y*rw) to Y/XY.
    for (let j = 0; j < U; ++j) {
      const s = gStart[j], e = s + gCount[j];
      let sw = 0, syw = 0;
      for (let r = s; r < e; ++r) {
        const w = robustWeights[r];
        sw += w;
        syw += Yc[r] * w;
      }
      groupW[j] = sw;
      groupY[j] = syw;
    }

    for (let j = 0; j < U; ++j) {
      const dx = Xc[j];
      const inv = invEdge[j];
      const l = winL[j], r = winR[j];

      let W = 0, X = 0, Y = 0, XY = 0, X2 = 0;
      for (let k = l; k <= r; ++k) {
        const xk = Xc[k];
        const t = tricube(Math.abs(dx - xk) * inv);
        const ty = t * groupY[k];
        const w = t * groupW[k];
        const xkw = xk * w;

        W += w;
        X += xkw;
        Y += ty;
        XY += xk * ty;
        X2 += xk * xkw;
      }

      // linear regression fit in mean-centered coordinates
      const [a, b] = ols(X / W, Y / W, XY / W, X2 / W);
      yhat[j] = a + b * dx;
    }

    if (iter === maxiters) break;

    // Per-row absolute residual against the fit at its own x group.
    for (let j = 0; j < U; ++j) {
      const fit = yhat[j];
      const s = gStart[j], e = s + gCount[j];
      for (let r = s; r < e; ++r) {
        residuals[r] = Math.abs(Yc[r] - fit);
      }
    }

    const medianResidual = medianResiduals(residuals);
    if (Math.abs(medianResidual) < Epsilon) break;

    for (let i = 0; i < n; ++i) {
      const arg = residuals[i] / (6 * medianResidual);
      // default to Epsilon (rather than zero) for large deviations, keeping
      // weights tiny but non-zero prevents singularities
      if (arg >= 1) {
        robustWeights[i] = Epsilon;
      } else {
        const w = 1 - arg * arg;
        robustWeights[i] = w * w;
      }
    }
  }

  // One output point per unique x, de-centered back to raw coordinates.
  const out = new Array(U);
  for (let j = 0; j < U; ++j) {
    out[j] = [gx[j], yhat[j] + uy];
  }
  return out;
}

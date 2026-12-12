import loessLegacy from './loess-legacy.js';
import loessGrouped from './loess-grouped.js';
import {collectValidRows} from './valid.js';

// Fit a smoothed, non-parametric trend line with LOESS (locally-estimated
// scatterplot smoothing). `bandwidth` is a [0, 1] fraction of the number
// of valid rows and sets the number of nearest-neighbor rows used by each
// local fit; the returned value is an array of [x, y] pairs with one point
// per distinct valid x.
//
// Rows with null/undefined/empty-string/non-numeric/Infinity x or y are
// dropped before fitting, so the result depends only on the multiset of
// valid rows: reordering the input (or replicating the table while the
// bandwidth row count scales with n) no longer changes the curve.
//
// For inputs whose valid x values are all distinct the historical row-wise
// implementation is used verbatim, preserving the exact legacy output;
// inputs with repeated x use the canonical grouped engine, which aggregates
// repeated rows by x while keeping every row's weight and the same robust
// LOESS procedure.
export default function regressionLoess(data, x, y, bandwidth) {
  const {rows, duplicateX} = collectValidRows(data, x, y);

  if (rows.length === 0) return [];

  // A single valid point has no local regression to perform; the grouped
  // engine returns that point's value directly.
  if (duplicateX || rows.length === 1) {
    return loessGrouped(rows, x, y, bandwidth);
  }

  return loessLegacy(rows, x, y, bandwidth);
}

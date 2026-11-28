'use strict';

//
// Small dense linear algebra helpers (row-major Float64Array matrices).
// Only the Node.js standard library is used; everything is deterministic.
//
// The fairing plan keeps the energy matrix A and the constraint matrix B
// factored by Cholesky, then works with Y = L^-1 B^T (L L^T = A). The
// minimum-energy constrained displacement is x = L^-T Y^+ r, where r is the
// constraint right-hand side and Y^+ is the Moore-Penrose pseudoinverse of Y
// (Y = U Sigma V^T). Working through Y instead of the normal-equations
// Schur complement S = B A^-1 B^T squares the condition number: cond(Y) is
// sqrt(cond(S)), which keeps the constraint residual near machine precision.
//

// Cholesky factorization A = L L^T (lower triangular). Throws on a
// non-positive pivot. A must be symmetric positive definite.
function choleskyFactor (A, n) {
  var L = new Float64Array(A.slice(0, n * n));
  var j, k, i, s, ljj, inv;
  for (j = 0; j < n; j++) {
    s = L[j * n + j];
    for (k = 0; k < j; k++) s -= L[j * n + k] * L[j * n + k];
    if (!(s > 0) || !isFinite(s)) {
      throw new Error('Cholesky pivot ' + j + ' is not positive (' + s + ')');
    }
    ljj = Math.sqrt(s);
    L[j * n + j] = ljj;
    inv = 1 / ljj;
    for (i = j + 1; i < n; i++) {
      var t = L[i * n + j];
      for (k = 0; k < j; k++) t -= L[i * n + k] * L[j * n + k];
      L[i * n + j] = t * inv;
    }
  }
  return L;
}

// Solve L X = B by forward substitution. L is n x n lower triangular, B is
// n x nrhs. Returns X (n x nrhs).
function forwardSolve (L, n, B, nrhs) {
  var X = new Float64Array(n * nrhs);
  for (var c = 0; c < nrhs; c++) {
    for (var i = 0; i < n; i++) {
      var y = B[i * nrhs + c];
      for (var k = 0; k < i; k++) y -= L[i * n + k] * X[k * nrhs + c];
      X[i * nrhs + c] = y / L[i * n + i];
    }
  }
  return X;
}

// Solve L^T X = B by back substitution. L is n x n lower triangular, B is
// n x nrhs. Returns X (n x nrhs).
function backSolveTranspose (L, n, B, nrhs) {
  var X = new Float64Array(n * nrhs);
  for (var c = 0; c < nrhs; c++) {
    for (var i = n - 1; i >= 0; i--) {
      var y = B[i * nrhs + c];
      for (var k = i + 1; k < n; k++) y -= L[k * n + i] * X[k * nrhs + c];
      X[i * nrhs + c] = y / L[i * n + i];
    }
  }
  return X;
}

// One-sided Jacobi SVD of an arbitrary (rows x cols) matrix.
// Y = U Sigma V^T computed without squaring the condition number, so small
// singular values keep their relative accuracy. Internally the shorter side is
// used as the column count (transposing when rows < cols).
// Returns
//   { sigma: Float64Array(k), Ucolumns: array of k Float64Array(rows),
//     V: array of k Float64Array(cols) },  k = min(rows, cols),
//   where Ucolumns[j] = sigma_j * U_j and V[j] = V_j.
function jacobiSVD (Y, rows, cols, maxSweeps) {
  if (maxSweeps === undefined || maxSweeps === null) maxSweeps = 100;
  for (var fi = 0; fi < rows * cols; fi++) {
    if (!isFinite(Y[fi])) throw new Error('Jacobi SVD received a non-finite entry');
  }
  var transposed = rows < cols;
  var R = transposed ? cols : rows;
  var C = transposed ? rows : cols;
  var B = new Float64Array(R * C);
  var i, j, p, q;
  for (i = 0; i < rows; i++) {
    for (j = 0; j < cols; j++) {
      if (transposed) B[j * C + i] = Y[i * cols + j];
      else B[i * C + j] = Y[i * cols + j];
    }
  }
  var V = [];
  for (j = 0; j < C; j++) {
    V.push(new Float64Array(C));
    V[j][j] = 1;
  }
  var converged = false;
  var maxColumnSweeps = maxSweeps;
  for (var sweep = 0; sweep < maxColumnSweeps; sweep++) {
    var rotated = false;
    for (p = 0; p < C; p++) {
      for (q = p + 1; q < C; q++) {
        var alpha = 0;
        var beta = 0;
        var gamma = 0;
        for (i = 0; i < R; i++) {
          var bp = B[i * C + p];
          var bq = B[i * C + q];
          alpha += bp * bp;
          beta += bq * bq;
          gamma += bp * bq;
        }
        if (!(alpha > 0) || !(beta > 0)) continue;
        if (Math.abs(gamma) <= 1e-15 * Math.sqrt(alpha * beta)) continue;
        rotated = true;
        var tau = (beta - alpha) / (2 * gamma);
        var t = (tau >= 0 ? 1 : -1) / (Math.abs(tau) + Math.sqrt(1 + tau * tau));
        var cos = 1 / Math.sqrt(1 + t * t);
        var sin = t * cos;
        for (i = 0; i < R; i++) {
          var aip = B[i * C + p];
          var aiq = B[i * C + q];
          B[i * C + p] = cos * aip - sin * aiq;
          B[i * C + q] = sin * aip + cos * aiq;
        }
        for (i = 0; i < C; i++) {
          var vip = V[p][i];
          var viq = V[q][i];
          V[p][i] = cos * vip - sin * viq;
          V[q][i] = sin * vip + cos * viq;
        }
      }
    }
    if (!rotated) {
      converged = true;
      break;
    }
  }
  if (!converged) throw new Error('Jacobi SVD did not converge');

  var sigma = new Float64Array(C);
  var columns = [];
  for (j = 0; j < C; j++) {
    var norm = 0;
    for (i = 0; i < R; i++) norm += B[i * C + j] * B[i * C + j];
    norm = Math.sqrt(norm);
    sigma[j] = norm;
    var col = new Float64Array(R);
    if (norm > 0) {
      for (i = 0; i < R; i++) col[i] = B[i * C + j] / norm;
    }
    columns.push(col);
  }
  if (!transposed) {
    return { sigma: sigma, Ucolumns: columns, V: V };
  }
  // Y = (Y^T)^T. With Y^T = U' Sigma V'^T (U' has C=rows_of_Y^T rows, i.e.
  // cols rows of Y, and V' has rows_of_Y rows), Y = V' Sigma U'^T. Hence
  // U_j = V'_j (length `rows`) and V_j = U'_j (length `cols`).
  // V[j] (the j-th row of V') is the j-th column of the transposed matrix,
  // i.e. U'_j, and columns[j] is U'_j scaled by sigma_j (the normalized
  // column of Y^T), i.e. sigma_j U'_j.
  // With the uniform convention Ucolumns[j] = U_j (unit) and V[j] = V_j
  // (unit), tall and wide matrices share the same consumer code.
  // For the transposed case Y = V' Sigma U'^T, so U_j = V'_j = row j of V
  // (unit) and V_j = sigma_j U'_j = column j of the rotated Y^T (unit).
  // B = Y^T = W Sigma Z^T, where W (c x r) holds the left singular vectors
  // of B and Z (r x r) its right singular vectors. Then Y = B^T =
  // Z Sigma W^T, so for Y (r rows, c cols) the left vectors are Z (length r)
  // and the right vectors are W (length c).
  // In the loop above, V (accumulated) is Z and columns[j] (normalized) is W_j.
  var uCols = [];
  var vCols = [];
  for (j = 0; j < C; j++) {
    var uj = new Float64Array(rows);
    for (i = 0; i < rows; i++) uj[i] = V[j][i];
    uCols.push(uj);
    var vj = new Float64Array(cols);
    for (i = 0; i < cols; i++) vj[i] = columns[j][i];
    vCols.push(vj);
  }
  return { sigma: sigma, Ucolumns: uCols, V: vCols, transposed: true };
}

module.exports = {
  choleskyFactor: choleskyFactor,
  forwardSolve: forwardSolve,
  backSolveTranspose: backSolveTranspose,
  jacobiSVD: jacobiSVD
};

/**
 * Small, dependency-free linear algebra helpers.
 *
 * The workbench only needs dense solve/least-squares for dimensions up to 3
 * and a 2×2 eigenvalue routine (plus a general fallback used by tests).
 */

export function solveLinear(A, b, { tolerance = 1e-12 } = {}) {
  const n = A.length;
  if (b.length !== n) throw new Error('Dimension mismatch');
  const M = A.map((row, i) => [...row, b[i]]);
  let scale = 0;
  for (let i = 0; i < n; i += 1) {
    for (let j = 0; j < n; j += 1) scale = Math.max(scale, Math.abs(M[i][j]));
  }
  const pivotTolerance = tolerance * Math.max(1, scale);

  for (let col = 0; col < n; col += 1) {
    let pivot = col;
    for (let row = col + 1; row < n; row += 1) {
      if (Math.abs(M[row][col]) > Math.abs(M[pivot][col])) pivot = row;
    }
    if (Math.abs(M[pivot][col]) <= pivotTolerance) return null;
    if (pivot !== col) [M[pivot], M[col]] = [M[col], M[pivot]];

    const divisor = M[col][col];
    for (let j = col; j <= n; j += 1) M[col][j] /= divisor;
    for (let row = 0; row < n; row += 1) {
      if (row === col) continue;
      const factor = M[row][col];
      if (factor === 0) continue;
      for (let j = col; j <= n; j += 1) M[row][j] -= factor * M[col][j];
    }
  }
  return M.map((row) => row[n]);
}

export function solveLeastSquares(A, b, { damping = 1e-10 } = {}) {
  // Solve the normal equations with a tiny Tikhonov term. The augmented
  // systems are small and well scaled, and damping makes a (near-)singular
  // Jacobian fail gracefully instead of producing NaNs.
  const n = A[0].length;
  const m = A.length;
  const normal = Array.from({ length: n }, () => new Array(n).fill(0));
  const rhs = new Array(n).fill(0);
  for (let i = 0; i < m; i += 1) {
    for (let j = 0; j < n; j += 1) {
      rhs[j] += A[i][j] * b[i];
      for (let k = 0; k < n; k += 1) normal[j][k] += A[i][j] * A[i][k];
    }
  }
  let scale = 0;
  for (let i = 0; i < n; i += 1) scale = Math.max(scale, Math.abs(normal[i][i]));
  for (let i = 0; i < n; i += 1) normal[i][i] += damping * Math.max(1, scale);
  return solveLinear(normal, rhs);
}

export function norm(vector) {
  let sum = 0;
  for (const value of vector) sum += value * value;
  return Math.sqrt(sum);
}

export function maxAbs(vector) {
  let result = 0;
  for (const value of vector) result = Math.max(result, Math.abs(value));
  return result;
}

/**
 * Eigenvalues of a real 2×2 matrix. Returns [{ re, im }] in arbitrary order.
 */
export function eigen2x2(A) {
  const [[a, b], [c, d]] = A;
  const trace = a + d;
  const det = a * d - b * c;
  const discriminant = trace * trace - 4 * det;
  if (discriminant >= 0) {
    const root = Math.sqrt(discriminant);
    return [
      { re: (trace + root) / 2, im: 0 },
      { re: (trace - root) / 2, im: 0 },
    ];
  }
  const root = Math.sqrt(-discriminant);
  return [
    { re: trace / 2, im: root / 2 },
    { re: trace / 2, im: -root / 2 },
  ];
}

/**
 * General real eigenvalues via reduction to upper Hessenberg form followed by
 * the shifted QR algorithm. Used by tests and for future-dimensional systems.
 */
export function eigenGeneral(A) {
  const n = A.length;
  if (n === 0) return [];
  if (n === 1) return [{ re: A[0][0], im: 0 }];
  if (n === 2) return eigen2x2(A);

  const matrix = A.map((row) => [...row]);
  for (let k = 1; k < n - 1; k += 1) {
    let max = 0;
    let pivot = k;
    for (let i = k + 1; i < n; i += 1) {
      const value = Math.abs(matrix[i][k - 1]);
      if (value > max) {
        max = value;
        pivot = i;
      }
    }
    if (max === 0) continue;
    if (pivot !== k) {
      [matrix[pivot], matrix[k]] = [matrix[k], matrix[pivot]];
      for (let j = 0; j < n; j += 1) {
        [matrix[j][pivot], matrix[j][k]] = [matrix[j][k], matrix[j][pivot]];
      }
    }
    for (let i = k + 1; i < n; i += 1) {
      const factor = matrix[i][k - 1] / matrix[k][k - 1];
      if (factor === 0) continue;
      for (let j = k - 1; j < n; j += 1) matrix[i][j] -= factor * matrix[k][j];
      for (let j = 0; j < n; j += 1) matrix[j][k] += factor * matrix[j][i];
    }
  }

  // Unshifted QR iteration converges for the modest matrices used here; a
  // convergence test on the subdiagonal terminates standard cases quickly.
  let iterations = 0;
  const maxIterations = 500 * n;
  while (iterations < maxIterations) {
    let below = 0;
    let scale = 0;
    for (let i = 0; i < n; i += 1) {
      for (let j = 0; j < n; j += 1) scale = Math.max(scale, Math.abs(matrix[i][j]));
    }
    for (let i = 1; i < n; i += 1) below += Math.abs(matrix[i][i - 1]);
    if (below <= 1e-13 * Math.max(1, scale)) break;

    const [Q, R] = qrDecompose(matrix);
    const next = multiply(R, Q);
    for (let i = 0; i < n; i += 1) matrix[i] = next[i];
    iterations += 1;
  }

  const values = [];
  let i = 0;
  while (i < n) {
    if (i < n - 1 && Math.abs(matrix[i + 1][i]) > 1e-10) {
      // Complex pair from the trailing 2×2 block.
      const pair = eigen2x2([
        [matrix[i][i], matrix[i][i + 1]],
        [matrix[i + 1][i], matrix[i + 1][i + 1]],
      ]);
      values.push(pair[0], pair[1]);
      i += 2;
    } else {
      values.push({ re: matrix[i][i], im: 0 });
      i += 1;
    }
  }
  return values;
}

function qrDecompose(A) {
  const n = A.length;
  const Q = Array.from({ length: n }, (_, i) =>
    Array.from({ length: n }, (_, j) => (i === j ? 1 : 0)),
  );
  const R = A.map((row) => [...row]);
  for (let k = 0; k < n - 1; k += 1) {
    let normX = 0;
    for (let i = k; i < n; i += 1) normX += R[i][k] * R[i][k];
    normX = Math.sqrt(normX);
    if (normX <= 1e-15) continue;
    const alpha = R[k][k] >= 0 ? -normX : normX;
    const v = new Array(n).fill(0);
    v[k] = R[k][k] - alpha;
    for (let i = k + 1; i < n; i += 1) v[i] = R[i][k];
    let vNorm2 = 0;
    for (let i = k; i < n; i += 1) vNorm2 += v[i] * v[i];
    if (vNorm2 <= 1e-30) continue;
    for (let j = k; j < n; j += 1) {
      let dot = 0;
      for (let i = k; i < n; i += 1) dot += v[i] * R[i][j];
      const factor = (2 * dot) / vNorm2;
      for (let i = k; i < n; i += 1) R[i][j] -= factor * v[i];
    }
    for (let j = 0; j < n; j += 1) {
      let dot = 0;
      for (let i = k; i < n; i += 1) dot += Q[j][i] * v[i];
      const factor = (2 * dot) / vNorm2;
      for (let i = k; i < n; i += 1) Q[j][i] -= factor * v[i];
    }
  }
  return [Q, R];
}

function multiply(A, B) {
  const n = A.length;
  const result = Array.from({ length: n }, () => new Array(n).fill(0));
  for (let i = 0; i < n; i += 1) {
    for (let j = 0; j < n; j += 1) {
      let sum = 0;
      for (let k = 0; k < n; k += 1) sum += A[i][k] * B[k][j];
      result[i][j] = sum;
    }
  }
  return result;
}

export function det2x2([[a, b], [c, d]]) {
  return a * d - b * c;
}

export function trace2x2([[a, b], [c, d]]) {
  return a + d;
}

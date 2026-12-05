// 平面几何与数值工具（无 DOM 依赖，可直接在 Node 中测试）
export const EPS = 1e-9;

export function dist(ax, ay, bx, by) {
  return Math.hypot(ax - bx, ay - by);
}

// 两圆交点。返回 null（无交点）、一个或两个交点（数组，带 tangent 标志）。
// tangent 在精确相切或足够接近相切（离散采样跨过死点）时为 true，
// 近相切时仍返回两个交点，以保证求解精度与支路连续性。
export function circleIntersections(ax, ay, ra, bx, by, rb, tangentTol = 1e-4) {
  const d = dist(ax, ay, bx, by);
  if (d < EPS) return null;
  const scale = Math.max(ra, rb, d);
  if (d > ra + rb + tangentTol * scale || d < Math.abs(ra - rb) - tangentTol * scale) return null;
  const a = (ra * ra - rb * rb + d * d) / (2 * d);
  const h2 = ra * ra - a * a;
  const near = Math.min(Math.abs(d - (ra + rb)), Math.abs(d - Math.abs(ra - rb))) <= tangentTol * scale;
  const ux = (bx - ax) / d;
  const uy = (by - ay) / d;
  const mx = ax + a * ux;
  const my = ay + a * uy;
  if (h2 <= 1e-14) return Object.assign([{ x: mx, y: my }], { tangent: true });
  const h = Math.sqrt(h2);
  const px = -uy * h;
  const py = ux * h;
  return Object.assign([
    { x: mx + px, y: my + py },
    { x: mx - px, y: my - py },
  ], { tangent: near });
}

// 点到直线（过 p、方向角 angle）的垂足，即点被滑轨约束后的位置
export function projectToLine(px, py, lx, ly, angle) {
  const dx = px - lx;
  const dy = py - ly;
  const c = Math.cos(angle);
  const s = Math.sin(angle);
  const t = dx * c + dy * s;
  return { x: lx + t * c, y: ly + t * s };
}

// 解线性方程组 A x = b，返回 x；奇异返回 null。带部分主元消元。
export function gaussianSolve(Ain, bin) {
  const n = bin.length;
  const A = Ain.map((row) => row.slice());
  const b = bin.slice();
  for (let col = 0; col < n; col++) {
    let piv = col;
    for (let r = col + 1; r < n; r++) {
      if (Math.abs(A[r][col]) > Math.abs(A[piv][col])) piv = r;
    }
    if (Math.abs(A[piv][col]) < 1e-14) return null;
    if (piv !== col) {
      [A[piv], A[col]] = [A[col], A[piv]];
      [b[piv], b[col]] = [b[col], b[piv]];
    }
    for (let r = col + 1; r < n; r++) {
      const factor = A[r][col] / A[col][col];
      for (let c = col; c < n; c++) A[r][c] -= factor * A[col][c];
      b[r] -= factor * b[col];
    }
  }
  const x = new Array(n).fill(0);
  for (let r = n - 1; r >= 0; r--) {
    let sum = b[r];
    for (let c = r + 1; c < n; c++) sum -= A[r][c] * x[c];
    x[r] = sum / A[r][r];
  }
  return x;
}

// 矩阵秩（带阈值的高斯消元），用于自由度与冗余/矛盾判定
export function matrixRank(Ain, threshold = 1e-9) {
  if (!Ain.length) return 0;
  const A = Ain.map((row) => row.slice());
  const rows = A.length;
  const cols = A[0].length;
  let rank = 0;
  for (let col = 0; col < cols && rank < rows; col++) {
    let piv = -1;
    let best = threshold;
    for (let r = rank; r < rows; r++) {
      if (Math.abs(A[r][col]) > best) { best = Math.abs(A[r][col]); piv = r; }
    }
    if (piv < 0) continue;
    [A[piv], A[rank]] = [A[rank], A[piv]];
    for (let r = 0; r < rows; r++) {
      if (r === rank) continue;
      const factor = A[r][col] / A[rank][col];
      for (let c = col; c < cols; c++) A[r][c] -= factor * A[rank][c];
    }
    rank++;
  }
  return rank;
}

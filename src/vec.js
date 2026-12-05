// 最小 3D/2D 向量工具，全部纯函数，便于在 Node 测试与浏览器中复用。

export function add(a, b) {
  return [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
}

export function sub(a, b) {
  return [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
}

export function scale(a, s) {
  return [a[0] * s, a[1] * s, a[2] * s];
}

export function dot(a, b) {
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

export function cross(a, b) {
  return [
    a[1] * b[2] - a[2] * b[1],
    a[2] * b[0] - a[0] * b[2],
    a[0] * b[1] - a[1] * b[0],
  ];
}

export function length(a) {
  return Math.hypot(a[0], a[1], a[2]);
}

export function distance(a, b) {
  return length(sub(a, b));
}

export function normalize(a) {
  const len = length(a);
  return len > 1e-12 ? scale(a, 1 / len) : [0, 0, 0];
}

// 二维叉积（z 分量）：正=逆时针，负=顺时针，零=共线。
export function cross2(a, b) {
  return a[0] * b[1] - a[1] * b[0];
}

// 带符号的二维三角形面积，永不取绝对值。
export function signedTriArea(p0, p1, p2) {
  return 0.5 * cross2([p1[0] - p0[0], p1[1] - p0[1]], [p2[0] - p0[0], p2[1] - p0[1]]);
}

export function clamp(x, lo, hi) {
  return Math.min(hi, Math.max(lo, x));
}

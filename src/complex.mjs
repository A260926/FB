// 复数运算：统一用二元数组 [x, y] 表示 x + i y，不依赖任何外部库。

export const ZERO = [0, 0];

export function cadd(a, b) {
  return [a[0] + b[0], a[1] + b[1]];
}

export function csub(a, b) {
  return [a[0] - b[0], a[1] - b[1]];
}

export function cneg(a) {
  return [-a[0], -a[1]];
}

export function cmul(a, b) {
  return [a[0] * b[0] - a[1] * b[1], a[0] * b[1] + a[1] * b[0]];
}

export function cdiv(a, b) {
  const d = b[0] * b[0] + b[1] * b[1];
  return [(a[0] * b[0] + a[1] * b[1]) / d, (a[1] * b[0] - a[0] * b[1]) / d];
}

export function cconj(a) {
  return [a[0], -a[1]];
}

export function cscale(a, s) {
  return [a[0] * s, a[1] * s];
}

export function cabs2(a) {
  return a[0] * a[0] + a[1] * a[1];
}

export function cabs(a) {
  return Math.hypot(a[0], a[1]);
}

export function carg(a) {
  return Math.atan2(a[1], a[0]);
}

export function cexp(angle) {
  return [Math.cos(angle), Math.sin(angle)];
}

export function crot(a, angle) {
  return cmul(a, cexp(angle));
}

// 二维叉积（标量）
export function cross(a, b) {
  return a[0] * b[1] - a[1] * b[0];
}

export function dot(a, b) {
  return a[0] * b[0] + a[1] * b[1];
}

export function csqrt2(x) {
  return Math.sqrt(Math.max(0, x));
}

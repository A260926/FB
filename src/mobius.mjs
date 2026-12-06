// SU(1,1) Möbius 变换：z -> (a z + b) / (conj(b) z + conj(a))，|a|^2 - |b|^2 = 1。
// 这类变换恰好是保持开单位圆盘的保向双曲等距变换，是“拖动视点”的唯一合法作用方式
// （不是屏幕像素平移）。所有计算只使用 src/complex.mjs 的复数运算。

import {
  ZERO, cadd, csub, cmul, cdiv, cconj, cscale, cabs2, cexp, csqrt2,
} from './complex.mjs';

// 恒等变换
export function identity() {
  return { a: [1, 0], b: [0, 0] };
}

// 双曲平移：把 0 映到 target（target 在开圆盘内）。
// target = b / conj(a)，取 a 为正实数：a = 1/sqrt(1-|t|^2)，b = a t。
export function translation(target) {
  const r2 = cabs2(target);
  if (r2 >= 1) throw new Error('translation target must lie inside the open disk');
  const a = 1 / csqrt2(1 - r2);
  return { a: [a, 0], b: cscale(target, a) };
}

// 绕原点旋转 angle
export function rotation(angle) {
  return { a: cexp(angle / 2), b: [0, 0] };
}

// 校验 SU(1,1) 约束（测试用）
export function checkSU11(g, tol = 1e-12) {
  return Math.abs(cabs2(g.a) - cabs2(g.b) - 1) <= tol;
}

// 作用于点 z
export function apply(g, z) {
  const num = cadd(cmul(g.a, z), g.b);
  const den = cadd(cmul(cconj(g.b), z), cconj(g.a));
  return cdiv(num, den);
}

// 复合 g ∘ h（先作用 h，再作用 g）。
// 每次复合后把矩阵重新归一化到 SU(1,1) 约束：分式线性矩阵差一个复标量不改变映射，
// 用实标量缩放即可消除长会话中的浮点漂移，保证视点永不被数值误差推出圆盘。
export function compose(g, h) {
  const raw = {
    a: cadd(cmul(g.a, h.a), cmul(g.b, cconj(h.b))),
    b: cadd(cmul(g.a, h.b), cmul(g.b, cconj(h.a))),
  };
  const norm = Math.sqrt(Math.max(1e-300, cabs2(raw.a) - cabs2(raw.b)));
  return { a: cscale(raw.a, 1 / norm), b: cscale(raw.b, 1 / norm) };
}

// 逆变换
export function inverse(g) {
  return { a: cconj(g.a), b: cneg(g.b) };
}

function cneg(a) {
  return [-a[0], -a[1]];
}

// 两点间双曲距离（圆盘模型），d(0,z) = 2 atanh |z|
export function hyperbolicDistance(z1, z2) {
  const d = csub(z1, z2);
  const num = cabs2(d);
  const den = (1 - cabs2(z1)) * (1 - cabs2(z2));
  return 2 * Math.atanh(Math.min(1, Math.sqrt(num / den)));
}

// 变换 g 在点 z 处的共形伸缩因子（欧氏长度倍率）
// |g'(z)| = 1 / |conj(b) z + conj(a)|^2
export function scaleAt(g, z) {
  const den = cadd(cmul(cconj(g.b), z), cconj(g.a));
  return 1 / cabs2(den);
}

// 把整个圆盘“视角”表达为：先把视点 v 搬到 0 的等距 T_v^{-1}，
// 再可选绕原点旋转 heading。返回的变换作用在镶嵌几何上。
export function viewTransform(viewpoint, heading = 0) {
  const t = translation(viewpoint); // 0 -> viewpoint
  return compose(rotation(heading), inverse(t));
}

export { ZERO };

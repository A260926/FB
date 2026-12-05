// 最小复数库：所有函数均不修改入参，返回新对象。
// 反射系数平面与阻抗/导纳运算全部基于这里的原语。

export const c = (re = 0, im = 0) => ({ re, im });

export const add = (a, b) => ({ re: a.re + b.re, im: a.im + b.im });
export const sub = (a, b) => ({ re: a.re - b.re, im: a.im - b.im });
export const neg = (a) => ({ re: -a.re, im: -a.im });
export const scale = (a, k) => ({ re: a.re * k, im: a.im * k });

export const mul = (a, b) => ({
  re: a.re * b.re - a.im * b.im,
  im: a.re * b.im + a.im * b.re,
});

export const div = (a, b) => {
  const d = b.re * b.re + b.im * b.im;
  return {
    re: (a.re * b.re + a.im * b.im) / d,
    im: (a.im * b.re - a.re * b.im) / d,
  };
};

export const abs2 = (a) => a.re * a.re + a.im * a.im;
export const abs = (a) => Math.hypot(a.re, a.im);
export const arg = (a) => Math.atan2(a.im, a.re);
export const conj = (a) => ({ re: a.re, im: -a.im });

export const expj = (theta) => ({ re: Math.cos(theta), im: Math.sin(theta) });

export const fromPolar = (mag, theta) => ({
  re: mag * Math.cos(theta),
  im: mag * Math.sin(theta),
});

// 角度（度）
export const argDeg = (a) => (Math.atan2(a.im, a.re) * 180) / Math.PI;

export const isFiniteNumber = (n) => typeof n === 'number' && Number.isFinite(n);

export const near = (a, b, tol = 1e-12) => abs(sub(a, b)) <= tol;

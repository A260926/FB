// 二维对称二阶张量的基础数学。
// 张量统一表示为 {a, b, c}，对应矩阵 [[a, b], [b, c]]。

/**
 * 公开的退化判定阈值：各向异性比 (λ1-λ2)/(|λ1|+|λ2|) 低于该值时，
 * 认为两个特征值足够接近、主方向不再可靠，积分必须终止而不是任选一根轴。
 * 该阈值是页面与测试共同使用的公开约定，不是渲染时的内部魔数。
 */
export const ANISO_THRESHOLD = 0.08;

/** 由主轴方向角、半特征值差 g 与平均特征值 s 组装对称张量。 */
export function tensorFromAngle(theta, g, s = 1) {
  const c = Math.cos(theta);
  const sn = Math.sin(theta);
  // R(θ) diag(s+g, s-g) R(θ)^T
  return {
    a: s + g * (c * c - sn * sn),
    b: 2 * g * sn * c,
    c: s - g * (c * c - sn * sn),
  };
}

/**
 * 对称 2×2 矩阵的闭式特征分解。
 * 返回主特征值 λ1（较大）、次特征值 λ2、主方向 v1 与次方向 v2。
 *
 * v1 经过规范化（y>0，或 y==0 时 x>0），保证同一张量每次算出的向量完全一致；
 * 但真实场中相邻格点的规范化符号仍可能相反，符号连续性由积分器负责，
 * 不能依赖这里的朝向约定。
 */
export function eigSym2x2(a, b, c) {
  const halfTrace = (a + c) / 2;
  const disc = Math.hypot((a - c) / 2, b); // 恒 >= 0
  const lambda1 = halfTrace + disc;
  const lambda2 = halfTrace - disc;

  let vx;
  let vy;
  if (Math.abs(b) > 1e-12) {
    vx = b;
    vy = lambda1 - a;
  } else if (a >= c) {
    vx = 1;
    vy = 0;
  } else {
    vx = 0;
    vy = 1;
  }
  const norm = Math.hypot(vx, vy) || 1;
  vx /= norm;
  vy /= norm;
  // 规范化到上半平面，消除特征向量整体翻号的歧义。
  if (vy < 0 || (vy === 0 && vx < 0)) {
    vx = -vx;
    vy = -vy;
  }

  const scale = Math.abs(lambda1) + Math.abs(lambda2);
  const anisotropy = scale > 1e-12 ? (lambda1 - lambda2) / scale : 0;
  return {
    lambda1,
    lambda2,
    v1: { x: vx, y: vy },
    v2: { x: -vy, y: vx },
    anisotropy,
  };
}

/** 两个无向轴是否等价（允许整体翻号）。 */
export function sameAxis(v, w, eps = 1e-9) {
  return Math.abs(Math.abs(v.x * w.x + v.y * w.y) - 1) < eps;
}

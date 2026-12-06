// 庞加莱圆盘中的测地线：端点在单位圆上、与边界圆正交的圆弧；
// 当圆弧经过原点时曲率中心在无穷远，退化为直径（直线段），这是唯一允许的直线情形。
// 反射一律沿测地线进行：直径用直线反射，一般情形用圆反演。

import {
  csub, cadd, cmul, cdiv, cconj, cscale, cabs2, cabs, cross, dot, csqrt2,
} from './complex.mjs';

// 过圆盘内两点 u、v 的唯一测地线。
// 返回 { center, radius }；直径时 center 为 null，direction 为单位方向。
export function geodesicCircle(u, v) {
  const cr = cross(u, v);
  if (Math.abs(cr) < 1e-10) {
    // u、v 与原点共线：测地线就是直径
    const d = cabs(u) > cabs(v) ? u : v;
    const len = cabs(d) || 1;
    return { center: null, radius: Infinity, direction: cscale(d, 1 / len) };
  }
  // 正交圆方程 |z|^2 - 2 Re(conj(C) z) + 1 = 0（正交性 |C|^2 - R^2 = 1）
  // 解线性方程组求中心 C
  const sU = cabs2(u) + 1;
  const sV = cabs2(v) + 1;
  const det = 2 * (u[0] * v[1] - u[1] * v[0]); // 2 cross(u,v)
  const cx = (sU * v[1] - sV * u[1]) / det;
  const cy = (u[0] * sV - v[0] * sU) / det;
  const center = [cx, cy];
  const radius = csqrt2(cabs2(center) - 1);
  return { center, radius, direction: null };
}

// 正交性检验：|C|^2 - R^2 必须等于 1（测试用）
export function orthogonalityResidual(geo) {
  if (geo.center === null) return 0; // 直径天然与单位圆正交
  return Math.abs(cabs2(geo.center) - geo.radius * geo.radius - 1);
}

// 沿测地线反射点 z（反全纯等距）
export function reflectIn(geo, z) {
  if (geo.center === null) {
    // 关于过原点、方向为 e 的直线反射：z -> e^2 * conj(z)
    const e2 = cmul(geo.direction, geo.direction);
    return cmul(e2, cconj(z));
  }
  // 圆反演：z -> C + R^2 / conj(z - C)
  const w = csub(z, geo.center);
  return cadd(geo.center, cscale(cdiv([geo.radius * geo.radius, 0], cconj(w)), 1));
}

// 把反射表达成通用圆盘等距矩阵 m（z 或 conj(z) 的分式线性变换），anti 标记是否反全纯。
// 反射恒为反全纯：anti = true。
export function reflectionMatrix(geo) {
  if (geo.center === null) {
    const a = cmul(geo.direction, geo.direction); // e^{2iθ}
    return {
      anti: true,
      m: [[a, [0, 0]], [[0, 0], cconj(a)]],
    };
  }
  // z' = C + R^2/(conj(z)-conj(C)) = (C conj(z) + R^2-|C|^2) / (conj(z) - conj(C))
  // 正交圆上 R^2 - |C|^2 = -1
  const C = geo.center;
  const R = geo.radius;
  return {
    anti: true,
    m: [
      [C, [R * R - cabs2(C), 0]],
      [[1, 0], cneg(cconj(C))],
    ],
  };
}

function cneg(a) {
  return [-a[0], -a[1]];
}

function conjMat(m) {
  return m.map((row) => row.map((z) => cconj(z)));
}

function matMul(a, b) {
  const out = [
    [
      cadd(cmul(a[0][0], b[0][0]), cmul(a[0][1], b[1][0])),
      cadd(cmul(a[0][0], b[0][1]), cmul(a[0][1], b[1][1])),
    ],
    [
      cadd(cmul(a[1][0], b[0][0]), cmul(a[1][1], b[1][0])),
      cadd(cmul(a[1][0], b[0][1]), cmul(a[1][1], b[1][1])),
    ],
  ];
  return out;
}

// 通用圆盘等距（全纯或反全纯分式线性变换）
export function applyIsometry(iso, z) {
  const t = iso.anti ? cconj(z) : z;
  const num = cadd(cmul(iso.m[0][0], t), iso.m[0][1]);
  const den = cadd(cmul(iso.m[1][0], t), iso.m[1][1]);
  return cdiv(num, den);
}

// 复合：先 g 后 f
export function composeIsometry(f, g) {
  const inner = f.anti ? conjMat(g.m) : g.m;
  return { anti: Boolean(f.anti !== g.anti), m: matMul(f.m, inner) };
}

export function identityIsometry() {
  return {
    anti: false,
    m: [[[1, 0], [0, 0]], [[0, 0], [1, 0]]],
  };
}

// 测地圆弧采样：返回 u 到 v 之间（圆盘内部那段）的折线点列，n 为分段数。
export function arcPoints(u, v, n) {
  const geo = geodesicCircle(u, v);
  const pts = [];
  if (geo.center === null) {
    for (let k = 0; k <= n; k++) {
      const t = k / n;
      pts.push([u[0] + (v[0] - u[0]) * t, u[1] + (v[1] - u[1]) * t]);
    }
    return pts;
  }
  const a0 = Math.atan2(u[1] - geo.center[1], u[0] - geo.center[0]);
  let a1 = Math.atan2(v[1] - geo.center[1], v[0] - geo.center[0]);
  // 取较短弧（两端点都在盘内，盘内弧就是短弧）
  let da = a1 - a0;
  while (da > Math.PI) da -= 2 * Math.PI;
  while (da < -Math.PI) da += 2 * Math.PI;
  for (let k = 0; k <= n; k++) {
    const a = a0 + da * (k / n);
    pts.push([
      geo.center[0] + geo.radius * Math.cos(a),
      geo.center[1] + geo.radius * Math.sin(a),
    ]);
  }
  return pts;
}

// 两条测地线在交点 w 处的切向夹角（弧度，0..π）。Möbius 变换保角，
// 因此模型空间算出的夹角等于任意视点下屏幕上的夹角。
// 注意：无向切线只能给出两直线夹角中的较小角；多边形内角请用 interiorAngle。
export function angleAt(geo1, geo2, w) {
  const tangent = (geo) => {
    if (geo.center === null) return geo.direction;
    const radial = csub(w, geo.center);
    // 圆的切线方向 = 径向旋转 90°
    return [-radial[1], radial[0]];
  };
  const t1 = tangent(geo1);
  const t2 = tangent(geo2);
  const cosA = dot(t1, t2) / (cabs(t1) * cabs(t2));
  return Math.acos(Math.min(1, Math.max(-1, cosA)));
}

// w 处沿测地线、朝向 toward 端点的单位切向量（定向切线）
export function orientedTangent(geo, w, toward) {
  let t;
  if (geo.center === null) {
    t = geo.direction;
  } else {
    const radial = csub(w, geo.center);
    t = [-radial[1], radial[0]];
  }
  const guide = csub(toward, w);
  if (dot(t, guide) < 0) t = [-t[0], -t[1]];
  const n = cabs(t);
  return [t[0] / n, t[1] / n];
}

// 多边形顶点 w 处的内角。
// incoming 是进入 w 的边（其 v 端为 w），outgoing 是离开 w 的边（其 u 端为 w）。
// 沿逆时针边界行走时左转外角 β，内角 = π − β。
export function interiorAngle(w, incoming, outgoing) {
  // 进入边的前进切向在 w 处背向其起点 u
  const back = orientedTangent(incoming.geo, w, incoming.u);
  const tIn = [-back[0], -back[1]];
  const tOut = orientedTangent(outgoing.geo, w, outgoing.v);
  const beta = Math.atan2(cross(tIn, tOut), dot(tIn, tOut));
  let interior = Math.PI - beta;
  if (interior < 0) interior += 2 * Math.PI;
  return interior;
}

/**
 * Jones 矩阵核心 —— 无任何第三方光学库。
 *
 * 约定：
 * - 光沿 +z 传播，全局坐标轴为 x（水平）与 y（竖直）。
 * - 复振幅写作 E = (Ex, Ey)，时间因子取 e^{-iωt}。
 * - 元件轴角 θ 从全局 +x 轴逆时针量到快轴（线偏振片则量到透光轴）。
 * - 元件先转到自己的轴系，乘上局部矩阵，再转回全局：
 *       J(θ) = R(θ) · D · Rᵀ(θ)
 *   其中 R(θ) = [[cosθ, −sinθ], [sinθ, cosθ]] 是局部坐标到全局坐标的旋转。
 * - 传播严格按顺序左乘：E_n = J_n J_{n−1} … J_1 E_0。
 * - 波片局部矩阵为 diag(1, e^{−iδ})，δ 为慢轴相对快轴的相位延迟。
 *   半波片 δ=π，四分之一波片 δ=π/2。整体公共相位不影响强度与椭圆。
 */

export const DEG_TO_RAD = Math.PI / 180;
export const EXTINCTION_RELATIVE_THRESHOLD = 1e-6;

const SQRT1_2 = Math.SQRT1_2;

/* ------------------------------------------------------------------ */
/* 复数                                                                */
/* ------------------------------------------------------------------ */

export function complex(re = 0, im = 0) {
  return { re, im };
}

export function cAdd(a, b) {
  return complex(a.re + b.re, a.im + b.im);
}

export function cSub(a, b) {
  return complex(a.re - b.re, a.im - b.im);
}

export function cMul(a, b) {
  return complex(a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re);
}

export function cScale(a, s) {
  return complex(a.re * s, a.im * s);
}

export function cConj(a) {
  return complex(a.re, -a.im);
}

export function cAbs2(a) {
  return a.re * a.re + a.im * a.im;
}

export function cAbs(a) {
  return Math.hypot(a.re, a.im);
}

export function cExp(phaseRad) {
  return complex(Math.cos(phaseRad), Math.sin(phaseRad));
}

/* ------------------------------------------------------------------ */
/* 2×2 复矩阵                                                          */
/* ------------------------------------------------------------------ */

export function matrixIdentity() {
  return [
    [complex(1, 0), complex(0, 0)],
    [complex(0, 0), complex(1, 0)],
  ];
}

export function matrixMultiply(a, b) {
  return [
    [
      cAdd(cMul(a[0][0], b[0][0]), cMul(a[0][1], b[1][0])),
      cAdd(cMul(a[0][0], b[0][1]), cMul(a[0][1], b[1][1])),
    ],
    [
      cAdd(cMul(a[1][0], b[0][0]), cMul(a[1][1], b[1][0])),
      cAdd(cMul(a[1][0], b[0][1]), cMul(a[1][1], b[1][1])),
    ],
  ];
}

export function matrixVectorMultiply(matrix, vector) {
  return [
    cAdd(cMul(matrix[0][0], vector[0]), cMul(matrix[0][1], vector[1])),
    cAdd(cMul(matrix[1][0], vector[0]), cMul(matrix[1][1], vector[1])),
  ];
}

export function matrixTranspose(matrix) {
  return [
    [complex(matrix[0][0].re, matrix[0][0].im), complex(matrix[1][0].re, matrix[1][0].im)],
    [complex(matrix[0][1].re, matrix[0][1].im), complex(matrix[1][1].re, matrix[1][1].im)],
  ];
}

export function rotationMatrix(thetaRad) {
  const c = Math.cos(thetaRad);
  const s = Math.sin(thetaRad);
  return [
    [complex(c, 0), complex(-s, 0)],
    [complex(s, 0), complex(c, 0)],
  ];
}

/* ------------------------------------------------------------------ */
/* 元件                                                                */
/* ------------------------------------------------------------------ */

export const ELEMENT_TYPES = {
  'linear-polarizer': {
    id: 'linear-polarizer',
    label: '线偏振片',
    shortLabel: 'POL',
    axisLabel: '透光轴',
    defaultAngleDeg: 0,
    localDescription: 'D = diag(1, 0)',
    localMatrix: () => [
      [complex(1, 0), complex(0, 0)],
      [complex(0, 0), complex(0, 0)],
    ],
  },
  'half-wave-plate': {
    id: 'half-wave-plate',
    label: '半波片',
    shortLabel: 'HWP',
    axisLabel: '快轴',
    defaultAngleDeg: 45,
    localDescription: 'D = diag(1, −1)',
    localMatrix: () => [
      [complex(1, 0), complex(0, 0)],
      [complex(0, 0), complex(-1, 0)],
    ],
  },
  'quarter-wave-plate': {
    id: 'quarter-wave-plate',
    label: '四分之一波片',
    shortLabel: 'QWP',
    axisLabel: '快轴',
    defaultAngleDeg: 45,
    localDescription: 'D = diag(1, e^{−iπ/2})',
    localMatrix: () => [
      [complex(1, 0), complex(0, 0)],
      [complex(0, 0), complex(0, -1)],
    ],
  },
};

export const ELEMENT_TYPE_ORDER = [
  'linear-polarizer',
  'half-wave-plate',
  'quarter-wave-plate',
];

export function getElementMeta(type) {
  const meta = ELEMENT_TYPES[type];
  if (!meta) throw new TypeError(`未知元件类型: ${type}`);
  return meta;
}

function validateAngle(angleDeg) {
  if (!Number.isFinite(angleDeg)) throw new TypeError(`轴角必须是有限数值，收到 ${angleDeg}`);
}

function validateElement(element) {
  if (!element || typeof element !== 'object') throw new TypeError('元件描述必须是对象');
  getElementMeta(element.type);
  validateAngle(element.angleDeg);
}

export function localElementMatrix(type) {
  return getElementMeta(type).localMatrix();
}

/**
 * 在全局坐标中的元件矩阵：J(θ) = R(θ) D Rᵀ(θ)。
 * 这是“局部轴系作用后转回全局”的唯一实现点。
 */
export function elementMatrix(element) {
  validateElement(element);
  const theta = element.angleDeg * DEG_TO_RAD;
  const rotation = rotationMatrix(theta);
  const inverseRotation = matrixTranspose(rotation);
  const local = localElementMatrix(element.type);
  return matrixMultiply(matrixMultiply(rotation, local), inverseRotation);
}

/** 按光路顺序的累计矩阵 J_n … J_1。 */
export function composeElementMatrices(elements) {
  let cumulative = matrixIdentity();
  for (const element of elements) {
    cumulative = matrixMultiply(elementMatrix(element), cumulative);
  }
  return cumulative;
}

/* ------------------------------------------------------------------ */
/* 传播                                                                */
/* ------------------------------------------------------------------ */

export function intensityOf(jones) {
  return cAbs2(jones[0]) + cAbs2(jones[1]);
}

function validateJones(jones, label = 'Jones 向量') {
  if (!Array.isArray(jones) || jones.length !== 2) {
    throw new TypeError(`${label} 必须是长度为 2 的数组`);
  }
  for (const component of jones) {
    if (!component || !Number.isFinite(component.re) || !Number.isFinite(component.im)) {
      throw new TypeError(`${label} 的分量必须是 {re, im} 有限复数`);
    }
  }
}

function cloneJones(jones) {
  return [complex(jones[0].re, jones[0].im), complex(jones[1].re, jones[1].im)];
}

/**
 * 按顺序传播，并返回每一级的输入、输出、元件矩阵与累计矩阵。
 * 输入与输出都不会被原地修改。
 */
export function propagate(elements, inputJones) {
  if (!Array.isArray(elements)) throw new TypeError('光路必须是元件数组');
  validateJones(inputJones);
  elements.forEach(validateElement);

  const input = cloneJones(inputJones);
  let current = cloneJones(input);
  let cumulative = matrixIdentity();
  const stages = [
    {
      index: 0,
      element: null,
      matrix: null,
      cumulativeMatrix: cumulative,
      input: null,
      output: cloneJones(current),
      intensity: intensityOf(current),
    },
  ];

  elements.forEach((element, i) => {
    const matrix = elementMatrix(element);
    const output = matrixVectorMultiply(matrix, current);
    cumulative = matrixMultiply(matrix, cumulative);
    stages.push({
      index: i + 1,
      element: { ...element },
      matrix,
      cumulativeMatrix: cumulative,
      input: cloneJones(current),
      output: cloneJones(output),
      intensity: intensityOf(output),
    });
    current = output;
  });

  return {
    input,
    output: cloneJones(current),
    intensity: intensityOf(current),
    stages,
    elements: elements.map((element) => ({ ...element })),
    cumulativeMatrix: cumulative,
  };
}

/**
 * 逐级“发育”：每一级都把前面元件的输出当作入射光的独立计算。
 * 用于验证矩阵乘法与顺序，而不是只核对最终强度。
 */
export function developStages(elements, inputJones) {
  return propagate(elements, inputJones).stages.slice(1);
}

/* ------------------------------------------------------------------ */
/* 偏振分析                                                            */
/* ------------------------------------------------------------------ */

/**
 * 由 Jones 向量解析强度、Stokes 参量与电场端点椭圆。
 * 所有角度均使用数学坐标（x 向右、y 向上）。
 */
export function analyzeJones(jones) {
  validateJones(jones);
  const [ex, ey] = jones;
  const intensity = cAbs2(ex) + cAbs2(ey);

  const S1 = cAbs2(ex) - cAbs2(ey);
  const S2 = 2 * (ex.re * ey.re + ex.im * ey.im);
  const S3 = 2 * (ex.re * ey.im - ex.im * ey.re);

  const D = Math.hypot(S1, S2);
  const semiMajor = Math.sqrt(Math.max(0, (intensity + D) / 2));
  const semiMinor = Math.sqrt(Math.max(0, (intensity - D) / 2));
  const orientationRad = D > 1e-14 * Math.max(intensity, 1) ? 0.5 * Math.atan2(S2, S1) : null;
  const orientationDeg = orientationRad === null ? null : normalizeOrientationDeg(orientationRad / DEG_TO_RAD);
  const ellipticityAngleRad = 0.5 * Math.atan2(S3, D);
  const axisRatio = semiMajor > 0 ? semiMinor / semiMajor : 0;

  let handedness = 'none';
  if (intensity > 0) {
    if (Math.abs(S3) <= 1e-12 * intensity) handedness = 'linear';
    else handedness = S3 > 0 ? 'x-to-y' : 'x-to-minus-y';
  }

  const normalized = intensity > 0
    ? { s1: S1 / intensity, s2: S2 / intensity, s3: S3 / intensity }
    : { s1: 0, s2: 0, s3: 0 };

  return {
    jones: cloneJones(jones),
    intensity,
    stokes: { S0: intensity, S1, S2, S3, normalized },
    ellipse: {
      semiMajor,
      semiMinor,
      axisRatio,
      orientationRad,
      orientationDeg,
      ellipticityAngleRad,
      handedness,
      isLinear: intensity > 0 && Math.abs(S3) <= 1e-9 * intensity,
      isCircular: intensity > 0
        && Math.abs(S3) >= intensity * (1 - 1e-9)
        && D <= 1e-9 * intensity,
    },
    degreeOfPolarization: intensity > 0
      ? Math.min(1, Math.sqrt(S1 * S1 + S2 * S2 + S3 * S3) / intensity)
      : 0,
  };
}

/**
 * “接近零”的消光判定。阈值以光源强度为参考，避免把浮点噪声画成亮轨迹。
 */
export function isExtinct(intensity, referenceIntensity, threshold = EXTINCTION_RELATIVE_THRESHOLD) {
  if (!Number.isFinite(intensity) || intensity < 0) return true;
  const reference = Number.isFinite(referenceIntensity) && referenceIntensity > 0
    ? referenceIntensity
    : 1;
  return intensity <= reference * threshold;
}

export function normalizeOrientationDeg(angleDeg) {
  let value = angleDeg % 180;
  if (value < 0) value += 180;
  if (Math.abs(value - 180) < 1e-10) value = 0;
  return value;
}

/* ------------------------------------------------------------------ */
/* 光源与预设                                                          */
/* ------------------------------------------------------------------ */

export const SOURCE_PRESETS = [
  { id: 'horizontal', label: '水平线偏振', symbol: 'H', jones: [complex(1, 0), complex(0, 0)], vectorLabel: '(1, 0)' },
  { id: 'vertical', label: '垂直线偏振', symbol: 'V', jones: [complex(0, 0), complex(1, 0)], vectorLabel: '(0, 1)' },
  { id: 'diagonal-plus', label: '+45° 线偏振', symbol: 'D+', jones: [complex(SQRT1_2, 0), complex(SQRT1_2, 0)], vectorLabel: '(1, 1)/√2' },
  { id: 'diagonal-minus', label: '−45° 线偏振', symbol: 'D−', jones: [complex(SQRT1_2, 0), complex(-SQRT1_2, 0)], vectorLabel: '(1, −1)/√2' },
  { id: 'circular-plus', label: '圆偏振 +', symbol: 'C+', jones: [complex(SQRT1_2, 0), complex(0, SQRT1_2)], vectorLabel: '(1, i)/√2' },
  { id: 'circular-minus', label: '圆偏振 −', symbol: 'C−', jones: [complex(SQRT1_2, 0), complex(0, -SQRT1_2)], vectorLabel: '(1, −i)/√2' },
];

export function getSourcePreset(id) {
  const preset = SOURCE_PRESETS.find((candidate) => candidate.id === id);
  if (!preset) throw new TypeError(`未知光源预设: ${id}`);
  return preset;
}

/** 已知 Jones 向量乘以全局相位后的实际输入。 */
export function sourceJones(presetId, globalPhaseDeg = 0) {
  const preset = getSourcePreset(presetId);
  const factor = cExp(globalPhaseDeg * DEG_TO_RAD);
  return preset.jones.map((component) => cMul(component, factor));
}

export const PRESETS = [
  {
    id: 'crossed',
    title: '交叉偏振',
    sourcePresetId: 'horizontal',
    summary: '水平线偏振先经过 0° 偏振片，再遇到 90° 正交偏振片。第二片把第一片的输出完全挡住。',
    expectation: '屏幕强度 0，电场端点进入消光。',
    elements: [
      { id: 'crossed-1', type: 'linear-polarizer', angleDeg: 0 },
      { id: 'crossed-2', type: 'linear-polarizer', angleDeg: 90 },
    ],
  },
  {
    id: 'circular',
    title: '圆偏振',
    sourcePresetId: 'horizontal',
    summary: '水平线偏振经过快轴 45° 的四分之一波片。x、y 分量获得 90° 相位差，端点轨迹成为圆。',
    expectation: '强度保持 100%，椭圆轴比 b/a = 1。',
    elements: [
      { id: 'circular-1', type: 'quarter-wave-plate', angleDeg: 45 },
    ],
  },
  {
    id: 'reorder',
    title: '元件换序',
    sourcePresetId: 'horizontal',
    summary: '同一组半波片与偏振片换序。半波片 45° 先把水平偏振变成竖直偏振，0° 偏振片便将其挡住；若光先经过 0° 偏振片，半波片只在之后旋转偏振方向，强度保持 100%。',
    expectation: '次序 A 最终强度 0；次序 B 最终强度 100%。',
    elements: [
      { id: 'reorder-1', type: 'half-wave-plate', angleDeg: 45 },
      { id: 'reorder-2', type: 'linear-polarizer', angleDeg: 0 },
    ],
    alternateElements: [
      { id: 'reorder-alt-1', type: 'linear-polarizer', angleDeg: 0 },
      { id: 'reorder-alt-2', type: 'half-wave-plate', angleDeg: 45 },
    ],
  },
];

export function getPreset(id) {
  const preset = PRESETS.find((candidate) => candidate.id === id);
  if (!preset) throw new TypeError(`未知预设: ${id}`);
  return preset;
}

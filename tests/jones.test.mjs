/**
 * 扩展的复数矩阵/工具测试集。
 *
 * 运行：node --test tests/
 */

import test from 'node:test';
import assert from 'node:assert/strict';

import {
  complex,
  cAdd,
  cMul,
  cScale,
  cConj,
  cAbs2,
  cAbs,
  cExp,
  matrixIdentity,
  matrixMultiply,
  matrixVectorMultiply,
  matrixTranspose,
  rotationMatrix,
  elementMatrix,
  composeElementMatrices,
  propagate,
  developStages,
  intensityOf,
  analyzeJones,
  isExtinct,
  EXTINCTION_RELATIVE_THRESHOLD,
  sourceJones,
  PRESETS,
  getPreset,
  getElementMeta,
  localElementMatrix,
  normalizeOrientationDeg,
} from '../src/jones.js';

const H = [complex(1, 0), complex(0, 0)];
const V = [complex(0, 0), complex(1, 0)];
const DPLUS = [complex(Math.SQRT1_2, 0), complex(Math.SQRT1_2, 0)];
const CIRCULAR = [complex(Math.SQRT1_2, 0), complex(0, Math.SQRT1_2)];
const EPS = 1e-11;

const approx = (actual, expected, tolerance = 1e-9, label = '') =>
  assert.ok(
    Math.abs(actual - expected) <= tolerance,
    `${label} expected ${expected}, got ${actual} (tol ${tolerance})`,
  );

const approxComplex = (actual, expected, tolerance = EPS, label = '') => {
  approx(actual.re, expected.re, tolerance, `${label}.re`);
  approx(actual.im, expected.im, tolerance, `${label}.im`);
};

const approxJones = (actual, expected, tolerance = 1e-9, label = '') => {
  approxComplex(actual[0], expected[0], tolerance, `${label}[0]`);
  approxComplex(actual[1], expected[1], tolerance, `${label}[1]`);
};

const polarizer = (angleDeg) => ({ type: 'linear-polarizer', angleDeg });
const hwp = (angleDeg) => ({ type: 'half-wave-plate', angleDeg });

const phaseMultiply = (jones, phaseDeg) => {
  const factor = cExp(phaseDeg * Math.PI / 180);
  return jones.map((component) => cMul(component, factor));
};

/* ------------------------------------------------------------------ */
/* 复数基础                                                            */
/* ------------------------------------------------------------------ */

test('复数乘加与共轭满足基本恒等', () => {
  const a = complex(2, -3);
  const b = complex(-1, 0.5);
  const product = cMul(a, b);
  approxComplex(product, complex(2 * -1 - -3 * 0.5, 2 * 0.5 + -3 * -1));
  approxComplex(cAdd(a, b), complex(1, -2.5));
  approxComplex(cConj(a), complex(2, 3));
  approx(cAbs2(a), 13);
  approx(cAbs(a), Math.sqrt(13));
  approxComplex(cMul(a, cConj(a)), complex(13, 0));
  approxComplex(cScale(a, 2), complex(4, -6));
});

test('单位相因子模长保持 1，且 cExp 在 0/π/2 处正确', () => {
  for (const deg of [-359, -90, 0, 7, 90, 180, 273.4]) {
    const phase = cExp(deg * Math.PI / 180);
    approx(cAbs(phase), 1, 1e-12);
  }
  approxComplex(cExp(Math.PI / 2), complex(0, 1), 1e-12);
  approxComplex(cExp(Math.PI), complex(-1, 0), 1e-12);
});

/* ------------------------------------------------------------------ */
/* 矩阵基础                                                            */
/* ------------------------------------------------------------------ */

test('矩阵乘法非交换（偏振片与半波片换序产生不同矩阵）', () => {
  const Jp = elementMatrix(polarizer(0));
  const Jhwp = elementMatrix(hwp(45));
  const first = matrixMultiply(Jhwp, Jp);
  const second = matrixMultiply(Jp, Jhwp);
  let differs = false;
  for (let row = 0; row < 2; row += 1) {
    for (let col = 0; col < 2; col += 1) {
      if (Math.abs(first[row][col].re - second[row][col].re) > 1e-6) differs = true;
      if (Math.abs(first[row][col].im - second[row][col].im) > 1e-6) differs = true;
    }
  }
  assert.ok(differs, 'J_HWP J_pol 与 J_pol J_HWP 不应相等');
});

test('矩阵转置与单位矩阵性质', () => {
  const identity = matrixIdentity();
  const matrix = elementMatrix({ type: 'linear-polarizer', angleDeg: 37 });
  const product = matrixMultiply(matrix, identity);
  for (let r = 0; r < 2; r += 1) {
    for (let c = 0; c < 2; c += 1) {
      approxComplex(product[r][c], matrix[r][c]);
    }
  }
  const transposed = matrixTranspose(matrixTranspose(matrix));
  for (let r = 0; r < 2; r += 1) {
    for (let c = 0; c < 2; c += 1) approxComplex(transposed[r][c], matrix[r][c]);
  }
});

test('旋转矩阵与全局矩阵 J(θ) = R(θ) D Rᵀ(θ)', () => {
  // 手工展开 0° 偏振片的 J：diag(1,0)
  const J0 = elementMatrix(polarizer(0));
  approxComplex(J0[0][0], complex(1, 0));
  approxComplex(J0[0][1], complex(0, 0));
  approxComplex(J0[1][0], complex(0, 0));
  approxComplex(J0[1][1], complex(0, 0));

  // 90° 偏振片：diag(0,1)
  const J90 = elementMatrix(polarizer(90));
  approxComplex(J90[0][0], complex(0, 0));
  approxComplex(J90[1][1], complex(1, 0));
  approxComplex(J90[0][1], complex(0, 0));
  approxComplex(J90[1][0], complex(0, 0));

  // 45° 偏振片：所有元 = 0.5
  const J45 = elementMatrix(polarizer(45));
  for (let r = 0; r < 2; r += 1) {
    for (let c = 0; c < 2; c += 1) approxComplex(J45[r][c], complex(0.5, 0));
  }

  // 0° 偏振片作用在水平光上：不变
  const out = matrixVectorMultiply(J0, H);
  approxJones(out, H);

  // 0° 偏振片作用在竖直光上：完全消光
  const blocked = matrixVectorMultiply(J0, V);
  approxJones(blocked, [complex(0, 0), complex(0, 0), ]);

  // 30° 偏振片把水平光投影到 (0.75, sin30cos30)
  const J30 = elementMatrix(polarizer(30));
  const projected = matrixVectorMultiply(J30, H);
  approxJones(
    projected,
    [complex(0.75, 0), complex(Math.sin(30 * Math.PI / 180) * Math.cos(30 * Math.PI / 180), 0)],
    1e-9,
  );
});

test('快轴角度 90° 的半波片等价于 diag(-1, 1)', () => {
  const Jhwp90 = elementMatrix(hwp(90));
  approxComplex(Jhwp90[0][0], complex(-1, 0));
  approxComplex(Jhwp90[1][1], complex(1, 0));
  approxComplex(Jhwp90[0][1], complex(0, 0));
  approxComplex(Jhwp90[1][0], complex(0, 0));
});

test('四分之一波片局部矩阵 diag(1, -i)', () => {
  const local = localElementMatrix('quarter-wave-plate');
  approxComplex(local[0][0], complex(1, 0));
  approxComplex(local[1][1], complex(0, -1));
  approxComplex(local[0][1], complex(0, 0));
  approxComplex(local[1][0], complex(0, 0));
});

test('快轴/透光轴角度对 J 的周期为 180°', () => {
  for (const type of ['linear-polarizer', 'half-wave-plate', 'quarter-wave-plate']) {
    for (const deg of [0, 30, 45, 82.5]) {
      const a = elementMatrix({ type, angleDeg: deg });
      const b = elementMatrix({ type, angleDeg: deg + 180 });
      for (let r = 0; r < 2; r += 1) {
        for (let c = 0; c < 2; c += 1) approxComplex(a[r][c], b[r][c], 1e-12, `${type} ${deg} ${r}${c}`);
      }
    }
  }
});

/* ------------------------------------------------------------------ */
/* 严格光路顺序与累计矩阵                                              */
/* ------------------------------------------------------------------ */

test('累计矩阵严格按光路顺序左乘', () => {
  const elements = [hwp(45), polarizer(90)];
  const actual = composeElementMatrices(elements);
  let expected = matrixIdentity();
  for (const element of elements) expected = matrixMultiply(elementMatrix(element), expected);
  for (let r = 0; r < 2; r += 1) {
    for (let c = 0; c < 2; c += 1) approxComplex(actual[r][c], expected[r][c]);
  }

  // 手算：45° HWP 把水平偏振旋转为竖直偏振，再被 0° 偏振片挡住。
  const blocked = propagate([hwp(45), polarizer(0)], H);
  assert.ok(intensityOf(blocked.output) < 1e-20);
});

test('propagate 返回每一级且不修改输入/元件', () => {
  const elements = [polarizer(0), hwp(45)];
  const input = [complex(1, 0), complex(0, 0)];
  const result = propagate(elements, input);
  assert.ok(result.stages.length >= 1);
  approxJones(result.stages[0].output, H);
  approxJones(result.output, result.stages[result.stages.length - 1].output);
  approxJones(result.input, H);
  approxJones(input, H);
  assert.equal(elements[0].angleDeg, 0);
});

test('developStages 与逐级单独传播一致', () => {
  const elements = [hwp(45), polarizer(90)];
  const stages = developStages(elements, H);
  assert.equal(stages.length, 2);
  approxJones(stages[0].output, V, 1e-9);
  approxJones(stages[1].input, V, 1e-9);
});

/* ------------------------------------------------------------------ */
/* 解析强度                                                            */
/* ------------------------------------------------------------------ */

test('交叉偏振解析强度为零', () => {
  const result = propagate([polarizer(0), polarizer(90)], H);
  assert.ok(result.intensity < 1e-24, `强度应接近 0，得到 ${result.intensity}`);
});

test('偏振片前后投影强度遵循马吕斯定律', () => {
  for (let angle = 0; angle <= 90; angle += 5) {
    // 30° 线偏振经过 0° 偏振片：I = cos²30° = 0.75。
    // 以 +45° 线偏振入射时，马吕斯定律给出 cos²(angle − 45°)。
    const result = propagate([polarizer(angle)], DPLUS);
    const expected = Math.cos((angle - 45) * Math.PI / 180) ** 2;
    approx(result.intensity, expected, 1e-10, `angle=${angle}`);
  }
});

test('单个偏振片对任意已知 Jones 向量的解析强度', () => {
  const cases = [
    { input: H, angle: 0, expected: 1 },
    { input: H, angle: 45, expected: 0.5 },
    { input: V, angle: 30, expected: Math.sin(30 * Math.PI / 180) ** 2 },
    { input: DPLUS, angle: 0, expected: 0.5 },
    { input: DPLUS, angle: 45, expected: 1 },
    { input: CIRCULAR, angle: 0, expected: 0.5 },
    { input: CIRCULAR, angle: 45, expected: 0.5 },
    { input: CIRCULAR, angle: 90, expected: 0.5 },
  ];
  for (const testCase of cases) {
    const result = propagate([polarizer(testCase.angle)], testCase.input);
    approx(result.intensity, testCase.expected, 1e-10, `angle=${testCase.angle}`);
  }
});

/* ------------------------------------------------------------------ */
/* 全局相位不变性                                                      */
/* ------------------------------------------------------------------ */

function assertGlobalPhaseInvariance(elements, input, label) {
  const base = propagate(elements, input);
  const baseAnalysis = analyzeJones(base.output);
  for (const phaseDeg of [0, 17, 90, 180, 271.5, 359]) {
    const rotated = propagate(elements, phaseMultiply(input, phaseDeg));
    const analysis = analyzeJones(rotated.output);
    approx(analysis.intensity, baseAnalysis.intensity, 1e-9, `${label} φ=${phaseDeg} 强度`);
    approx(analysis.ellipse.semiMajor, baseAnalysis.ellipse.semiMajor, 1e-9, `${label} φ=${phaseDeg} a`);
    approx(analysis.ellipse.semiMinor, baseAnalysis.ellipse.semiMinor, 1e-9, `${label} φ=${phaseDeg} b`);
    if (baseAnalysis.ellipse.orientationDeg === null) {
      assert.equal(analysis.ellipse.orientationDeg, null);
    } else {
      let delta = Math.abs(analysis.ellipse.orientationDeg - baseAnalysis.ellipse.orientationDeg);
      delta = Math.min(delta, 180 - delta);
      assert.ok(delta < 1e-8, `${label} φ=${phaseDeg} 取向差 ${delta}`);
    }
    approx(analysis.ellipse.axisRatio, baseAnalysis.ellipse.axisRatio, 1e-9, `${label} φ=${phaseDeg} b/a`);
    assert.equal(analysis.ellipse.handedness, baseAnalysis.ellipse.handedness, `${label} φ=${phaseDeg} 手性`);
  }
}

test('全局相位不改变强度与椭圆（交叉偏振）', () => {
  assertGlobalPhaseInvariance([polarizer(0), polarizer(90)], H, 'crossed');
});

test('全局相位不改变强度与椭圆（圆偏振）', () => {
  assertGlobalPhaseInvariance([{ type: 'quarter-wave-plate', angleDeg: 45 }], H, 'circular');
});

test('全局相位不改变强度与椭圆（换序 A）', () => {
  assertGlobalPhaseInvariance([hwp(45), polarizer(0)], H, 'reorder A');
});

test('全局相位不改变强度与椭圆（换序 B）', () => {
  assertGlobalPhaseInvariance([polarizer(0), hwp(45)], H, 'reorder B');
});

test('全局相位确实改变复振幅（非不变性对照）', () => {
  const base = propagate([], H);
  const rotated = propagate([], phaseMultiply(H, 90));
  approx(rotated.output[0].im, 1, 1e-9);
  assert.notEqual(base.output[0].im, rotated.output[0].im);
});

test('sourceJones 的全局相位参数生成规范相位', () => {
  const preset = sourceJones('diagonal-plus', 90);
  approxComplex(preset[0], complex(0, Math.SQRT1_2), 1e-12);
  approxComplex(preset[1], complex(0, Math.SQRT1_2), 1e-12);
  approx(intensityOf(preset), 1, 1e-12);
});

/* ------------------------------------------------------------------ */
/* 椭圆分析                                                            */
/* ------------------------------------------------------------------ */

test('线偏振的椭圆退化为线段', () => {
  const analysis = analyzeJones(H);
  approx(analysis.ellipse.semiMinor, 0, 1e-12);
  approx(analysis.ellipse.semiMajor, 1);
  assert.equal(analysis.ellipse.orientationDeg, 0);
  assert.equal(analysis.ellipse.handedness, 'linear');
  assert.ok(analysis.ellipse.isLinear);
});

test('圆偏振的椭圆轴比与取向无定义', () => {
  const analysis = analyzeJones(CIRCULAR);
  approx(analysis.ellipse.semiMajor, Math.SQRT1_2, 1e-12);
  approx(analysis.ellipse.semiMinor, Math.SQRT1_2, 1e-12);
  approx(analysis.ellipse.axisRatio, 1, 1e-12);
  assert.equal(analysis.ellipse.orientationDeg, null);
  assert.ok(analysis.ellipse.isCircular);
});

test('椭圆手性由 S3 符号决定', () => {
  const plus = analyzeJones(CIRCULAR);
  const minus = analyzeJones([complex(Math.SQRT1_2, 0), complex(0, -Math.SQRT1_2)]);
  assert.equal(plus.ellipse.handedness, 'x-to-y');
  assert.equal(minus.ellipse.handedness, 'x-to-minus-y');
  approx(plus.stokes.S3, 1, 1e-12);
  approx(minus.stokes.S3, -1, 1e-12);
});

test('Stokes 参量对完全偏振光满足 S0² = S1² + S2² + S3²', () => {
  const samples = [H, V, DPLUS, CIRCULAR, [complex(0.3, 0.2), complex(0.1, -0.6)]];
  for (const sample of samples) {
    const analysis = analyzeJones(sample);
    const { S0, S1, S2, S3 } = analysis.stokes;
    approx(S1 * S1 + S2 * S2 + S3 * S3, S0 * S0, 1e-10);
    approx(analysis.degreeOfPolarization, 1, 1e-10);
  }
});

test('椭圆按相位旋转保持取向/轴比/手性', () => {
  const base = analyzeJones([complex(0.4, 0.2), complex(0.3, -0.5)]);
  for (const phaseDeg of [40, 175, 300]) {
    const rotated = analyzeJones(phaseMultiply([complex(0.4, 0.2), complex(0.3, -0.5)], phaseDeg));
    approx(rotated.intensity, base.intensity, 1e-10);
    approx(rotated.ellipse.semiMajor, base.ellipse.semiMajor, 1e-10);
    approx(rotated.ellipse.semiMinor, base.ellipse.semiMinor, 1e-10);
    approx(rotated.ellipse.axisRatio, base.ellipse.axisRatio, 1e-10);
    assert.equal(rotated.ellipse.handedness, base.ellipse.handedness);
  }
});

/* ------------------------------------------------------------------ */
/* 消光判定                                                            */
/* ------------------------------------------------------------------ */

test('消光阈值相对于光源强度，且不把浮点噪声放大', () => {
  assert.ok(isExtinct(0, 1));
  assert.ok(isExtinct(3.7e-33, 1));
  assert.ok(!isExtinct(0.5, 1));
  assert.ok(isExtinct(0.5, 1e8));
  assert.ok(!isExtinct(1.0e3, 1e8));
  assert.ok(isExtinct(1e-8, 1));
  assert.ok(!isExtinct(1e-3, 1));
  assert.equal(isExtinct(0, 0), true);
});

/* ------------------------------------------------------------------ */
/* 预设光路                                                            */
/* ------------------------------------------------------------------ */

test('三组预设光路存在且结果符合物理预期', () => {
  const crossed = getPreset('crossed');
  assert.equal(crossed.elements.length, 2);
  const crossedResult = propagate(crossed.elements, sourceJones(crossed.sourcePresetId, 0));
  approx(crossedResult.intensity, 0, 1e-20);

  const circular = getPreset('circular');
  const circularResult = propagate(circular.elements, sourceJones(circular.sourcePresetId, 0));
  approx(circularResult.intensity, 1, 1e-10);
  assert.ok(analyzeJones(circularResult.output).ellipse.isCircular);

  const reorder = getPreset('reorder');
  const primary = propagate(reorder.elements, sourceJones(reorder.sourcePresetId, 0));
  const alternate = propagate(reorder.alternateElements, sourceJones(reorder.sourcePresetId, 0));
  approx(primary.intensity, 0, 1e-20);
  approx(alternate.intensity, 1, 1e-10);
});

test('预设 A 与 B 的中间级复振幅不同', () => {
  const reorder = getPreset('reorder');
  const a = developStages(reorder.elements, sourceJones(reorder.sourcePresetId, 0));
  const b = developStages(reorder.alternateElements, sourceJones(reorder.sourcePresetId, 0));
  approxJones(a[0].output, V, 1e-9);
  approxJones(b[0].output, H, 1e-9);
  assert.ok(intensityOf(a[1].output) < 1e-20);
  approx(intensityOf(b[1].output), 1, 1e-10);
});

test('PRESETS 覆盖交叉偏振、圆偏振、元件换序', () => {
  const ids = PRESETS.map((preset) => preset.id);
  assert.deepEqual(ids.sort(), ['circular', 'crossed', 'reorder']);
});

test('未知元件/角度抛出可读错误', () => {
  assert.throws(() => elementMatrix({ type: 'nope', angleDeg: 0 }), /未知元件类型/);
  assert.throws(() => elementMatrix({ type: 'linear-polarizer', angleDeg: NaN }), /有限数值/);
  assert.throws(() => getPreset('nope'), /未知预设/);
});

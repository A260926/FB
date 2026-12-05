/** 逐元件复振幅、全局相位不变性的测试。 */

import test from 'node:test';
import assert from 'node:assert/strict';
import {
  complex,
  elementMatrix,
  propagate,
  developStages,
  analyzeJones,
  intensityOf,
  sourceJones,
  PRESETS,
} from '../src/jones.js';

const H = [complex(1, 0), complex(0, 0)];
const DPLUS = [complex(Math.SQRT1_2, 0), complex(Math.SQRT1_2, 0)];

const approx = (actual, expected, tolerance = 1e-9, label = '') =>
  assert.ok(
    Math.abs(actual - expected) <= tolerance,
    `${label} expected ${expected}, got ${actual} (tol ${tolerance})`,
  );

const approxComplex = (actual, expected, tolerance = 1e-9, label = '') => {
  approx(actual.re, expected.re, tolerance, `${label}.re`);
  approx(actual.im, expected.im, tolerance, `${label}.im`);
};

const approxJones = (actual, expected, tolerance = 1e-9, label = '') => {
  approxComplex(actual[0], expected[0], tolerance, `${label}[0]`);
  approxComplex(actual[1], expected[1], tolerance, `${label}[1]`);
};

/**
 * 逐级输出必须能由“前一级输出 × 本级矩阵”独立复算。
 */
function assertStageChain(elements, input) {
  const stages = propagate(elements, input).stages;
  let expected = input;
  for (const stage of stages) {
    if (!stage.element) {
      approxJones(stage.output, expected, 1e-12, 'source');
      continue;
    }
    const matrix = elementMatrix(stage.element);
    const computed = [
      complex(
        matrix[0][0].re * expected[0].re - matrix[0][0].im * expected[0].im
          + matrix[0][1].re * expected[1].re - matrix[0][1].im * expected[1].im,
        matrix[0][0].re * expected[0].im + matrix[0][0].im * expected[0].re
          + matrix[0][1].re * expected[1].im + matrix[0][1].im * expected[1].re,
      ),
      complex(
        matrix[1][0].re * expected[0].re - matrix[1][0].im * expected[0].im
          + matrix[1][1].re * expected[1].re - matrix[1][1].im * expected[1].im,
        matrix[1][0].re * expected[0].im + matrix[1][0].im * expected[0].re
          + matrix[1][1].re * expected[1].im + matrix[1][1].im * expected[1].re,
      ),
    ];
    approxJones(stage.output, computed, 1e-12, `stage ${stage.index}`);
    expected = stage.output;
  }
}

/* ------------------------------------------------------------------ */
/* 逐步复振幅                                                          */
/* ------------------------------------------------------------------ */

test('交叉偏振逐级：E0→E1 不变，E2 消光', () => {
  const elements = [
    { type: 'linear-polarizer', angleDeg: 0 },
    { type: 'linear-polarizer', angleDeg: 90 },
  ];
  assertStageChain(elements, H);
  const stages = propagate(elements, H).stages;
  approxJones(stages[1].output, H, 1e-12, 'E1');
  approxJordan(stages[2].output, 0);
});

test('圆偏振逐级：QWP 45° 后 x/y 等幅且相差 90°', () => {
  const stages = propagate([{ type: 'quarter-wave-plate', angleDeg: 45 }], H).stages;
  const out = stages[1].output;
  approx(Math.hypot(out[0].re, out[0].im), Math.SQRT1_2, 1e-12);
  approx(Math.hypot(out[1].re, out[1].im), Math.SQRT1_2, 1e-12);
  // 相对相位：arg(Ey) − arg(Ex) = 90°
  const phaseDelta = Math.atan2(out[1].im, out[1].re) - Math.atan2(out[0].im, out[0].re);
  approx(phaseDelta, Math.PI / 2, 1e-9);
  approx(intensityOf(out), 1, 1e-12);
});

test('圆偏振反例：快轴 0° 的 QWP 不改变水平线偏振', () => {
  const stages = propagate([{ type: 'quarter-wave-plate', angleDeg: 0 }], H).stages;
  approxJones(stages[1].output, H, 1e-12);
  const analysis = analyzeJones(stages[1].output);
  assert.ok(analysis.ellipse.isLinear);
});

test('换序 A 逐级：HWP45 输出竖直偏振，后续偏振片消光', () => {
  const stages = propagate(
    [
      { type: 'half-wave-plate', angleDeg: 45 },
      { type: 'linear-polarizer', angleDeg: 0 },
    ],
    H,
  ).stages;
  approxComplex(stages[1].output[0], complex(0, 0), 1e-12, 'E1x');
  approxComplex(stages[1].output[1], complex(1, 0), 1e-12, 'E1y');
  approxJordan(stages[2].output, 0);
});

test('换序 B 逐级：偏振片输出不变，HWP45 把它翻成竖直偏振', () => {
  const stages = propagate(
    [
      { type: 'linear-polarizer', angleDeg: 0 },
      { type: 'half-wave-plate', angleDeg: 45 },
    ],
    H,
  ).stages;
  approxJones(stages[1].output, H, 1e-12, 'E1');
  approxComplex(stages[2].output[0], complex(0, 0), 1e-12, 'E2x');
  approxComplex(stages[2].output[1], complex(1, 0), 1e-12, 'E2y');
  approx(intensityOf(stages[2].output), 1, 1e-12);
});

test('半波片快轴 22.5° 旋转线偏振 45°', () => {
  const stages = propagate([{ type: 'half-wave-plate', angleDeg: 22.5 }], H).stages;
  const analysis = analyzeJones(stages[1].output);
  approx(analysis.ellipse.orientationDeg, 45, 1e-9);
  approx(analysis.intensity, 1, 1e-12);
});

test('HWP 45° 与 QWP 45° 串联产生圆偏振（换序不受影响因为同轴）', () => {
  const elements = [
    { type: 'half-wave-plate', angleDeg: 45 },
    { type: 'quarter-wave-plate', angleDeg: 45 },
  ];
  const analysis = analyzeJones(propagate(elements, H).output);
  approx(analysis.intensity, 1, 1e-12);
  approx(analysis.ellipse.axisRatio, 1, 1e-9);
});

test('偏振片与波片换序改变结果（水平入射，HWP 22.5°）', () => {
  // P0 → HWP22.5：偏振片先让强度保持 1，波片只旋转方向，最终 I = 1。
  // HWP22.5 → P0：波片先把偏振转 45°，0° 偏振片只透过 cos²45° = 0.5。
  const polarizerFirst = propagate(
    [{ type: 'linear-polarizer', angleDeg: 0 }, { type: 'half-wave-plate', angleDeg: 22.5 }],
    H,
  ).intensity;
  const waveplateFirst = propagate(
    [{ type: 'half-wave-plate', angleDeg: 22.5 }, { type: 'linear-polarizer', angleDeg: 0 }],
    H,
  ).intensity;
  approx(polarizerFirst, 1, 1e-10, 'P→HWP');
  approx(waveplateFirst, 0.5, 1e-10, 'HWP→P');
});

test('所有预设逐级链自洽', () => {
  for (const preset of PRESETS) {
    const input = sourceJones(preset.sourcePresetId, 0);
    assertStageChain(preset.elements, input);
    if (preset.alternateElements) assertStageChain(preset.alternateElements, input);
  }
});

/* ------------------------------------------------------------------ */
/* 全局相位                                                            */
/* ------------------------------------------------------------------ */

test('所有预设：全局相位 0..350° 扫描下强度与椭圆不变', () => {
  for (const preset of PRESETS) {
    for (const [label, elements] of [
      ['primary', preset.elements],
      ['alternate', preset.alternateElements],
    ]) {
      if (!elements) continue;
      const base = analyzeJones(propagate(elements, sourceJones(preset.sourcePresetId, 0)).output);
      for (let phase = 0; phase < 360; phase += 30) {
        const analysis = analyzeJones(
          propagate(elements, sourceJones(preset.sourcePresetId, phase)).output,
        );
        approx(analysis.intensity, base.intensity, 1e-9, `${preset.id}/${label}/${phase}`);
        approx(analysis.ellipse.semiMajor, base.ellipse.semiMajor, 1e-9, `${preset.id}/${label}/${phase} a`);
        approx(analysis.ellipse.semiMinor, base.ellipse.semiMinor, 1e-9, `${preset.id}/${label}/${phase} b`);
      }
    }
  }
});

/* ------------------------------------------------------------------ */

function approxJordan(jones, expectedIntensity, tolerance = 1e-20) {
  assert.ok(intensityOf(jones) <= tolerance, `期望强度≈0，得到 ${intensityOf(jones)}`);
}

/**
 * 格式化与显示文本测试。
 */

import test from 'node:test';
import assert from 'node:assert/strict';
import { complex } from '../src/jones.js';
import {
  formatNumber,
  formatComplex,
  formatJones,
  formatPercent,
  formatAngle,
  formatPhase,
} from '../src/format.js';

test('formatNumber 把浮点噪声归零并保留符号', () => {
  assert.equal(formatNumber(0.5, 3), '0.500');
  assert.equal(formatNumber(3.7e-33, 3), '0.000');
  assert.equal(formatNumber(-3.7e-33, 3), '0.000');
  assert.equal(formatNumber(-0.1234, 3), '−0.123');
  assert.equal(formatNumber(NaN, 3), '—');
});

test('formatComplex 覆盖实数、虚数、零与两者混合', () => {
  assert.equal(formatComplex(complex(0, 0)), '0.000');
  assert.equal(formatComplex(complex(1, 0)), '1.000');
  assert.equal(formatComplex(complex(0, 1)), '1.000i');
  assert.equal(formatComplex(complex(0, -1)), '−1.000i');
  assert.equal(formatComplex(complex(0.5, 0.25)), '0.500 + 0.250i');
  assert.equal(formatComplex(complex(0.5, -0.25)), '0.500 − 0.250i');
});

test('formatJones 展示两个分量', () => {
  assert.equal(formatJones([complex(1, 0), complex(0, 0)]), '(1.000, 0.000)');
  assert.equal(formatJones([complex(0.5, -0.5), complex(0.5, 0.5)]), '(0.500 − 0.500i, 0.500 + 0.500i)');
});

test('formatPercent 与 formatAngle', () => {
  assert.equal(formatPercent(1), '100.0%');
  assert.equal(formatPercent(0), '0.0%');
  assert.equal(formatPercent(0.1234, 2), '12.34%');
  assert.equal(formatAngle(0), '0.0°');
  assert.equal(formatAngle(180), '0.0°');
  assert.equal(formatAngle(-1), '179.0°');
  assert.equal(formatPhase(Math.PI / 2), '90°');
});

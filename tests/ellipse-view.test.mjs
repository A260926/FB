/**
 * 椭圆视图与显示几何测试。
 *
 * 核心守护点：强度接近零时不得把噪声归一化成亮轨迹。
 */

import test from 'node:test';
import assert from 'node:assert/strict';

import { complex, analyzeJones, isExtinct, intensityOf } from '../src/jones.js';
import {
  buildEllipseView,
  ellipseTracePoints,
  screenBrightness,
  ellipseSignature,
} from '../src/ellipse-view.js';

const H = [complex(1, 0), complex(0, 0)];
const CIRCULAR = [complex(Math.SQRT1_2, 0), complex(0, Math.SQRT1_2)];

const approx = (actual, expected, tolerance = 1e-9, label = '') =>
  assert.ok(
    Math.abs(actual - expected) <= tolerance,
    `${label} expected ${expected}, got ${actual} (tol ${tolerance})`,
  );

test('归一化椭圆按 I₀ 标定，而非按当前强度', () => {
  const full = buildEllipseView(analyzeJones(H), 1, { radiusPx: 60, minDrawablePx: 1 });
  assert.equal(full.state, 'visible');
  approx(full.semiMajorPx, 60, 1e-6, 'a_full');
  approx(full.pxPerFieldUnit, 60, 1e-6);
});

test('强度减半时椭圆按振幅收缩，而非重新归一化到同样大小', () => {
  const attenuated = [complex(Math.SQRT1_2, 0), complex(0, 0)];
  const view = buildEllipseView(analyzeJones(attenuated), 1, { radiusPx: 60, minDrawablePx: 1 });
  assert.equal(view.state, 'visible');
  approx(view.semiMajorPx, 60 * Math.SQRT1_2, 1e-6);
});

test('接近消光时进入 below-display，不归一化', () => {
  // I = 1e-4 I₀，高于消光阈值；但振幅 × 半径 = 1px，低于 2px 可绘阈值。
  const tiny = [complex(1e-2, 0), complex(0, 0)];
  const view = buildEllipseView(analyzeJones(tiny), 1, { radiusPx: 100, minDrawablePx: 2 });
  assert.equal(view.state, 'below-display');
  assert.equal(view.semiMajorPx, 0);
  assert.equal(view.semiMinorPx, 0);
});

test('低于消光阈值时强制 extinct，即使有浮点残余', () => {
  const noise = [complex(3.7e-33, 0), complex(6.1e-17, 0)];
  const view = buildEllipseView(analyzeJones(noise), 1, { radiusPx: 100, minDrawablePx: 2 });
  assert.equal(view.state, 'extinct');
  assert.equal(view.visible, false);
  assert.equal(view.semiMajorPx, 0);
  assert.equal(view.semiMinorPx, 0);
  assert.equal(view.traceAlpha, 0);
});

test('extinct 状态不会因参考强度异常而把噪声放大', () => {
  const noise = [complex(1e-8, 0), complex(2e-8, 0)];
  for (const reference of [1, 1e6, 0, -1, NaN, Infinity]) {
    const view = buildEllipseView(analyzeJones(noise), reference, { radiusPx: 100 });
    // 作为参考的 I₀ 异常时回退为 1；1e-16 的强度必然消光
    assert.equal(view.visible, false, `reference=${reference}`);
  }
});

test('屏幕亮度严格取 I/I₀；消光时亮度为 0', () => {
  const full = screenBrightness(analyzeJones(H), 1);
  approx(full.brightness, 1, 1e-12);
  assert.equal(full.extinct, false);

  const half = screenBrightness(analyzeJones([complex(Math.SQRT1_2, 0), complex(0, 0)]), 1);
  approx(half.brightness, 0.5, 1e-12);

  const extinct = screenBrightness(analyzeJones([complex(0, 0), complex(0, 0)]), 1);
  assert.equal(extinct.extinct, true);
  assert.equal(extinct.brightness, 0);
  assert.equal(extinct.glow, 0);
});

test('椭圆轨迹采样点位于共轭轴长度之内', () => {
  const points = ellipseTracePoints(CIRCULAR, 64);
  assert.equal(points.length, 65);
  for (const point of points) {
    approx(point.x ** 2 + point.y ** 2, 0.5, 1e-9, 'circular radius');
  }
});

test('线偏振的轨迹退化为一条线段的往返', () => {
  const points = ellipseTracePoints(H, 32);
  for (const point of points) approx(point.y, 0, 1e-12);
  approx(Math.max(...points.map((point) => point.x)), 1, 1e-9);
  approx(Math.min(...points.map((point) => point.x)), -1, 1e-9);
});

test('椭圆签名在全局相位下保持不变', () => {
  const jones = [complex(0.4, 0.2), complex(0.3, -0.5)];
  const base = ellipseSignature(analyzeJones(jones));
  const factor = complex(Math.cos(1.2), Math.sin(1.2));
  const rotated = jones.map((component) => complex(
    component.re * factor.re - component.im * factor.im,
    component.re * factor.im + component.im * factor.re,
  ));
  const after = ellipseSignature(analyzeJones(rotated));
  approx(after.intensity, base.intensity, 1e-10);
  approx(after.semiMajor, base.semiMajor, 1e-10);
  approx(after.semiMinor, base.semiMinor, 1e-10);
  assert.equal(after.handedness, base.handedness);
});

test('消光判定与强度视图一致：I ≤ 1e-6 I₀ 时不显示', () => {
  const cases = [
    { jones: [complex(0, 0), complex(0, 0)], reference: 1 },
    { jones: [complex(1e-10, 0), complex(0, 0)], reference: 1 },
    { jones: [complex(1e-4, 0), complex(0, 0)], reference: 1e4 },
  ];
  for (const { jones, reference } of cases) {
    const view = buildEllipseView(analyzeJones(jones), reference, { radiusPx: 100, minDrawablePx: 1 });
    assert.equal(view.visible, false);
    assert.ok(isExtinct(intensityOf(jones), reference));
  }
});

test('阈值可显式覆盖，用于调试大尺度光强', () => {
  const jones = [complex(0.5, 0), complex(0, 0)];
  const view = buildEllipseView(analyzeJones(jones), 1, { threshold: 1, minDrawablePx: 1 });
  assert.equal(view.extinct, true);
  assert.equal(view.semiMajorPx, 0);
});

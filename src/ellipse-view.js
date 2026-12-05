/** 观测屏与椭圆视图的显示几何 —— 纯函数，不依赖 DOM。 */

import { isExtinct, DEG_TO_RAD } from './jones.js';

/**
 * 决定椭圆如何显示。
 *
 * 关键约束：低于消光阈值后不再把剩余强度归一化成可见轨迹。
 * 所有尺寸都按“光源振幅”为参考；绝不按当前强度重新归一化。
 *
 * @param {{intensity:number, ellipse:{semiMajor:number, semiMinor:number, orientationRad:number|null}}} analysis
 * @param {number} referenceIntensity 光源强度 I₀
 * @param {{radiusPx?: number, minDrawablePx?: number, threshold?: number}} options
 */
export function buildEllipseView(analysis, referenceIntensity = 1, options = {}) {
  const radiusPx = options.radiusPx ?? 100;
  const minDrawablePx = options.minDrawablePx ?? 1.25;
  const threshold = options.threshold;
  const reference = Number.isFinite(referenceIntensity) && referenceIntensity > 0
    ? referenceIntensity
    : 1;

  const relativeIntensity = analysis.intensity / reference;
  const extinct = isExtinct(analysis.intensity, reference, threshold);
  const amplitudeFraction = Math.sqrt(Math.max(0, relativeIntensity));

  // 比例严格以光源强度 I₀ 标定：I₀ 对应参考半径 radiusPx。
  // 这里绝不按当前强度做归一化，因此接近消光时椭圆自然收缩为零。
  const pxPerFieldUnit = radiusPx / Math.sqrt(reference);
  const semiMajorPx = analysis.ellipse.semiMajor * pxPerFieldUnit;
  const semiMinorPx = analysis.ellipse.semiMinor * pxPerFieldUnit;

  const visible = extinct ? false : semiMajorPx >= minDrawablePx;
  let state;
  if (extinct) state = 'extinct';
  else if (!visible) state = 'below-display';
  else state = 'visible';

  return {
    state,
    extinct,
    visible,
    relativeIntensity,
    amplitudeFraction,
    semiMajorPx: visible ? semiMajorPx : 0,
    semiMinorPx: visible ? semiMinorPx : 0,
    pxPerFieldUnit,
    orientationRad: analysis.ellipse.orientationRad,
    referenceIntensity: reference,
    traceAlpha: visible ? Math.min(1, 0.35 + 0.65 * amplitudeFraction) : 0,
    message: {
      extinct: '消光 · I ≈ 0',
      'below-display': '近消光 · 低于可绘阈值（不归一化）',
      visible: '',
    }[state],
  };
}

/**
 * 电场端点在一个光学周期内的采样点（全局 x/y 分量，未缩放）。
 * E(t) = Re[ E · e^{−iωt} ]。
 */
export function ellipseTracePoints(jones, samples = 128) {
  const [ex, ey] = jones;
  const points = [];
  const count = Math.max(8, Math.floor(samples));
  for (let k = 0; k <= count; k += 1) {
    const phase = (2 * Math.PI * k) / count;
    const cos = Math.cos(phase);
    const sin = Math.sin(phase);
    points.push({
      x: ex.re * cos + ex.im * sin,
      y: ey.re * cos + ey.im * sin,
      phase,
    });
  }
  return points;
}

/**
 * 观测屏亮度：严格按 I/I₀ 线性映射；消光时亮度直接为 0，
 * 不会为了“看得见”而把残余放大。
 */
export function screenBrightness(analysis, referenceIntensity = 1) {
  const reference = Number.isFinite(referenceIntensity) && referenceIntensity > 0
    ? referenceIntensity
    : 1;
  if (isExtinct(analysis.intensity, reference)) {
    return {
      extinct: true,
      relativeIntensity: analysis.intensity / reference,
      brightness: 0,
      glow: 0,
      label: '消光',
    };
  }
  const relativeIntensity = Math.max(0, Math.min(1, analysis.intensity / reference));
  return {
    extinct: false,
    relativeIntensity,
    brightness: relativeIntensity,
    glow: relativeIntensity,
    label: `${(relativeIntensity * 100).toFixed(1)}%`,
  };
}

/** 方便比较椭圆参数；角度为 null 表示退化为无取向。 */
export function ellipseSignature(analysis) {
  return {
    intensity: analysis.intensity,
    semiMajor: analysis.ellipse.semiMajor,
    semiMinor: analysis.ellipse.semiMinor,
    orientationDeg: analysis.ellipse.orientationDeg,
    handedness: analysis.ellipse.handedness,
    ellipticityAngleRad: analysis.ellipse.ellipticityAngleRad,
  };
}

export { DEG_TO_RAD };

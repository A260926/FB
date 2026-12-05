/*!
 * 训练台核心数学：逐轴校准范围归一化 + 二维径向死区。
 * 纯函数、无 DOM 依赖，Node 测试与浏览器页面共用同一份实现（UMD）。
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) module.exports = factory();
  else { root.TS = root.TS || {}; root.TS.math = factory(); }
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
  'use strict';

  const clamp = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v);
  const lerp = (a, b, t) => a + (b - a) * t;
  const roundTo = (v, n) => {
    const p = 10 ** (n == null ? 4 : n);
    return Math.round(Number(v) * p) / p;
  };
  const finiteOr = (v, fallback) => (Number.isFinite(Number(v)) ? Number(v) : fallback);

  /** 未校准时按 Gamepad 标准轴范围 [-1,1] 处理，并兜底非数字。 */
  function normalizeStandard(raw) {
    return clamp(finiteOr(raw, 0), -1, 1);
  }

  /**
   * 按每根轴各自的校准区间归一化（支持偏心摇杆）。
   * cal = { min: 实测最小原始值, center: 静止中心原始值, max: 实测最大原始值 }
   * 正半程：(raw-center)/(max-center) -> [0,1]
   * 负半程：(raw-center)/(center-min) -> [-1,0]
   * 这样左右量程不对称、中心漂移的摇杆，两端推满都能准确映射到 ±1。
   */
  function normalizeAxis(raw, cal) {
    const v = finiteOr(raw, 0);
    if (!cal) return normalizeStandard(v);
    const min = finiteOr(cal.min, NaN);
    const center = finiteOr(cal.center, NaN);
    const max = finiteOr(cal.max, NaN);
    if (![min, center, max].every(Number.isFinite)) return normalizeStandard(v);
    if (v >= center) {
      const span = max - center;
      return span <= 1e-9 ? 0 : clamp((v - center) / span, 0, 1);
    }
    const span = center - min;
    return span <= 1e-9 ? 0 : clamp((v - center) / span, -1, 0);
  }

  /**
   * 从一段采样轨迹推导校准区间。
   * centerHint 可指定静止中心；否则取采样中位数（静止段占多数时可靠）。
   * 若轨迹只覆盖单侧，会补一个对称跨度避免除零。
   */
  function calibrationFromSamples(samples, centerHint) {
    if (!Array.isArray(samples) || samples.length === 0) return null;
    let min = Infinity;
    let max = -Infinity;
    const nums = [];
    for (const s of samples) {
      const v = finiteOr(s, 0);
      nums.push(v);
      if (v < min) min = v;
      if (v > max) max = v;
    }
    let center = finiteOr(centerHint, NaN);
    if (!Number.isFinite(center)) {
      const sorted = nums.slice().sort((a, b) => a - b);
      center = sorted[Math.floor(sorted.length / 2)];
    }
    if (min >= center) min = center - 0.5;
    if (max <= center) max = center + 0.5;
    return { min: roundTo(min, 6), center: roundTo(center, 6), max: roundTo(max, 6) };
  }

  /** 轴交换 / 反向（教员设置中的“交换 X/Y”“反转左右/上下轴”）。 */
  function applyAxisTransform(x, y, opts) {
    opts = opts || {};
    let X = x;
    let Y = y;
    if (opts.swapXY) { const t = X; X = Y; Y = t; }
    if (opts.invertX) X = -X;
    if (opts.invertY) Y = -Y;
    return { x: X, y: Y };
  }

  /**
   * 二维径向死区（含方形量程 -> 单位圆归一）。
   * 输入是逐轴归一化后的向量，每个分量 ∈ [-1,1]，斜向推满时模长可达 √2。
   * 步骤：
   *   1) 模长 >1 时按 1/r 压回单位圆，于是斜向满推 (1,1) 变为 (√2/2,√2/2)，模长=1；
   *   2) r <= deadzone 输出零向量（径向死区，方向无关）；
   *   3) 否则强度 t=(r-dz)/(1-dz) 重映射死区，并沿原方向输出，t 天然 ≤1。
   * 性质：正向满推 (1,0) 与斜向满推 (1,1) 的最终模长都为 1 —— 斜向不会比正向更快。
   */
  function radialDeadzone(x, y, deadzone) {
    const dz = clamp(finiteOr(deadzone, 0.18), 0, 0.95);
    const rawMagnitude = Math.hypot(x, y);
    let nx = x;
    let ny = y;
    if (rawMagnitude > 1) {
      const s = 1 / rawMagnitude;
      nx = x * s;
      ny = y * s;
    }
    const radius = Math.hypot(nx, ny);
    if (radius <= dz || radius < 1e-9) {
      return {
        x: 0, y: 0, magnitude: 0, rawMagnitude, radius,
        deadzone: dz, active: false
      };
    }
    const intensity = clamp((radius - dz) / (1 - dz), 0, 1);
    const ux = nx / radius;
    const uy = ny / radius;
    return {
      x: ux * intensity,
      y: uy * intensity,
      magnitude: intensity,
      rawMagnitude,
      radius,
      deadzone: dz,
      active: true
    };
  }

  /**
   * 把处理后的二维向量分类为四个方向布尔量与八方位扇区。
   * 调用方约定传入“屏幕坐标”：x 右为正，y 上为正。
   */
  function classifyDirection(x, y, threshold) {
    const th = clamp(finiteOr(threshold, 0.35), 0, 1);
    const up = y > th;
    const down = y < -th;
    const left = x < -th;
    const right = x > th;
    const m = Math.hypot(x, y);
    let sector = 'C';
    let angleDeg = 0;
    if (m >= th) {
      angleDeg = Math.atan2(y, x) * 180 / Math.PI; // 0=右，90=上
      let deg = angleDeg;
      if (deg < 0) deg += 360;
      const sectors = ['E', 'NE', 'N', 'NW', 'W', 'SW', 'S', 'SE'];
      sector = sectors[Math.round(deg / 45) % 8];
      angleDeg = roundTo(angleDeg, 1);
    }
    return { up, down, left, right, sector, angleDeg };
  }

  const SECTOR_LABEL = {
    E: '右', NE: '右上', N: '上', NW: '左上',
    W: '左', SW: '左下', S: '下', SE: '右下', C: '居中'
  };

  /**
   * 一根摇杆的完整处理链，返回各阶段中间值，供“输入图”与对比视图展示
   * 原始输入与最终动作之间的每一步差别。
   */
  function processStick(input) {
    input = input || {};
    const xRaw = finiteOr(input.xRaw, 0);
    const yRaw = finiteOr(input.yRaw, 0);
    const normX = normalizeAxis(xRaw, input.calibX);
    const normY = normalizeAxis(yRaw, input.calibY);
    const transformed = applyAxisTransform(normX, normY, {
      swapXY: !!input.swapXY,
      invertX: !!input.invertX,
      invertY: !!input.invertY
    });
    // Gamepad 轴 Y 向下为正；屏幕方向 Y 向上为正。
    const screenX = transformed.x;
    const screenY = -transformed.y;
    const dz = radialDeadzone(screenX, screenY, input.deadzone);
    const dir = classifyDirection(dz.x, dz.y, input.dirThreshold);
    return Object.assign({
      xRaw, yRaw,
      normX, normY,
      calibratedX: !!input.calibX,
      calibratedY: !!input.calibY,
      transformedX: transformed.x, transformedY: transformed.y,
      screenX, screenY,
      outX: dz.x, outY: dz.y,
      magnitude: dz.magnitude,
      rawMagnitude: dz.rawMagnitude,
      radiusAfterNormalize: dz.radius,
      deadzone: dz.deadzone,
      active: dz.active
    }, dir);
  }

  return {
    clamp, lerp, roundTo, finiteOr,
    normalizeStandard, normalizeAxis, calibrationFromSamples,
    applyAxisTransform, radialDeadzone, classifyDirection, processStick,
    SECTOR_LABEL
  };
});

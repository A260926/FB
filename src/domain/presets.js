// 校准预设：六视点（图块数不能整除，含空格）与九视点（整除）两套材料。
// UI 与 fixtures 生成器共用此处的规范配置；参考期望值由 tools/gen-calibration.mjs
// 调用领域模块计算后写入 fixtures，测试再独立复核。

export const CALIBRATION_PRESETS = {
  six: {
    id: 'calib-6view',
    label: '六视点校准（4×2 图块，2 个空格）',
    views: 6,
    columns: 4,
    rows: 2,
    viewOrder: 'row-major',
    camera: { eyeSpacing: 0.14, convergenceDepth: 4, fovYDeg: 45, aspect: 16 / 9, zNear: 0.05, zFar: 100 },
    lens: { pitch: 9, slope: 0.25, centerPhase: 4.5, subpixelOrder: 'RGB' },
    display: { width: 480, height: 270 },
    tile: { width: 240, height: 135 },
  },
  nine: {
    id: 'calib-9view',
    label: '九视点校准（3×3 图块，无空格）',
    views: 9,
    columns: 3,
    rows: 3,
    viewOrder: 'row-major',
    camera: { eyeSpacing: 0.11, convergenceDepth: 4, fovYDeg: 45, aspect: 16 / 9, zNear: 0.05, zFar: 100 },
    lens: { pitch: 7, slope: -0.4, centerPhase: 0, subpixelOrder: 'RGB' },
    display: { width: 480, height: 270 },
    tile: { width: 320, height: 180 },
  },
};

// 应用启动默认配置（与六视点材料一致，便于复现 fixtures 中的参考值）。
export const DEFAULT_CONFIG = {
  mode: 'lens',
  rotation: 0,
  pitch: CALIBRATION_PRESETS.six.lens.pitch,
  slope: CALIBRATION_PRESETS.six.lens.slope,
  centerPhase: CALIBRATION_PRESETS.six.lens.centerPhase,
  subpixelOrder: 'RGB',
  singleView: 0,
};

export const VIEW_ORDER_LABELS = {
  'row-major': '逐行（row-major）',
  'column-major': '逐列（column-major）',
  'snake-row': '蛇形逐行（snake）',
};

// 子像素次序定义在 lenticular.js，这里统一转出，UI 只从 presets 取配置枚举。
export { SUBPIXEL_ORDERS, VIEW_ORDERS } from './lenticular.js';

// 随项目生成的两个合成张量场，全部由解析公式在格点上采样得到，
// 不读取任何外部测量数据。
//
// 每个格点写入的是张量分量（a, b, c），方向信息隐含在分量中，
// 因此不存在“格点特征向量反号”的存储歧义。

import { TensorField } from './field.js';
import { tensorFromAngle } from './tensor.js';

function grid(nx, ny, fn) {
  const cells = new Array(nx * ny);
  for (let iy = 0; iy < ny; iy++) {
    for (let ix = 0; ix < nx; ix++) {
      const u = nx > 1 ? ix / (nx - 1) : 0.5;
      const v = ny > 1 ? iy / (ny - 1) : 0.5;
      cells[iy * nx + ix] = fn(u, v, ix, iy);
    }
  }
  return new TensorField(nx, ny, cells);
}

/**
 * 旋转场：主轴方向在整个域内平滑旋转，各向异性恒定（无退化区）。
 * @param {number} turns 从左到右主轴转过的半圈数（角度 = turns·π·u）
 */
export function createRotatingField(nx = 12, ny = 12, { turns = 1.5, g = 1, s = 1.5 } = {}) {
  return grid(nx, ny, (u, v) => {
    const theta = Math.PI * turns * u + 0.35 * Math.PI * v;
    return tensorFromAngle(theta, g, s);
  });
}

/**
 * 含各向同性核心的合成场：背景主轴带轻微漩涡，
 * 中心区域半特征值差 g 按高斯规律衰减到 0，形成各向同性（退化）核心，
 * 向外平滑恢复为强各向异性。
 */
export function createIsotropicCoreField(
  nx = 12,
  ny = 12,
  { coreRadius = 0.18, g = 1, s = 1.5, swirl = 0.8 } = {},
) {
  return grid(nx, ny, (u, v) => {
    const dx = u - 0.5;
    const dy = v - 0.5;
    const r = Math.hypot(dx, dy);
    // g(0)=0：核心各向同性；远离核心 g→给定值。
    const localG = g * (1 - Math.exp(-(r * r) / (coreRadius * coreRadius)));
    const theta = swirl * Math.PI * r + Math.PI * 0.15 * u;
    return tensorFromAngle(theta, localG, s);
  });
}

/** 页面下拉框使用的场预设。 */
export const FIELD_PRESETS = [
  { id: 'rotating', label: '旋转场', build: (nx, ny) => createRotatingField(nx, ny) },
  {
    id: 'isotropic-core',
    label: '含各向同性核心的合成场',
    build: (nx, ny) => createIsotropicCoreField(nx, ny),
  },
];

export function buildPreset(id, nx, ny) {
  const preset = FIELD_PRESETS.find((p) => p.id === id);
  if (!preset) throw new Error('未知场预设: ' + id);
  return preset.build(nx, ny);
}

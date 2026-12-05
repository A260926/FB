// 内置教学样例：开/短路边界、四分之一波长变换、参考阻抗切换对照。
// 每个样例都是可直接打开、继续拖动修改的完整工程（物理参数精确保存）。

import { makeSeries, makeShunt, makeLine } from './domain.js';
import { createNetwork } from './serialize.js';

const base = (overrides) => ({
  format: 'smith-lab-project',
  version: 1,
  referenceOhms: 50,
  frequencyHz: 1e9,
  load: { kind: 'finite', re: 100, im: 0 },
  compareMode: false,
  ...overrides,
});

// 样例 1：开/短路作为明确边界状态。
// 短路经串联电感离开原点；开路经 λ/4 无损线在边界上旋转到短路。
const openShort = () => {
  const a = createNetwork('短路 + 串联电感', '#e0533d', [
    makeSeries(50), // 短路 (0,0) -> j50 Ω
  ]);
  const b = createNetwork('开路 + λ/4 线段', '#2f6fed', [
    makeLine(50, 90), // 开路 Γ=1 旋转 180° -> 短路 Γ=-1
  ]);
  b.loadOverride = { kind: 'open' }; // 与网络 A 的短路负载对照
  return base({
    load: { kind: 'short' },
    networks: [a, b],
    activeNetworkId: a.id,
    compareMode: true,
    selection: { networkId: a.id, nodeIndex: 1 },
    sampleNote:
      '短路 Γ=-1、开路 Γ=1 是单位圆上的显式边界。串联 j50Ω 把短路带到 (0,+j50)；' +
      '开路经过 90°（λ/4）无损线旋转 180° 后恰好变为短路，全程没有用极大数代替。',
  });
};

// 样例 2：四分之一波长阻抗变换 Zin = Z0²/ZL。
// 负载 100Ω 实数，Z0=50Ω 的 λ/4 线 -> 输入 25Ω 实数；再接一段 Z0=50 的 λ/4 还原 100Ω。
const quarterWave = () => {
  const a = createNetwork('单段 λ/4：100Ω → 25Ω', '#e0533d', [
    makeLine(50, 90),
  ]);
  const b = createNetwork('两段 λ/4：往返还原 100Ω', '#2f6fed', [
    makeLine(50, 90),
    makeLine(50, 90),
  ]);
  return base({
    load: { kind: 'finite', re: 100, im: 0 },
    networks: [a, b],
    activeNetworkId: a.id,
    compareMode: true,
    selection: { networkId: a.id, nodeIndex: 1 },
    sampleNote:
      'λ/4 无损线只旋转反射系数相位、模长不变。实阻负载沿等 |Γ| 圆走到对面实轴：' +
      'Zin = Z0²/ZL = 2500/100 = 25Ω；两段 λ/4 共旋转 360°，阻抗往返还原为 100Ω。',
  });
};

// 样例 3：参考阻抗切换 —— 同一套物理元件，分别在 50Ω 与 75Ω 参考下查看。
// 切换 Zref 时从原始物理元件重算整条链，物理阻抗不变，只有归一化读数与 Γ 改变。
const referenceSwitch = () => {
  const a = createNetwork('L 型匹配（物理参数固定）', '#e0533d', [
    makeShunt(0.01),     // 并联 +jB=+j10 mS（容性）
    makeSeries(25),      // 串联 +j25Ω（感性）
  ]);
  const p = base({
    referenceOhms: 50,
    load: { kind: 'finite', re: 25, im: -25 },
    networks: [a],
    activeNetworkId: a.id,
    compareMode: false,
    selection: { networkId: a.id, nodeIndex: 2 },
    sampleNote:
      '把参考阻抗在 50Ω / 75Ω 间切换：元件与负载的物理欧姆值完全不动，' +
      '应用从物理参数重算整条链，归一化 z、y 与 Γ 随之变化，但链上每个物理阻抗保持一致。',
  });
  return p;
};

// 样例 4：并联元件必须在导纳域叠加（对照常见错误）。
const shuntAdmittance = () => {
  const a = createNetwork('并联电容（导纳域叠加）', '#2f6fed', [
    makeShunt(0.02), // 50Ω 负载：Y=20mS，叠加 j20mS 后 Z=25−j25Ω
  ]);
  return base({
    load: { kind: 'finite', re: 50, im: 0 },
    networks: [a],
    activeNetworkId: a.id,
    selection: { networkId: a.id, nodeIndex: 1 },
    sampleNote:
      '并联电纳先把 Z 转成 Y，在导纳上叠加 jB 再转回 Z。' +
      '50Ω 负载 Y=20mS，并联 +j20mS 后 Y=20+j20 mS，对应 Z=25−j25Ω，而不是 50+jX。',
  });
};

export const SAMPLES = [
  { id: 'open-short', title: '开路 / 短路边界', build: openShort },
  { id: 'quarter-wave', title: '四分之一波长变换', build: quarterWave },
  { id: 'reference-switch', title: '参考阻抗切换重算', build: referenceSwitch },
  { id: 'shunt-admittance', title: '并联：导纳域叠加', build: shuntAdmittance },
];

export const buildSample = (id) => {
  const found = SAMPLES.find((s) => s.id === id);
  if (!found) throw new Error(`未知样例: ${id}`);
  return found.build();
};

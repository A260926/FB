// 内置教学材料：共享节点、双输出权重 VJP、分段函数（max 折点）。
// 图结构与 fixtures/sample.json 的公开参考值一致：u=x*x, f=u+u, x=3 → f=18, df/dx=12。

import { createGraph, addNode, addEdge, addOutput } from './model.js';

function buildShared() {
  const g = createGraph();
  g.rev = 1;
  const x = addNode(g, 'input', { id: 'p_shared_x', label: 'x', value: 3, x: 56, y: 300 });
  const u = addNode(g, 'square', { id: 'p_shared_u', label: 'u', x: 280, y: 300 });
  const f = addNode(g, 'add', { id: 'p_shared_f', label: 'f', x: 520, y: 300 });
  // 同一个 u 被两条边使用：分别接入 f 的两个输入槽 —— 反传必须累加。
  addEdge(g, { from: x.id, to: u.id, slot: 0, id: 'p_shared_e_xu' });
  addEdge(g, { from: u.id, to: f.id, slot: 0, id: 'p_shared_e_uf0' });
  addEdge(g, { from: u.id, to: f.id, slot: 1, id: 'p_shared_e_uf1' });
  addOutput(g, f.id, 1);
  return g;
}

function buildDual() {
  const g = createGraph();
  const x = addNode(g, 'input', { id: 'p_dual_x', label: 'x', value: 1, x: 48, y: 330 });
  const s = addNode(g, 'square', { id: 'p_dual_s', label: 's = x²', x: 250, y: 330 });
  const y1 = addNode(g, 'exp', { id: 'p_dual_y1', label: 'y₁ = eˢ', x: 480, y: 170 });
  const y2 = addNode(g, 'mul', { id: 'p_dual_y2', label: 'y₂ = s·x', x: 480, y: 470 });
  addEdge(g, { from: x.id, to: s.id, slot: 0, id: 'p_dual_e_xs' });
  addEdge(g, { from: s.id, to: y1.id, slot: 0, id: 'p_dual_e_sy1' });
  addEdge(g, { from: s.id, to: y2.id, slot: 0, id: 'p_dual_e_sy2_0' });
  addEdge(g, { from: x.id, to: y2.id, slot: 1, id: 'p_dual_e_xy2_1' });
  // 两个输出按用户权重合成标量目标 L = 1·y₁ + 2·y₂。
  addOutput(g, y1.id, 1);
  addOutput(g, y2.id, 2);
  return g;
}

function buildPiecewise() {
  const g = createGraph();
  const x = addNode(g, 'input', { id: 'p_pw_x', label: 'x', value: 0, x: 56, y: 300 });
  const c = addNode(g, 'input', { id: 'p_pw_c', label: 'c = 0', value: 0, constant: true, x: 56, y: 470 });
  const m = addNode(g, 'max', { id: 'p_pw_m', label: 'm = max(x, 0)', x: 320, y: 380 });
  addEdge(g, { from: x.id, to: m.id, slot: 0, id: 'p_pw_e_xm' });
  addEdge(g, { from: c.id, to: m.id, slot: 1, id: 'p_pw_e_cm' });
  addOutput(g, m.id, 1);
  return g;
}

export const PRESETS = [
  {
    id: 'shared',
    title: '共享节点：u = x²，f = u + u',
    subtitle: '同一中间结果走两条边，反传把两份贡献累加',
    hint: 'x=3 时 u=9、f=u+u=18；f 对 u 的两条边各贡献 1，故 ∂f/∂u=2；∂u/∂x=2x=6，于是 df/dx=2×6=12。',
    build: buildShared,
    reference: { x: 3, expectedF: 18, expectedDerivative: 12 },
  },
  {
    id: 'dual',
    title: '双输出加权：L = 1·y₁ + 2·y₂',
    subtitle: '向量-雅可比积：输出权重就是反传种子',
    hint: 'x=1，y₁=e^(x²)≈2.718，y₂=x³=1；dL/dx = 2e + 6 ≈ 11.437。改权重可观察种子变化。',
    build: buildDual,
    reference: { x: 1, expectedL: Math.E + 2, expectedDerivative: 2 * Math.E + 6 },
  },
  {
    id: 'piecewise',
    title: '分段函数：m = max(x, 0)（ReLU）',
    subtitle: 'x=0 两输入相等：显式展示左右分支，不暗选导数',
    hint: '把 x 改成 1 看左分支导数 1，改成 −1 看右分支导数 0；停在 0 时可看不可导与次梯度区间。',
    build: buildPiecewise,
    reference: { x: 0, tie: true, leftDerivative: 1, rightDerivative: 0, averageDerivative: 0.5 },
  },
];

export function getPreset(id) {
  return PRESETS.find((p) => p.id === id) ?? PRESETS[0];
}

export function buildPreset(id) {
  return getPreset(id).build();
}

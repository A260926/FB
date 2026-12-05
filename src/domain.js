// 射频匹配网络领域模型（理想、单频、无仪器连接）。
//
// 设计约定：
// 1. 链路状态一律以“物理阻抗（欧姆）”保存与运算，归一化只在读数/绘图时进行。
//    因此更换参考阻抗是整条链从原始物理元件重算，而不是对已归一化结果再次缩放。
// 2. 开路 / 短路是显式边界状态（kind: 'open' | 'short'），
//    绝不使用 1e99 之类的极大数代替，避免污染后续每一步运算。
// 3. 串联元件在阻抗域相加；并联元件先转导纳、在导纳域叠加，再转回阻抗。
// 4. 无损传输线只旋转反射系数相位（相对该线特性阻抗归一化），模长保持。

import {
  c, add, sub, mul, div, scale, abs, arg, expj, fromPolar, conj, isFiniteNumber,
} from './complex.js';

export const EPS = 1e-12;

// ---------- 物理阻抗状态 ----------

export const finiteState = (re, im = 0) => ({ kind: 'finite', z: c(re, im) });
export const openState = () => ({ kind: 'open' });
export const shortState = () => ({ kind: 'short' });

export const isOpen = (s) => s.kind === 'open';
export const isShort = (s) => s.kind === 'short';
export const isFinite = (s) => s.kind === 'finite';

// 物理导纳状态（1/Z），同样显式处理边界：
// 开路 Z=∞ ↔ 导纳 0（有限零点）；短路 Z=0 ↔ 导纳无穷（open 型边界）。
export const stateToAdmittance = (s) => {
  if (s.kind === 'open') return { kind: 'finite', y: c(0, 0) };
  if (s.kind === 'short') return { kind: 'open' };
  const y = div(c(1, 0), s.z);
  return { kind: 'finite', y };
};

export const admittanceToState = (a) => {
  if (a.kind === 'open') return shortState();
  if (a.y.re === 0 && a.y.im === 0) return openState();
  return { kind: 'finite', z: div(c(1, 0), a.y) };
};

// ---------- 归一化与反射系数（相对参考阻抗 Zref） ----------

// 物理状态 -> 归一化阻抗 z = Z / Zref（保留边界语义）
export const normalizeState = (s, zRef) => {
  if (s.kind === 'open') return openState();
  if (s.kind === 'short') return shortState();
  return { kind: 'finite', z: scale(s.z, 1 / zRef) };
};

// 归一化阻抗 -> 反射系数 Γ=(z-1)/(z+1)；开路 Γ=1，短路 Γ=-1。
export const zToGamma = (zs) => {
  if (zs.kind === 'open') return c(1, 0);
  if (zs.kind === 'short') return c(-1, 0);
  return div(sub(zs.z, c(1, 0)), add(zs.z, c(1, 0)));
};

// 反射系数 -> 归一化阻抗 z=(1+Γ)/(1-Γ)；|Γ|=1 的两个实轴端点显式归为开/短路。
export const gammaToZ = (g) => {
  if (abs(sub(g, c(1, 0))) <= EPS) return openState();
  if (abs(sub(g, c(-1, 0))) <= EPS) return shortState();
  return { kind: 'finite', z: div(add(c(1, 0), g), sub(c(1, 0), g)) };
};

// 归一化导纳 y=1/z（并联运算用），边界互换。
export const zToY = (zs) => {
  if (zs.kind === 'open') return { kind: 'finite', y: c(0, 0) };
  if (zs.kind === 'short') return { kind: 'open' };
  return { kind: 'finite', y: div(c(1, 0), zs.z) };
};

export const yToZ = (ys) => admittanceToState(ys);

// 物理状态直接求反射系数（绘图/读数用）。
export const stateToGamma = (s, zRef) => zToGamma(normalizeState(s, zRef));

// ---------- 元件（参数全部为物理单位，精确保存，不做舍入） ----------

export const makeSeries = (reactanceOhms) => ({
  id: `el_${Math.random().toString(36).slice(2, 10)}`,
  type: 'series',
  reactanceOhms: reactanceOhms, // 带符号：+ 感抗，− 容抗
});

export const makeShunt = (susceptanceSiemens) => ({
  id: `el_${Math.random().toString(36).slice(2, 10)}`,
  type: 'shunt',
  susceptanceSiemens, // 带符号：+ 容性电纳，− 感性电纳
});

export const makeLine = (z0Ohms, thetaDeg) => ({
  id: `el_${Math.random().toString(36).slice(2, 10)}`,
  type: 'line',
  z0Ohms,           // 该段无损线自身的特性阻抗
  thetaDeg,         // 电长度（工作频率下的 βl，度）；90° 即 λ/4
});

// 串联电抗：Z' = Z + jX
export const applySeries = (s, xOhms) => {
  if (s.kind === 'open') return openState();          // ∞ + jX 仍是开路
  if (s.kind === 'short') {
    if (xOhms === 0) return shortState();             // 短路边界保持
    return finiteState(0, xOhms);                     // 短路线经纯电抗 -> jX
  }
  return finiteState(s.z.re, s.z.im + xOhms);
};

// 并联电纳：先转导纳 Y' = Y + jB，再转回阻抗（绝不按串联相加）。
export const applyShunt = (s, bSiemens) => {
  if (s.kind === 'short') return shortState();        // 短路并联有限电纳仍是短路
  const y0 = stateToAdmittance(s).y;
  const yp = add(y0, c(0, bSiemens));
  if (abs(yp) <= EPS) return openState();             // 电纳恰好抵消导纳 -> 并联谐振开路
  return admittanceToState({ kind: 'finite', y: yp });
};

// 无损传输线：相对“线自身特性阻抗”求 Γ，旋转 -2θ 后再还原物理阻抗。
// 模长 |Γ| 严格保持；θ=90°（λ/4）时 Zin = Zline²/ZL。
export const applyLine = (s, z0Line, thetaDeg) => {
  const theta = (thetaDeg * Math.PI) / 180;
  let gammaL;
  if (s.kind === 'open') gammaL = c(1, 0);
  else if (s.kind === 'short') gammaL = c(-1, 0);
  else gammaL = div(sub(s.z, c(z0Line, 0)), add(s.z, c(z0Line, 0)));

  const gammaIn = mul(gammaL, expj(-2 * theta));

  if (abs(sub(gammaIn, c(1, 0))) <= EPS) return openState();
  if (abs(sub(gammaIn, c(-1, 0))) <= EPS) return shortState();
  const zIn = scale(div(add(c(1, 0), gammaIn), sub(c(1, 0), gammaIn)), z0Line);
  return finiteState(zIn.re, zIn.im);
};

export const applyElement = (s, el) => {
  if (el.type === 'series') return applySeries(s, el.reactanceOhms);
  if (el.type === 'shunt') return applyShunt(s, el.susceptanceSiemens);
  if (el.type === 'line') return applyLine(s, el.z0Ohms, el.thetaDeg);
  throw new Error(`未知元件类型: ${el.type}`);
};

// ---------- 负载 ----------

export const loadToState = (load) => {
  if (load.kind === 'open') return openState();
  if (load.kind === 'short') return shortState();
  return finiteState(load.re, load.im);
};

// ---------- 整条链路：每次都从原始物理元件重算 ----------
//
// 网络可带 loadOverride，用于让比较中的两条链从不同边界（如短路/开路）出发；
// 缺省使用工程共享负载。
//
// 返回 nodes[0..n]：node 0 是负载，node k 是第 k 个元件之后的状态。
// 每个节点同时带物理状态、相对 zRef 的归一化 z/y 与 Γ，
// 以及相对“当前元件线路阻抗”所需的信息，供逐级查看与绘图。
export const computeChain = (network, load, zRef) => {
  const actualLoad = network.loadOverride ?? load;
  let state = loadToState(actualLoad);
  const nodes = [nodeFor(state, zRef, 0, null)];
  for (let i = 0; i < network.elements.length; i++) {
    const el = network.elements[i];
    state = applyElement(state, el);
    nodes.push(nodeFor(state, zRef, i + 1, el));
  }
  return nodes;
};

const nodeFor = (state, zRef, index, element) => {
  const nz = normalizeState(state, zRef);
  const gamma = zToGamma(nz);
  const ny = zToY(nz);
  return {
    index,
    element,            // 产生该节点的元件（节点 0 为 null）
    state,              // 物理状态（含 open/short 边界）
    z: nz,              // 归一化阻抗状态
    y: ny,              // 归一化导纳状态
    gamma,              // 反射系数（模长 <=1，边界在单位圆上）
    gammaMag: abs(gamma),
    gammaArgDeg: (arg(gamma) * 180) / Math.PI,
  };
};

// 双网络比较：各自独立从物理参数重算。
export const compareChains = (project) => project.networks.map((net) => ({
  networkId: net.id,
  nodes: computeChain(net, project.load, project.referenceOhms),
}));

// 单个元件的连续轨迹采样（绘图用）：把元件参数从 0 扫到目标值，
// 返回每一步相对 zRef 的 Γ。串联扫出等 r 圆、并联扫出等 g 圆、
// 无损线扫出等 |Γ| 圆（即使线路 Z0 ≠ Zref，采样得到的也是真实变换轨迹，
// 而不是错误地以图心为圆心画圆）。
export const locusGamma = (prevState, element, zRef, steps = 48) => {
  const out = [];
  for (let i = 0; i <= steps; i++) {
    const t = i / steps;
    let s;
    if (element.type === 'series') s = applySeries(prevState, element.reactanceOhms * t);
    else if (element.type === 'shunt') s = applyShunt(prevState, element.susceptanceSiemens * t);
    else s = applyLine(prevState, element.z0Ohms, element.thetaDeg * t);
    out.push(stateToGamma(s, zRef));
  }
  return out;
};

// 由频率与电抗/电纳反算等效 L / C（只读教学信息，不参与链路运算）。
export const equivalentComponent = (el, frequencyHz) => {
  const w = 2 * Math.PI * frequencyHz;
  if (el.type === 'series') {
    const x = el.reactanceOhms;
    return x >= 0
      ? { kind: 'L', value: x / w, unit: 'H' }
      : { kind: 'C', value: 1 / (w * -x), unit: 'F' };
  }
  if (el.type === 'shunt') {
    const b = el.susceptanceSiemens;
    return b >= 0
      ? { kind: 'C', value: b / w, unit: 'F' }
      : { kind: 'L', value: 1 / (w * -b), unit: 'H' };
  }
  return null;
};

export const validateProject = (p) => {
  const errors = [];
  if (!p || typeof p !== 'object') errors.push('工程必须是对象');
  if (!isFiniteNumber(p?.referenceOhms) || p.referenceOhms <= 0) errors.push('参考阻抗必须为正数');
  if (!isFiniteNumber(p?.frequencyHz) || p.frequencyHz <= 0) errors.push('频率必须为正数');
  if (!p?.load || !['finite', 'open', 'short'].includes(p.load.kind)) errors.push('负载状态非法');
  if (p?.load?.kind === 'finite' && (!isFiniteNumber(p.load.re) || !isFiniteNumber(p.load.im))) {
    errors.push('复负载必须是有限实数对');
  }
  for (const net of p?.networks ?? []) {
    if (net.loadOverride !== undefined && !['finite', 'open', 'short'].includes(net.loadOverride.kind)) {
      errors.push('网络的负载覆盖状态非法');
    }
    if (net.loadOverride?.kind === 'finite'
      && (!isFiniteNumber(net.loadOverride.re) || !isFiniteNumber(net.loadOverride.im))) {
      errors.push('网络的复负载覆盖必须是有限实数对');
    }
    for (const el of net.elements ?? []) {
      if (el.type === 'series' && !isFiniteNumber(el.reactanceOhms)) errors.push('串联电抗必须是有限数');
      if (el.type === 'shunt' && !isFiniteNumber(el.susceptanceSiemens)) errors.push('并联电纳必须是有限数');
      if (el.type === 'line' && (!isFiniteNumber(el.z0Ohms) || el.z0Ohms <= 0)) errors.push('线路特性阻抗必须为正数');
      if (el.type === 'line' && !isFiniteNumber(el.thetaDeg)) errors.push('线路电长度必须是有限数');
    }
  }
  return errors;
};

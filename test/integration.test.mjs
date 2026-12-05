// 应用层集成（不依赖 DOM）：模拟 app.js 的重算流程，覆盖
// 双网络比较、轨迹端点一致性、参考阻抗切换与工程重开后继续修改。
import { test } from 'node:test';
import assert from 'node:assert/strict';

import { near, abs } from '../src/complex.js';
import {
  computeChain, locusGamma, makeSeries, makeShunt, applyElement, loadToState,
} from '../src/domain.js';
import { createProject, serializeProject, parseProject, createNetwork } from '../src/serialize.js';
import { buildSample } from '../src/samples.js';

const TOL = 1e-12;

// 复刻 app.js 中 recompute 的核心（无渲染部分）。
const buildChains = (project) => project.networks.map((net) => {
  const nodes = computeChain(net, project.load, project.referenceOhms);
  const loci = net.elements.map((el, i) => locusGamma(nodes[i].state, el, project.referenceOhms));
  return { networkId: net.id, nodes, loci };
});

test('双网络比较：两条链独立从物理参数重算且互不影响', () => {
  const p = buildSample('quarter-wave');
  const chains = buildChains(p);
  assert.equal(chains.length, 2);
  // 网络 A 一个元件（2 节点），网络 B 两个元件（3 节点）
  assert.equal(chains[0].nodes.length, 2);
  assert.equal(chains[1].nodes.length, 3);
  // 两条链终点不同（25Ω vs 100Ω），但起点负载相同
  assert.ok(near(chains[0].nodes[0].gamma, chains[1].nodes[0].gamma, TOL));
  assert.ok(!near(chains[0].nodes.at(-1).gamma, chains[1].nodes.at(-1).gamma, TOL));
});

test('每条元件轨迹的端点与相邻链路节点完全重合', () => {
  const p = createProject();
  p.networks[0].elements = [makeShunt(0.012), makeSeries(-30), {
    id: 'l1', type: 'line', z0Ohms: 50, thetaDeg: 57.3,
  }];
  const [chain] = buildChains(p);
  chain.loci.forEach((locus, i) => {
    assert.ok(near(locus[0], chain.nodes[i].gamma, TOL), `轨迹${i}起点不符`);
    assert.ok(near(locus[locus.length - 1], chain.nodes[i + 1].gamma, TOL), `轨迹${i}终点不符`);
  });
});

test('参考阻抗切换：应用同一套物理元件，整条链重算结果正确', () => {
  const p = buildSample('reference-switch');
  const at50 = buildChains(p)[0];
  p.referenceOhms = 75; // 模拟 UI 改 Zref（物理元件与负载不动）
  const at75 = buildChains(p)[0];

  at50.nodes.forEach((n50, i) => {
    const n75 = at75.nodes[i];
    // 物理阻抗完全一致
    assert.equal(n50.state.kind, n75.state.kind);
    if (n50.state.kind === 'finite') assert.ok(near(n50.state.z, n75.state.z, TOL));
  });
  // 归一化读数按新参考缩放：z75 = Z/75 = z50 * (50/75)
  const ratio = 50 / 75;
  at50.nodes.forEach((n50, i) => {
    if (n50.z.kind === 'finite' && at75.nodes[i].z.kind === 'finite') {
      assert.ok(near(at75.nodes[i].z.z, { re: n50.z.z.re * ratio, im: n50.z.z.im * ratio }, 1e-12));
    }
  });
});

test('工程重开后可继续修改，且新链路从原始物理参数正确延伸', () => {
  const p = createProject({ load: { kind: 'finite', re: 30, im: 20 } });
  p.networks[0].elements.push(makeSeries(15));
  const reopened = parseProject(serializeProject(p)); // 精确保存 -> 重开
  // 继续在重开工程上加元件
  reopened.networks[0].elements.push(makeShunt(0.004));

  // 手算对照
  let s = loadToState(reopened.load);
  for (const el of reopened.networks[0].elements) s = applyElement(s, el);
  const [chain] = buildChains(reopened);
  assert.ok(near(chain.nodes.at(-1).state.z, s.z, TOL));
  // 第一个元件参数精确保留
  assert.equal(reopened.networks[0].elements[0].reactanceOhms, 15);
});

test('开/短路样例两条链分别从显式边界出发，结果都不越出单位圆', () => {
  const p = buildSample('open-short');
  const chains = buildChains(p);
  for (const chain of chains) {
    for (const node of chain.nodes) {
      const m = abs(node.gamma);
      assert.ok(m <= 1 + 1e-12, '无源点不应越出单位圆');
      // 显式开/短路边界严格落在 |Γ|=1 上
      if (node.state.kind !== 'finite') assert.ok(Math.abs(m - 1) < 1e-12, '边界点应在单位圆上');
    }
  }
  // 两条链的起点分别是短路与开路（loadOverride 生效）
  assert.equal(chains[0].nodes[0].state.kind, 'short');
  assert.equal(chains[1].nodes[0].state.kind, 'open');
});

test('新增网络与元件后比较视图结构正确', () => {
  const p = createProject();
  const second = createNetwork('网络 B', '#2f6fed', [makeSeries(-10)]);
  p.networks.push(second);
  p.compareMode = true;
  const chains = buildChains(p);
  assert.equal(chains.length, 2);
  assert.equal(chains[1].nodes.length, 2);
  // 重新序列化/解析仍然合法
  assert.doesNotThrow(() => parseProject(serializeProject(p)));
});

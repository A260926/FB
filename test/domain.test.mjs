// 领域算法测试：node --test test/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';

import { c, near, abs, sub } from '../src/complex.js';
import {
  finiteState, openState, shortState, isOpen, isShort,
  zToGamma, gammaToZ, zToY, yToZ, normalizeState, stateToGamma,
  applySeries, applyShunt, applyLine, applyElement,
  computeChain, loadToState, makeSeries, makeShunt, makeLine, validateProject,
} from '../src/domain.js';
import {
  createProject, serializeProject, parseProject, FORMAT,
} from '../src/serialize.js';
import { buildSample, SAMPLES } from '../src/samples.js';

const TOL = 1e-12;

// ---------- 两种表示的往返 ----------

test('Γ=(z−1)/(z+1) 与逆变换对有限阻抗往返一致', () => {
  for (const z0 of [c(2, 0), c(0.5, 1), c(1, -1.7), c(3.3, 2.2), c(0.01, -0.02)]) {
    const g = zToGamma({ kind: 'finite', z: z0 });
    assert.ok(abs(g) <= 1 + TOL, '无源阻抗 |Γ| 应 ≤ 1');
    const back = gammaToZ(g);
    assert.equal(back.kind, 'finite');
    assert.ok(near(back.z, z0, TOL), `往返失败: ${JSON.stringify(z0)}`);
  }
});

test('开路/短路是显式边界，Γ 位于 ±1 且可往返', () => {
  assert.deepEqual(zToGamma(openState()), c(1, 0));
  assert.deepEqual(zToGamma(shortState()), c(-1, 0));
  assert.equal(isOpen(gammaToZ(c(1, 0))), true);
  assert.equal(isShort(gammaToZ(c(-1, 0))), true);
  // 归一化导纳边界互换
  assert.deepEqual(zToY(openState()), { kind: 'finite', y: c(0, 0) });
  assert.equal(zToY(shortState()).kind, 'open');
  assert.equal(isOpen(yToZ({ kind: 'finite', y: c(0, 0) })), true);
  assert.equal(isShort(yToZ({ kind: 'open' })), true);
});

test('公开样例值：100Ω 负载对 50Ω 参考 Γ=1/3', async () => {
  const sample = JSON.parse(await readFile(new URL('../fixtures/sample.json', import.meta.url), 'utf8'));
  const g = stateToGamma(finiteState(sample.loadOhms[0], sample.loadOhms[1]), sample.referenceOhms);
  assert.ok(Math.abs(g.re - sample.expectedGamma[0]) < 1e-15);
  assert.ok(Math.abs(g.im - sample.expectedGamma[1]) < 1e-15);
});

// ---------- 串联元件 ----------

test('串联电抗在阻抗域相加，且正确处理边界', () => {
  const s1 = applySeries(shortState(), 50);
  assert.equal(s1.kind, 'finite');
  assert.deepEqual(s1.z, c(0, 50)); // 短路 + j50
  assert.equal(isOpen(applySeries(openState(), 999)), true); // 开路不被极大数污染
  const s2 = applySeries(finiteState(25, -10), 10);
  assert.deepEqual(s2.z, c(25, 0));
  assert.equal(isShort(applySeries(shortState(), 0)), true); // 零电抗短路保持边界
});

// ---------- 并联元件：导纳域叠加 ----------

test('并联电纳先转导纳再叠加，不当作串联相加', () => {
  // 50Ω 负载 Y=20mS；并联 +j20mS -> Y=20+j20 mS -> Z=25-j25 Ω
  const out = applyShunt(finiteState(50, 0), 0.02);
  assert.equal(out.kind, 'finite');
  assert.ok(near(out.z, c(25, -25), TOL));
  // 短路并联任何有限电纳仍是短路
  assert.equal(isShort(applyShunt(shortState(), 0.5)), true);
  // 电纳恰好抵消导纳 -> 并联谐振开路（显式边界，而非极大数）
  // j50 电感的导纳 Y=-j/50，并联 +j/50 恰好抵消为零
  const resonate = applyShunt(finiteState(0, 50), 1 / 50);
  assert.equal(isOpen(resonate), true);
});

// ---------- 无损传输线：只旋转相位，模长保持 ----------

test('λ/4 线段 Zin=Z0²/ZL，两段往返还原', () => {
  const q = applyLine(finiteState(100, 0), 50, 90);
  assert.ok(near(q.z, c(25, 0), TOL));
  const q2 = applyLine(applyLine(finiteState(100, 0), 50, 90), 50, 90);
  assert.ok(near(q2.z, c(100, 0), TOL));
});

test('无损线旋转时 |Γ| 严格保持（任意中间角度）', () => {
  const load = finiteState(30, 40);
  const g0 = abs(stateToGamma(load, 50));
  for (const deg of [0, 7, 23.5, 45, 77.7, 90, 131.2, 180, 260, 359]) {
    const g = stateToGamma(applyLine(load, 50, deg), 50);
    assert.ok(Math.abs(abs(g) - g0) < 1e-14, `角度 ${deg} 模长改变`);
  }
});

test('开/短路经 λ/4 在边界上互换，全程为显式边界', () => {
  assert.equal(isShort(applyLine(openState(), 50, 90)), true);
  assert.equal(isOpen(applyLine(shortState(), 50, 90)), true);
  // λ/2 还原
  assert.equal(isOpen(applyLine(openState(), 50, 180)), true);
  assert.equal(isShort(applyLine(shortState(), 75, 180)), true);
  // 短路经任意线段仍在单位圆边界上（短路点纯旋转）
  const moved = applyLine(shortState(), 50, 30);
  assert.ok(Math.abs(abs(stateToGamma(moved, 50)) - 1) < 1e-14);
});

// ---------- 链路中间点 ----------

test('computeChain 给出每个中间节点且与逐步手算一致', () => {
  const project = createProject();
  const net = project.networks[0];
  net.elements = [makeShunt(0.02), makeSeries(25), makeLine(50, 45)];
  const load = { kind: 'finite', re: 50, im: 0 };
  const nodes = computeChain(net, load, 50);
  assert.equal(nodes.length, 4);

  // 手工逐步
  const s1 = applyShunt(loadToState(load), 0.02);
  const s2 = applySeries(s1, 25);
  const s3 = applyLine(s2, 50, 45);
  assert.ok(near(nodes[1].state.z, s1.z, TOL));
  assert.ok(near(nodes[2].state.z, s2.z, TOL));
  assert.ok(near(nodes[3].state.z, s3.z, TOL));
  // 节点 0 是负载本身
  assert.equal(nodes[0].element, null);
  assert.ok(near(nodes[0].state.z, c(50, 0), TOL));
  // 相邻节点的元件引用正确
  assert.equal(nodes[1].element.type, 'shunt');
  assert.equal(nodes[2].element.type, 'series');
  assert.equal(nodes[3].element.type, 'line');
});

// ---------- 参考阻抗切换：从物理元件重算 ----------

test('切换参考阻抗时物理阻抗不变，仅归一化值改变', () => {
  const load = { kind: 'finite', re: 25, im: -25 };
  const net = { id: 'x', name: 'n', color: '#000', elements: [makeShunt(0.01), makeSeries(25)] };
  const n50 = computeChain(net, load, 50);
  const n75 = computeChain(net, load, 75);

  for (let i = 0; i < n50.length; i++) {
    const a = n50[i].state;
    const b = n75[i].state;
    assert.equal(a.kind, b.kind);
    if (a.kind === 'finite') {
      assert.ok(near(a.z, b.z, TOL), '物理阻抗必须一致');
      // 归一化值确实随 Zref 改变（物理 z 非零，缩放因子不同）
      assert.ok(!near(n50[i].z.z, n75[i].z.z, 1e-6), `节点 ${i} 归一化值未随参考阻抗变化`);
    }
  }
  // 具体校验负载归一化：25/50=0.5 vs 25/75=1/3
  assert.ok(near(n50[0].z.z, c(0.5, -0.5), TOL));
  assert.ok(near(n75[0].z.z, c(1 / 3, -1 / 3), TOL));
  // Γ 不同但都满足定义
  const g50 = stateToGamma(loadToState(load), 50);
  const g75 = stateToGamma(loadToState(load), 75);
  assert.ok(abs(sub(g50, g75)) > 1e-6);
});

// ---------- 工程保存/重开：精确保存 ----------

test('工程序列化往返精确保存元件参数（不做舍入）', () => {
  const p = createProject({ referenceOhms: 50, frequencyHz: 915e6, load: { kind: 'finite', re: 73.123456789, im: -41.271828 } });
  const net = p.networks[0];
  net.elements = [
    makeSeries(12.3456789012345),
    makeShunt(-0.009876543210987),
    makeLine(51.7, 63.456789),
  ];
  const reopened = parseProject(serializeProject(p));
  assert.equal(reopened.format, FORMAT);
  const [e1, e2, e3] = reopened.networks[0].elements;
  assert.equal(e1.reactanceOhms, 12.3456789012345);
  assert.equal(e2.susceptanceSiemens, -0.009876543210987);
  assert.equal(e3.z0Ohms, 51.7);
  assert.equal(e3.thetaDeg, 63.456789);
  assert.equal(reopened.load.re, 73.123456789);
  assert.equal(reopened.frequencyHz, 915e6);
  // 重开后链路结果与原工程一致
  const a = computeChain(net, p.load, p.referenceOhms);
  const b = computeChain(reopened.networks[0], reopened.load, reopened.referenceOhms);
  for (let i = 0; i < a.length; i++) assert.ok(near(a[i].gamma, b[i].gamma, TOL));
});

test('解析非法工程抛出中文错误', () => {
  assert.throws(() => parseProject('{bad'), /合法 JSON/);
  assert.throws(() => parseProject(JSON.stringify({ format: 'other' })), /格式/);
  const bad = createProject();
  bad.referenceOhms = -1;
  assert.throws(() => parseProject(serializeProject(bad)), /参考阻抗/);
});

test('校验拒绝非有限元件参数（防止极大数混入）', () => {
  const p = createProject();
  p.networks[0].elements = [makeSeries(Infinity)];
  assert.ok(validateProject(p).some((e) => e.includes('有限数')));
  const ok = createProject();
  ok.networks[0].elements = [makeSeries(0), makeLine(50, 0)];
  assert.equal(validateProject(ok).length, 0);
});

// ---------- 内置样例 ----------

test('全部内置样例可构建、可重开，且关键教学结论成立', () => {
  for (const s of SAMPLES) {
    const p = parseProject(serializeProject(s.build()));
    assert.ok(p.networks.length >= 1, s.id);
  }
  // 开/短路样例：网络 A 终点 j50，网络 B（开路 λ/4）终点短路
  const os = buildSample('open-short');
  const a = computeChain(os.networks[0], os.load, 50);
  assert.ok(near(a[1].state.z, c(0, 50), TOL));
  const b = computeChain(os.networks[1], os.load, 50);
  assert.equal(isShort(b[1].state), true);
  // λ/4 样例结论
  const qw = buildSample('quarter-wave');
  assert.ok(near(computeChain(qw.networks[0], qw.load, 50)[1].state.z, c(25, 0), TOL));
  assert.ok(near(computeChain(qw.networks[1], qw.load, 50)[2].state.z, c(100, 0), TOL));
});

test('applyElement 分发正确且对未知类型报错', () => {
  assert.equal(applyElement(shortState(), makeSeries(10)).z.im, 10);
  assert.throws(() => applyElement(finiteState(1), { type: 'mystery' }), /未知元件/);
});

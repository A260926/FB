// Canvas 渲染冒烟测试：用代理桩模拟 2D 上下文，验证 SmithChart 的
// 尺寸换算、完整绘制路径（含开/短路边界）、命中测试都能无异常运行。
// 领域数值的正确性由 domain.test.mjs 保证。
import { test } from 'node:test';
import assert from 'node:assert/strict';

import { SmithChart } from '../src/smith.js';
import { computeChain, locusGamma } from '../src/domain.js';
import { buildSample } from '../src/samples.js';

// 任意方法均为 no-op、任意属性可读写的 2D 上下文桩。
const makeCtx = () => new Proxy({}, {
  get(target, prop) {
    if (prop in target) return target[prop];
    if (prop === 'measureText') return (s) => ({ width: String(s).length * 6 });
    return () => {};
  },
  set(target, prop, value) { target[prop] = value; return true; },
});

const makeCanvas = (ctx) => ({
  width: 0,
  height: 0,
  getBoundingClientRect: () => ({ width: 600, height: 600, left: 0, top: 0 }),
  getContext: () => ctx,
  addEventListener() {},
});

const viewFromProject = (project) => ({
  selection: project.selection,
  reveal: Object.fromEntries(project.networks.map((n) => [n.id, n.elements.length])),
  showAdmittance: true,
  chains: project.networks.map((net) => {
    const nodes = computeChain(net, project.load, project.referenceOhms);
    const loci = net.elements.map((el, i) => locusGamma(nodes[i].state, el, project.referenceOhms));
    return { networkId: net.id, color: net.color, nodes, loci };
  }),
});

test('SmithChart 完成尺寸换算并渲染完整网格与链路（无异常）', () => {
  const chart = new SmithChart(makeCanvas(makeCtx()));
  chart.resize();
  assert.ok(chart.radius > 100);
  assert.deepEqual(chart.center, { x: 300, y: 300 });

  const view = viewFromProject(buildSample('quarter-wave'));
  assert.doesNotThrow(() => chart.render(view));
  // 关闭导纳网格也能渲染
  assert.doesNotThrow(() => chart.render({ ...view, showAdmittance: false }));
});

test('Γ 与像素坐标往返一致，圆外点被截断到单位圆', () => {
  const chart = new SmithChart(makeCanvas(makeCtx()));
  chart.resize();
  const g = { re: 0.3, im: -0.4 };
  const p = chart.toPixel(g);
  const back = chart.toGamma(p.x, p.y);
  assert.ok(Math.abs(back.re - g.re) < 1e-12);
  assert.ok(Math.abs(back.im - g.im) < 1e-12);
  const far = chart.toGamma(chart.center.x + 5 * chart.radius, chart.center.y);
  assert.ok(Math.hypot(far.re, far.im) <= 1 + 1e-12);
});

test('命中测试能定位到节点', () => {
  const chart = new SmithChart(makeCanvas(makeCtx()));
  chart.resize();
  const project = buildSample('shunt-admittance'); // 单网络，节点位置确定
  const view = viewFromProject(project);
  chart.render(view);
  const node1 = view.chains[0].nodes[1];
  const px = chart.toPixel(node1.gamma);
  const hit = chart.hitTest(view.chains, px.x, px.y);
  assert.deepEqual(hit, { networkId: view.chains[0].networkId, nodeIndex: 1 });
  assert.equal(chart.hitTest(view.chains, chart.center.x, chart.center.y - 9999), null);
});

test('开路/短路边界节点（方块标记）也能完整渲染', () => {
  const chart = new SmithChart(makeCanvas(makeCtx()));
  chart.resize();
  const project = buildSample('open-short'); // 含短路与开路两条链
  const view = viewFromProject(project);
  assert.doesNotThrow(() => chart.render(view));
  const kinds = view.chains.flatMap((c) => c.nodes.map((n) => n.state.kind));
  assert.ok(kinds.includes('short'));
  assert.ok(kinds.includes('open'));
});

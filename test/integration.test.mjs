// 控制器集成测试：用 DOM 桩在 Node 中实例化完整 App，模拟真实交互。
// 每个用例都建立独立的 DOM 与 App，避免桩上的事件监听器在多个 App 间串扰。
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { makeDom, jointTarget } from './dom-stub.mjs';

const { App } = await import('../js/app.js');
const { resolveAsset } = await import('../tools/preview.mjs');

const EPS = 1e-6;
const dist = (p, q) => Math.hypot(p.x - q.x, p.y - q.y);

function newApp() {
  const dom = makeDom();
  globalThis.document = dom.document;
  globalThis.window = dom.window;
  const app = new App();
  return { app, dom };
}

function barsKeepLength(app, tol = 1e-5) {
  for (const bar of app.draft.bars.values()) {
    const got = dist(app.pose.get(bar.a), app.pose.get(bar.b));
    assert.ok(Math.abs(got - bar.length) <= tol, `杆 ${bar.id} 长度改变 ${got}≠${bar.length}`);
  }
}
const clientAt = (app, wp) => ({
  clientX: app.renderer.offset.x + app.renderer.scale * wp.x,
  clientY: app.renderer.offset.y + app.renderer.scale * wp.y,
});

test('集成：启动即载入四杆机构，自由度 1，无冲突', () => {
  const { app, dom } = newApp();
  assert.equal(app.draft.joints.size, 4);
  assert.equal(app.draft.bars.size, 3);
  assert.equal(dom.byId.get('dof-number').textContent, '1');
  assert.equal(app.conflict.bars.size, 0);
  assert.ok(dom.byId.get('constraint-list').children.length >= 3);
  barsKeepLength(app);
});

test('集成：拖动输入铰 B，机构联动、杆长不变、自由度保持 1', () => {
  const { app, dom } = newApp();
  const stage = dom.byId.get('stage');
  const start = app.pose.get('B');
  const c0 = { ...app.pose.get('C') };
  const A = app.draft.joints.get('A'); const L = 40;
  stage.dispatch('pointerdown', { clientX: 0, clientY: 0, pointerId: 1, target: jointTarget(dom, 'B') });
  let lastC = c0;
  for (let deg = 30; deg <= 120; deg += 15) {
    const a = deg * Math.PI / 180;
    dom.window.dispatch('pointermove', clientAt(app, { x: A.x + L * Math.cos(a), y: A.y + L * Math.sin(a) }));
    barsKeepLength(app);
    lastC = app.pose.get('C');
  }
  dom.window.dispatch('pointerup', {});
  assert.ok(dist(app.pose.get('B'), start) > 1, 'B 应被拖动到新位置');
  assert.ok(dist(lastC, c0) > 1, 'C 应随机构联动');
  assert.equal(dom.byId.get('dof-number').textContent, '1');
});

test('集成：双击固定观察件 C 后再拖动 B，C 保持不动', () => {
  const { app, dom } = newApp();
  const stage = dom.byId.get('stage');
  stage.dispatch('dblclick', { target: jointTarget(dom, 'C') });
  assert.ok(app.pinned.has('C'));
  const pinnedC = { ...app.pose.get('C') };
  const A = app.draft.joints.get('A');
  stage.dispatch('pointerdown', { clientX: 0, clientY: 0, pointerId: 2, target: jointTarget(dom, 'B') });
  dom.window.dispatch('pointermove', clientAt(app, { x: A.x + 40 * Math.cos(1.2), y: A.y + 40 * Math.sin(1.2) }));
  dom.window.dispatch('pointerup', {});
  assert.ok(dist(app.pose.get('C'), pinnedC) < EPS, '被固定观察件 C 不应移动');
  barsKeepLength(app);
});

test('集成：撤销恢复拖动前的姿态与装配支路', () => {
  const { app, dom } = newApp();
  const before = { ...app.pose.get('C') };
  const stage = dom.byId.get('stage');
  const A = app.draft.joints.get('A');
  stage.dispatch('pointerdown', { clientX: 0, clientY: 0, pointerId: 3, target: jointTarget(dom, 'B') });
  dom.window.dispatch('pointermove', clientAt(app, { x: A.x + 40 * Math.cos(2), y: A.y + 40 * Math.sin(2) }));
  dom.window.dispatch('pointerup', {});
  assert.ok(dist(app.pose.get('C'), before) > 1);
  dom.byId.get('btn-undo').dispatch('click', {});
  assert.ok(dist(app.pose.get('C'), before) < EPS, '撤销后应回到拖动前姿态');
});

test('集成：矛盾装配高亮冲突、保留草稿并启用逐步回放', () => {
  const { app, dom } = newApp();
  app.loadFixture('inconsistent');
  assert.equal(app.conflict.bars.size > 0, true);
  assert.equal(app.conflict.joints.size > 0, true);
  const lengths = [...app.draft.bars.values()].map((b) => b.length).sort((a, b) => a - b);
  assert.deepEqual(lengths, [30, 40, 100]);
  assert.equal(app.replay.active, true);
  assert.ok(Number(dom.byId.get('replay-slider').max) >= 1);
  const steps = app.lastResult.steps.length;
  app.setReplay(0);
  assert.equal(app.replay.index, 0);
  app.setReplay(steps - 1);
  assert.equal(app.replay.index, steps - 1);
});

test('集成：静态资源解析白名单与目录穿越防护', () => {
  assert.ok(resolveAsset('/').filePath.endsWith('index.html'));
  assert.ok(resolveAsset('/js/app.js').filePath.endsWith('app.js'));
  assert.equal(resolveAsset('/not-there.xyz'), null);
  assert.equal(resolveAsset('/../../etc/passwd'), null);
  assert.ok(resolveAsset('/request.txt').filePath.endsWith('REQUEST.md'));
});

test('集成：用工具从零搭建曲柄滑块（固定铰→转动铰→杆→滑轨），自由度 1', () => {
  const { app, dom } = newApp();
  const stage = dom.byId.get('stage');
  const clickTool = (tool) => dom.tools.find((b) => b.dataset.tool === tool).dispatch('click', {});
  const plainTarget = new dom.StubElement('svg');

  dom.byId.get('btn-clear').dispatch('click', {});
  assert.equal(app.draft.joints.size, 0);

  clickTool('add-fixed');
  stage.dispatch('pointerdown', { ...clientAt(app, { x: 0, y: 0 }), target: plainTarget });
  const fixedId = [...app.draft.joints.keys()][0];
  assert.ok(app.draft.joints.get(fixedId).fixed);

  clickTool('add-rotary');
  stage.dispatch('pointerdown', { ...clientAt(app, { x: 40, y: 0 }), target: plainTarget });
  const bId = [...app.draft.joints.keys()].find((id) => id !== fixedId);

  clickTool('add-rotary');
  stage.dispatch('pointerdown', { ...clientAt(app, { x: 140, y: 0 }), target: plainTarget });
  const cId = [...app.draft.joints.keys()].find((id) => id !== fixedId && id !== bId);

  clickTool('add-bar');
  stage.dispatch('pointerdown', { target: jointTarget(dom, fixedId) });
  stage.dispatch('pointerdown', { target: jointTarget(dom, bId) });
  stage.dispatch('pointerdown', { target: jointTarget(dom, bId) });
  stage.dispatch('pointerdown', { target: jointTarget(dom, cId) });
  assert.equal(app.draft.bars.size, 2);

  dom.byId.get('rail-angle').dispatch('input', { target: { value: '0' } });
  clickTool('add-rail');
  stage.dispatch('pointerdown', { target: jointTarget(dom, cId) });
  assert.ok(app.draft.joints.get(cId).rail);

  assert.equal(app.conflict.bars.size, 0);
  assert.equal(dom.byId.get('dof-number').textContent, '1');
  barsKeepLength(app);
});

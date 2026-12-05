import test from 'node:test';
import assert from 'node:assert/strict';
import {
  MAX_STAGES,
  equilibriumX,
  equilibriumY,
  minimumReflux,
  solve,
} from '../src/core.js';

/**
 * 夹点测试共用场景：默认 R = 3 时的最小回流比约为 1.917。
 */
const BASE = { alpha: 2, xF: 0.4, xD: 0.9, xB: 0.1, R: 3 };
const probe = solve(BASE);

test('minimumReflux 与进料平衡蒸气组成一致', () => {
  const rMin = minimumReflux({ ...BASE, R: 1 });
  const yEq = equilibriumY(BASE.alpha, BASE.xF);
  assert.ok(Math.abs(rMin - (BASE.xD - yEq) / (yEq - BASE.xF)) < 1e-12);
});

test('xD 不高于 y_eq(xF) 时最小回流比不适用', () => {
  const params = { alpha: 3, xF: 0.4, xD: 0.6, xB: 0.1, R: 0.2 };
  assert.equal(minimumReflux(params), null);
  const plan = solve(params);
  assert.equal(plan.status, 'completed');
  assert.equal(plan.rMin, null);
});

test('夹点由 R ≤ R_min 判定，并定位在进料线以上', () => {
  for (const factor of [0.2, 0.5, 0.9, 0.999, 1]) {
    const plan = solve({ ...BASE, R: probe.rMin * factor });
    assert.equal(plan.pinchByReflux, true);
    assert.equal(plan.status, 'pinch');
    assert.equal(plan.stageCount, null);
    assert.ok(plan.points.length < MAX_STAGES);
    if (plan.pinchPoint) {
      assert.ok(plan.pinchPoint.x > BASE.xF);
      assert.ok(Math.abs(plan.pinchPoint.y - equilibriumY(BASE.alpha, plan.pinchPoint.x)) < 1e-9);
    }
  }
});

test('夹点终止原因说明有限级不可达，不给板数', () => {
  const plan = solve({ ...BASE, R: probe.rMin * 0.5 });
  assert.equal(plan.termination.code, 'pinch');
  assert.equal(plan.termination.title, '夹点：无法在有限级内达到目标');
  assert.match(plan.termination.detail, /不存在有限理论级/);
  // 终止文案里不应给出“N 级”这样的板数结论
  assert.doesNotMatch(plan.termination.detail, /理论级数 =|共 \d+ 级/);
});

test('R 充足时完成推演，最后一级液相不高于 xB', () => {
  const plan = solve(BASE);
  assert.equal(plan.status, 'completed');
  assert.equal(plan.stageCount, plan.points.length);
  assert.ok(plan.points.every((point, index) => index === 0 || point.x <= plan.points[index - 1].x));
  assert.ok(plan.points[plan.points.length - 1].x <= BASE.xB);
});

test('达到循环上限时不冒充板数', () => {
  const plan = solve(
    { alpha: 1.05, xF: 0.4, xD: 0.99, xB: 0.001, R: 52 },
    { maxStages: 120 },
  );
  assert.equal(plan.status, 'limit');
  assert.equal(plan.stageCount, null);
  assert.match(plan.termination.title, /计算上限/);
  assert.match(plan.termination.detail, /不是理论板数/);
});

test('平衡线与反函数互逆', () => {
  for (const x of [0.01, 0.1, 0.5, 0.9, 0.99]) {
    assert.ok(Math.abs(equilibriumX(BASE.alpha, equilibriumY(BASE.alpha, x)) - x) < 1e-12);
  }
});

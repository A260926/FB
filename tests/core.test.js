import test from 'node:test';
import assert from 'node:assert/strict';
import {
  DEFAULT_PARAMS,
  equilibriumX,
  equilibriumY,
  solve,
  validateParams,
  visibleSegments,
} from '../src/core.js';

const approx = (actual, expected, tolerance = 1e-9) =>
  assert.ok(Math.abs(actual - expected) <= tolerance, `${actual} ≉ ${expected}`);

test('给定示例的平衡线值 α=2, x=0.5 → y=2/3', () => {
  approx(equilibriumY(2, 0.5), 2 / 3);
  approx(equilibriumX(2, 2 / 3), 0.5);
  approx(equilibriumY(2, 0), 0);
  approx(equilibriumY(2, 1), 1);
});

test('默认参数可解且组成校验通过', () => {
  const validation = validateParams(DEFAULT_PARAMS);
  assert.equal(validation.valid, true, validation.errors.join(' '));
  const plan = solve(DEFAULT_PARAMS);
  assert.equal(plan.valid, true);
  assert.equal(plan.status, 'completed');
  assert.ok(plan.stageCount > 0);
});

test('操作线交点：精馏线、提馏线都过进料交点，且精馏线过 (xD, xD)', () => {
  const plan = solve(DEFAULT_PARAMS);
  const { R, xD, xF } = plan;
  const expectedY = (R * xF + xD) / (R + 1);
  approx(plan.feedPoint.y, expectedY);
  approx(plan.rectifying.slope * xD + plan.rectifying.intercept, xD);
  approx(plan.rectifying.slope * xF + plan.rectifying.intercept, expectedY);
  approx(plan.stripping.slope * xF + plan.stripping.intercept, expectedY);
  approx(plan.stripping.slope * plan.xB + plan.stripping.intercept, plan.xB);
});

test('进料切换：第一级在精馏段，液相首次低于 xF 的级改用提馏线', () => {
  const plan = solve(DEFAULT_PARAMS);
  const switched = plan.points.find((point) => point.section === 'stripping');
  assert.ok(switched, '应当出现提馏段级');
  assert.equal(switched.switched, true);
  const before = plan.points.filter((point) => point.stage < switched.stage);
  assert.ok(before.every((point) => point.section === 'rectifying'));
  for (const point of plan.points) {
    if (point.yNext === null) continue;
    if (point.section === 'rectifying') {
      approx(
        point.yNext,
        plan.rectifying.slope * point.x + plan.rectifying.intercept,
      );
    } else {
      approx(
        point.yNext,
        plan.stripping.slope * point.x + plan.stripping.intercept,
      );
    }
  }
  assert.equal(plan.switchStage, switched.stage);
});

test('逐步台阶：水平线终点在平衡线上，竖线终点在对应操作线上', () => {
  const plan = solve(DEFAULT_PARAMS);
  for (const point of plan.points) {
    approx(equilibriumY(plan.alpha, point.x), point.y);
    if (point.yNext !== null) {
      const expected =
        point.section === 'rectifying'
          ? plan.rectifying.at(point.x)
          : plan.stripping.at(point.x);
      approx(point.yNext, expected);
    }
  }
  const last = plan.points[plan.points.length - 1];
  assert.equal(last.x <= plan.xB, true);
  assert.equal(plan.stageCount, plan.points.length);
  const segments = visibleSegments(plan, plan.stageCount);
  assert.ok(segments.some((segment) => segment.kind === 'finish'));
  assert.equal(
    visibleSegments(plan, 1).filter((segment) => segment.stage > 1).length,
    0,
  );
});

test('最小回流比由进料平衡蒸气组成决定', () => {
  const params = { ...DEFAULT_PARAMS };
  const plan = solve(params);
  const yEq = equilibriumY(params.alpha, params.xF);
  approx(plan.rMin, (params.xD - yEq) / (yEq - params.xF));
  // 在 R_min 下精馏操作线恰好穿过进料线与平衡线的交点 (xF, yEq)
  const atMinimum = solve({ ...params, R: plan.rMin });
  approx(atMinimum.rectifying.at(params.xF), yEq);
});

test('夹点：R 等于最小回流比时不返回板数，而是解释有限级不可达', () => {
  const base = { ...DEFAULT_PARAMS };
  const probe = solve(base);
  const params = { ...base, R: probe.rMin * 0.999 };
  const plan = solve(params);
  assert.equal(plan.valid, true);
  assert.equal(plan.status, 'pinch');
  assert.equal(plan.stageCount, null);
  assert.equal(plan.termination.code, 'pinch');
  assert.match(plan.termination.title, /有限级/);
  assert.ok(plan.points.length > 0);
  assert.ok(plan.points.length < 600);
  assert.ok(plan.pinchPoint && plan.pinchPoint.x > params.xF);
});

test('R 等于最小回流比本身也判定为夹点', () => {
  const base = { ...DEFAULT_PARAMS };
  const probe = solve(base);
  const plan = solve({ ...base, R: probe.rMin });
  assert.equal(plan.status, 'pinch');
  assert.equal(plan.stageCount, null);
});

test('回流比充足时才给出有限板数', () => {
  const base = { ...DEFAULT_PARAMS };
  const probe = solve(base);
  const plan = solve({ ...base, R: probe.rMin * 1.3 });
  assert.equal(plan.status, 'completed');
  assert.ok(plan.stageCount >= 1);
});

test('无效组成顺序被阻止', () => {
  assert.equal(validateParams({ ...DEFAULT_PARAMS, xD: 0.3 }).valid, false);
  assert.equal(validateParams({ ...DEFAULT_PARAMS, xB: 0.6 }).valid, false);
  assert.equal(validateParams({ ...DEFAULT_PARAMS, xB: 0.4 }).valid, false);
  assert.equal(validateParams({ ...DEFAULT_PARAMS, alpha: 1 }).valid, false);
  assert.equal(validateParams({ ...DEFAULT_PARAMS, R: 0 }).valid, false);
  const plan = solve({ ...DEFAULT_PARAMS, xB: 0.5, xF: 0.4, xD: 0.9 });
  assert.equal(plan.valid, false);
  assert.ok(plan.errors.length > 0);
});

test('提馏线穿过 (xB, xB) 且与精馏线在 xF 处相接', () => {
  const plan = solve({ ...DEFAULT_PARAMS, R: 2.2, xB: 0.05, xF: 0.45, xD: 0.95 });
  assert.equal(plan.status, 'completed');
  const gap = plan.stripping.at(plan.xF) - plan.rectifying.at(plan.xF);
  approx(gap, 0);
  approx(plan.stripping.at(plan.xB), plan.xB);
});

test('操作线与平衡线的夹点交点满足两线方程', () => {
  const probe = solve(DEFAULT_PARAMS);
  const plan = solve({ ...DEFAULT_PARAMS, R: probe.rMin * 0.95 });
  assert.equal(plan.status, 'pinch');
  const { x, y } = plan.pinchPoint;
  approx(y, plan.rectifying.at(x), 1e-8);
  approx(y, equilibriumY(plan.alpha, x), 1e-8);
  assert.ok(x >= plan.xF, '精馏段夹点应位于进料组成之上');
  assert.ok(Math.abs(x - plan.xF) < 0.05);
});

test('接近但低于最小回流比时，夹点在循环上限前被识别', () => {
  const probe = solve(DEFAULT_PARAMS);
  for (const factor of [0.5, 0.9, 0.99, 0.999]) {
    const plan = solve({ ...DEFAULT_PARAMS, R: probe.rMin * factor });
    assert.equal(plan.status, 'pinch');
    assert.equal(plan.termination.code, 'pinch');
    assert.ok(plan.points.length < 200);
  }
});

test('回流比略高于最小回流比时给出有限板数', () => {
  const probe = solve(DEFAULT_PARAMS);
  const plan = solve({ ...DEFAULT_PARAMS, R: probe.rMin * 1.01 });
  assert.equal(plan.status, 'completed');
  assert.ok(plan.stageCount > 20, '接近最小回流比时级数明显增多');
});

test('循环上限只作为计算上限，不冒充板数', () => {
  const plan = solve(
    { alpha: 1.05, xF: 0.5, xD: 0.99, xB: 0.001, R: 39.18 * 1.001 },
    { maxStages: 600 },
  );
  assert.equal(plan.status, 'limit');
  assert.equal(plan.stageCount, null);
  assert.equal(plan.termination.code, 'limit');
  assert.match(plan.termination.detail, /不是理论板数/);
});

test('最后一级补画到操作线的收尾段', () => {
  const plan = solve(DEFAULT_PARAMS);
  const finish = plan.segments.filter((segment) => segment.kind === 'finish');
  assert.equal(finish.length, 1);
  const last = plan.points[plan.points.length - 1];
  assert.deepEqual(finish[0].from, [last.x, last.y]);
  approx(finish[0].to[0], last.x);
  approx(finish[0].to[1], plan.stripping.at(last.x));
});

test('参数网格求解稳定：组成始终留在单元区间', () => {
  let completed = 0;
  let pinch = 0;
  for (let alpha = 1.1; alpha <= 4; alpha += 0.3) {
    for (let xB = 0.01; xB < 0.3; xB += 0.05) {
      for (let xF = xB + 0.05; xF < 0.9; xF += 0.1) {
        for (let xD = xF + 0.05; xD < 0.99; xD += 0.1) {
          const plan = solve(
            {
              alpha: Number(alpha.toFixed(2)),
              xB: Number(xB.toFixed(2)),
              xF: Number(xF.toFixed(2)),
              xD: Number(xD.toFixed(2)),
              R: 3,
            },
            { maxStages: 600 },
          );
          assert.equal(plan.valid, true);
          assert.ok(['completed', 'pinch', 'limit'].includes(plan.status));
          for (const point of plan.points) {
            assert.ok(point.x > 0 && point.x < 1);
            assert.ok(point.y > 0 && point.y < 1);
          }
          if (plan.status === 'completed') completed += 1;
          if (plan.status === 'pinch') pinch += 1;
        }
      }
    }
  }
  assert.ok(completed > 50);
  assert.ok(pinch > 5);
});

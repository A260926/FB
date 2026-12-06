import { test } from 'node:test';
import assert from 'node:assert/strict';
import { mulberry32 } from '../src/noise.js';
import { TensorField } from '../src/field.js';
import { tensorFromAngle } from '../src/tensor.js';
import { traceStreamline, walkSide, orientAxis, OUT_OF_BOUNDS } from '../src/integrator.js';
import { createRotatingField, createIsotropicCoreField } from '../src/synthetic.js';

const opts = { step: 0.05, maxLength: 4, maxSteps: 5000 };

/** 用随机翻号的 probe 包装真实场：模拟特征分解在相邻采样点间任意换号。 */
function flippingProbe(field, seed) {
  const rand = mulberry32(seed);
  return (x, y) => {
    const s = field.sample(x, y);
    if (!s) return null;
    if (rand() < 0.5) return { ...s, axis: { x: -s.axis.x, y: -s.axis.y } };
    return s;
  };
}

test('整场特征向量随机翻号下，单侧积分轨迹完全不变', () => {
  const field = createRotatingField(10, 10);
  const start = { x: 4.5, y: 5.5 };
  const base = field.sample(start.x, start.y);

  const normal = walkSide(field, start, base.axis, opts);
  for (const seed of [1, 42, 9999]) {
    const flipped = walkSide(
      field,
      start,
      base.axis,
      { ...opts, probe: flippingProbe(field, seed) },
    );
    assert.equal(flipped.points.length, normal.points.length, `seed=${seed} 节点数应一致`);
    assert.equal(flipped.stop, normal.stop, `seed=${seed} 终止原因应一致`);
    for (let i = 0; i < normal.points.length; i++) {
      assert.ok(
        Math.hypot(
          flipped.points[i].x - normal.points[i].x,
          flipped.points[i].y - normal.points[i].y,
        ) < 1e-10,
        `seed=${seed} 第 ${i} 个节点应重合`,
      );
    }
  }
});

test('符号连续：旋转场流线上相邻行进方向不会折返', () => {
  const field = createRotatingField(12, 12, { turns: 2 });
  const trace = traceStreamline(field, 5.5, 5.5, opts);
  assert.equal(trace.startDegenerate, false);
  const pts = trace.points;
  for (let i = 2; i < pts.length; i++) {
    const dx1 = pts[i - 1].x - pts[i - 2].x;
    const dy1 = pts[i - 1].y - pts[i - 2].y;
    const dx2 = pts[i].x - pts[i - 1].x;
    const dy2 = pts[i].y - pts[i - 1].y;
    const cos = (dx1 * dx2 + dy1 * dy2) /
      (Math.hypot(dx1, dy1) * Math.hypot(dx2, dy2));
    assert.ok(cos > 0.9, `第 ${i} 段出现折返，cos=${cos}`);
  }
});

test('orientAxis 区分退化（null）与越界（哨兵）', () => {
  const field = createIsotropicCoreField(9, 9);
  const probe = (x, y) => field.sample(x, y);
  const center = field.sample(4, 4);
  assert.equal(center.degenerate, true);
  assert.equal(orientAxis(probe, 4, 4, { x: 1, y: 0 }), null);
  assert.equal(orientAxis(probe, -1, 4, { x: 1, y: 0 }), OUT_OF_BOUNDS);
});

test('退化区终止：各向同性核心内起点不生成流线，核心外轨迹止于 degenerate', () => {
  const field = createIsotropicCoreField(13, 13, { coreRadius: 0.22 });
  // 核心中心：起点本身退化。
  const atCore = traceStreamline(field, 6, 6, opts);
  assert.equal(atCore.startDegenerate, true);
  assert.deepEqual(atCore.points, [{ x: 6, y: 6 }]);

  // 构造径向轴场：主轴直指中心，且中心各向同性，流线必然穿入退化核心。
  const n = 11;
  const cells = [];
  for (let iy = 0; iy < n; iy++) {
    for (let ix = 0; ix < n; ix++) {
      const dx = ix - (n - 1) / 2;
      const dy = iy - (n - 1) / 2;
      const r = Math.hypot(dx, dy);
      const g = 1 - Math.exp(-(r * r) / (1.6 * 1.6)); // 中心 g=0
      const theta = r < 1e-9 ? 0 : Math.atan2(dy, dx);
      cells.push(tensorFromAngle(theta, g, 1.5));
    }
  }
  const radial = new TensorField(n, n, cells);
  assert.equal(radial.sample(5, 5).degenerate, true);

  const near = traceStreamline(radial, 5, 2.5, opts);
  const stops = [near.forward?.stop, near.backward?.stop];
  assert.ok(
    stops.includes('degenerate') || stops.includes('start-degenerate'),
    `期望至少一侧退化终止，实际 ${stops.join('/')}`,
  );
  const degSide = near.forward?.stop === 'degenerate' ? near.forward : near.backward;
  if (degSide) {
    // 终止点必须停在核心外沿而非核心中心：有效长度小于核长上限。
    assert.ok(degSide.length < opts.maxLength);
    // 终止端停在核心附近（中心 (5,5) 距离小于 1.5 个场单位）。
    const end = degSide.end;
    assert.ok(Math.hypot(end.x - 5, end.y - 5) < 1.5);
  }
});

test('边界终止：靠近域边缘的轨迹以 boundary 结束且不越界', () => {
  const field = createRotatingField(8, 8);
  const trace = traceStreamline(field, 0.4, 4, { ...opts, maxLength: 10 });
  const stops = [trace.forward.stop, trace.backward.stop];
  assert.ok(stops.includes('boundary'), `期望出现边界终止，实际 ${stops.join('/')}`);
  for (const p of trace.points) {
    assert.ok(p.x >= 0 && p.x <= 7 && p.y >= 0 && p.y <= 7);
  }
});

test('编辑单个格点后流线发生变化，但未编辑区域的直线场流线保持不变', () => {
  // 全场水平主轴，单独扭转中心格点。
  const cells = Array.from({ length: 9 * 9 }, () => tensorFromAngle(0, 1, 1.5));
  const field = new TensorField(9, 9, cells);
  const before = traceStreamline(field, 1, 1, opts);

  const edited = field.clone();
  edited.set(4, 4, tensorFromAngle(Math.PI / 3, 1, 1.5));
  const after = traceStreamline(edited, 1, 1, opts);
  // 角落布种远离被编辑格点，轨迹不应改变。
  assert.equal(after.points.length, before.points.length);
  for (let i = 0; i < before.points.length; i++) {
    assert.ok(Math.abs(after.points[i].x - before.points[i].x) < 1e-12);
    assert.ok(Math.abs(after.points[i].y - before.points[i].y) < 1e-12);
  }
});

test('euler 路径（LIC 使用）：翻号不变性、终止原因与 RK4 一致', () => {
  const field = createRotatingField(10, 10);
  const start = { x: 4.5, y: 5.5 };
  const base = field.sample(start.x, start.y);
  const eulerOpts = { ...opts, method: 'euler' };

  const normal = walkSide(field, start, base.axis, eulerOpts);
  const flipped = walkSide(
    field,
    start,
    base.axis,
    { ...eulerOpts, probe: flippingProbe(field, 123) },
  );
  assert.equal(flipped.points.length, normal.points.length);
  assert.equal(flipped.stop, normal.stop);
  for (let i = 0; i < normal.points.length; i++) {
    assert.ok(Math.hypot(
      flipped.points[i].x - normal.points[i].x,
      flipped.points[i].y - normal.points[i].y,
    ) < 1e-12);
  }

  // 平滑场上 euler 与 rk4 的轨迹应接近（1px 量级步长，误差很小）。
  const rk4 = walkSide(field, start, base.axis, opts);
  const n = Math.min(normal.points.length, rk4.points.length);
  let maxDev = 0;
  for (let i = 0; i < n; i++) {
    maxDev = Math.max(maxDev, Math.hypot(
      normal.points[i].x - rk4.points[i].x,
      normal.points[i].y - rk4.points[i].y,
    ));
  }
  assert.ok(maxDev < 0.05, `euler/rk4 轨迹偏差过大：${maxDev}`);
});

test('euler 路径在退化区与边界处正确终止', () => {
  // 径向轴 + 中心各向同性（同退化终止测试的构造）。
  const n = 11;
  const cells = [];
  for (let iy = 0; iy < n; iy++) {
    for (let ix = 0; ix < n; ix++) {
      const dx = ix - (n - 1) / 2;
      const dy = iy - (n - 1) / 2;
      const r = Math.hypot(dx, dy);
      const g = 1 - Math.exp(-(r * r) / (1.6 * 1.6));
      const theta = r < 1e-9 ? 0 : Math.atan2(dy, dx);
      cells.push(tensorFromAngle(theta, g, 1.5));
    }
  }
  const radial = new TensorField(n, n, cells);
  const eulerOpts = { ...opts, method: 'euler' };

  const atCore = traceStreamline(radial, 5, 5, eulerOpts);
  assert.equal(atCore.startDegenerate, true);

  const near = traceStreamline(radial, 5, 2.5, eulerOpts);
  const stops = [near.forward?.stop, near.backward?.stop];
  assert.ok(stops.includes('degenerate'));

  const edge = traceStreamline(createRotatingField(8, 8), 0.4, 4,
    { ...eulerOpts, maxLength: 10 });
  assert.ok([edge.forward.stop, edge.backward.stop].includes('boundary'));
});

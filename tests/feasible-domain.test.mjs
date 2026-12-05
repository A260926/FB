// 可行域边界测试：两个反应程度共用同一份 A；任一物种为负的区域必须被排除；
// 滑杆动态区间的端点恰好落在边界上；fixtures/sample.json 是公开参考值。
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import {
  SPECIES,
  amountsFromExtents,
  feasibility,
  feasiblePolygon,
  sliderLimits,
  clampToFeasible,
  nullclineR1,
  nullclineR2,
  logResiduals,
} from '../src/chemistry.js';
import { mulberry32, uniform } from './helpers.mjs';

test('公开样例：ξ=(0.6, 0.5) 使 A 为 -0.1，落在可行域之外', async () => {
  const sample = JSON.parse(await readFile(new URL('../fixtures/sample.json', import.meta.url), 'utf8'));
  const n = amountsFromExtents(sample.initial, sample.extent);
  assert.ok(Math.abs(n.A - sample.expectedA) < 1e-12, `n(A) 应为 ${sample.expectedA}，实得 ${n.A}`);
  const f = feasibility(n);
  assert.equal(sample.expected, 'outside-feasible-domain');
  assert.equal(f.feasible, false);
  assert.deepEqual(f.violations, ['A'], '只有 A 越界：两个程度合起来超用了共享的 A');
});

test('可行域多边形：D=0 时退化为三角形，顶点与解析解一致', () => {
  const { vertices, hasInterior } = feasiblePolygon({ A: 1, B: 1, C: 0, D: 0 });
  assert.equal(hasInterior, true);
  assert.equal(vertices.length, 3);
  const key = (p) => p.map((v) => Math.round(v * 1e12) / 1e12).join(',');
  const got = new Set(vertices.map(key));
  assert.ok(got.has('0,0') && got.has('1,0') && got.has('0.5,0.5'), `顶点不符：${[...got]}`);
});

test('可行域多边形：所有顶点满足约束，内部点可行、外部点不可行', () => {
  const rng = mulberry32(7);
  for (let trial = 0; trial < 100; trial++) {
    const anchor = {
      A: uniform(rng, 0.1, 3), B: uniform(rng, 0.1, 3),
      C: uniform(rng, 0, 2), D: uniform(rng, 0, 2),
    };
    const { vertices, hasInterior } = feasiblePolygon(anchor);
    assert.ok(hasInterior);
    for (const p of vertices) {
      const n = amountsFromExtents(anchor, p);
      assert.ok(feasibility(n, 1e-9).feasible, `顶点越界：${p}`);
      // 每个顶点至少有一个物种贴在边界上
      assert.ok(SPECIES.some((s) => Math.abs(n[s]) < 1e-6), `顶点不在任何边界上：${p}`);
    }
    // 质心必为严格内点
    const cx = vertices.reduce((s, p) => s + p[0], 0) / vertices.length;
    const cy = vertices.reduce((s, p) => s + p[1], 0) / vertices.length;
    const nc = amountsFromExtents(anchor, [cx, cy]);
    for (const s of SPECIES) assert.ok(nc[s] > 0, '质心必须是严格内点');
    // 沿对角线充分外推必出可行域
    const far = amountsFromExtents(anchor, [cx + 100, cy + 100]);
    assert.equal(feasibility(far).feasible, false);
  }
});

test('滑杆动态区间：端点恰好贴在边界上，区间共用同一份 A', () => {
  const rng = mulberry32(99);
  for (let trial = 0; trial < 200; trial++) {
    const anchor = {
      A: uniform(rng, 0.1, 3), B: uniform(rng, 0.1, 3),
      C: uniform(rng, 0, 2), D: uniform(rng, 0, 2),
    };
    const lim = sliderLimits(anchor);
    const x2 = uniform(rng, lim.xi2Range[0], lim.xi2Range[1]);
    const [lo1, hi1] = lim.xi1GivenXi2(x2);
    assert.ok(lo1 <= hi1 + 1e-12, '区间必须非空');
    // 端点处可行且至少一个物种贴边界
    for (const x1 of [lo1, hi1]) {
      const n = amountsFromExtents(anchor, [x1, x2]);
      assert.ok(feasibility(n, 1e-9).feasible, `端点不可行：ξ=(${x1}, ${x2})`);
      assert.ok(SPECIES.some((s) => Math.abs(n[s]) < 1e-6), `端点未贴边界：ξ=(${x1}, ${x2})`);
    }
    // 稍微越出端点即不可行（负物种区域被禁用）
    const eps = 1e-6 * Math.max(1, hi1 - lo1);
    if (lo1 > lim.xi1Range[0] + 1e-12) {
      assert.equal(feasibility(amountsFromExtents(anchor, [lo1 - eps, x2])).feasible, false, '下端点之外必须禁用');
    }
    if (hi1 < lim.xi1Range[1] - 1e-12) {
      assert.equal(feasibility(amountsFromExtents(anchor, [hi1 + eps, x2])).feasible, false, '上端点之外必须禁用');
    }
  }
});

test('ξ1 的上界随 ξ2 增大而收紧：A 只有一份，不能两个滑杆各用一份', () => {
  const anchor = { A: 1, B: 10, C: 0, D: 0 }; // B 充裕，A 是唯一瓶颈
  const lim = sliderLimits(anchor);
  const [, hi0] = lim.xi1GivenXi2(0);
  const [, hi1] = lim.xi1GivenXi2(0.4);
  assert.ok(Math.abs(hi0 - 1) < 1e-12, 'ξ2=0 时 ξ1 最多用完全部 A');
  assert.ok(Math.abs(hi1 - 0.6) < 1e-12, 'ξ2=0.4 时 ξ1 只能用剩下的 0.6');
  assert.ok(Math.abs(hi0 - hi1 - 0.4) < 1e-12, 'ξ2 每增加 1，ξ1 的上界就减少 1（共享同一池 A）');
});

test('clampToFeasible：任意点击都落回可行域', () => {
  const rng = mulberry32(1234);
  for (let trial = 0; trial < 200; trial++) {
    const anchor = {
      A: uniform(rng, 0.1, 3), B: uniform(rng, 0.1, 3),
      C: uniform(rng, 0, 2), D: uniform(rng, 0, 2),
    };
    const xi = [uniform(rng, -5, 5), uniform(rng, -5, 5)];
    const clamped = clampToFeasible(anchor, xi);
    assert.ok(feasibility(amountsFromExtents(anchor, clamped), 1e-12).feasible, `夹取后仍不可行：${clamped}`);
  }
});

test('零等值线：曲线上的点确实使对应 ln(Q/K) = 0', () => {
  const rng = mulberry32(555);
  let checked1 = 0, checked2 = 0;
  for (let trial = 0; trial < 60; trial++) {
    const anchor = {
      A: uniform(rng, 0.3, 3), B: uniform(rng, 0.3, 3),
      C: uniform(rng, 0, 2), D: uniform(rng, 0, 2),
    };
    const V = uniform(rng, 0.4, 3);
    const K1 = 10 ** uniform(rng, -2, 2);
    const K2 = 10 ** uniform(rng, -2, 2);
    const lim = sliderLimits(anchor);
    for (let s = 0; s < 40; s++) {
      const x = uniform(rng, lim.xi1Range[0], lim.xi1Range[1]);
      const y1 = nullclineR1(anchor, V, K1, x);
      if (Number.isFinite(y1)) {
        const n = amountsFromExtents(anchor, [x, y1]);
        if (SPECIES.every((sp) => n[sp] > 1e-9)) {
          const [f1] = logResiduals(n, V, K1, K2);
          assert.ok(Math.abs(f1) < 1e-9, `R1 零等值线偏差 ${f1}`);
          checked1++;
        }
      }
      for (const y2 of nullclineR2(anchor, V, K2, x)) {
        const n = amountsFromExtents(anchor, [x, y2]);
        if (SPECIES.every((sp) => n[sp] > 1e-9)) {
          const [, f2] = logResiduals(n, V, K1, K2);
          assert.ok(Math.abs(f2) < 1e-9, `R2 零等值线偏差 ${f2}`);
          checked2++;
        }
      }
    }
  }
  assert.ok(checked1 > 100, `R1 零等值线采样过少（${checked1}）`);
  assert.ok(checked2 > 100, `R2 零等值线采样过少（${checked2}）`);
});

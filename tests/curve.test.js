// 弧长参数化与接缝对应测试。
// 首先验证 fixtures/sample.json 公开约定：anchorDistance=25 在 B 侧必须得到 t=0.25，
// 且该结果与顶点序号无关（两侧采样密度不同）。

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import {
  cumulativeLengths,
  pointAtArcLength,
  correspondByArcLength,
  resampleByCount,
  parameterAtArcLength,
} from '../src/curve.js';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const sample = JSON.parse(await readFile(path.join(root, 'fixtures', 'sample.json'), 'utf8'));

// 把一维弧长站构造成沿 x 轴的三维折线。
function polyline1D(stations) {
  const points = stations.map((s) => [s, 0, 0]);
  return { points, cum: cumulativeLengths(points) };
}

test('sample.json 公开参考值：弧长 25 在 B 侧对应归一化参数 0.25', () => {
  const A = polyline1D(sample.samplesA);
  const B = polyline1D(sample.samplesB);
  assert.equal(A.cum[A.cum.length - 1], sample.seamLength);
  assert.equal(B.cum[B.cum.length - 1], sample.seamLength);
  const r = correspondByArcLength(A, B, sample.anchorDistance);
  assert.ok(Math.abs(r.t - sample.expectedBParameter) < 1e-12);
  assert.ok(Math.abs(r.arc - 25) < 1e-12);
});

test('按弧长取到的是插值点 (25)，按顶点序号凑齐会错误地取到 50', () => {
  const A = polyline1D(sample.samplesA); // 站 0,25,100
  const B = polyline1D(sample.samplesB); // 站 0,50,100
  const r = correspondByArcLength(A, B, 25);
  assert.ok(Math.abs(r.point[0] - 25) < 1e-12);
  // 错误做法（同序号顶点）会拿到 B 的第 2 个站 50：
  assert.notEqual(B.points[1][0], r.point[0]);
  assert.equal(B.points[1][0], 50);
});

test('折线路径内部点按弧长线性插值', () => {
  const pts = [
    [0, 0, 0],
    [3, 4, 0], // 段长 5
    [3, 4, 12], // 段长 12，总长 17
  ];
  const cum = cumulativeLengths(pts);
  assert.deepEqual(cum, [0, 5, 17]);
  const mid = pointAtArcLength(pts, cum, 5 + 12 * 0.5);
  assert.ok(Math.abs(mid[2] - 6) < 1e-12);
  assert.equal(parameterAtArcLength(cum, 17), 1);
  assert.equal(parameterAtArcLength(cum, 0), 0);
});

test('等弧长重采样不依赖原始采样密度，两条曲线重采样后对应点重合', () => {
  const dense = polyline1D([0, 10, 20, 30, 40, 50]);
  const sparse = polyline1D([0, 25, 50]);
  const rd = resampleByCount(dense.points, 6);
  const rs = resampleByCount(sparse.points, 6);
  for (let k = 0; k < 6; k++) {
    assert.ok(Math.abs(rd[k][0] - rs[k][0]) < 1e-10, '第 ' + k + ' 个等弧长点应重合');
  }
});

test('端点弧长钳制在 [0, 总长]，不抛错', () => {
  const c = polyline1D([0, 5, 10]);
  assert.ok(Math.abs(pointAtArcLength(c.points, c.cum, -3)[0]) < 1e-12);
  assert.ok(Math.abs(pointAtArcLength(c.points, c.cum, 999)[0] - 10) < 1e-12);
});

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { ANISO_THRESHOLD, eigSym2x2, sameAxis, tensorFromAngle } from '../src/tensor.js';
import { TensorField } from '../src/field.js';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

test('fixtures/sample.json 的公开参考值：对角张量主轴沿 x 轴', async () => {
  const sample = JSON.parse(
    await readFile(path.join(root, 'fixtures/sample.json'), 'utf8'),
  );
  const [[a, b1], [b2, c]] = sample.tensor;
  assert.equal(b1, b2);
  const e = eigSym2x2(a, b1, c);
  assert.ok(Math.abs(e.lambda1 - 3) < 1e-12);
  assert.ok(Math.abs(e.lambda2 - 1) < 1e-12);
  assert.ok(sameAxis(e.v1, { x: sample.expectedPrincipalAxis[0], y: sample.expectedPrincipalAxis[1] }));
  // 参考文件明确给出 (1,0) 与 (-1,0) 是同一条轴。
  assert.ok(sameAxis(e.v1, { x: sample.signEquivalent[0], y: sample.signEquivalent[1] }));
});

test('特征分解对同一张量给出确定性朝向，且翻号轴等价', () => {
  const e1 = eigSym2x2(2, 0.7, 1);
  const e2 = eigSym2x2(2, 0.7, 1);
  assert.equal(e1.v1.x, e2.v1.x);
  assert.equal(e1.v1.y, e2.v1.y);
  assert.ok(sameAxis(e1.v1, { x: -e1.v1.x, y: -e1.v1.y }));
  assert.ok(Math.abs(e1.v1.x * e1.v2.x + e1.v1.y * e1.v2.y) < 1e-12);
});

test('tensorFromAngle 与特征分解互逆：主轴角度按模 π 恢复', () => {
  for (const theta of [0.13, 0.9, 2.05, 3.0]) {
    const t = tensorFromAngle(theta, 0.8, 1.4);
    const e = eigSym2x2(t.a, t.b, t.c);
    const recovered = Math.atan2(e.v1.y, e.v1.x);
    let delta = Math.abs(recovered - theta) % Math.PI;
    if (delta > Math.PI / 2) delta = Math.PI - delta;
    assert.ok(delta < 1e-10, `角度 ${theta} 恢复失败，偏差 ${delta}`);
  }
});

test('各向同性张量各向异性为 0 并低于公开退化阈值', () => {
  const e = eigSym2x2(1, 0, 1);
  assert.equal(e.lambda1, e.lambda2);
  assert.equal(e.anisotropy, 0);
  assert.ok(e.anisotropy < ANISO_THRESHOLD);
});

test('先插值张量再求特征方向：相邻主轴近乎反向时仍得到确定方向', () => {
  // 两个相邻格点主轴相差 170°（规范化到上半平面后看起来“突然翻面”）。
  const t0 = tensorFromAngle((5 * Math.PI) / 180, 1, 1.5); // 5°
  const t1 = tensorFromAngle((175 * Math.PI) / 180, 1, 1.5); // 175°，与 5° 是同一条线附近的大角跳变
  // 2x2 格点，两列分别使用两个方向，行间重复以满足最小网格尺寸。
  const field = new TensorField(2, 2, [t0, t1, t0, t1]);
  const mid = field.sample(0.5, 0.5);
  assert.equal(mid.degenerate, false);
  assert.ok(Math.hypot(mid.axis.x, mid.axis.y) > 0.99);

  // 反例：直接对（可能反号的）特征向量做线性插值会得到接近零向量的错误结果。
  const e0 = eigSym2x2(t0.a, t0.b, t0.c).v1;
  const e1 = eigSym2x2(t1.a, t1.b, t1.c).v1;
  const naive = { x: (e0.x + e1.x) / 2, y: (e0.y + e1.y) / 2 };
  assert.ok(Math.hypot(naive.x, naive.y) < 0.2, '直接插值反向向量应趋近零向量');
});

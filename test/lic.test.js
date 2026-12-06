import { test } from 'node:test';
import assert from 'node:assert/strict';
import { mulberry32, NoiseField } from '../src/noise.js';
import { TensorField } from '../src/field.js';
import { tensorFromAngle } from '../src/tensor.js';
import { computeLIC, STOP_CODE } from '../src/lic.js';
import { diffImageData, licToImageData } from '../src/renderer.js';
import { createIsotropicCoreField, createRotatingField } from '../src/synthetic.js';

const W = 48;
const H = 48;
const KERNEL = 12;

function licOf(field, noise, extra = {}) {
  return computeLIC(field, noise, { width: W, height: H, kernelPixels: KERNEL, ...extra });
}

/** 随机翻号 probe：模拟整场特征向量在任意采样点换号。 */
function flippingProbe(field, seed) {
  const rand = mulberry32(seed);
  return (x, y) => {
    const s = field.sample(x, y);
    if (!s) return null;
    if (rand() < 0.5) return { ...s, axis: { x: -s.axis.x, y: -s.axis.y } };
    return s;
  };
}

test('噪声种子锁定：同种子逐元素相同，异种子不同', () => {
  const a = new NoiseField(123, W, H);
  const b = new NoiseField(123, W, H);
  const c = new NoiseField(124, W, H);
  assert.deepEqual(Array.from(a.values), Array.from(b.values));
  let different = 0;
  for (let i = 0; i < a.values.length; i++) if (a.values[i] !== c.values[i]) different++;
  assert.ok(different > a.values.length * 0.5);
});

test('同种子同场重复计算 LIC 得到完全一致的纹理', () => {
  const field = createRotatingField(8, 8);
  const n1 = new NoiseField(77, W, H);
  const n2 = new NoiseField(77, W, H);
  const l1 = licOf(field, n1);
  const l2 = licOf(field, n2);
  for (let i = 0; i < l1.gray.length; i++) assert.equal(l1.gray[i], l2.gray[i]);
});

test('纹理级翻号不变性：probe 全程随机换号，LIC 灰度逐像素相同', () => {
  const field = createRotatingField(8, 8);
  const noise = new NoiseField(77, W, H);
  const normal = licOf(field, noise);
  const flipped = licOf(field, noise, { probe: flippingProbe(field, 2024) });
  for (let i = 0; i < normal.gray.length; i++) {
    assert.ok(Math.abs(normal.gray[i] - flipped.gray[i]) < 1e-12,
      `像素 ${i} 灰度因特征向量换号而改变`);
  }
  assert.deepEqual(Array.from(normal.degenerate), Array.from(flipped.degenerate));
});

test('退化区：核心像素打掩码、输出中性灰且不参与卷积积分', () => {
  const field = createIsotropicCoreField(9, 9, { coreRadius: 0.25 });
  const noise = new NoiseField(5, W, H);
  const lic = licOf(field, noise);

  let masked = 0;
  for (let i = 0; i < lic.gray.length; i++) {
    if (lic.degenerate[i]) {
      masked++;
      assert.equal(lic.gray[i], 0.5, '退化像素不应用任意轴卷积，保持中性灰');
      assert.equal(lic.stopF[i], STOP_CODE['start-degenerate']);
      assert.equal(lic.stopB[i], STOP_CODE['start-degenerate']);
      assert.equal(lic.effLengthF[i], 0);
      assert.equal(lic.effLengthB[i], 0);
    }
  }
  assert.ok(masked > 0, '各向同性核心应产生非空退化区');

  // 退化掩码在输出图像中着警示色而非灰度。
  const image = licToImageData(lic, 1);
  const k = lic.degenerate.findIndex(Boolean) * 4;
  assert.ok(image.data[k] > image.data[k + 1], '退化区应偏琥珀色调');
});

test('边缘归一：边界像素一侧有效长度为 0，常量噪声下灰度仍等于噪声值', () => {
  const field = createRotatingField(6, 6);
  const noise = new NoiseField(9, W, H);
  noise.values.fill(0.7); // 常量噪声：归一正确时任何截断都给出 0.7
  const lic = licOf(field, noise);

  const edgeIdx = 24 * W; // 左边缘中点 (px=0, py=24)
  const centerIdx = 24 * W + 24;

  assert.equal(lic.stopB[edgeIdx], STOP_CODE.boundary);
  assert.equal(lic.effLengthB[edgeIdx], 0, '越界侧不应累积任何有效长度');
  assert.ok(lic.effLength[edgeIdx] < lic.effLength[centerIdx],
    '边缘像素实际有效长度应短于中心像素');

  for (let i = 0; i < lic.gray.length; i++) {
    if (lic.degenerate[i]) continue;
    // 灰度存于 Float32Array，比较时留出单精度余量。
    assert.ok(Math.abs(lic.gray[i] - 0.7) < 1e-6,
      `像素 ${i} 未按实际有效长度归一：${lic.gray[i]}`);
    assert.ok(lic.gray[i] >= 0 && lic.gray[i] <= 1);
  }
});

test('边缘归一保持亮度无偏：边缘行与中心区域平均灰度接近', () => {
  const field = createRotatingField(8, 8);
  const noise = new NoiseField(31, W, H);
  const lic = licOf(field, noise);
  const mean = (indices) => {
    let sum = 0;
    let n = 0;
    for (const i of indices) {
      if (lic.degenerate[i]) continue;
      sum += lic.gray[i];
      n++;
    }
    return sum / n;
  };
  const border = [];
  for (let p = 0; p < W; p++) {
    border.push(p, (H - 1) * W + p, p * W, p * W + W - 1);
  }
  const interior = [];
  for (let y = 16; y < 32; y++) for (let x = 16; x < 32; x++) interior.push(y * W + x);
  assert.ok(Math.abs(mean(border) - mean(interior)) < 0.06,
    '按实际长度归一后边缘不应系统性变暗或变亮');
});

test('拖动一个张量后：同种子噪声下邻近纹理改变、远处纹理不变，差异图可检出', () => {
  const cells = Array.from({ length: 8 * 8 }, () => tensorFromAngle(0, 1, 1.5));
  const before = new TensorField(8, 8, cells);
  const after = before.clone();
  after.set(4, 4, tensorFromAngle(Math.PI / 2, 1, 1.5)); // 中心格点主轴转 90°

  const noise = new NoiseField(555, W, H);
  const licBefore = licOf(before, noise);
  const licAfter = licOf(after, noise);

  const editedPx = 24 * W + 24; // 编辑格点对应的中心像素
  assert.ok(Math.abs(licBefore.gray[editedPx] - licAfter.gray[editedPx]) > 1e-9,
    '被拖动格点处的纹理应发生变化');

  const cornerPx = 2 * W + 2; // 远离编辑点、超出卷积核影响范围
  assert.equal(licBefore.gray[cornerPx], licAfter.gray[cornerPx],
    '卷积核影响范围外的纹理必须逐像素一致');

  const image = diffImageData(licBefore, licAfter);
  let redPixels = 0;
  for (let i = 0; i < licBefore.gray.length; i++) {
    if (image.data[i * 4] > 100) redPixels++;
  }
  assert.ok(redPixels > 0, '差异图应标出更新前后发生变化的像素');
  assert.ok(redPixels < licBefore.gray.length * 0.6, '变化应局限在编辑点附近而非整场');
});

test('积分长度调整：更长的卷积核产生更长的有效长度', () => {
  const field = createRotatingField(8, 8);
  const noise = new NoiseField(3, W, H);
  const short = computeLIC(field, noise, { width: W, height: H, kernelPixels: 6 });
  const long = computeLIC(field, noise, { width: W, height: H, kernelPixels: 24 });
  const center = 24 * W + 24;
  assert.ok(long.effLength[center] > short.effLength[center] * 1.5);
});

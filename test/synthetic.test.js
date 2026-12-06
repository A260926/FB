import { test } from 'node:test';
import assert from 'node:assert/strict';
import {
  createRotatingField,
  createIsotropicCoreField,
  buildPreset,
  FIELD_PRESETS,
} from '../src/synthetic.js';
import { generateSeeds, computeStreamlines, pickSeed } from '../src/streamline.js';
import { makeTransform } from '../src/renderer.js';
import { ANISO_THRESHOLD } from '../src/tensor.js';

const opts = { step: 0.05, maxLength: 3, maxSteps: 4000 };

test('两个预设都可构建，且尺寸与格点数量正确', () => {
  for (const preset of FIELD_PRESETS) {
    const field = buildPreset(preset.id, 10, 12);
    assert.equal(field.nx, 10);
    assert.equal(field.ny, 12);
    assert.equal(field.cells.length, 120);
  }
});

test('旋转场全程强各向异性，不存在退化区', () => {
  const field = createRotatingField(10, 10);
  for (let i = 0; i < field.cells.length; i++) {
    assert.ok(field.sample(i % 10, Math.floor(i / 10)).anisotropy >= ANISO_THRESHOLD);
  }
});

test('各向同性核心场：中心退化、外围恢复强各向异性', () => {
  const field = createIsotropicCoreField(11, 11, { coreRadius: 0.2 });
  assert.ok(field.sample(5, 5).degenerate, '域中心应为退化区');
  const corner = field.sample(0.2, 0.2);
  assert.equal(corner.degenerate, false);
  assert.ok(corner.anisotropy > 0.4, '远离核心应恢复强各向异性');
});

test('布种确定性：同参数两次生成完全相同的布点', () => {
  const a = generateSeeds(10, 10, 3, 4, 42);
  const b = generateSeeds(10, 10, 3, 4, 42);
  assert.deepEqual(a, b);
  assert.equal(a.length, 12);
  for (const s of a) {
    assert.ok(s.x >= 0 && s.x <= 9 && s.y >= 0 && s.y <= 9);
  }
});

test('流线计算：旋转场全部布种成功，核心场至少一条在退化区终止', () => {
  const rotating = createRotatingField(9, 9);
  const seeds = generateSeeds(9, 9, 3, 3, 11);
  const traces = computeStreamlines(rotating, seeds, opts);
  assert.equal(traces.length, seeds.length);
  assert.ok(traces.every((t) => !t.startDegenerate && t.points.length >= 2));

  const core = createIsotropicCoreField(13, 13, { coreRadius: 0.25 });
  const coreTraces = computeStreamlines(core, generateSeeds(13, 13, 4, 4, 11), opts);
  const hitCore = coreTraces.some(
    (t) => t.startDegenerate ||
      t.forward?.stop === 'degenerate' ||
      t.backward?.stop === 'degenerate',
  );
  assert.ok(hitCore, '应有流线在各向同性核心处终止');
});

test('pickSeed 选中像素距离最近的布种，超出容差返回 -1', () => {
  const field = createRotatingField(8, 8);
  const seeds = generateSeeds(8, 8, 2, 2, 1);
  const transform = makeTransform(200, 200, field);
  const target = seeds[0];
  const px = target.x * transform.scaleX;
  const py = target.y * transform.scaleY;
  assert.equal(pickSeed(px, py, seeds, transform, 14), 0);
  assert.equal(pickSeed(-999, -999, seeds, transform, 14), -1);
});

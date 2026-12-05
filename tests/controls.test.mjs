/**
 * 交互状态机测试：无需 DOM，验证拖放/改角/换序后的传播结果。
 *
 * 运行：node --test tests/
 */

import test from 'node:test';
import assert from 'node:assert/strict';

import { propagate, analyzeJones, intensityOf } from '../src/jones.js';
import {
  createAppState,
  addStage,
  removeStage,
  moveStage,
  setStageAngle,
  setStageType,
  setSourcePreset,
  setGlobalPhase,
  loadPreset,
  clearStages,
  computeScene,
  normalizeInputAngle,
} from '../src/controls.js';

const approx = (actual, expected, tolerance = 1e-9, label = '') =>
  assert.ok(
    Math.abs(actual - expected) <= tolerance,
    `${label} expected ${expected}, got ${actual}`,
  );

test('初始状态为空，computeScene 输出等于光源 Jones 向量', () => {
  const state = createAppState();
  const scene = computeScene(state);
  assert.equal(state.stages.length, 0);
  approx(intensityOf(scene.result.output), 1, 1e-12);
});

test('addStage 按顺序追加，activeStageUid 跟随新元件', () => {
  let state = createAppState();
  state = addStage(state, 'linear-polarizer', 0);
  state = addStage(state, 'linear-polarizer', 90);
  assert.equal(state.stages.length, 2);
  assert.equal(state.activeStageUid, state.stages[1].uid);
  const scene = computeScene(state);
  assert.ok(scene.result.intensity < 1e-20, '交叉偏振应消光');
});

test('拖放位置 start 把元件插到光路最前', () => {
  let state = createAppState();
  state = addStage(state, 'linear-polarizer', 0);
  state = addStage(state, 'half-wave-plate', 45, 'start');
  assert.equal(state.stages[0].type, 'half-wave-plate');
  const scene = computeScene(state);
  // HWP45 把水平变为竖直，再被 0° 偏振片挡住；若按末尾插入则强度为 1。
  assert.ok(scene.result.intensity < 1e-20);
});

test('数字位置把元件插到任意两级之间', () => {
  let state = createAppState();
  state = addStage(state, 'linear-polarizer', 0);
  const firstUid = state.stages[0].uid;
  state = addStage(state, 'linear-polarizer', 90);
  state = addStage(state, 'half-wave-plate', 45, 1);
  assert.deepEqual(state.stages.map((stage) => stage.type), [
    'linear-polarizer',
    'half-wave-plate',
    'linear-polarizer',
  ]);
  assert.equal(state.stages[0].uid, firstUid);
  // P0 → HWP45 → P90：第一片保持水平，HWP 翻转成竖直，P90 透过，I = 1
  approx(computeScene(state).result.intensity, 1, 1e-10);
});

test('setStageAngle 归一化到 [0,180) 并改变结果', () => {
  let state = createAppState();
  state = addStage(state, 'linear-polarizer', 0);
  state = setStageAngle(state, state.stages[0].uid, 200);
  assert.equal(state.stages[0].angleDeg, 20);
  state = setStageAngle(state, state.stages[0].uid, -30);
  assert.equal(state.stages[0].angleDeg, 150);
});

test('normalizeInputAngle 处理边界与非法输入', () => {
  assert.equal(normalizeInputAngle(180), 0);
  assert.equal(normalizeInputAngle(360), 0);
  assert.equal(normalizeInputAngle(-180), 0);
  assert.equal(normalizeInputAngle(NaN), 0);
  assert.equal(normalizeInputAngle('45'), 45);
});

test('moveStage 改变乘法次序并改变结果', () => {
  let state = createAppState();
  state = addStage(state, 'half-wave-plate', 45);
  state = addStage(state, 'linear-polarizer', 0);
  const before = computeScene(state).result.intensity;
  assert.ok(before < 1e-20, 'HWP→P0 应消光');

  state = moveStage(state, state.stages[1].uid, -1);
  const after = computeScene(state).result.intensity;
  approx(after, 1, 1e-10, 'P0→HWP 应保持满强度');
});

test('setStageType 切换元件但保留角度', () => {
  let state = createAppState();
  state = addStage(state, 'linear-polarizer', 45);
  state = setStageType(state, state.stages[0].uid, 'quarter-wave-plate');
  assert.equal(state.stages[0].type, 'quarter-wave-plate');
  assert.equal(state.stages[0].angleDeg, 45);
  const scene = computeScene(state);
  assert.ok(analyzeJones(scene.result.output).ellipse.isCircular);
});

test('removeStage 删除指定元件', () => {
  let state = createAppState();
  state = addStage(state, 'linear-polarizer', 0);
  state = addStage(state, 'linear-polarizer', 0);
  state = removeStage(state, state.stages[0].uid);
  assert.equal(state.stages.length, 1);
  assert.equal(state.stages[0].angleDeg, 0);
  approx(computeScene(state).result.intensity, 1, 1e-9);
});

test('单独保留 90° 偏振片会挡住水平光源', () => {
  let state = createAppState();
  state = addStage(state, 'linear-polarizer', 0);
  state = addStage(state, 'linear-polarizer', 90);
  state = removeStage(state, state.stages[0].uid);
  assert.equal(state.stages[0].angleDeg, 90);
  assert.ok(computeScene(state).result.intensity < 1e-20);
});

test('clearStages 后只剩光源', () => {
  let state = createAppState();
  state = addStage(state, 'linear-polarizer', 0);
  state = clearStages(state);
  assert.equal(state.stages.length, 0);
  assert.equal(state.activeStageUid, null);
});

test('setGlobalPhase 不改变 computeScene 的强度与椭圆', () => {
  let state = createAppState();
  state = addStage(state, 'quarter-wave-plate', 45);
  const base = analyzeJones(computeScene(state).result.output);
  state = setGlobalPhase(state, 90);
  const rotated = analyzeJones(computeScene(state).result.output);
  approx(rotated.intensity, base.intensity, 1e-10);
  approx(rotated.ellipse.semiMajor, base.ellipse.semiMajor, 1e-10);
  approx(rotated.ellipse.semiMinor, base.ellipse.semiMinor, 1e-10);
  assert.equal(rotated.ellipse.handedness, base.ellipse.handedness);
});

test('setSourcePreset 改变入射 Jones 向量', () => {
  let state = createAppState();
  state = setSourcePreset(state, 'vertical');
  const scene = computeScene(state);
  approx(scene.result.output[0].re, 0, 1e-12);
  approx(scene.result.output[1].re, 1, 1e-12);
});

test('loadPreset 三组光路都能装载并复现公开预期', () => {
  for (const [id, variant] of [
    ['crossed', 'primary'],
    ['circular', 'primary'],
    ['reorder', 'primary'],
    ['reorder', 'alternate'],
  ]) {
    let state = createAppState();
    state = loadPreset(state, id, variant);
    const scene = computeScene(state);
    if (id === 'crossed') assert.ok(scene.result.intensity < 1e-20);
    if (id === 'circular') approx(scene.result.intensity, 1, 1e-10);
    if (id === 'reorder' && variant === 'primary') assert.ok(scene.result.intensity < 1e-20);
    if (id === 'reorder' && variant === 'alternate') approx(scene.result.intensity, 1, 1e-10);
    assert.equal(state.globalPhaseDeg, 0);
  }
});

test('状态更新不修改旧快照（不可变）', () => {
  const original = loadPreset(createAppState(), 'crossed');
  const next = setStageAngle(original, original.stages[0].uid, 45);
  assert.equal(original.stages[0].angleDeg, 0);
  assert.equal(next.stages[0].angleDeg, 45);
  assert.notEqual(original.stages[0], next.stages[0]);
});

test('computeScene 与直接 propagate 完全一致', () => {
  let state = loadPreset(createAppState(), 'reorder', 'alternate');
  const scene = computeScene(state);
  const direct = propagate(state.stages, scene.jones);
  approx(scene.result.intensity, direct.intensity, 1e-12);
  for (let i = 0; i < 2; i += 1) {
    approx(scene.result.output[i].re, direct.output[i].re, 1e-12);
    approx(scene.result.output[i].im, direct.output[i].im, 1e-12);
  }
});

import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import {
  safeDivide,
  interpolateAt,
  buildTrack,
  alignObservations,
  observationsFromRecord,
  annotateMotion,
} from '../src/core/sampling.mjs';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

test('公开夹具 sample.json：t=5 的缺失压力插值为 0.5', async () => {
  const sample = JSON.parse(await readFile(path.join(root, 'fixtures', 'sample.json'), 'utf8'));
  // 夹具字段名是 pressure；interpolateAt 接收 {t,v} 轨道。
  const pTrack = sample.samples.map((s) => ({ t: s.t, v: s.pressure }));
  const r = interpolateAt(pTrack, sample.queryTime);
  assert.equal(r.kind, 'interpolated');
  assert.ok(Math.abs(r.value - sample.expectedPressure) < 1e-12);
  assert.ok(Math.abs(r.value - 0.5) < 1e-12);
});

test('safeDivide 与重复时间戳不产生零除/NaN', () => {
  assert.equal(safeDivide(1, 0, 0), 0);
  assert.equal(safeDivide(1, 0, 9), 9);
  assert.equal(safeDivide(NaN, 2, -1), -1);
  assert.equal(safeDivide(6, 3), 2);

  // 同一时间戳两个压力点：合并后查询不触发除零。
  const dupTrack = buildTrack(
    [
      { t: 10, p: 0.2 },
      { t: 10, p: 0.8 },
      { t: 20, p: 1 },
    ],
    'p',
  );
  assert.equal(dupTrack.length, 2);
  assert.equal(dupTrack[0].v, 0.5);
  const atDup = interpolateAt(dupTrack, 10);
  assert.ok(Number.isFinite(atDup.value));
  assert.equal(atDup.value, 0.5);
  const mid = interpolateAt(dupTrack, 15);
  assert.ok(Number.isFinite(mid.value));
  assert.ok(mid.value > 0.5 && mid.value < 1);
});

test('interpolateAt 端点钳制与空轨道', () => {
  const track = [
    { t: 0, v: 0.2 },
    { t: 10, v: 0.8 },
  ];
  assert.equal(interpolateAt(track, -5).kind, 'clamp-start');
  assert.equal(interpolateAt(track, -5).value, 0.2);
  assert.equal(interpolateAt(track, 100).kind, 'clamp-end');
  assert.equal(interpolateAt(track, 100).value, 0.8);
  assert.equal(interpolateAt([], 5).kind, 'empty');
  assert.equal(interpolateAt([], 5).value, null);
});

test('压力更新与位置采样时间错位时按时间对齐插值', () => {
  // 位置样本在 t=5，压力只在 t=0 / t=10 更新（不同时间通道）。
  const obs = [
    { t: 0, x: 0, y: 0, p: 0.2 },
    { t: 5, x: 50, y: 0, p: null },
    { t: 10, x: 100, y: 0, p: 0.8 },
  ];
  const aligned = alignObservations(obs);
  assert.equal(aligned.samples.length, 3);
  const at5 = aligned.samples.find((s) => s.t === 5);
  assert.ok(Math.abs(at5.p - 0.5) < 1e-12);
  assert.equal(at5.pInterpolated, true);
  assert.equal(at5.pKind, 'interpolated');
  // 观测到压力的样本标记 exact。
  assert.equal(aligned.samples[0].pKind, 'exact');
  assert.equal(aligned.samples[2].pKind, 'exact');
});

test('重复时间戳的位置样本全部保留且运动统计无 NaN', () => {
  const obs = [
    { t: 30, x: 320, y: 292, p: 0.5 },
    { t: 30, x: 322, y: 291, p: 0.5 },
    { t: 40, x: 380, y: 290, p: 0.4 },
  ];
  const aligned = alignObservations(obs);
  assert.equal(aligned.samples.length, 3); // 不丢弃重复时间戳样本
  annotateMotion(aligned.samples);
  for (const s of aligned.samples) {
    assert.ok(Number.isFinite(s.x) && Number.isFinite(s.y) && Number.isFinite(s.p));
    assert.ok(Number.isFinite(s.speed));
  }
  // 第二个样本 dt=0 → speed=0（安全除法），第三个正常。
  assert.equal(aligned.samples[1].dt, 0);
  assert.equal(aligned.samples[1].speed, 0);
  assert.ok(aligned.samples[2].speed > 0);
});

test('observationsFromRecord 展开主事件与合并采样并保留各自时间戳', () => {
  const rec = {
    t: 40,
    x: 380,
    y: 290,
    pressure: 0.4,
    tiltX: 8,
    tiltY: -4,
    coalesced: [
      { t: 20, x: 260, y: 296, pressure: null, tiltX: null, tiltY: null },
      { t: 30, x: 320, y: 292 },
    ],
  };
  const obs = observationsFromRecord(rec);
  assert.equal(obs.length, 3);
  assert.deepEqual(obs.map((o) => o.t), [40, 20, 30]);
  assert.equal(obs[0].src, 'main');
  assert.equal(obs[1].src, 'coalesced');
  assert.equal(obs[1].p, null); // 缺失压力保留为 null，留给对齐插值
  assert.equal(obs[2].p, null);
});

test('倾角通道同样按时间插值', () => {
  const obs = [
    { t: 0, x: 0, y: 0, p: 0.5, tx: 10, ty: 0 },
    { t: 20, x: 20, y: 0, p: null, tx: null, ty: null },
    { t: 40, x: 40, y: 0, p: 0.5, tx: 8, ty: -4 },
  ];
  const s = alignObservations(obs).samples.find((x) => x.t === 20);
  assert.ok(Math.abs(s.tx - 9) < 1e-12); // (10+8)/2
  assert.ok(Math.abs(s.ty - -2) < 1e-12); // (0 + -4)/2
  assert.equal(s.txKind, 'interpolated');
});

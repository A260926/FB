import { test } from 'node:test';
import assert from 'node:assert/strict';
import { StrokeStore, StrokeBuilder } from '../src/core/strokes.mjs';
import { smoothStroke } from '../src/core/smooth.mjs';
import { alignObservations } from '../src/core/sampling.mjs';

const obs = (t, x, y, p = 0.5, extra = {}) => ({ t, x, y, p, tx: 0, ty: 0, ...extra });

function drawStroke(store, id, points, meta = {}) {
  store.begin({ pointerId: id, rotation: 0, brushSize: 18, ...meta });
  for (const [t, x, y, p] of points) store.add(obs(t, x, y, p));
  return store.finish('complete', 'pointerup');
}

test('抬笔后分段：两次 down/up 产生两个独立笔段', () => {
  const store = new StrokeStore();
  const a = drawStroke(store, 1, [
    [0, 0, 0, 0.2],
    [10, 10, 0, 0.8],
  ]);
  const b = drawStroke(store, 1, [
    [100, 100, 100, 0.5],
    [110, 110, 100, 0.6],
  ]);
  assert.equal(store.strokes.length, 2);
  assert.equal(a.samples.length, 2);
  assert.equal(b.samples.length, 2);
  assert.equal(store.strokes[0].id, a.id);
  assert.notEqual(a.id, b.id);
  // 每段都保留完整原始轨迹/压力/时间。
  assert.deepEqual(a.samples.map((s) => s.t), [0, 10]);
  assert.deepEqual(a.samples.map((s) => s.p), [0.2, 0.8]);
});

test('平滑不跨段：smoothStroke 只使用本笔样本，首尾与原样本一致', () => {
  const store = new StrokeStore();
  const a = drawStroke(store, 1, [
    [0, 0, 0, 0.2],
    [10, 40, 0, 0.8],
    [20, 80, 10, 0.4],
  ]);
  const b = drawStroke(store, 1, [
    [100, 100, 100, 0.5],
    [110, 500, 500, 0.9], // B 独有的远处点
  ]);

  const sa = smoothStroke(a, { steps: 8 });
  const sb = smoothStroke(b, { steps: 8 });
  assert.equal(sa.length, (a.samples.length - 1) * 8 + 1); // 17
  assert.equal(sb.length, (b.samples.length - 1) * 8 + 1); // 9
  // 端点严格等于原样本（不被邻段污染）。
  assert.deepEqual({ x: sa[0].x, y: sa[0].y }, { x: 0, y: 0 });
  assert.deepEqual({ x: sa.at(-1).x, y: sa.at(-1).y }, { x: 80, y: 10 });
  assert.deepEqual({ x: sb[0].x, y: sb[0].y }, { x: 100, y: 100 });
  assert.deepEqual({ x: sb.at(-1).x, y: sb.at(-1).y }, { x: 500, y: 500 });
  // A 的平滑点里不可能出现 B 的特征远点。
  for (const p of sa) {
    assert.ok(!(Math.abs(p.x - 500) < 1 && Math.abs(p.y - 500) < 1));
  }
  // 平滑点携带跟随的压力（笔锋信息保留）。
  assert.ok(sa[0].p > 0.19 && sa[0].p < 0.21);
});

test('快速撤销：一次只移除最后一个完整笔段，连续调用逐笔回退', () => {
  const store = new StrokeStore();
  const s1 = drawStroke(store, 1, [[0, 1, 1, 0.3]]);
  const s2 = drawStroke(store, 1, [[0, 2, 2, 0.3]]);
  const s3 = drawStroke(store, 1, [[0, 3, 3, 0.3]]);

  const removed = store.undoLast();
  assert.equal(removed.id, s3.id);
  assert.equal(store.strokes.length, 2);
  // 被撤销的是整段（全部样本一起离开）。
  assert.equal(removed.samples.length, 1);

  assert.equal(store.undoLast().id, s2.id);
  assert.equal(store.strokes.length, 1);
  assert.equal(store.undoLast().id, s1.id);
  assert.equal(store.strokes.length, 0);
  assert.equal(store.undoLast(), null); // 空栈撤销安全
});

test('撤销不影响正在书写的 active 笔画', () => {
  const store = new StrokeStore();
  const committed = drawStroke(store, 1, [[0, 1, 1, 0.3]]);
  store.begin({ pointerId: 9 });
  store.add(obs(0, 10, 10, 0.5));
  store.add(obs(10, 20, 10, 0.6));
  assert.equal(store.strokes.length, 1);
  assert.ok(store.active);

  // 撤销移除的是上一个定稿笔段，正在写的 active 原样保留。
  const undone = store.undoLast();
  assert.equal(undone.id, committed.id);
  assert.equal(store.strokes.length, 0);
  assert.ok(store.active, '进行中的笔画不能被撤销');
  assert.equal(store.active.raw.length, 2);

  const finished = store.finish('complete', 'pointerup');
  assert.equal(finished.samples.length, 2);
  assert.equal(store.strokes.length, 1);
});

test('指针捕获丢失：关闭未完成笔画并标记 interrupted', () => {
  const store = new StrokeStore();
  store.begin({ pointerId: 7, rotation: 90 });
  store.add(obs(200, 520, 300, 0.6));
  store.add(obs(210, 580, 302, 0.65));
  const interrupted = store.interrupt('capture-lost');
  assert.equal(interrupted.status, 'interrupted');
  assert.equal(interrupted.reason, 'capture-lost');
  assert.equal(interrupted.samples.length, 2);
  assert.equal(store.active, null);
  assert.equal(store.strokes.length, 1);

  // 捕获丢失后的“重连移动”到达时 active 已关闭：丢弃，不补长线。
  store.add(obs(260, 900, 300, 0.9));
  const after = store.strokes[0];
  assert.equal(after.samples.length, 2);
  assert.equal(after.samples.at(-1).x, 580);
  assert.ok(!after.samples.some((s) => s.x === 900));

  // 后续 pointerup 也不会复活或追加。
  assert.equal(store.finish('complete', 'pointerup'), null);
  assert.equal(store.strokes.length, 1);
});

test('pointercancel 同样按中断处理', () => {
  const store = new StrokeStore();
  store.begin({ pointerId: 2 });
  store.add(obs(0, 0, 0, 0.5));
  const s = store.interrupt('pointercancel');
  assert.equal(s.status, 'interrupted');
  assert.equal(s.reason, 'pointercancel');
});

test('空笔画（没有任何有效观测）定稿为 null 且不入栈', () => {
  const builder = new StrokeBuilder({});
  assert.equal(builder.finalize(), null);
  const store = new StrokeStore();
  store.begin({});
  assert.equal(store.finish(), null);
  assert.equal(store.strokes.length, 0);
});

test('remove(id) 与 clear 行为', () => {
  const store = new StrokeStore();
  const s1 = drawStroke(store, 1, [[0, 1, 1]]);
  const s2 = drawStroke(store, 1, [[0, 2, 2]]);
  assert.equal(store.remove(s1.id).id, s1.id);
  assert.deepEqual(store.strokes.map((s) => s.id), [s2.id]);
  assert.equal(store.remove('nope'), null);
  assert.equal(store.clear(), 1);
  assert.equal(store.strokes.length, 0);
});

test('序列化往返保留原始样本与对齐标记', () => {
  const store = new StrokeStore();
  drawStroke(store, 1, [
    [0, 0, 0, 0.2],
    [10, 10, 0, 0.8],
  ]);
  const json = store.toJSON();
  const restored = StrokeStore.fromJSON(json);
  assert.equal(restored.strokes.length, 1);
  assert.deepEqual(restored.strokes[0].samples, store.strokes[0].samples);
  assert.equal(restored.strokes[0].raw.length, 2);
  // 从 raw 重新对齐仍得到相同压力。
  const realigned = alignObservations(restored.strokes[0].raw);
  assert.equal(realigned.samples[1].p, 0.8);
});

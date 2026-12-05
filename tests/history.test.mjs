// tests/history.test.mjs — 撤销/重做、播放游标、讲解保存与逐步重放。
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { createModel, applyAction, crossingWord, CONFIRMED } from '../app/js/model.mjs';
import {
  createStore, dispatch, undo, redo, canUndo, canRedo,
  seek, modelAt, stepCount, serializeLesson, replayLesson, replayFrames, labelFor,
} from '../app/js/history.mjs';

const root = path.join(path.dirname(fileURLToPath(import.meta.url)), '..');

function seed() {
  const store = createStore(createModel());
  dispatch(store, {
    type: 'addRope',
    rope: { name: '甲', color: '#d83931', closed: false, points: [
      { x: 100, y: 100 }, { x: 500, y: 100 }, { x: 500, y: 500 }, { x: 100, y: 500 },
    ] },
  });
  dispatch(store, {
    type: 'addRope',
    rope: { name: '乙', color: '#1f7a4d', closed: false, points: [
      { x: 50, y: 300 }, { x: 600, y: 300 },
    ] },
  });
  return store;
}

test('撤销/重做：动作逐步回退与恢复，新动作清空重做栈', () => {
  const store = seed();
  const total = stepCount(store);
  const endId = store.present.ropes[1].points[1].id;
  dispatch(store, { type: 'movePoint', ropeId: store.present.ropes[1].id, pointId: endId, x: 560, y: 340 });
  assert.equal(stepCount(store), total + 1);
  const beforeDragX = modelAt(store, total).ropes[1].points[1].x;
  assert.equal(beforeDragX, 600);

  const undone = undo(store);
  assert.ok(undone);
  assert.equal(canRedo(store), true);
  assert.equal(store.present.ropes[1].points[1].x, 600);
  redo(store);
  assert.equal(store.present.ropes[1].points[1].x, 560);
  assert.equal(canRedo(store), false);

  // 撤销后做新动作 → 重做栈清空
  undo(store);
  assert.equal(canUndo(store), true);
  dispatch(store, { type: 'renameRope', ropeId: store.present.ropes[0].id, name: '甲绳改' });
  assert.equal(canRedo(store), false);
  assert.equal(store.present.ropes[0].name, '甲绳改');
});

test('播放游标只派生视图模型，不改变可撤销的历史', () => {
  const store = seed();
  const target = store.present.crossings[0];
  const m = target.members[0];
  dispatch(store, {
    type: 'confirmCrossing', crossingId: target.id,
    overMember: { ropeId: m.ropeId, beforePointId: m.beforePointId, afterPointId: m.afterPointId },
  });
  const steps = stepCount(store);
  const view = seek(store, 1); // 只看第 1 步后的状态
  assert.equal(view.ropes.length, 1);
  assert.equal(stepCount(store), steps, 'seek 不写入历史');
  assert.equal(store.present.ropes.length, 2, 'present 不受播放影响');
  seek(store, steps);
  assert.equal(store.present.ropes.length, 2);
});

test('保存的讲解可逐步重放，每一次上穿决定都能恢复', async () => {
  const store = seed();
  const decisions = [];
  for (const c of store.present.crossings) {
    const m = c.members[0];
    dispatch(store, {
      type: 'confirmCrossing', crossingId: c.id,
      overMember: { ropeId: m.ropeId, beforePointId: m.beforePointId, afterPointId: m.afterPointId },
    });
    decisions.push(c.id);
  }
  const first = store.present.crossings[0];
  dispatch(store, { type: 'flipCrossing', crossingId: first.id });

  const json = serializeLesson(store, { title: '测试讲解' });
  const frames = [...replayFrames(json)];
  assert.equal(frames.length, stepCount(store) + 1);
  assert.equal(frames[0].index, 0);

  // 在“确认该交叉”那一帧之前它还是待确认，之后变成已确认且上穿股正确
  for (const crossingId of decisions) {
    const frameIdx = frames.findIndex(
      (f) => f.action && f.action.type === 'confirmCrossing' && f.action.crossingId === crossingId,
    );
    assert.ok(frameIdx > 0);
    const before = frames[frameIdx - 1].model.crossings.find((c) => c.id === crossingId);
    const after = frames[frameIdx].model.crossings.find((c) => c.id === crossingId);
    assert.notEqual(before.status, CONFIRMED);
    assert.equal(after.status, CONFIRMED);
  }

  // 完整重放得到与保存时一致的最终模型与穿越词
  const restored = replayLesson(json);
  const ropeId = restored.present.ropes[0].id;
  assert.deepEqual(
    crossingWord(restored.present, ropeId).map((w) => w.symbol),
    crossingWord(store.present, ropeId).map((w) => w.symbol),
  );
});

test('两个随包示例都是合法讲解，元数据与交叉数一致', async () => {
  for (const file of ['single-loop.json', 'two-rope.json']) {
    const raw = await readFile(path.join(root, 'app/examples', file), 'utf8');
    const lesson = JSON.parse(raw);
    assert.equal(lesson.format, 'knot-lesson/v1');
    const store = replayLesson(lesson);
    assert.equal(store.present.ropes.length, lesson.meta.expected.ropes);
    assert.equal(
      store.present.crossings.filter((c) => !c.dangling).length,
      lesson.meta.expected.crossings,
    );
    // 示例中所有交叉都已被显式裁决，不存在待确认点
    assert.equal(store.present.crossings.some((c) => c.status !== CONFIRMED), false);
  }
});

test('动作标签：翻转与确认使用明确中文描述，普通拖动标注不改变上下关系', () => {
  assert.match(labelFor({ type: 'flipCrossing', crossingId: 'x1' }), /翻转/);
  assert.match(labelFor({ type: 'confirmCrossing', crossingId: 'x1' }), /确认/);
  assert.match(labelFor({ type: 'movePoint' }), /不改变上下关系/);
  assert.doesNotMatch(labelFor({ type: 'movePoint' }), /翻转/);
});

test('空历史时撤销安全返回 null', () => {
  const store = createStore(createModel());
  assert.equal(canUndo(store), false);
  assert.equal(undo(store), null);
  assert.equal(redo(store), null);
});

test('applyAction 纯函数：派发不修改上一帧快照', () => {
  const store = seed();
  const snapshot = modelAt(store, stepCount(store));
  const endId = store.present.ropes[0].points[0].id;
  dispatch(store, { type: 'movePoint', ropeId: store.present.ropes[0].id, pointId: endId, x: 123, y: 123 });
  assert.equal(snapshot.ropes[0].points[0].x, 100, '历史快照不被后续动作改写');
  void applyAction;
});

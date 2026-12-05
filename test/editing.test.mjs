/* 补充测试：教师编辑（文字/排序/新建）与保存重开；播放含分支的插值。 */

import { test } from 'node:test';
import assert from 'node:assert/strict';
import {
  createSession, updatePoseText, movePose, addBlankPose, saveExercise, openExercise,
  buildPlaybackSequence, analyzePlayback, dragControl, pauseBetween, editPoseById,
} from '../src/practice.js';
import { buildSampleExercise } from '../src/samples.js';
import { validatePose, interpolatePose, isInPalateBand } from '../src/model.js';

test('教师可修改学生说明，保存重开后文字保留', () => {
  const s = createSession(buildSampleExercise());
  updatePoseText(s, s.exercise.poses[0].id, 'studentLeft', '教师改写：先看舌尖与上齿龈的距离。');
  const text = saveExercise(s);
  const { state: reopened } = openExercise(text);
  assert.equal(reopened.exercise.poses[0].studentLeft, '教师改写：先看舌尖与上齿龈的距离。');
});

test('调整姿态顺序会改变相邻段，并能保存重开', () => {
  const s = createSession(buildSampleExercise());
  const id = s.exercise.poses[1].id;
  assert.equal(movePose(s, id, -1), true);
  const before = analyzePlayback(s.exercise, false);
  assert.notEqual(before[0].status, 'ok');
  const { state: reopened } = openExercise(saveExercise(s));
  assert.equal(reopened.exercise.poses[0].id, id);
});

test('新建姿态是合法的，并插入到模板之后', () => {
  const s = createSession(buildSampleExercise());
  const template = s.exercise.poses[1];
  const np = addBlankPose(s, template);
  assert.equal(s.exercise.poses[2].id, np.id);
  assert.equal(validatePose(np).ok, true);
  assert.ok(np.studentLeft.length > 0 && np.studentRight.length > 0);
});

test('播放包含分支时，分支插入在原过渡段内且顺序稳定', () => {
  const s = createSession(buildSampleExercise());
  pauseBetween(s, 0, 0.5);
  dragControl(s, 'tongueTip', [0.30, 0.30], 'side', false);
  const seq = buildPlaybackSequence(s.exercise, true);
  assert.equal(seq.length, 4);
  assert.equal(seq[0].pose.id, s.exercise.poses[0].id);
  assert.equal(seq[1].viaBranch, true);
  assert.equal(seq[2].pose.id, s.exercise.poses[1].id);
  const segs = analyzePlayback(s.exercise, true);
  assert.equal(segs.length, 3);
});

test('同一次拖动手势多次 move 只更新刚创建的分支', () => {
  const s = createSession(buildSampleExercise());
  pauseBetween(s, 0, 0.5);
  const first = dragControl(s, 'tongueTip', [0.30, 0.30], 'side', false);
  assert.equal(first.kind, 'branch');
  assert.equal(s.exercise.branches.length, 1);
  const second = editPoseById(s, first.poseId, 'tongueTip', [0.32, 0.32], 'side', false);
  assert.equal(second.kind, 'pose');
  assert.equal(s.exercise.branches.length, 1);
  assert.equal(s.exercise.branches[0].pose.points.tongueTip[0], 0.32);
});

test('插值帧的控制点始终安全且在局部范围内', () => {
  const s = createSession(buildSampleExercise());
  const items = buildPlaybackSequence(s.exercise, false);
  for (let i = 0; i < items.length - 1; i++) {
    for (let k = 0; k <= 20; k++) {
      const f = interpolatePose(items[i].pose, items[i + 1].pose, k / 20);
      for (const [id, p] of Object.entries(f.points)) {
        assert.ok(Number.isFinite(p[0]) && Number.isFinite(p[1]), `${id} 坐标必须是有限数`);
        assert.equal(isInPalateBand(id, p), false, `${id} 不得进入硬腭带`);
      }
    }
  }
});

import { test } from 'node:test';
import assert from 'node:assert/strict';

import { CONTROL_IDS, isInPalateBand, validatePose } from '../src/model.js';
import {
  createSession,
  pauseBetween,
  clearPause,
  pausedSnapshot,
  dragControl,
  forkFromPause,
  saveExercise,
  openExercise,
  buildPlaybackSequence,
  analyzePlayback,
  selectPose,
  pauseAtIds,
} from '../src/practice.js';
import { buildSampleExercise } from '../src/samples.js';

function freshSession() {
  return createSession(buildSampleExercise());
}

function deepPoints(state) {
  return JSON.stringify(state.exercise.poses.map((p) => ({ id: p.id, points: p.points })));
}

function countBranches(state) {
  return state.exercise.branches.length;
}

test('暂停在 40% 处再拖动舌尖 → 生成分支，原姿态一字不变', () => {
  const s = freshSession();
  const before = deepPoints(s);
  const pause = pauseBetween(s, 1, 0.4); // 第2 → 第3 姿态中间
  assert.ok(pause);
  assert.equal(pause.fromIndex, 1);
  assert.equal(pause.t, 0.4);

  const snap = pausedSnapshot(s);
  assert.ok(snap);
  // 拖动前：暂停快照是插值，不是任何原始姿态
  assert.ok(snap.points.tongueTip);

  const res = dragControl(s, 'tongueTip', [0.55, 0.38], 'side', false);
  assert.equal(res.kind, 'branch');
  assert.equal(res.originalUntouched, true);

  // 原始三姿态完全没有变化
  assert.equal(deepPoints(s), before);
  assert.equal(countBranches(s), 1);

  // 分支姿态继承了暂停快照，仅改动被拖动的控制点
  const branch = s.exercise.branches[0];
  for (const id of CONTROL_IDS) {
    if (id === 'tongueTip') {
      assert.deepEqual(branch.pose.points[id], [0.55, 0.38]);
    } else {
      assert.deepEqual(branch.pose.points[id], snap.points[id]);
    }
  }
  assert.equal(branch.fork.fromPoseId, s.exercise.poses[1].id);
  assert.equal(branch.fork.toPoseId, s.exercise.poses[2].id);
  assert.equal(branch.t, 0.4);
});

test('同一暂停点连续拖动会产生并列的多个分支，而不是覆盖', () => {
  const s = freshSession();
  const before = deepPoints(s);
  pauseBetween(s, 0, 0.5);
  dragControl(s, 'tongueTip', [0.44, 0.42], 'side', false);
  dragControl(s, 'upperLip', [0.07, 0.31], 'side', false);
  assert.equal(countBranches(s), 2);
  assert.equal(deepPoints(s), before);
  const ids = new Set(s.exercise.branches.map((b) => b.pose.id));
  assert.equal(ids.size, 2);
});

test('暂停时拖动不会写进被暂停的原始姿态', () => {
  const s = freshSession();
  const targetId = s.exercise.poses[1].id;
  selectPose(s, targetId);
  pauseBetween(s, 1, 0.25);
  const original = JSON.stringify(s.exercise.poses.find((p) => p.id === targetId).points);
  dragControl(s, 'tongueTip', [0.30, 0.40], 'side', false);
  assert.equal(JSON.stringify(s.exercise.poses.find((p) => p.id === targetId).points), original);
});

test('未暂停时拖动只修改选中的姿态', () => {
  const s = freshSession();
  const targetId = s.exercise.poses[1].id;
  selectPose(s, targetId);
  const before = JSON.parse(deepPoints(s));
  const res = dragControl(s, 'jaw', [0.12, 0.74], 'side', false);
  assert.equal(res.kind, 'pose');
  assert.equal(res.poseId, targetId);
  const after = JSON.parse(deepPoints(s));
  assert.deepEqual(after[1].points.jaw, [0.12, 0.74]);
  // 其他姿态未变
  assert.deepEqual(after[0].points, before[0].points);
  assert.deepEqual(after[2].points, before[2].points);
});

test('在镜像视图拖动按显示坐标反投影，保存仍是解剖坐标', () => {
  const s = freshSession();
  // 显示坐标 0.66 在镜像下对应解剖 0.34
  const res = dragControl(s, 'tongueDorsum', [0.66, 0.50], 'frontal', true);
  assert.equal(res.kind, 'pose');
  const p = s.exercise.poses[0].points.tongueDorsum;
  assert.equal(p[0], 0.34);
  assert.equal(p[1], 0.50);
});

test('分支保存并重新打开后仍然存在，且与原始姿态关系正确', () => {
  const s = freshSession();
  const originalBefore = deepPoints(s);
  pauseBetween(s, 0, 0.35);
  dragControl(s, 'tongueTip', [0.47, 0.41], 'side', false);
  pauseBetween(s, 1, 0.6);
  dragControl(s, 'jaw', [0.12, 0.78], 'side', false);
  assert.equal(countBranches(s), 2);

  const text = saveExercise(s);
  const { state: reopened, report } = openExercise(text);

  assert.equal(reopened.exercise.poses.length, 3);
  assert.equal(reopened.exercise.branches.length, 2);
  assert.equal(deepPoints(reopened), originalBefore);
  assert.deepEqual(report.map((r) => r.ok), [true, true, true]);

  const reBranch = reopened.exercise.branches[0];
  assert.equal(reBranch.fork.fromPoseId, reopened.exercise.poses[0].id);
  assert.equal(reBranch.fork.toPoseId, reopened.exercise.poses[1].id);
  assert.equal(reBranch.t, 0.35);
  assert.deepEqual(reBranch.pose.points.tongueTip, [0.47, 0.41]);

  // 重开后可继续选中分支与再分叉
  assert.ok(selectPose(reopened, reBranch.pose.id));
});

test('重开后原始姿态与分支的父子关系仍能重建播放序列', () => {
  const s = freshSession();
  pauseBetween(s, 0, 0.5);
  dragControl(s, 'tongueTip', [0.42, 0.45], 'side', false);
  const { state: reopened } = openExercise(saveExercise(s));

  const seq = buildPlaybackSequence(reopened.exercise, true);
  assert.equal(seq.length, 4); // 基础 3 + 分支 1，分支插在 s1→s2 之间
  const baseIds = reopened.exercise.poses.map((p) => p.id);
  assert.deepEqual(seq.map((x) => x.pose.id).slice(0, 2), [baseIds[0], seq[1].pose.id]);
  assert.equal(seq[1].viaBranch, true);
  assert.equal(seq[1].forkFrom, baseIds[0]);
  assert.equal(seq[1].forkTo, baseIds[1]);
  assert.equal(seq[3].pose.id, baseIds[2]);
});

test('播放分析覆盖分支段，穿过硬腭的段会标出', () => {
  const s = freshSession();
  // 构造一个会撞上活动上界的相邻段：把 s1 舌尖抬到齿背高位，再与 s3 腭后低位连接
  s.exercise.poses[0].points.tongueTip = [0.30, 0.245];
  s.exercise.poses[1].points.tongueTip = [0.62, 0.345];
  const segments = analyzePlayback(s.exercise, false);
  assert.equal(segments.length, 2);
  const seg0 = segments[0];
  assert.notEqual(seg0.status, 'ok');
  assert.ok(seg0.problems.some((p) => p.code === 'range' || p.code === 'palate'));
});

test('分叉时拖进硬腭带会被压回安全位置，分支本身合法', () => {
  const s = freshSession();
  pauseBetween(s, 0, 0.5);
  const res = dragControl(s, 'tongueTip', [0.50, 0.10], 'side', false);
  assert.equal(res.kind, 'branch');
  const branch = s.exercise.branches[0];
  assert.ok(branch.pose.points.tongueTip[1] > 0.10);
  // 分支姿态不能进入硬腭带（用模型的判定，而非写死阈值）
  assert.equal(isInPalateBand('tongueTip', branch.pose.points.tongueTip), false);
  assert.equal(validatePose(branch.pose).ok, true);
});

test('暂停在分支派生的段中再分叉：分支链保持，原姿态与上层分支不变', () => {
  const s = freshSession();
  pauseBetween(s, 0, 0.5);
  const first = dragControl(s, 'tongueTip', [0.45, 0.40], 'side', false);
  assert.equal(first.kind, 'branch');
  const branchPoseId = first.poseId;
  const branchJson = JSON.stringify(s.exercise.branches[0].pose);

  // 在第一分支与其后继姿态之间暂停
  const seq = buildPlaybackSequence(s.exercise, true);
  const idx = seq.findIndex((x) => x.pose.id === branchPoseId);
  assert.ok(idx >= 0);
  const fromItem = seq[idx];
  const toItem = seq[idx + 1];
  assert.equal(toItem.pose.id, s.exercise.poses[1].id);

  pauseAtIds(s, fromItem.pose.id, toItem.pose.id, 0.3);
  const second = dragControl(s, 'jaw', [0.12, 0.76], 'side', false);
  assert.equal(second.kind, 'branch');
  assert.equal(s.exercise.branches.length, 2);
  assert.equal(JSON.stringify(s.exercise.branches[0].pose), branchJson);
  assert.equal(deepPoints(s), JSON.stringify(s.exercise.poses.map((p) => ({ id: p.id, points: p.points }))));
  const b2 = s.exercise.branches[1];
  assert.equal(b2.fork.fromPoseId, branchPoseId);
  assert.equal(b2.fork.toPoseId, s.exercise.poses[1].id);

  // 播放序列含两层分支
  const seq2 = buildPlaybackSequence(s.exercise, true);
  const ids = seq2.map((x) => x.pose.id);
  assert.ok(ids.indexOf(branchPoseId) >= 0);
  assert.ok(ids.indexOf(second.poseId) >= 0);
  assert.ok(ids.indexOf(branchPoseId) < ids.indexOf(second.poseId));
});

test('镜像视图下暂停分叉，分支保存坐标不受显示翻转影响', () => {
  const s = freshSession();
  pauseBetween(s, 0, 0.5);
  // 显示 0.80 → 解剖 0.20
  const res = dragControl(s, 'tongueTip', [0.80, 0.40], 'frontal', true);
  assert.equal(res.kind, 'branch');
  const tip = s.exercise.branches[0].pose.points.tongueTip;
  // 舌尖 x 的下限是 0.18，0.20 在范围内
  assert.equal(tip[0], 0.20);
  assert.equal(tip[1], 0.40);
});

test('清除暂停后拖动回到普通编辑', () => {
  const s = freshSession();
  pauseBetween(s, 0, 0.5);
  assert.ok(clearPause(s));
  selectPose(s, s.exercise.poses[0].id);
  const res = dragControl(s, 'jaw', [0.12, 0.72], 'side', false);
  assert.equal(res.kind, 'pose');
});

test('保存/重开对同一输入幂等', () => {
  const s = freshSession();
  pauseBetween(s, 0, 0.4);
  dragControl(s, 'tongueTip', [0.45, 0.40], 'side', false);
  const t1 = saveExercise(s);
  const { state: s2 } = openExercise(t1);
  const t2 = saveExercise(s2);
  assert.equal(t2, t1);
});

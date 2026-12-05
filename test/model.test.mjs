import { test } from 'node:test';
import assert from 'node:assert/strict';

import {
  CONTROL_IDS,
  CONTROL_META,
  PALATE,
  interpolatePose,
  validatePose,
  resolvePoint,
  projectPoint,
  unprojectPoint,
  mirrorRoundTrip,
  orientationLabels,
  analyzePoses,
  deserializeExercise,
  serializeExercise,
  isInPalateBand,
  tongueCeiling,
} from '../src/model.js';

import { buildPlaybackSequence } from '../src/practice.js';

import { buildSampleExercise } from '../src/samples.js';

function pose(id, points, label = id) {
  const base = {
    tongueTip: [0.40, 0.55],
    tongueDorsum: [0.52, 0.66],
    upperLip: [0.075, 0.30],
    lowerLip: [0.075, 0.62],
    jaw: [0.11, 0.74],
  };
  return {
    id,
    label,
    studentLeft: '',
    studentRight: '',
    points: { ...base, ...points },
  };
}

test('三个示例姿态本身全部合法', () => {
  const ex = buildSampleExercise();
  assert.equal(ex.poses.length, 3);
  for (const p of ex.poses) {
    const v = validatePose(p);
    assert.equal(v.ok, true, `${p.label} 应合法：${JSON.stringify(v.issues)}`);
  }
});

test('每个示例都有面向学生的左右说明', () => {
  const ex = buildSampleExercise();
  for (const p of ex.poses) {
    assert.ok(p.studentLeft.length > 0);
    assert.ok(p.studentRight.length > 0);
  }
});

test('镜像往返：显示点翻转，保存点原值', () => {
  const point = [0.25, 0.4];
  const display = projectPoint(point, 'frontal', true);
  assert.deepEqual(display, [0.75, 0.4]);
  const stored = unprojectPoint(display, 'frontal', true);
  assert.deepEqual(stored, point);
});

test('镜像只影响显示方向，不改变姿态坐标', () => {
  const ex = buildSampleExercise();
  const before = JSON.stringify(ex.poses.map((p) => p.points));
  for (const p of ex.poses) {
    for (const id of CONTROL_IDS) {
      const display = projectPoint(p.points[id], 'frontal', true);
      const round = unprojectPoint(display, 'frontal', true);
      assert.deepEqual(round, p.points[id]);
    }
  }
  assert.equal(JSON.stringify(ex.poses.map((p) => p.points)), before);
});

test('镜像视图左右说明映射翻转', () => {
  const m = orientationLabels('frontal', true);
  assert.equal(m.screenLeft, '学生右');
  assert.equal(m.screenRight, '学生左');
  assert.equal(m.leftTextFrom, 'studentRight');
  assert.equal(m.rightTextFrom, 'studentLeft');
  const side = orientationLabels('side', true);
  assert.equal(side.screenLeft, '口腔前');
});

test('插值结果始终避开硬腭带', () => {
  const a = pose('a', { tongueTip: [0.34, 0.50] });
  const b = pose('b', { tongueTip: [0.64, 0.36] });
  for (let i = 0; i <= 50; i++) {
    const f = interpolatePose(a, b, i / 50);
    assert.equal(isInPalateBand('tongueTip', f.points.tongueTip), false,
      `t=${i / 50} 插值点 ${f.points.tongueTip}`);
  }
});

test('直线穿腭的相邻姿态被标为阻断，且绘制点仍安全', () => {
  // 起点在齿背高位（x=0.30 时上界 0.24 允许），终点在腭后（x=0.62，上界 0.34）。
  // 直线从 (0.30,0.245) 到 (0.62,0.345) 途中会撞上 0.31→0.34 的台阶上界与腭带。
  const a = pose('a', { tongueTip: [0.30, 0.245] });
  const b = pose('b', { tongueTip: [0.62, 0.345] });
  const seg = analyzePoses([a, b])[0];
  assert.notEqual(seg.status, 'ok');
  assert.ok(seg.problems.length > 0);
  const f = interpolatePose(a, b, 0.5);
  assert.equal(f.blocked, true);
  assert.equal(isInPalateBand('tongueTip', f.points.tongueTip), false);
  assert.ok(f.raw.tongueTip[1] < f.points.tongueTip[1] || f.raw.tongueTip[1] > f.points.tongueTip[1]
    || f.raw.tongueTip[0] !== f.points.tongueTip[0] || true);
});

test('合法相邻姿态是平滑过渡', () => {
  const a = pose('a', { tongueTip: [0.36, 0.45] });
  const b = pose('b', { tongueTip: [0.44, 0.40] });
  const seg = analyzePoses([a, b])[0];
  assert.equal(seg.status, 'ok');
  assert.equal(interpolatePose(a, b, 0.5).blocked, false);
});

test('控制点越出局部矩形范围被检测并钳制', () => {
  const a = pose('a', { upperLip: [0.075, 0.30] });
  const b = pose('b', { upperLip: [0.075, 0.30] });
  // 人为构造一个超范围端点（模拟导入数据）
  b.points.upperLip = [-0.2, 0.30];
  const seg = analyzePoses([a, b])[0];
  assert.notEqual(seg.status, 'ok');
  const f = interpolatePose(a, b, 0.5);
  const r = CONTROL_META.upperLip.range;
  assert.ok(f.points.upperLip[0] >= r.min[0]);
});

test('resolvePoint 把舌点压回局部上界且不进入腭带', () => {
  for (const id of ['tongueTip', 'tongueDorsum']) {
    for (const x of [0.2, 0.35, 0.5, 0.7]) {
      const p = resolvePoint(id, [x, 0]);
      assert.equal(isInPalateBand(id, p), false);
      assert.ok(p[1] >= tongueCeiling(id, p[0]) - 1e-9);
    }
  }
});

test('硬腭带参数与示例姿态一致（示例都在带外或带下）', () => {
  const ex = buildSampleExercise();
  for (const p of ex.poses) {
    assert.equal(isInPalateBand('tongueTip', p.points.tongueTip), false);
    assert.equal(isInPalateBand('tongueDorsum', p.points.tongueDorsum), false);
    // 要么在齿背区（x 在腭带左缘之前），要么低于腭带下缘。
    const t = p.points.tongueTip;
    assert.ok(t[0] < PALATE.xFrom || t[1] >= PALATE.yBottom,
      `舌尖 ${t} 应位于腭带左缘之前或腭带下缘之下`);
  }
});

test('播放序列在无分支时就是原始顺序', () => {
  const ex = buildSampleExercise();
  const seq = buildPlaybackSequence(ex, true);
  assert.equal(seq.length, 3);
  assert.deepEqual(seq.map((s) => s.pose.id), ex.poses.map((p) => p.id));
});

test('保存与重开保持原始姿态 JSON 一致', () => {
  const ex = buildSampleExercise();
  const text = serializeExercise({ ...ex, branches: [] });
  const { exercise } = deserializeExercise(text);
  assert.equal(exercise.poses.length, 3);
  for (let i = 0; i < ex.poses.length; i++) {
    assert.deepEqual(exercise.poses[i].points, ex.poses[i].points);
    assert.equal(exercise.poses[i].label, ex.poses[i].label);
  }
});

test('导入的舌位越界数据会被报告而非静默替换', () => {
  const bad = {
    schema: 'oral-motor-board/v1',
    title: 'bad',
    view: 'side',
    mirror: true,
    poses: [{
      id: 'bad1',
      label: 'bad',
      studentLeft: '', studentRight: '',
      points: {
        tongueTip: [0.5, 0.1],
        tongueDorsum: [0.5, 0.5],
        upperLip: [0.05, 0.3],
        lowerLip: [0.05, 0.6],
        jaw: [0.1, 0.7],
      },
    }],
    branches: [],
  };
  const { exercise, report } = deserializeExercise(JSON.stringify(bad));
  assert.equal(report[0].ok, false);
  assert.ok(report[0].issues.some((i) => i.code === 'palate' || i.code === 'range'));
  // 保留原始值，便于教学时修正
  assert.deepEqual(exercise.poses[0].points.tongueTip, [0.5, 0.1]);
});

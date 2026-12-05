import { test } from 'node:test';
import assert from 'node:assert/strict';
import {
  createRun, tick, tickMany, runToEnd, runSimulation, createCheckpoint, restoreRun,
  setWind, createPlaybackDriver, defaultConfig, scenarioConfigs, groundVelocity,
  fixtureDisplacementKm, headingDeg, windVector, SimError,
} from '../src/sim.js';

const close = (a, b, eps = 1e-9) => Math.abs(a - b) <= eps;

function runPlayback(config, speed, totalSimSeconds) {
  const run = createRun(config);
  const driver = createPlaybackDriver(run, speed);
  const frameReal = 1 / 60;
  const totalReal = totalSimSeconds / speed;
  const frames = Math.ceil(totalReal * 60);
  for (let i = 0; i < frames && !run.finished; i += 1) driver.frame(frameReal);
  return run;
}

function pauseAt(run, condition) {
  let guard = 0;
  while (!run.finished && !condition(run)) {
    tick(run);
    guard += 1;
    if (guard > 400000) throw new Error('pause guard');
  }
  return run;
}

test('默认无风演练：定时段按空中时间结束，截获段检测跨越', () => {
  const run = runSimulation(defaultConfig());
  assert.equal(run.segments.length, 4);
  assert.equal(run.segments[0].endReason, 'duration');
  assert.ok(close(run.segments[0].durationSec, 12, 1e-9));
  assert.ok(close(run.segments[1].durationSec, 30, 1e-9));
  assert.ok(close(run.segments[2].durationSec, 20, 1e-9));
  assert.equal(run.segments[3].endReason, 'crossed');
  assert.ok(Math.abs(run.segments[3].crossing.rel) < 1e-10);
});

test('顺风使地速变快时定时段结束时刻不变（按空中时间）', () => {
  const still = runSimulation({ ...defaultConfig(), wind: { fromDeg: 0, kt: 0 } });
  const tail = runSimulation({ ...defaultConfig(), wind: { fromDeg: 270, kt: 40 } }); // 来向 270° 即向西风吹向东
  const gsStill = groundVelocity(90, 100, { fromDeg: 0, kt: 0 });
  const gsTail = groundVelocity(90, 100, { fromDeg: 270, kt: 40 });
  assert.ok(gsTail.speedKt > gsStill.speedKt, '顺风地速应更快');
  for (let i = 0; i < 3; i += 1) {
    assert.ok(close(tail.segments[i].endT, still.segments[i].endT, 1e-6),
      `第 ${i + 1} 段结束时刻应相同`);
    assert.ok(close(tail.segments[i].durationSec, still.segments[i].durationSec, 1e-6));
  }
  // 地面位移确实因顺风变大（对比第三段结束时的东向位移）
  const stillSeg = still.segments[2].endPose;
  const tailSeg = tail.segments[2].endPose;
  assert.ok(tailSeg.x > stillSeg.x + 0.5, '顺风使东向地面位移更大');
});

test('侧风把地面航迹吹偏，但机头方向由计划段决定', () => {
  const noWind = runSimulation({ ...defaultConfig(), wind: { fromDeg: 0, kt: 0 } });
  const cross = runSimulation({ ...defaultConfig(), wind: { fromDeg: 0, kt: 30 } });
  // 来向 0° 为北风，吹向南；直线段机头 90°/180° 不变
  assert.ok(close(headingDeg(cross.segments[0].endPose.heading), 90, 1e-9));
  // 地面航迹被吹向南，y 更小
  assert.ok(cross.y < noWind.y - 0.5);
  // 定时转弯的时间长度不因风改变
  assert.ok(close(cross.segments[1].durationSec, 30, 1e-9));
});

test('播放倍率不改变最终轨迹：0.5×/1×/5×/20× 一致', () => {
  const cfg = { ...defaultConfig(), stepSec: 0.2 };
  const total = 110;
  const base = runPlayback(cfg, 1, total);
  for (const speed of [0.5, 5, 20]) {
    const r = runPlayback(cfg, speed, total);
    assert.ok(close(r.t, base.t, 1e-9), `倍率 ${speed} 结束时钟一致`);
    assert.ok(close(r.x, base.x, 1e-10), `倍率 ${speed} 终点 x 一致`);
    assert.ok(close(r.y, base.y, 1e-10), `倍率 ${speed} 终点 y 一致`);
    assert.deepEqual(r.segments.map((s) => s.endReason), base.segments.map((s) => s.endReason));
  }
});

test('不同播放倍率的逐 tick 路径完全相同', () => {
  const cfg = { ...defaultConfig(), stepSec: 0.1 };
  const a = createRun(cfg);
  const b = createRun(cfg);
  // 两种“真实帧率 + 倍率”组合，模拟总时间相同，最终 tick 数也相同
  const da = createPlaybackDriver(a, 1);
  const db = createPlaybackDriver(b, 6);
  for (let i = 0; i < 600; i += 1) da.frame(1 / 60); // 60 fps × 1×
  for (let i = 0; i < 100; i += 1) db.frame(1 / 60); // 60 fps × 6×
  // 两种驱动产生的 tick 数不必逐帧一致，但都应是 0.1 s 的整数步；
  // 逐点比对相同步数前缀（两者都在 10 秒内，共 100 个 tick）
  const n = Math.min(a.tickCount, b.tickCount);
  const pa = a.path.slice(0, Math.min(a.path.length, b.path.length));
  const pb = b.path.slice(0, pa.length);
  assert.deepEqual(pa.map((p) => [p.x, p.y]), pb.map((p) => [p.x, p.y]));
  assert.ok(n > 0);
});

test('粗步长一步跨过参考线仍能捕获事件并细化落点', () => {
  const cfg = { ...defaultConfig(), stepSec: 60,
    plan: [
      { type: 'straight', name: '直飞', headingDeg: 90, durationSec: 12 },
      { type: 'capture', name: '粗步截获', headingDeg: 180,
        reference: { aheadNm: 0.8, lineHeadingDeg: 90 }, maxDurationSec: 120 },
    ] };
  const r = runSimulation(cfg);
  assert.equal(r.segments[1].endReason, 'crossed');
  assert.ok(Math.abs(r.segments[1].crossing.rel) < 1e-9);
  // 落点与细步长一致
  const fine = runSimulation({ ...cfg, stepSec: 0.05 });
  assert.ok(close(r.segments[1].crossing.t, fine.segments[1].crossing.t, 1e-9));
  assert.ok(close(r.segments[1].crossing.x, fine.segments[1].crossing.x, 1e-9));
  // 事件时刻早于 60 s 步长边界，证明不是“等一整步”
  assert.ok(r.segments[1].crossing.t < 60);
});

test('截获参考线平行不交叉时按最大空中时间超时', () => {
  const cfg = { ...defaultConfig(), plan: [
    { type: 'straight', name: '直飞', headingDeg: 90, durationSec: 5 },
    { type: 'capture', name: '平行截获', headingDeg: 180,
      reference: { aheadNm: 0, lineHeadingDeg: 180 }, maxDurationSec: 10 },
  ] };
  const r = runSimulation(cfg);
  assert.equal(r.segments[1].endReason, 'timeout');
  assert.ok(close(r.segments[1].durationSec, 10, 1e-9));
});

test('暂停改风只影响后续积分，之前的轨迹与分界保留', () => {
  const run = createRun({ ...defaultConfig(), stepSec: 0.1, wind: { fromDeg: 0, kt: 0 } });
  pauseAt(run, (r) => r.t >= 65);
  const beforePath = run.path.map((p) => ({ ...p }));
  const marker = setWind(run, { fromDeg: 270, kt: 25 });
  assert.ok(marker, '改风应产生分界标记');
  assert.ok(close(marker.t, run.t));
  // 改风不重写历史
  for (let i = 0; i < beforePath.length; i += 1) {
    assert.ok(close(run.path[i].x, beforePath[i].x, 1e-15));
    assert.ok(close(run.path[i].y, beforePath[i].y, 1e-15));
  }
  assert.equal(run.path[marker.pathIndex].x, marker.x);
  // 之后继续飞，风矢量生效
  runToEnd(run);
  assert.equal(run.markers.length, 1);
  const continued = run.path.slice(marker.pathIndex + 1);
  assert.ok(continued.length > 0);
  // 与不改风对照：终点应不同
  const base = runSimulation(defaultConfig());
  assert.ok(!close(run.x, base.x, 1e-3), '改风后终点横向偏移应可见');
});

test('段起点重新试飞：旧分支保持不变，新分支从快照再飞', () => {
  const run = createRun({ ...defaultConfig(), stepSec: 0.1 });
  pauseAt(run, (r) => r.segments[1]?.status === 'active' && r.cursor === 1);
  const saved = run.checkpoints.slice();
  const checkpointT = saved[1].t;
  const checkpointX = saved[1].x;
  const checkpointY = saved[1].y;
  // 原分支继续（无风）
  const original = restoreRun(saved[1], saved);
  runToEnd(original);
  // 新分支：从同一起点、改风
  const branch = restoreRun(saved[1], saved);
  setWind(branch, { fromDeg: 270, kt: 30 });
  runToEnd(branch);
  assert.ok(close(branch.t, original.t, 1e-9));
  assert.ok(!close(branch.x, original.x, 1e-3), '新分支地面航迹应不同');
  // 起点一致
  assert.ok(close(original.segments[1].startPose.t, checkpointT));
  assert.ok(close(original.segments[1].startPose.x, checkpointX));
  assert.ok(close(original.segments[1].startPose.y, checkpointY));
  // 旧分支没被改风污染
  assert.equal(original.markers.length, 0);
  assert.equal(branch.markers.length, 1);
});

test('重新试飞分支的快照与原始运行到该点逐位一致', () => {
  const run = createRun({ ...defaultConfig(), stepSec: 0.1 });
  pauseAt(run, (r) => r.cursor === 3);
  const originalPathToFork = run.path.map((p) => [p.x, p.y]);
  const forked = restoreRun(run.checkpoints[3], run.checkpoints.slice(0, 4));
  runToEnd(forked);
  // 分叉点之前的路径完全相同
  assert.deepEqual(forked.path.slice(0, originalPathToFork.length).map((p) => [p.x, p.y]), originalPathToFork);
  // 分叉点之后继续推进不会改变分叉前的点
  for (let i = 0; i < originalPathToFork.length; i += 1) {
    assert.deepEqual([forked.path[i].x, forked.path[i].y], originalPathToFork[i]);
  }
});

test('每段结束原因有可读文本，页面可直接展示', () => {
  const r = runSimulation(defaultConfig());
  for (const seg of r.segments) {
    assert.ok(seg.reasonText && seg.reasonText.length > 2, `段 ${seg.index} 有原因说明`);
  }
  assert.match(r.segments[1].reasonText, /空中时间/);
  assert.match(r.segments[3].reasonText, /跨越/);
});

test('虚拟样例位移 [1, 0.2] km 与矢量合成一致', () => {
  const sample = { airspeed: [100, 0], wind: [0, 20], durationSeconds: 36 };
  const d = fixtureDisplacementKm(sample);
  assert.ok(close(d[0], 1, 1e-12));
  assert.ok(close(d[1], 0.2, 1e-12));
  assert.deepEqual(sample, { ...sample });
});

test('风矢量与航向约定（正北为 0，顺时针）', () => {
  assert.ok(close(windVector({ fromDeg: 0, kt: 36 }).north, -0.01, 1e-12), '来向 0° 即向南吹');
  assert.ok(close(windVector({ fromDeg: 270, kt: 36 }).east, 0.01, 1e-12), '来向 270° 即向东吹');
  assert.ok(close(headingDeg(Math.PI / 2), 90, 1e-12));
  const gv = groundVelocity(90, 100, { fromDeg: 270, kt: 20 });
  assert.ok(close(gv.eastKt, 120, 1e-9), '向东飞遇西风（来向 270°）地速 120');
});

test('不合法的计划被拒绝', () => {
  assert.throws(() => runSimulation({ ...defaultConfig(), plan: [{ type: 'straight', durationSec: 0 }] }),
    SimError);
  assert.throws(() => runSimulation({ ...defaultConfig(), plan: [{ type: 'bogus', durationSec: 5 }] }),
    SimError);
});

test('三个公开样例场景都能跑完并给出确定原因', () => {
  const scenarios = scenarioConfigs();
  for (const [key, sc] of Object.entries(scenarios)) {
    const r = runSimulation(sc.config);
    assert.ok(r.finished, `${key} 应完成`);
    const cap = r.segments.find((s) => s.type === 'capture');
    assert.ok(['crossed', 'timeout'].includes(cap.endReason), `${key} 截获原因明确`);
    if (key !== 'coarse') assert.ok(['crossed', 'timeout'].includes(cap.endReason));
  }
});

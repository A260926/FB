import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { compileReplay, strokesAtCursor, ReplayPlayer } from '../src/core/replay.mjs';
import { smoothStroke } from '../src/core/smooth.mjs';
import { paperToScreen } from '../src/core/transform.mjs';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const loadScript = async () => JSON.parse(await readFile(path.join(root, 'fixtures', 'replay-events.json'), 'utf8'));

const approx = (a, b, eps = 1e-9) => assert.ok(Math.abs(a - b) <= eps, `${a} ≈ ${b}`);

test('回放脚本编译：三段笔段、样本数与状态符合设计', async () => {
  const script = await loadScript();
  const compiled = compileReplay(script);
  assert.equal(compiled.strokes.length, 3);
  assert.deepEqual(
    compiled.strokes.map((s) => s.samples.length),
    script.reference.strokeCounts,
  );
  assert.deepEqual(
    compiled.strokes.map((s) => s.status),
    ['complete', 'complete', 'interrupted'],
  );
  assert.equal(compiled.strokes[2].reason, 'capture-lost');
  assert.equal(compiled.flat.length, script.reference.flatSampleCount); // 13
});

test('缺失压力按时间插值：t=20 → 2/3，t=30 → 8/15，重复时间戳同值', async () => {
  const compiled = compileReplay(await loadScript());
  const s1 = compiled.strokes[0].samples;
  const atT = (t, i = 0) => s1.filter((s) => s.t === t)[i];

  const p20 = atT(20);
  approx(p20.p, 2 / 3, 1e-12);
  assert.equal(p20.pInterpolated, true);

  const t30 = s1.filter((s) => s.t === 30);
  assert.equal(t30.length, 2, '重复时间戳的两个位置样本都保留');
  for (const s of t30) {
    approx(s.p, 8 / 15, 1e-12);
    assert.ok(Number.isFinite(s.x) && Number.isFinite(s.y));
  }

  // 倾角插值：t=20 时 tx=32/3、ty=0。
  approx(p20.tx, 32 / 3, 1e-12);
  approx(p20.ty, 0, 1e-12);

  // 所有样本与平滑点均为有限数。
  for (const stroke of compiled.strokes) {
    for (const s of stroke.samples) {
      for (const k of ['t', 'x', 'y', 'p', 'tx', 'ty']) assert.ok(Number.isFinite(s[k]), `${k} 非有限`);
    }
    const sm = smoothStroke(stroke);
    for (const p of sm) assert.ok(Number.isFinite(p.x) && Number.isFinite(p.y) && Number.isFinite(p.p));
  }
});

test('捕获丢失后的远处移动没有补成长线', async () => {
  const compiled = compileReplay(await loadScript());
  const interrupted = compiled.strokes[2];
  assert.equal(interrupted.samples.length, 2);
  approx(interrupted.samples[0].x, 520);
  approx(interrupted.samples[1].x, 580);
  assert.ok(!interrupted.samples.some((s) => s.x >= 900));
  // 后两段（第二笔）不受第三段中断影响。
  assert.equal(compiled.strokes[1].samples.at(-1).x, 300);
});

test('编译后的仓库撤销同样一次一笔', async () => {
  const compiled = compileReplay(await loadScript());
  const store = compiled.store;
  assert.equal(store.strokes.length, 3);
  assert.equal(store.undoLast().status, 'interrupted');
  assert.equal(store.strokes.length, 2);
  assert.equal(store.undoLast().samples.length, 4); // 第二笔整段
  assert.equal(store.strokes.length, 1);
  assert.equal(store.undoLast().samples.length, 7); // 第一笔整段
  assert.equal(store.strokes.length, 0);
});

test('旋转 90° 重编译：同一批屏幕事件落到换算后的纸面坐标并可闭合回落点', async () => {
  const script = await loadScript();
  const rot0 = compileReplay(script, { rotation: 0 });
  const rot90 = compileReplay(script, { rotation: 90 });

  // 旋转 0：脚本坐标与纸面 1:1，首个落点 (100,300) 原样入库。
  approx(rot0.strokes[0].samples[0].x, 100, 1e-9);
  approx(rot0.strokes[0].samples[0].y, 300, 1e-9);

  // 旋转 90：首落点经 screenToPaper 反算（scale 18/25=0.72，中心 (500,360)）：
  // dx=-5000/9, dy=-250/3；q = M(-90)·(dx,dy) = (dy, -dx) = (-250/3, 5000/9)
  // paper = (500+qx, 360+qy) = (1250/3, 8240/9) ≈ (416.6667, 915.5556)。
  const first90 = rot90.strokes[0].samples[0];
  approx(first90.x, 1250 / 3, 1e-6);
  approx(first90.y, 8240 / 9, 1e-6);
  // 直接做闭合验证：纸面点经同一视图变换必须回到脚本屏幕落点 (100,300)。
  const back = paperToScreen(first90, rot90.view);
  approx(back.x, 100, 1e-7);
  approx(back.y, 300, 1e-7);

  // 两段编译的样本数量与时间轴完全一致（旋转只改几何帧，不改采样结构）。
  assert.deepEqual(
    rot90.flat.map((f) => f.sample.t),
    rot0.flat.map((f) => f.sample.t),
  );
});

test('strokesAtCursor 逐样本截断', async () => {
  const compiled = compileReplay(await loadScript());
  const countsAt = (cursor) => strokesAtCursor(compiled, cursor).map((s) => s.samples.length);
  assert.deepEqual(countsAt(0), [1, 0, 0]);
  assert.deepEqual(countsAt(6), [7, 0, 0]); // 第一笔 7 个样本走完（flat 0..6）
  assert.deepEqual(countsAt(7), [7, 1, 0]); // 进入第二笔（flat 7..10）
  assert.deepEqual(countsAt(10), [7, 4, 0]); // 第二笔走完
  assert.deepEqual(countsAt(11), [7, 4, 1]); // 进入第三笔（flat 11..12）
  assert.deepEqual(countsAt(12), [7, 4, 2]); // 全部
  // 越界游标钳制。
  assert.deepEqual(countsAt(999), [7, 4, 2]);
  assert.deepEqual(countsAt(-5), [0, 0, 0]);
});

test('ReplayPlayer 步进/跳转/变速与回调', async () => {
  const compiled = compileReplay(await loadScript());
  const states = [];
  const player = new ReplayPlayer(compiled, {
    onChange: (s) => states.push(s.cursor),
    schedule: () => 0, // 不启动真实定时器链
    clear: () => {},
  });
  assert.equal(player.cursor, 0);
  player.step(3);
  assert.equal(player.cursor, 3);
  player.step(-1);
  assert.equal(player.cursor, 2);
  player.seek(12);
  assert.equal(player.cursor, 12);
  player.step(100); // 钳到末尾
  assert.equal(player.cursor, 12);
  player.first();
  assert.equal(player.cursor, 0);
  player.setSpeed(2);
  assert.equal(player.speed, 2);
  // play 立即推进一个样本（注入的 scheduler 不再继续）。
  player.play();
  assert.equal(player.playing, true);
  assert.equal(player.cursor, 1);
  player.pause();
  assert.equal(player.playing, false);
  assert.ok(states.includes(1));
  player.destroy();
});

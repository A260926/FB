'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const Rng = require('../js/rng.js');
const Engine = require('../js/engine.js');
const Texture = require('../js/texture.js');

const { Staircase, DEFAULT_CONFIG, round6 } = Engine;

/* ---------------- 种子与可复现 ---------------- */

test('mulberry32 同种子序列完全一致，不同种子不同', () => {
  const a = Rng.mulberry32(12345);
  const b = Rng.mulberry32(12345);
  const c = Rng.mulberry32(999);
  const sa = Array.from({ length: 64 }, () => a());
  const sb = Array.from({ length: 64 }, () => b());
  const sc = Array.from({ length: 64 }, () => c());
  assert.deepEqual(sa, sb);
  assert.notDeepEqual(sa, sc);
  assert.ok(sa.every((x) => x >= 0 && x < 1));
});

test('xmur3 文本哈希与试次种子稳定', () => {
  assert.equal(Rng.hashSeed('PSY-METHOD-2026'), Rng.hashSeed('PSY-METHOD-2026'));
  assert.notEqual(Rng.hashSeed('A'), Rng.hashSeed('B'));
  assert.equal(Rng.trialSeed('seed', 0, 'A'), Rng.trialSeed('seed', 0, 'A'));
  assert.notEqual(Rng.trialSeed('seed', 0, 'A'), Rng.trialSeed('seed', 1, 'A'));
  assert.notEqual(Rng.trialSeed('seed', 0, 'A'), Rng.trialSeed('seed', 0, 'B'));
});

test('mulberry32 状态可保存恢复（会话继续的随机流保证）', () => {
  const r1 = Rng.mulberry32(7);
  r1(); r1();
  const state = r1.getState();
  const rest = Rng.mulberry32(0);
  rest.setState(state);
  const expected = [r1(), r1(), r1()];
  const got = [rest(), rest(), rest()];
  assert.deepEqual(got, expected);
});

/* ---------------- 纹理 ---------------- */

test('合成纹理：同种子像素逐字节一致，不同种子不同', () => {
  const tex = { seed: 4242, width: 64, height: 64, patternAmp: 20, meanBright: 160, meanDark: 96 };
  const p1 = Texture.renderPair({ texture: tex, sideBright: 'L' });
  const p2 = Texture.renderPair({ texture: tex, sideBright: 'L' });
  assert.equal(p1.left.data.length, 64 * 64 * 4);
  assert.deepEqual(Array.from(p1.left.data), Array.from(p2.left.data));

  const p3 = Texture.renderPair({ texture: Object.assign({}, tex, { seed: 999 }), sideBright: 'L' });
  let diff = 0;
  for (let i = 0; i < p1.left.data.length; i += 4) {
    if (p1.left.data[i] !== p3.left.data[i]) diff++;
  }
  assert.ok(diff > 100, '不同种子应产生明显不同的纹理，实际差异像素 ' + diff);
});

test('左右纹理共用图案、仅均值不同，亮侧平均灰度确实更高', () => {
  const trial = {
    sideBright: 'R',
    texture: { seed: 2026, width: 128, height: 128, patternAmp: 18, meanBright: 188, meanDark: 68 }
  };
  const pair = Texture.renderPair(trial);
  const mL = Texture.meanLuminance(pair.left);
  const mR = Texture.meanLuminance(pair.right);
  assert.ok(mR > mL + 60, '右侧应为亮侧：L=' + mL.toFixed(1) + ' R=' + mR.toFixed(1));
  // 图案偏移场相同 → 逐像素差值恒定等于均值差（截断前）
  let consistent = true;
  for (let i = 0; i < pair.left.data.length; i += 4) {
    const d = pair.right.data[i] - pair.left.data[i];
    if (Math.abs(d - (188 - 68)) > 1 && !(pair.left.data[i] === 0 && pair.right.data[i] === 0)) consistent = false;
  }
  assert.ok(consistent, '两块纹理应是同一图案的整体亮度平移');
});

/* ---------------- 公开参考值 fixtures/sample.json ---------------- */

test('与 fixtures/sample.json 公开约定一致：0.1 + step0.02 + [对,对] → 0.08', () => {
  const sample = JSON.parse(fs.readFileSync(path.join(__dirname, '..', 'fixtures', 'sample.json'), 'utf8'));
  assert.equal(sample.rule, '2-down-1-up');
  const s = new Staircase('X', { minDelta: 0, maxDelta: 1, step: sample.step, halveAfterReversals: 4 }, sample.value);
  for (const ans of sample.answers) {
    if (ans === true) s.answer('correct');
    else s.answer('wrong');
  }
  assert.equal(round6(s.level), sample.expectedNext);
});

/* ---------------- 固定规则：2-down-1-up ---------------- */

test('连对两次才降一步；单次连对不动；答错立即升一步并清零连对', () => {
  const s = new Staircase('A', { minDelta: 0, maxDelta: 1, step: 0.1, halveAfterReversals: 4 }, 0.5);
  const r1 = s.answer('correct');
  assert.equal(r1.moved, false);
  assert.equal(s.level, 0.5);
  assert.equal(s.correctStreak, 1);

  const r2 = s.answer('correct');
  assert.ok(r2.change.actualDir === 'down');
  assert.equal(s.level, 0.4);
  assert.equal(s.correctStreak, 0);

  const r3 = s.answer('wrong');
  assert.equal(s.level, 0.5);
  assert.equal(s.correctStreak, 0);

  // 答错后连对计数重新累积
  s.answer('correct');
  assert.equal(s.correctStreak, 1);
  assert.equal(s.level, 0.5);
});

test('非法结局（超时）不得进入阶梯更新', () => {
  const s = new Staircase('A', DEFAULT_CONFIG, 0.5);
  assert.throws(() => s.answer('timeout'), /只接受 correct\/wrong/);
});

/* ---------------- 边界截断与反转计数（题目核心要求） ---------------- */

test('下界截断：数值未变不算反转，且保留上一次真实方向', () => {
  // 初值正好在下界：第一次“连对降步”的目标会越过下界且拉回后数值不变
  const s = new Staircase('A', { minDelta: 0.10, maxDelta: 0.90, step: 0.10, halveAfterReversals: 4 }, 0.10);

  s.answer('correct');                 // 连对 1/2
  const downClamped = s.answer('correct').change; // 目标 0.00 → 截到 0.10，前后均为 0.10
  assert.equal(downClamped.clamped, true);
  assert.equal(downClamped.bound, 'min');
  assert.equal(downClamped.actualDir, null);
  assert.equal(s.level, 0.10);
  assert.equal(s.reversals, 0);
  assert.equal(s.lastMoveDir, null);

  const up1 = s.answer('wrong').change; // 0.10 → 0.20 真实向上（首次移动，无反转）
  assert.equal(up1.actualDir, 'up');
  assert.equal(s.reversals, 0);
  assert.equal(s.lastMoveDir, 'up');

  s.answer('correct');
  const down1 = s.answer('correct').change; // 0.20 → 0.10 向下，与 up 相反 → 反转 1
  assert.equal(down1.reversal, true);
  assert.equal(s.reversals, 1);
  assert.equal(s.lastMoveDir, 'down');

  s.answer('correct');
  const downClamped2 = s.answer('correct').change; // 0.10 再降：目标 0.00 → 截 0.10，未变
  assert.equal(downClamped2.clamped, true);
  assert.equal(downClamped2.actualDir, null);
  assert.equal(downClamped2.reversal, false);
  assert.equal(s.reversals, 1, '截断不应增加反转');
  assert.equal(s.lastMoveDir, 'down', '旧的真实方向保留');

  const up2 = s.answer('wrong').change; // 0.10 → 0.20 up，与保留的 down 相反 → 反转 2
  assert.equal(up2.reversal, true);
  assert.equal(s.reversals, 2);
});

test('从界内被截断拉回但仍有位移时，按真实方向正常计数', () => {
  // 初值 0.12 高于下界 0.10：目标 0.02 被拉到 0.10，0.12→0.10 是真实向下移动
  const s = new Staircase('A', { minDelta: 0.10, maxDelta: 0.90, step: 0.10, halveAfterReversals: 4 }, 0.12);
  const c = s.answer('correct');
  const move = s.answer('correct').change;
  assert.equal(move.clamped, true);
  assert.equal(move.actualDir, 'down');
  assert.equal(s.level, 0.10);
  assert.equal(s.lastMoveDir, 'down');
  assert.equal(s.reversals, 0, '首次真实移动无方向可反转');
});

test('上界截断同样不计反转', () => {
  const s = new Staircase('B', { minDelta: 0, maxDelta: 0.20, step: 0.10, halveAfterReversals: 4 }, 0.20);
  const c = s.answer('wrong').change; // 已在上界：目标 0.30 → 截 0.20，数值未变
  assert.equal(c.clamped, true);
  assert.equal(c.bound, 'max');
  assert.equal(c.actualDir, null);
  assert.equal(s.level, 0.20);
  assert.equal(s.reversals, 0);
});

test('反转按真实方向计数：被截住的反向意图不产生反转', () => {
  // 构造“意图反向但被边界吃掉”的场景：
  // level=min，lastDir=down（之前真实降到下界）；连对试图继续 down 被截；
  // 此时若错误把“意图方向”当方向会误计反转；我们断言反转仍为 0，直到真正 up。
  const s = new Staircase('A', { minDelta: 0.05, maxDelta: 1, step: 0.05, halveAfterReversals: 4 }, 0.10);
  s.answer('correct');
  s.answer('correct');   // 0.10→0.05 down，首方向
  assert.equal(s.reversals, 0);
  s.answer('correct');
  const clamped = s.answer('correct').change; // 0.05-0.05=0.00 → 截 0.05
  assert.equal(clamped.actualDir, null);
  assert.equal(s.reversals, 0);
  const up = s.answer('wrong').change; // 0.05→0.10 真实 up → 与 down 相反 = 反转 1
  assert.equal(up.reversal, true);
  assert.equal(s.reversals, 1);
});

/* ---------------- 四次反转 → 步长减半 ---------------- */

test('第 4 次真实反转时步长减半且只减半一次，之后用新步长', () => {
  const s = new Staircase('B', { minDelta: 0, maxDelta: 1, step: 0.06, halveAfterReversals: 4 }, 0.50);
  const pairDown = () => { s.answer('correct'); return s.answer('correct'); };

  s.answer('wrong');   // 0.50→0.56 up（首方向）
  pairDown();          // →0.50 down 反转 1
  s.answer('wrong');   // →0.56 up 反转 2
  pairDown();          // →0.50 down 反转 3
  const fourth = s.answer('wrong').change; // →0.56 up 反转 4，同时减半
  assert.equal(fourth.reversal, true);
  assert.equal(s.reversals, 4);
  assert.equal(fourth.stepHalved, true);
  assert.equal(fourth.stepBefore, 0.06);
  assert.equal(fourth.stepAfter, 0.03);
  assert.equal(s.step, 0.03);
  assert.ok(fourth.reason.includes('步长减半'));

  pairDown(); // 0.56 - 0.03 = 0.53
  assert.equal(s.level, 0.53);
  // 再积累反转也不会第二次减半
  s.answer('wrong');   // 0.53→0.56 up 反转 5
  assert.equal(s.step, 0.03);
  assert.equal(s.stepHalved, true);
});

test('变化原因文本包含截断与反转说明（供页面直接展示）', () => {
  // 初值在下界：截断且数值未变的原因必须明确写出“不计反转”
  const s = new Staircase('A', { minDelta: 0.1, maxDelta: 0.9, step: 0.1, halveAfterReversals: 4 }, 0.1);
  s.answer('correct');
  const c = s.answer('correct').change;
  assert.match(c.reason, /截断/);
  assert.match(c.reason, /不计反转/);

  // 反转 + 减半的原因文本
  const s2 = new Staircase('B', { minDelta: 0, maxDelta: 1, step: 0.06, halveAfterReversals: 4 }, 0.5);
  const pairDown = () => { s2.answer('correct'); return s2.answer('correct'); };
  s2.answer('wrong'); pairDown(); s2.answer('wrong'); pairDown();
  s2.answer('wrong'); pairDown(); s2.answer('wrong'); // 第 4 次反转同时减半
  const halveChange = s2.history.find((c) => c.stepHalved);
  assert.ok(halveChange, '应有一条 stepHalved 记录');
  assert.match(halveChange.reason, /第 4 次反转/);
  assert.match(halveChange.reason, /步长减半/);
});

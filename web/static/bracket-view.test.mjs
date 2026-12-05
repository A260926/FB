// bracket-view 的 Node 测试：验证浏览器/Node 共用的纯展示辅助。
// 运行：node --test web/static/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import path from 'node:path';

const require = createRequire(import.meta.url);
const V = require(path.resolve(path.dirname(fileURLToPath(import.meta.url)), 'bracket-view.js'));

// 与 Go 端 JSON 结构一致的最小签表快照（13 人 16 位的局部）。
const bracket = {
  players: [
    { seed: 1, name: '赵锋' }, { seed: 2, name: '钱锐' }, { seed: 3, name: '孙铭' },
    { seed: 8, name: '王瀚' }, { seed: 9, name: '冯磊' }
  ],
  size: 16,
  totalRounds: 4,
  rounds: [
    [
      { id: 'r1m0', round: 1, index: 0, fedFrom: [], slotA: 1, slotB: 0, status: 'bye', winner: 1, auto: true },
      { id: 'r1m1', round: 1, index: 1, fedFrom: [], slotA: 8, slotB: 9, status: 'finished', scoreA: 13, scoreB: 15, winner: 9 },
      { id: 'r1m2', round: 1, index: 2, fedFrom: [], slotA: 0, slotB: 0, status: 'pending', winner: 0 }
    ],
    [
      { id: 'r2m0', round: 2, index: 0, fedFrom: [0, 1], slotA: 1, slotB: 9, status: 'finished', scoreA: 15, scoreB: 10, winner: 1 },
      { id: 'r2m1', round: 2, index: 1, fedFrom: [2, 3], slotA: 0, slotB: 0, status: 'pending', winner: 0 }
    ],
    [
      { id: 'r3m0', round: 3, index: 0, fedFrom: [0, 1], slotA: 1, slotB: 0, status: 'pending', winner: 0 }
    ],
    [
      { id: 'r4m0', round: 4, index: 0, fedFrom: [0, 1], slotA: 0, slotB: 0, status: 'pending', winner: 0 }
    ]
  ],
  inconsistency: []
};

test('状态中文标签：弃权与未录入是不同状态', () => {
  assert.equal(V.statusLabel('pending'), '未录入');
  assert.equal(V.statusLabel('walkover'), '弃权');
  assert.equal(V.statusLabel('bye'), '轮空');
  assert.equal(V.statusLabel('finished'), '已确认');
});

test('轮次命名', () => {
  assert.equal(V.roundName(1, 4), '首轮');
  assert.equal(V.roundName(3, 4), '半决赛');
  assert.equal(V.roundName(4, 4), '决赛');
  assert.equal(V.roundName(2, 4), '四分之一决赛');
});

test('选手与空位展示', () => {
  assert.equal(V.playerName(bracket, 1), '1号 赵锋');
  assert.equal(V.playerName(bracket, 0), '空位');
  assert.equal(V.playerName(bracket, 77), '77号');
});

test('首轮来源：种子位与签表空位', () => {
  const seed = V.sourceOf(bracket, 1, 0, 0);
  assert.equal(seed.kind, 'seed');
  assert.match(seed.detail, /首轮种子位/);
  const empty = V.sourceOf(bracket, 1, 0, 1);
  assert.equal(empty.kind, 'empty');
});

test('轮空来源与获胜来源可追溯', () => {
  const bye = V.sourceOf(bracket, 2, 0, 0);
  assert.equal(bye.kind, 'bye');
  assert.equal(bye.label, '1号 赵锋');
  assert.match(bye.detail, /轮空自动晋级/);

  const win = V.sourceOf(bracket, 2, 0, 1);
  assert.equal(win.kind, 'win');
  assert.equal(win.label, '9号 冯磊');
  assert.match(win.detail, /13:15/);
});

test('双空位来源不产生选手', () => {
  const s = V.sourceOf(bracket, 2, 1, 0);
  assert.equal(s.kind, 'empty');
  assert.match(s.detail, /双空位/);
  assert.equal(V.summarizeMatch(bracket, bracket.rounds[1][1]), '双空位：不产生选手');
});

test('对阵摘要覆盖四种状态', () => {
  assert.match(V.summarizeMatch(bracket, bracket.rounds[0][0]), /轮空自动晋级/);
  assert.match(V.summarizeMatch(bracket, bracket.rounds[0][1]), /13:15/);
  const walk = { id: 'x', slotA: 1, slotB: 2, status: 'walkover', winner: 1, walkLoser: 2 };
  assert.match(V.summarizeMatch({ players: bracket.players, rounds: [] }, walk), /弃权/);
});

test('修订前后差异对比', () => {
  const after = JSON.parse(JSON.stringify(bracket));
  after.rounds[0][1].winner = 8;
  after.rounds[0][1].scoreA = 15;
  after.rounds[0][1].scoreB = 13;
  after.rounds[1][0].slotB = 8;
  after.rounds[1][0].status = 'pending';
  after.rounds[1][0].winner = 0;
  after.rounds[1][0].scoreA = 0;
  after.rounds[1][0].scoreB = 0;
  const changes = V.diffPreview(bracket, after);
  const ids = changes.map((c) => c.id).sort();
  assert.deepEqual(ids, ['r1m1', 'r2m0']);
  assert.match(changes[0].before + changes[1].before, /13:15|15:10/);
});

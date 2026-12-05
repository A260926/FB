// 前端纯逻辑测试：与 Go engine 同构的部分（占用人计算、视图归一化、号位分类）。
// 渲染函数依赖 DOM，不在此处测试；运行：node tools/test-board.mjs
import assert from "node:assert/strict";
import {
  occupant,
  subAt,
  activeLibero,
  normalizeView,
  isFront,
  positionLabel,
  FRONT,
  BACK,
} from "../web/board.js";

const players = [
  { id: "p1", name: "周一" },
  { id: "p2", name: "吴二" },
  { id: "p3", name: "郑三" },
  { id: "p4", name: "王四" },
  { id: "p5", name: "冯五" },
  { id: "p6", name: "陈六" },
  { id: "b1", name: "替补七" },
  { id: "l", name: "自由人", libero: true },
];

const match = {
  players,
  liberoId: "l",
  currentSet: 1,
  server: "home",
  scoreHome: 2,
  scoreAway: 1,
  rotation: ["p6", "p1", "p2", "p3", "p4", "p5"],
  rotCount: 1,
  subs: [
    { kind: "normal", pairKey: "A", position: 4, benchId: "b1", courtId: "p4", turn: 1 },
    { kind: "libero", position: 1, benchId: "l", courtId: "p1", turn: 2 },
  ],
  placement: { s0: "p6", s1: "l", s2: "p2", s3: "p3", s4: "b1", s5: "p5" },
  warnings: ["⚠ 测试警告"],
  note: "测试",
  turns: [{ no: 3 }],
};

// 号位分类与服务端 engine.IsFront 一致：索引 2/3/4 为前排。
assert.deepEqual(FRONT, [2, 3, 4]);
assert.deepEqual(BACK, [5, 0, 1]);
assert.equal(isFront(2), true);
assert.equal(isFront(4), true);
assert.equal(isFront(0), false);
assert.equal(isFront(5), false);
assert.equal(positionLabel(0), "1号位");
assert.equal(positionLabel(5), "6号位");

// occupant：有替换的位置取上场者，其余取轮换位上的原队员。
assert.equal(occupant(match, 4), "b1", "普通换人位置应显示替补");
assert.equal(occupant(match, 1), "l", "自由人位置应显示自由人");
assert.equal(occupant(match, 0), "p6", "无替换位置应显示轮转队员");
assert.equal(subAt(match, 4).pairKey, "A");
assert.equal(activeLibero(match).courtId, "p1", "自由人替换必须保留被替队员身份");

// 实时视图归一化。
const live = normalizeView(match);
assert.equal(live.set, 1);
assert.equal(live.turnNo, 3);
assert.equal(live.rotation[0], "p6");
assert.equal(live.placement.s1, "l");
assert.deepEqual(live.warnings, ["⚠ 测试警告"]);

// 回放快照归一化：Turn 与 Match 走不同分支，但渲染结构一致。
const turn = {
  no: 1,
  set: 1,
  server: "away",
  scoreHome: 1,
  scoreAway: 0,
  rotation: ["p1", "p2", "p3", "p4", "p5", "p6"],
  rotCount: 0,
  subs: [],
  placement: { s0: "p1", s1: "p2", s2: "p3", s3: "p4", s4: "p5", s5: "p6" },
  warnings: [],
  note: "开局",
};
const replay = normalizeView(turn, match);
assert.equal(replay.turnNo, 1);
assert.equal(replay.server, "away");
assert.equal(replay.players.length, players.length);
assert.equal(occupant(replay, 0), "p1");
assert.equal(replay.placement.s5, "p6");

// 接发站位与轮换位分离：placement 改变不影响 occupant 依据的 rotation/subs。
const moved = { ...match, placement: { ...match.placement, s0: "p2", s2: "p6" } };
assert.equal(occupant(normalizeView(moved), 0), "p6", "拖动实际站位不得改变轮转占用人");
assert.equal(moved.placement.s0, "p2");

console.log("WEB_LOGIC_OK " + FRONT.length + " front positions, occupants and replay view verified");

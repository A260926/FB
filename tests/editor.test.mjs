// Node 内置测试器（node:test），无第三方依赖。
// 检查设计到成布的计算，以及界面使用的纯状态模型 web/model.js。
// 求解器的最优性在 Go 侧 editor_target_test.go 中用独立穷举参照验证。
import test from "node:test";
import assert from "node:assert/strict";
import {
  LIMITS,
  cloneProject,
  computeCloth,
  cellExplanation,
  setThreading,
  cycleThreading,
  toggleTieup,
  setTieupBit,
  setTreadling,
  cycleTreadling,
  cycleTarget,
  setTargetCell,
  tieupLockValue,
  treadlingLockValue,
  toggleTieupLock,
  toggleTreadlingLock,
  clothMatchesTarget,
  validateProject,
} from "../web/model.js";

// 与 fixtures/project.json 同构的起点（4 经线 x 4 纬次，2 综框 2 踏板）。
function fixture() {
  return {
    id: "loom-demo",
    format: 1,
    shafts: 2,
    treadles: 2,
    threading: [0, 1, 0, 1],
    tieup: [
      [1, 0],
      [0, 1],
    ],
    treadling: [0, 1, 0, 1],
    target: [
      [1, 1, 1, 1],
      [0, 1, 0, 1],
      [1, 1, 1, 1],
      [0, 1, 0, 1],
    ],
    locks: { tieup: [], treadling: [] },
  };
}

test("computeCloth 逐格满足 cloth[pick][warp]=tieup[treadling[pick]][threading[warp]]", () => {
  const p = fixture();
  const cloth = computeCloth(p);
  assert.deepEqual(cloth, [
    [1, 0, 1, 0],
    [0, 1, 0, 1],
    [1, 0, 1, 0],
    [0, 1, 0, 1],
  ]);
  for (let i = 0; i < p.treadling.length; i++) {
    for (let w = 0; w < p.threading.length; w++) {
      assert.equal(
        cloth[i][w],
        p.tieup[p.treadling[i]][p.threading[w]],
        `cloth[${i}][${w}]`,
      );
    }
  }
});

test("四个区域共享同一设计：改穿综只影响对应经线列", () => {
  const p = fixture();
  const q = setThreading(p, 0, 1);
  assert.deepEqual(q.threading, [1, 1, 0, 1]);
  const cloth = computeCloth(q);
  // 经线 0 改用综框 1：纬次 0（踏板 0）tieup[0][1]=0，因此该列由 1 变 0。
  assert.deepEqual(cloth[0], [0, 0, 1, 0]);
  // 原状态不被修改（不可变更新）。
  assert.deepEqual(p.threading, [0, 1, 0, 1]);
  assert.deepEqual(computeCloth(p)[0], [1, 0, 1, 0]);
});

test("cycleThreading 在综框号内循环", () => {
  const p = fixture();
  assert.equal(cycleThreading(p, 0).threading[0], 1);
  assert.equal(cycleThreading(cycleThreading(p, 0), 0).threading[0], 0);
});

test("改踏盘位会同步改变所有引用该踏板的纬次", () => {
  const p = fixture();
  const q = toggleTieup(p, 0, 1); // tieup[0][1] 0 -> 1，即 README 样例的唯一改动
  assert.deepEqual(q.tieup, [
    [1, 1],
    [0, 1],
  ]);
  const cloth = computeCloth(q);
  // 纬次 0、2 都踩踏板 0，综框 1 的经线 1、3 同时由 0 变 1。
  assert.deepEqual(cloth[0], [1, 1, 1, 1]);
  assert.deepEqual(cloth[2], [1, 1, 1, 1]);
  assert.deepEqual(cloth[1], [0, 1, 0, 1]);
});

test("setTieupBit 只接受 0/1", () => {
  const p = fixture();
  assert.equal(setTieupBit(p, 0, 0, 0).tieup[0][0], 0);
  assert.throws(() => setTieupBit(p, 0, 0, 2));
});

test("改逐纬踏板只重算该纬行", () => {
  const p = fixture();
  const q = setTreadling(p, 0, 1);
  assert.deepEqual(q.treadling, [1, 1, 0, 1]);
  const cloth = computeCloth(q);
  assert.deepEqual(cloth[0], [0, 1, 0, 1]);
  assert.deepEqual(cloth[1], [0, 1, 0, 1]);
  assert.equal(cycleTreadling(p, 1).treadling[1], 0);
});

test("目标层取值在 null -> 1 -> 0 -> null 间循环，与成布分开存储", () => {
  const p = withNullTarget(fixture());
  let q = cycleTarget(p, 0, 0);
  assert.equal(q.target[0][0], 1);
  q = cycleTarget(q, 0, 0);
  assert.equal(q.target[0][0], 0);
  q = cycleTarget(q, 0, 0);
  assert.equal(q.target[0][0], null);
  // 目标层编辑不改变实际成布。
  assert.deepEqual(computeCloth(q), computeCloth(p));
  assert.throws(() => setTargetCell(p, 0, 0, 3));
});

test("选中成布格能追溯经线、综框与本纬踏板的共同决定", () => {
  const p = fixture();
  const ex = cellExplanation(p, 0, 1);
  assert.deepEqual(
    { pick: ex.pick, warp: ex.warp, shaft: ex.shaft, treadle: ex.treadle, bit: ex.bit },
    { pick: 0, warp: 1, shaft: 1, treadle: 0, bit: 0 },
  );
  assert.equal(ex.warpUp, false);
  assert.match(ex.text, /综框 1/);
  assert.match(ex.text, /踏板 0/);
});

test("踏盘位与纬次踏板的锁定可切换且记录当前值", () => {
  const p = fixture();
  assert.equal(tieupLockValue(p, 0, 1), null);
  const q = toggleTieupLock(p, 0, 1); // 锁定 tieup[0][1]=0
  assert.equal(tieupLockValue(q, 0, 1), 0);
  const r = toggleTieupLock(q, 0, 1); // 再次切换即解锁
  assert.equal(tieupLockValue(r, 0, 1), null);

  const s = toggleTreadlingLock(p, 2); // 锁定纬次 2 当前踏板 0
  assert.equal(treadlingLockValue(s, 2), 0);
  assert.equal(treadlingLockValue(toggleTreadlingLock(s, 2), 2), null);
});

test("clothMatchesTarget 只检查非 null 目标格", () => {
  const p = fixture();
  const cloth = computeCloth(p);
  const target = p.target.map((row) => row.map(() => null));
  assert.equal(clothMatchesTarget(cloth, target), true);
  target[0][0] = 1;
  assert.equal(clothMatchesTarget(cloth, target), true); // 实际 cloth[0][0]=1
  target[0][1] = 1;
  assert.equal(clothMatchesTarget(cloth, target), false); // 实际 cloth[0][1]=0
});

test("JSON 往返保留设计、null 目标与锁定", () => {
  const p = withNullTarget(fixture());
  const locked = toggleTieupLock(toggleTreadlingLock(p, 1), 0, 0);
  const restored = JSON.parse(JSON.stringify(locked));
  assert.deepEqual(restored, locked);
  assert.equal(restored.target[0][2], null);
  assert.deepEqual(restored.locks.tieup, [{ treadle: 0, shaft: 0, value: 1 }]);
  assert.deepEqual(restored.locks.treadling, [{ pick: 1, treadle: 1 }]);
  assert.equal(validateProject(restored), null);
});

test("validateProject 拒绝超尺寸、越界索引与非法取值", () => {
  const good = fixture();
  assert.equal(validateProject(good), null);

  const tooManyShafts = { ...good, shafts: LIMITS.shafts + 1 };
  assert.match(validateProject(tooManyShafts), /shafts/);

  const badThreading = cloneProject(good);
  badThreading.threading[0] = 9;
  assert.match(validateProject(badThreading), /threading\[0\]/);

  const badTreadling = cloneProject(good);
  badTreadling.treadling[0] = -1;
  assert.match(validateProject(badTreadling), /treadling\[0\]/);

  const badTieup = cloneProject(good);
  badTieup.tieup[0][0] = 7;
  assert.match(validateProject(badTieup), /tieup\[0\]\[0\]/);

  const badTarget = cloneProject(good);
  badTarget.target[0][0] = null;
  assert.equal(validateProject(badTarget), null); // null 合法
  badTarget.target[0][0] = 5;
  assert.match(validateProject(badTarget), /target\[0\]\[0\]/);

  const wrongShape = cloneProject(good);
  wrongShape.target = wrongShape.target.slice(0, 1);
  assert.match(validateProject(wrongShape), /target row count/);
});

test("尺寸上限与 README 契约一致：4 综框 4 踏板 12 纬次 24 经线", () => {
  assert.deepEqual(LIMITS, { shafts: 4, treadles: 4, picks: 12, warps: 24 });
  const max = {
    id: "max", format: 1, shafts: 4, treadles: 4,
    threading: Array.from({ length: 24 }, (_, w) => w % 4),
    tieup: Array.from({ length: 4 }, () => [1, 0, 1, 0]),
    treadling: Array.from({ length: 12 }, (_, i) => i % 4),
    target: Array.from({ length: 12 }, () => Array.from({ length: 24 }, () => null)),
    locks: { tieup: [], treadling: [] },
  };
  assert.equal(validateProject(max), null);
  assert.equal(computeCloth(max).length, 12);
  assert.equal(computeCloth(max)[0].length, 24);

  const over = cloneProject(max);
  over.threading.push(0);
  over.target = over.target.map((row) => [...row, null]);
  assert.match(validateProject(over), /warp count/);
});

test("非方形尺寸：5 经线 x 3 纬次仍逐格计算", () => {
  const rect = {
    id: "rect", format: 1, shafts: 2, treadles: 3,
    threading: [0, 1, 0, 1, 0],
    tieup: [[1, 0], [0, 1], [1, 1]],
    treadling: [0, 2, 1],
    target: [
      [1, null, 1, null, null],
      [null, 1, null, 1, 1],
      [0, 1, null, null, 0],
    ],
    locks: {
      tieup: [{ treadle: 2, shaft: 0, value: 1 }],
      treadling: [{ pick: 1, treadle: 2 }],
    },
  };
  assert.equal(validateProject(rect), null);
  assert.deepEqual(computeCloth(rect), [
    [1, 0, 1, 0, 1],
    [1, 1, 1, 1, 1],
    [0, 1, 0, 1, 0],
  ]);
  assert.equal(
    clothMatchesTarget(computeCloth(rect), rect.target),
    true,
  );
});

function withNullTarget(p) {
  const q = cloneProject(p);
  q.target = q.target.map((row) => row.map(() => null));
  return q;
}

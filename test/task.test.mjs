// test/task.test.mjs — 运输箱二维铺装原型测试。
// 覆盖：旋转尺寸、边界接触（半开）、gap 最大值/单轴满足、禁放区、
// 质心反例与边界等号、固定冲突与固定不可移动、多最优的字典序稳定选择、
// 不相容组配对、8×6 规模穷举性能/确定性，以及 HTTP 保存重载（直接驱动
// server.mjs 的真实 HTTP 请求处理函数与 JSON 文件持久化；本沙箱禁止
// listen 端口，故不绑定 socket，但路由/JSON 解析/状态仓库全部走真实代码）。

import test from 'node:test';
import assert from 'node:assert/strict';
import { EventEmitter } from 'node:events';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { readFileSync } from 'node:fs';

import { planPacking, candidateRect, buildReport } from '../src/core.mjs';
import { createStore, createHandler } from '../server.mjs';

const fixture = JSON.parse(
  readFileSync(new URL('../fixtures/packing.json', import.meta.url), 'utf8'),
);

const fullBalance = (w, h) => ({ x: 0, y: 0, width: w, height: h });
const box = (id, width, height, extra = {}) => ({
  id, width, height, maxWeight: extra.maxWeight ?? 1000,
  balance: extra.balance ?? fullBalance(width, height),
  blocked: extra.blocked ?? [],
});
const item = (id, width, height, extra = {}) => ({
  id, width, height,
  weight: extra.weight ?? 1,
  gap: extra.gap ?? 0,
  ...(extra.group !== undefined ? { group: extra.group } : {}),
  candidates: extra.candidates,
});
const pack = (boxes, items, extra = {}) => ({
  boxes, items, fixed: extra.fixed ?? {},
  incompatibleGroups: extra.incompatibleGroups ?? [],
});
const byId = (placements, id) => placements.find((p) => p.itemId === id);

/* ---------------- 1. 公开 fixture 的最小行为见证 + 精确最优 ---------------- */

test('fixture/packing.json：3 物件全部放入 b1，候选下标与质心/重量正确', () => {
  const input = JSON.parse(JSON.stringify(fixture));
  const r = planPacking(input);
  assert.deepEqual(r.errors, []);
  assert.equal(r.placements.length, 3);
  assert.equal(r.boxesUsed, 1);
  assert.equal(new Set(r.placements.map((p) => p.itemId)).size, 3);
  assert.deepEqual(
    r.placements.map((p) => [p.itemId, p.boxId, p.candidateIndex]).sort(),
    [['a', 'b1', 0], ['b', 'b1', 0], ['c', 'b1', 0]],
  );
  for (const p of r.placements) {
    const it = input.items.find((i) => i.id === p.itemId);
    assert.equal(it.candidates[p.candidateIndex].boxId, p.boxId);
  }
  const report = buildReport(input, r.placements);
  const b1 = report.find((x) => x.boxId === 'b1');
  assert.equal(b1.weight, 10);
  assert.equal(b1.maxWeight, 10);
  assert.ok(Math.abs(b1.comX - 5) < 1e-9, `comX=${b1.comX}`);
  assert.ok(Math.abs(b1.comY - 3.2) < 1e-9, `comY=${b1.comY}`);
  assert.equal(b1.comOk, true);
  // 求解过程是确定性穷举：同一输入重跑结果一致。
  const r2 = planPacking(input);
  assert.deepEqual(r2.placements, r.placements);
  assert.deepEqual(r2.boxesUsed, r.boxesUsed);
});

/* ---------------- 2. 旋转尺寸：90 度交换宽高 ---------------- */

test('rotation=90 交换占地宽高，且只有旋转候选能入箱时选中它', () => {
  const input = pack(
    [box('B', 3, 4)],
    [item('r', 4, 2, {
      candidates: [
        { boxId: 'B', x: 0, y: 0, rotation: 0 },  // 占地 4×2：宽 4 > 箱宽 3，越界
        { boxId: 'B', x: 0, y: 0, rotation: 90 }, // 占地 2×4：恰好 3×4 箱
      ],
    })],
  );
  const r = planPacking(input);
  assert.deepEqual(r.errors, [], r.errors.join('\n'));
  assert.deepEqual(r.placements, [{ itemId: 'r', boxId: 'B', candidateIndex: 1 }]);
  const it = input.items[0];
  assert.deepEqual(candidateRect(it, it.candidates[0]).w, 4);
  assert.deepEqual(candidateRect(it, it.candidates[0]).h, 2);
  const rot = candidateRect(it, it.candidates[1]);
  assert.equal(rot.w, 2);
  assert.equal(rot.h, 4);
  assert.equal(rot.cx, 1);
  assert.equal(rot.cy, 2);
});

test('非法 rotation（只允许 0/90）产生候选错误且不会被采用', () => {
  const input = pack(
    [box('B', 10, 10)],
    [item('r', 2, 2, {
      candidates: [
        { boxId: 'B', x: 0, y: 0, rotation: 45 },
        { boxId: 'B', x: 2, y: 2, rotation: 0 },
      ],
    })],
  );
  const r = planPacking(input);
  assert.deepEqual(r.errors, []);
  assert.equal(byId(r.placements, 'r').candidateIndex, 1);
});

/* ---------------- 3. 半开矩形：边界接触允许，内部相交拒绝 ---------------- */

test('物件贴箱边、与禁放矩形仅边界接触均合法；侵入禁放区的候选被排除', () => {
  const input = pack(
    [box('b', 10, 10, { blocked: [{ x: 5, y: 0, width: 2, height: 10 }] })],
    [item('p', 3, 10, {
      candidates: [
        { boxId: 'b', x: 2, y: 0, rotation: 0 }, // x[2,5) 与 blocked[5,7) 在 x=5 接触；y 贴满箱边
        { boxId: 'b', x: 3, y: 0, rotation: 0 }, // x[3,6) 与 blocked 内部相交
      ],
    })],
  );
  const r = planPacking(input);
  assert.deepEqual(r.errors, [], r.errors.join('\n'));
  assert.deepEqual(r.placements, [{ itemId: 'p', boxId: 'b', candidateIndex: 0 }]);
});

test('两个物件半开矩形恰好共边（gap=0）不算重叠', () => {
  const input = pack(
    [box('b', 10, 10)],
    [
      item('A', 2, 2, { gap: 0, candidates: [{ boxId: 'b', x: 0, y: 0, rotation: 0 }] }),
      item('B', 2, 2, { gap: 0, candidates: [{ boxId: 'b', x: 2, y: 0, rotation: 0 }] }),
    ],
  );
  const r = planPacking(input);
  assert.deepEqual(r.errors, [], r.errors.join('\n'));
  assert.equal(r.placements.length, 2);
});

/* ---------------- 4. gap：取两者最大值、单轴满足、不相加 ---------------- */

test('gap 取 max(gapA,gapB)：分离恰好等于该值可行，差 1 不行', () => {
  const input = pack(
    [box('b', 20, 10)],
    [
      item('A', 2, 2, { gap: 2, candidates: [{ boxId: 'b', x: 0, y: 0, rotation: 0 }] }),
      item('B', 2, 2, { gap: 1, candidates: [
        { boxId: 'b', x: 4, y: 0, rotation: 0 }, // x 净分离 4-2=2 == max(2,1)
        { boxId: 'b', x: 3, y: 0, rotation: 0 }, // x 净分离 1 < 2，y 投影重叠
      ] }),
    ],
  );
  const r = planPacking(input);
  assert.deepEqual(r.errors, [], r.errors.join('\n'));
  assert.equal(byId(r.placements, 'B').candidateIndex, 0);
});

test('gap 只需沿 x 或 y 一个轴满足（另一轴投影重叠也可以）', () => {
  const input = pack(
    [box('b', 10, 10)],
    [
      item('A', 2, 2, { gap: 2, candidates: [{ boxId: 'b', x: 0, y: 0, rotation: 0 }] }),
      item('B', 2, 2, { gap: 2, candidates: [{ boxId: 'b', x: 0, y: 4, rotation: 0 }] }), // y 分离恰为 2
    ],
  );
  const r = planPacking(input);
  assert.deepEqual(r.errors, [], r.errors.join('\n'));
  assert.equal(r.placements.length, 2);
});

test('两个 gap 不相加：各 gap=1 时轴向分离 1 即满足', () => {
  const input = pack(
    [box('b', 10, 10)],
    [
      item('A', 2, 2, { gap: 1, candidates: [{ boxId: 'b', x: 0, y: 0, rotation: 0 }] }),
      item('B', 2, 2, { gap: 1, candidates: [{ boxId: 'b', x: 3, y: 0, rotation: 0 }] }), // 分离=1
    ],
  );
  const r = planPacking(input);
  assert.deepEqual(r.errors, [], r.errors.join('\n'));
});

test('gap 不足且无替代候选时无解，错误含间距原因与搜索汇总', () => {
  const input = pack(
    [box('b', 20, 10)],
    [
      item('A', 2, 2, { gap: 2, candidates: [{ boxId: 'b', x: 0, y: 0, rotation: 0 }] }),
      item('B', 2, 2, { gap: 1, candidates: [{ boxId: 'b', x: 3, y: 0, rotation: 0 }] }),
    ],
  );
  const r = planPacking(input);
  assert.deepEqual(r.placements, []);
  assert.ok(r.errors.some((e) => /间距|gap/i.test(e)), r.errors.join('\n'));
  assert.ok(r.search && r.search.exhaustive === true);
  assert.ok(/搜索汇总/.test(r.errors.join('\n')));
});

/* ---------------- 5. 禁放区导致无解 ---------------- */

test('所有候选都侵入禁放区时返回禁放拒绝原因', () => {
  const input = pack(
    [box('b', 5, 5, { blocked: [{ x: 0, y: 0, width: 5, height: 5 }] })],
    [item('p', 1, 1, { candidates: [
      { boxId: 'b', x: 0, y: 0, rotation: 0 },
      { boxId: 'b', x: 2, y: 2, rotation: 0 },
    ] })],
  );
  const r = planPacking(input);
  assert.deepEqual(r.placements, []);
  assert.ok(r.errors.some((e) => e.includes('禁放')), r.errors.join('\n'));
});

/* ---------------- 6. 质心：反例、边界等号、优化器选择 ---------------- */

test('质心反例：几何与重量都可行但 COM 落在 balance 外 -> 无解且报质心', () => {
  const input = pack(
    [box('b', 10, 10, { balance: { x: 4, y: 0, width: 2, height: 10 }, maxWeight: 10 })],
    [
      item('heavy', 4, 4, { weight: 9, gap: 0, candidates: [{ boxId: 'b', x: 0, y: 0, rotation: 0 }] }),
      item('light', 4, 4, { weight: 1, gap: 0, candidates: [{ boxId: 'b', x: 6, y: 0, rotation: 0 }] }),
    ],
  );
  const r = planPacking(input);
  assert.deepEqual(r.placements, []);
  assert.ok(r.errors.some((e) => e.includes('质心')), r.errors.join('\n'));
  assert.ok(r.search.counts.com >= 1);
});

test('质心恰好落在 balance 边界（闭矩形）允许通过', () => {
  const lower = pack(
    [box('b', 10, 10, { balance: { x: 5, y: 0, width: 5, height: 10 } })],
    [item('p', 2, 2, { candidates: [{ boxId: 'b', x: 4, y: 0, rotation: 0 }] })], // 中心 x=5
  );
  const r1 = planPacking(lower);
  assert.deepEqual(r1.errors, [], r1.errors.join('\n'));
  assert.equal(r1.placements.length, 1);

  const upper = pack(
    [box('b', 10, 10, { balance: { x: 0, y: 0, width: 9, height: 10 } })],
    [item('p', 2, 2, { candidates: [{ boxId: 'b', x: 8, y: 0, rotation: 0 }] })], // 中心 x=9
  );
  const r2 = planPacking(upper);
  assert.deepEqual(r2.errors, [], r2.errors.join('\n'));
});

test('质心约束参与选优：把重物移到使 COM 入区的候选', () => {
  const input = pack(
    [box('b', 10, 10, { balance: { x: 4, y: 0, width: 2, height: 10 }, maxWeight: 10 })],
    [
      item('heavy', 4, 4, { weight: 9, gap: 0, candidates: [
        { boxId: 'b', x: 0, y: 0, rotation: 0 }, // 中心 2 -> COM 2.6，出区
        { boxId: 'b', x: 2, y: 0, rotation: 0 }, // 中心 4 -> COM 4.4，入区
      ] }),
      item('light', 4, 4, { weight: 1, gap: 0, candidates: [{ boxId: 'b', x: 6, y: 0, rotation: 0 }] }),
    ],
  );
  const r = planPacking(input);
  assert.deepEqual(r.errors, [], r.errors.join('\n'));
  assert.equal(byId(r.placements, 'heavy').candidateIndex, 1);
});

test('重量超限被拒绝（等号 maxWeight 允许）', () => {
  const ok = pack(
    [box('b', 10, 10, { maxWeight: 5 })],
    [item('a', 2, 2, { weight: 5, candidates: [{ boxId: 'b', x: 0, y: 0, rotation: 0 }] })],
  );
  assert.deepEqual(planPacking(ok).errors, []);

  const bad = pack(
    [box('b', 10, 10, { maxWeight: 4 })],
    [item('a', 2, 2, { weight: 5, candidates: [{ boxId: 'b', x: 0, y: 0, rotation: 0 }] })],
  );
  const r = planPacking(bad);
  assert.deepEqual(r.placements, []);
  assert.ok(r.errors.some((e) => e.includes('重量')), r.errors.join('\n'));
});

/* ---------------- 7. 固定条件：强制、不可移动、冲突直接指出 ---------------- */

test('固定候选不会被优化器移动：固定到 b2 后箱数从 1 变为 2 且下标保持', () => {
  const input = pack(
    [box('b1', 10, 10), box('b2', 10, 10)],
    [
      item('a', 2, 2, { gap: 0, candidates: [
        { boxId: 'b1', x: 0, y: 0, rotation: 0 }, // #0
        { boxId: 'b2', x: 0, y: 0, rotation: 0 }, // #1 固定
      ] }),
      item('b', 2, 2, { gap: 0, candidates: [
        { boxId: 'b1', x: 0, y: 0, rotation: 0 }, // #0 与 a 的 b1#0 同位碰撞
        { boxId: 'b1', x: 5, y: 5, rotation: 0 }, // #1 可与 a 的 b1#0 共存
      ] }),
    ],
    { fixed: { a: 1 } },
  );
  const r = planPacking(input);
  assert.deepEqual(r.errors, [], r.errors.join('\n'));
  assert.equal(r.boxesUsed, 2);
  assert.deepEqual(byId(r.placements, 'a'), { itemId: 'a', boxId: 'b2', candidateIndex: 1 });
  assert.equal(byId(r.placements, 'b').boxId, 'b1');

  // 去掉固定后最优是 1 箱（a->b1#0, b->b1#1），证明固定确实改变了搜索结果。
  const free = planPacking(pack(input.boxes, input.items, { fixed: {} }));
  assert.deepEqual(free.errors, [], free.errors.join('\n'));
  assert.equal(free.boxesUsed, 1);
  assert.deepEqual(byId(free.placements, 'a'), { itemId: 'a', boxId: 'b1', candidateIndex: 0 });
  assert.deepEqual(byId(free.placements, 'b'), { itemId: 'b', boxId: 'b1', candidateIndex: 1 });
});

test('固定下标越界或固定未知物件：直接报固定错误且 placements 为空', () => {
  const badIndex = pack(
    [box('b', 10, 10)],
    [item('a', 2, 2, { candidates: [{ boxId: 'b', x: 0, y: 0, rotation: 0 }] })],
    { fixed: { a: 3 } },
  );
  const r1 = planPacking(badIndex);
  assert.deepEqual(r1.placements, []);
  assert.ok(r1.errors.some((e) => e.includes('固定')), r1.errors.join('\n'));

  const unknown = pack(
    [box('b', 10, 10)],
    [item('a', 2, 2, { candidates: [{ boxId: 'b', x: 0, y: 0, rotation: 0 }] })],
    { fixed: { ghost: 0 } },
  );
  const r2 = planPacking(unknown);
  assert.deepEqual(r2.placements, []);
  assert.ok(r2.errors.some((e) => /固定.*不存在|不存在.*固定/.test(e)), r2.errors.join('\n'));
});

test('两个固定候选互相碰撞：直接指出固定冲突与碰撞原因', () => {
  const input = pack(
    [box('b', 10, 10)],
    [
      item('a', 4, 4, { gap: 1, candidates: [
        { boxId: 'b', x: 0, y: 0, rotation: 0 },
        { boxId: 'b', x: 6, y: 0, rotation: 0 },
      ] }),
      item('b', 4, 4, { gap: 1, candidates: [
        { boxId: 'b', x: 0, y: 0, rotation: 0 },
        { boxId: 'b', x: 6, y: 0, rotation: 0 },
      ] }),
    ],
    { fixed: { a: 0, b: 0 } },
  );
  const r = planPacking(input);
  assert.deepEqual(r.placements, []);
  const text = r.errors.join('\n');
  assert.ok(text.includes('固定'), text);
  assert.ok(text.includes('碰撞'), text);
});

test('固定候选自身越界：报固定 + 边界原因', () => {
  const input = pack(
    [box('b', 10, 10)],
    [item('a', 4, 4, { candidates: [{ boxId: 'b', x: 9, y: 0, rotation: 0 }] })],
    { fixed: { a: 0 } },
  );
  const r = planPacking(input);
  assert.deepEqual(r.placements, []);
  const text = r.errors.join('\n');
  assert.ok(text.includes('固定'), text);
  assert.ok(/边界|越出/.test(text), text);
});

/* ---------------- 8. 多个同箱数最优：字典序稳定选择 ---------------- */

test('多最优稳定选择：同箱数下取排序三元组序列字典序最小', () => {
  const input = pack(
    [box('b1', 10, 10)],
    [
      item('i1', 2, 2, { gap: 0, candidates: [
        { boxId: 'b1', x: 0, y: 0, rotation: 0 },  // #0 左上
        { boxId: 'b1', x: 8, y: 8, rotation: 0 },  // #1 右下
      ] }),
      item('i2', 2, 2, { gap: 0, candidates: [
        { boxId: 'b1', x: 0, y: 8, rotation: 0 },  // #0 左下
        { boxId: 'b1', x: 8, y: 0, rotation: 0 },    // #1 右上
      ] }),
    ],
  );
  const r = planPacking(input);
  assert.deepEqual(r.errors, [], r.errors.join('\n'));
  assert.equal(r.boxesUsed, 1);
  assert.deepEqual(byId(r.placements, 'i1'), { itemId: 'i1', boxId: 'b1', candidateIndex: 0 });
  assert.deepEqual(byId(r.placements, 'i2'), { itemId: 'i2', boxId: 'b1', candidateIndex: 0 });
  // 无随机成分：重复运行结果完全一致。
  assert.deepEqual(planPacking(input).placements, r.placements);
});

test('箱数最少优先于字典序：b1 容不下两件时选 b2 一箱方案而非 b1 拆分', () => {
  const input = pack(
    [box('b1', 2, 2), box('b2', 10, 10)],
    [
      item('x', 2, 2, { gap: 0, candidates: [
        { boxId: 'b1', x: 0, y: 0, rotation: 0 }, // #0
        { boxId: 'b2', x: 0, y: 0, rotation: 0 }, // #1
      ] }),
      item('y', 2, 2, { gap: 0, candidates: [
        { boxId: 'b1', x: 0, y: 0, rotation: 0 }, // #0 与 x 的 b1 候选同位
        { boxId: 'b2', x: 5, y: 5, rotation: 0 }, // #1
      ] }),
    ],
  );
  const r = planPacking(input);
  assert.deepEqual(r.errors, [], r.errors.join('\n'));
  assert.equal(r.boxesUsed, 1);
  assert.equal(byId(r.placements, 'x').boxId, 'b2');
  assert.equal(byId(r.placements, 'y').boxId, 'b2');
});

test('字典序先比 boxId：单物件两箱可行时选字符串序更小的 b1（即使其候选下标更大）', () => {
  const input = pack(
    [box('b1', 10, 10), box('b2', 10, 10)],
    [item('only', 2, 2, { candidates: [
      { boxId: 'b2', x: 0, y: 0, rotation: 0 }, // #0 序列首元组 (b2,only,0)
      { boxId: 'b1', x: 0, y: 0, rotation: 0 }, // #1 序列首元组 (b1,only,1) 更小
    ] })],
  );
  const r = planPacking(input);
  assert.deepEqual(r.errors, [], r.errors.join('\n'));
  assert.deepEqual(r.placements, [{ itemId: 'only', boxId: 'b1', candidateIndex: 1 }]);
});

/* ---------------- 9. 不相容组配对 ---------------- */

test('incompatibleGroups 配对强制不同箱，并按字典序给出稳定分配', () => {
  const input = pack(
    [box('b1', 10, 10), box('b2', 10, 10)],
    [
      item('g1', 2, 2, { group: 'dry', gap: 0, candidates: [
        { boxId: 'b1', x: 0, y: 0, rotation: 0 }, // #0
        { boxId: 'b2', x: 0, y: 0, rotation: 0 }, // #1
      ] }),
      item('g2', 2, 2, { group: 'wet', gap: 0, candidates: [
        { boxId: 'b1', x: 2, y: 0, rotation: 0 }, // #0 与 g1-b1#0 边界接触但组不相容
        { boxId: 'b2', x: 2, y: 0, rotation: 0 }, // #1
      ] }),
    ],
    { incompatibleGroups: [['dry', 'wet']] },
  );
  const r = planPacking(input);
  assert.deepEqual(r.errors, [], r.errors.join('\n'));
  assert.equal(r.boxesUsed, 2);
  assert.deepEqual(byId(r.placements, 'g1'), { itemId: 'g1', boxId: 'b1', candidateIndex: 0 });
  assert.deepEqual(byId(r.placements, 'g2'), { itemId: 'g2', boxId: 'b2', candidateIndex: 1 });
});

test('组配对在单箱内无解时返回组配对拒绝原因', () => {
  const input = pack(
    [box('b', 10, 10)],
    [
      item('g1', 2, 2, { group: 'dry', candidates: [{ boxId: 'b', x: 0, y: 0, rotation: 0 }] }),
      item('g2', 2, 2, { group: 'wet', candidates: [{ boxId: 'b', x: 5, y: 5, rotation: 0 }] }),
    ],
    { incompatibleGroups: [['dry', 'wet']] },
  );
  const r = planPacking(input);
  assert.deepEqual(r.placements, []);
  assert.ok(r.errors.some((e) => e.includes('组配对')), r.errors.join('\n'));
});

test('incompatibleGroups 的对象写法同样生效', () => {
  const input = pack(
    [box('b1', 10, 10), box('b2', 10, 10)],
    [
      item('g1', 2, 2, { group: 'dry', candidates: [
        { boxId: 'b1', x: 0, y: 0, rotation: 0 }, { boxId: 'b2', x: 0, y: 0, rotation: 0 }] }),
      item('g2', 2, 2, { group: 'wet', candidates: [
        { boxId: 'b1', x: 4, y: 0, rotation: 0 }, { boxId: 'b2', x: 4, y: 0, rotation: 0 }] }),
    ],
    { incompatibleGroups: [{ a: 'dry', b: 'wet' }] },
  );
  const r = planPacking(input);
  assert.deepEqual(r.errors, [], r.errors.join('\n'));
  assert.equal(r.boxesUsed, 2);
});

/* ---------------- 10. 规模上限 8×6×4：穷举可完成且确定 ---------------- */

test('8 物件 × 6 候选全组合穷举（6^8）在限定时间内完成且结果稳定', { timeout: 30000 }, () => {
  const boxes = [box('b1', 220, 40), box('b2', 220, 40)];
  const items = [];
  for (let i = 0; i < 8; i++) {
    const candidates = [];
    for (let k = 0; k < 6; k++) {
      candidates.push({ boxId: 'b1', x: i * 24 + (k % 3) * 6, y: Math.floor(k / 3) * 8, rotation: 0 });
    }
    items.push(item(`i${i}`, 4, 4, { weight: 1, gap: 0, candidates }));
  }
  const input = pack(boxes, items);
  const t0 = Date.now();
  const r = planPacking(input);
  const ms = Date.now() - t0;
  assert.deepEqual(r.errors, [], r.errors.join('\n'));
  assert.equal(r.placements.length, 8);
  assert.equal(r.search.combinations, 6 ** 8);
  assert.equal(r.search.exhaustive, true);
  assert.ok(ms < 15000, `穷举耗时 ${ms}ms 过长`);
  const r2 = planPacking(input);
  assert.deepEqual(r2.placements, r.placements);
});

/* ---------------- 11. HTTP 保存 / 重载（真实 handler + JSON 文件） ---------------- */

// 用最小 mock 驱动 server.mjs 导出的真实 HTTP handler：req 是带 body 事件的
// EventEmitter（等价于 IncomingMessage 的 data/end 契约），res 捕获 writeHead/end。
function callHandler(handler, method, urlPath, payload, rawBody) {
  return new Promise((resolve, reject) => {
    const req = new EventEmitter();
    req.method = method;
    req.url = urlPath;
    req.headers = { 'content-type': 'application/json' };
    const res = {
      statusCode: 200,
      headers: {},
      writeHead(code, headers) { this.statusCode = code; Object.assign(this.headers || {}, headers || {}); },
      setHeader(k, v) { this.headers[k] = v; },
      end(chunk) {
        const body = chunk === undefined || chunk === null ? '' : Buffer.from(chunk).toString('utf8');
        let json = null;
        if (body) { try { json = JSON.parse(body); } catch { json = undefined; } }
        resolve({ status: this.statusCode, headers: this.headers, body, json });
      },
    };
    Promise.resolve(handler(req, res)).catch(reject);
    process.nextTick(() => {
      if (rawBody !== undefined) req.emit('data', Buffer.from(rawBody));
      else if (payload !== undefined) req.emit('data', Buffer.from(JSON.stringify(payload)));
      req.emit('end');
    });
  });
}

test('HTTP API：初始状态、页面、固定保存、400 校验、重启重载与输入保存', async (t) => {
  const dir = mkdtempSync(path.join(tmpdir(), 'packing-http-'));
  t.after(() => rmSync(dir, { recursive: true, force: true }));
  const dataFile = path.join(dir, 'state.json');

  // 首次加载：数据文件不存在 -> 从 fixtures/packing.json 初始化并落盘。
  let store = createStore(dataFile);
  await store.load();
  let handler = createHandler(store);

  let r = await callHandler(handler, 'GET', '/api/state');
  assert.equal(r.status, 200);
  assert.equal(r.json.ok, true);
  assert.equal(r.json.input.items.length, 3);
  assert.equal(r.json.result.boxesUsed, 1);
  assert.ok(Buffer.from(r.body).length > 0);

  // 页面静态托管（SVG + 标题）。
  r = await callHandler(handler, 'GET', '/');
  assert.equal(r.status, 200);
  assert.match(r.body, /<svg/);
  assert.match(r.body, /运输箱二维铺装原型/);
  assert.match(r.headers['content-type'], /text\/html/);

  // 固定 a -> 候选 0：服务端保存固定条件并立即重排。
  r = await callHandler(handler, 'POST', '/api/fix', { itemId: 'a', candidateIndex: 0 });
  assert.equal(r.status, 200, r.body);
  assert.equal(r.json.ok, true);
  assert.equal(r.json.input.fixed.a, 0);
  assert.equal(r.json.result.placements.length, 3);
  assert.deepEqual(byId(r.json.result.placements, 'a'), { itemId: 'a', boxId: 'b1', candidateIndex: 0 });

  // 未知物件 / 非法下标 / 坏 JSON -> 400。
  r = await callHandler(handler, 'POST', '/api/fix', { itemId: 'ghost', candidateIndex: 0 });
  assert.equal(r.status, 400);
  assert.equal(r.json.ok, false);
  r = await callHandler(handler, 'POST', '/api/fix', { itemId: 'a', candidateIndex: -1 });
  assert.equal(r.status, 400);
  r = await callHandler(handler, 'POST', '/api/fix', undefined, '{not-json');
  assert.equal(r.status, 400);

  // 模拟服务重启：用同一数据文件新建仓库与 handler，固定条件与结果必须重载。
  const reloadedStore = createStore(dataFile);
  await reloadedStore.load();
  const reloadedHandler = createHandler(reloadedStore);
  r = await callHandler(reloadedHandler, 'GET', '/api/state');
  assert.equal(r.status, 200);
  assert.equal(r.json.input.fixed.a, 0);
  assert.equal(r.json.result.boxesUsed, 1);

  // POST /api/plan 基于已保存固定条件重算。
  r = await callHandler(reloadedHandler, 'POST', '/api/plan');
  assert.equal(r.status, 200);
  assert.equal(r.json.result.placements.length, 3);

  // 通过 HTTP 保存一份全新输入（旋转用例），再“重启”验证落盘重载。
  const custom = pack(
    [box('C', 3, 4)],
    [item('r', 4, 2, { candidates: [
      { boxId: 'C', x: 0, y: 0, rotation: 0 },
      { boxId: 'C', x: 0, y: 0, rotation: 90 },
    ] })],
  );
  r = await callHandler(reloadedHandler, 'POST', '/api/input', custom);
  assert.equal(r.status, 200, r.body);
  assert.deepEqual(r.json.result.placements, [{ itemId: 'r', boxId: 'C', candidateIndex: 1 }]);

  const store3 = createStore(dataFile);
  await store3.load();
  r = await callHandler(createHandler(store3), 'GET', '/api/state');
  assert.equal(r.status, 200);
  assert.equal(r.json.input.items.length, 1);
  assert.equal(r.json.input.boxes[0].id, 'C');

  // /api/reset 回到内置 fixture 并持久化。
  r = await callHandler(createHandler(store3), 'POST', '/api/reset');
  assert.equal(r.status, 200);
  assert.equal(r.json.input.items.length, 3);
  const store4 = createStore(dataFile);
  await store4.load();
  r = await callHandler(createHandler(store4), 'GET', '/api/state');
  assert.equal(r.json.input.items.length, 3);
  assert.deepEqual(r.json.input.fixed, {});

  // 未知 API 路由 404。
  r = await callHandler(createHandler(store4), 'GET', '/api/nope');
  assert.equal(r.status, 404);
});

/* ---------------- 12. 页面产物契约：内联脚本可解析、关键交互/接口齐备 ---------------- */

test('public/index.html：含 SVG 俯视图、固定/排布接口与“只切换候选”的拖动契约，内联 JS 语法正确', () => {
  const html = readFileSync(new URL('../public/index.html', import.meta.url), 'utf8');
  const m = html.match(/<script>([\s\S]*?)<\/script>/);
  assert.ok(m, '页面必须包含内联 <script>');
  // 只编译不执行：任何语法错误都会让 new Function 抛错。
  assert.doesNotThrow(() => new Function(m[1]), '页面内联脚本必须语法正确');
  assert.match(html, /<svg/);
  assert.match(html, /viewBox=/);
  assert.match(html, /\/api\/state/);
  assert.match(html, /\/api\/fix/);
  assert.match(html, /\/api\/plan/);
  assert.match(html, /data-item-rect/);
  assert.match(html, /nearestCandidate/); // 拖动吸附只在已有候选中选择
  assert.match(html, /touch-action:\s*none/);
  assert.match(html, /质心/);
  assert.match(html, /balance|平衡区/);
  // 不引用任何外部脚本/样式/CDN（只使用浏览器原生能力）。
  assert.doesNotMatch(html, /<script[^>]+src=/);
  assert.doesNotMatch(html, /<link[^>]+href=["']https?:/);
});

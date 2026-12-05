import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import {
  createState, addGlyph, moveGlyph, removeGlyph, addCut, undoLastCut,
  evaluateCut, cutStatus, relocateCut, abandonCut,
  buildMaterialGrid, buildPrintGrid, connectedComponents,
  exportState, importState, printPoint, MODES,
} from '../src/core.js';
import { mirrorPointX, mirrorRectX, mirrorStroke } from '../src/geometry.js';

// ---------- 镜像组合：印面到纸面只翻转一次 ----------

test('单点镜像与公开参考值一致', async () => {
  const fixture = JSON.parse(await readFile(new URL('../fixtures/sample.json', import.meta.url), 'utf8'));
  const p = printPoint(fixture.point, fixture.sealWidth);
  assert.deepEqual([p.x, p.y], fixture.expectedPrintPoint);
  assert.equal(p.y, 3); // 镜像只沿 x 轴，y 不变
});

test('镜像变换做两次回到原位，印面到纸面只应用一次', () => {
  const once = mirrorPointX(2, 3, 10);
  assert.deepEqual(once, { x: 8, y: 3 });
  const twice = mirrorPointX(once.x, once.y, 10);
  assert.deepEqual(twice, { x: 2, y: 3 });
});

test('朱文/白文切换只改取色区域，不引入第二次翻转', () => {
  const state = createState(100);
  addGlyph(state, 'ring', { x: 0, y: 0 });
  const res = 100;
  const material = buildMaterialGrid(state, res);
  // 实体点 (25,25) 有材料，孔心 (50,50) 无材料
  assert.equal(material[25 * res + 25], 1);
  assert.equal(material[50 * res + 50], 0);

  state.mode = MODES.RED;
  const red = buildPrintGrid(state, res);
  // 唯一一次镜像：纸面列 res-1-x 的取值等于印面列 x，行不变
  for (let y = 0; y < res; y += 1) {
    for (let x = 0; x < res; x += 1) {
      assert.equal(red[y * res + (res - 1 - x)], material[y * res + x]);
    }
  }
  // 孔心镜像后仍是空白（不随模式变化而翻转位置）
  assert.equal(red[50 * res + 49], 0);

  state.mode = MODES.WHITE;
  const white = buildPrintGrid(state, res);
  // 白文坐标与朱文完全一致，只是颜色反相 —— 没有再次翻转
  for (let i = 0; i < red.length; i += 1) {
    assert.equal(white[i], 1 - red[i]);
  }
  // 白文同样只有一次镜像：纸面列 res-1-x 等于印面列 x 的反相
  for (let y = 0; y < res; y += 1) {
    for (let x = 0; x < res; x += 1) {
      assert.equal(white[y * res + (res - 1 - x)], 1 - material[y * res + x]);
    }
  }
});

test('矩形与笔画镜像保持 y 与尺寸不变', () => {
  const r = { x: 10, y: 20, w: 8, h: 14 };
  const m = mirrorRectX(r, 100);
  assert.deepEqual(m, { x: 82, y: 20, w: 8, h: 14 });
  const back = mirrorRectX(m, 100);
  assert.deepEqual(back, r);
  const s = mirrorStroke({ rect: r, id: 'x' }, 100);
  assert.equal(s.id, 'x');
  assert.equal(s.rect.y, 20);
});

// ---------- 材料正负区域：孔洞、朱白文、刀路扣除 ----------

test('带孔笔画的孔洞不是材料，外框仍是一个连通块', () => {
  const state = createState(100);
  addGlyph(state, 'ring', { x: 0, y: 0 });
  const grid = buildMaterialGrid(state, 100);
  assert.equal(grid[25 * 100 + 25], 1); // 实体
  assert.equal(grid[50 * 100 + 50], 0); // 孔内
  assert.equal(connectedComponents(state, 100).count, 1);
});

test('刀路按起止点与宽度扣除材料，撤刀后栅格与连通块同步恢复', () => {
  const state = createState(200);
  addGlyph(state, 'lines', { x: 10, y: 10 });
  const res = 120;
  const before = buildMaterialGrid(state, res);
  assert.equal(connectedComponents(state, res).count, 2); // 两条独立细线

  // 横向一刀同时跨过两条细笔画
  const cut = addCut(state, {
    from: { x: 20, y: 60 }, to: { x: 75, y: 60 }, width: 8,
  });
  assert.ok(cut.id);
  const during = buildMaterialGrid(state, res);
  assert.ok(during.some((v, i) => v === 0 && before[i] === 1)); // 材料确实被挖去
  assert.equal(connectedComponents(state, res).count, 4); // 两笔各被切成两段

  undoLastCut(state);
  const after = buildMaterialGrid(state, res);
  assert.deepEqual(Array.from(after), Array.from(before)); // 撤刀即恢复
  assert.equal(connectedComponents(state, res).count, 2);
});

test('白文模式下挖去处着墨、保留材料处不着墨', () => {
  const state = createState(100);
  state.mode = MODES.WHITE;
  addGlyph(state, 'ring', { x: 0, y: 0 });
  const print = buildPrintGrid(state, 100);
  // 孔心在印面无材料 -> 白文着墨；镜像后位于纸面列 49
  assert.equal(print[50 * 100 + 49], 1);
  // 实体处镜像后不着墨
  assert.equal(print[25 * 100 + 74], 0);
});

// ---------- 断笔风险 ----------

test('横跨相邻细笔画的刀路在预览评估中报断笔风险', () => {
  const state = createState(200);
  addGlyph(state, 'lines', { x: 10, y: 10 });
  const risky = evaluateCut(state, { x: 20, y: 60 }, { x: 75, y: 60 }, 6);
  assert.equal(risky.riskStrokeKeys.length, 2);

  // 沿细笔画方向、起止都在笔画内的走刀不算跨过
  const safe = evaluateCut(state, { x: 39, y: 30 }, { x: 39, y: 90 }, 4);
  assert.deepEqual(safe.riskStrokeKeys, []);
  assert.equal(safe.ownerId, state.instances[0].id);
});

// ---------- 移动后刀路归属：冻结、失配、重新定位、放弃 ----------

test('确认后的刀路几何冻结，字形移动只产生失配而不暗中带动刀路', () => {
  const state = createState(200);
  const inst = addGlyph(state, 'lines', { x: 10, y: 10 });
  const cut = addCut(state, {
    from: { x: 39, y: 30 }, to: { x: 39, y: 90 }, width: 4,
  });
  assert.equal(cutStatus(state, cut), 'anchored');
  const frozenFrom = { ...cut.from };
  const frozenTo = { ...cut.to };

  moveGlyph(state, inst.id, { x: 60, y: 40 });
  assert.deepEqual(cut.from, frozenFrom); // 坐标没有跟随
  assert.deepEqual(cut.to, frozenTo);
  assert.equal(cut.ownerId, inst.id);     // 归属仍可追溯
  assert.equal(cutStatus(state, cut), 'mismatch');
});

test('重新定位按字形位移平移刀路并重新锚定，放弃则删除', () => {
  const state = createState(200);
  const inst = addGlyph(state, 'lines', { x: 10, y: 10 });
  const cut = addCut(state, {
    from: { x: 39, y: 30 }, to: { x: 39, y: 90 }, width: 4,
  });
  moveGlyph(state, inst.id, { x: 40, y: 25 });
  assert.equal(cutStatus(state, cut), 'mismatch');

  relocateCut(state, cut.id);
  assert.deepEqual(cut.from, { x: 69, y: 45 });
  assert.deepEqual(cut.to, { x: 69, y: 105 });
  assert.deepEqual(cut.anchorPosition, { x: 40, y: 25 });
  assert.equal(cutStatus(state, cut), 'anchored');

  const other = addCut(state, { from: { x: 5, y: 5 }, to: { x: 8, y: 8 }, width: 3 });
  abandonCut(state, other.id);
  assert.ok(!state.cuts.some((c) => c.id === other.id));
});

test('归属字形被删除后刀路成为无归属，只能放弃', () => {
  const state = createState(200);
  const inst = addGlyph(state, 'asym', { x: 10, y: 10 });
  const cut = addCut(state, {
    from: { x: 35, y: 30 }, to: { x: 35, y: 80 }, width: 4,
  });
  removeGlyph(state, inst.id);
  assert.equal(cutStatus(state, cut), 'orphan');
  assert.throws(() => relocateCut(state, cut.id), /only be abandoned/);
  abandonCut(state, cut.id);
  assert.equal(state.cuts.length, 0);
});

test('不对称字形材料可正常摆放、切割与镜像', () => {
  const state = createState(200);
  addGlyph(state, 'asym', { x: 50, y: 50 });
  const grid = buildMaterialGrid(state, 120);
  assert.ok(grid.some((v) => v === 1));
  const cut = addCut(state, { from: { x: 60, y: 60 }, to: { x: 120, y: 120 }, width: 6 });
  assert.ok(cut.id);
  const print = buildPrintGrid(state, 120);
  assert.ok(print.some((v) => v === 1));
});

// ---------- 导入 / 导出 ----------

test('练习过程可导出并原样重新打开', () => {
  const state = createState(200);
  const inst = addGlyph(state, 'ring', { x: 30, y: 40 });
  addCut(state, { from: { x: 50, y: 50 }, to: { x: 70, y: 70 }, width: 5 });
  moveGlyph(state, inst.id, { x: 35, y: 45 }); // 导出时带失配状态

  const text = exportState(state);
  const reopened = importState(text);
  assert.deepEqual(reopened, JSON.parse(text));
  assert.equal(cutStatus(reopened, reopened.cuts[0]), 'mismatch');
  // 重新打开后推导结果与原练习完全一致：材料、钤印、连通块数
  assert.deepEqual(Array.from(buildMaterialGrid(reopened, 60)), Array.from(buildMaterialGrid(state, 60)));
  assert.deepEqual(Array.from(buildPrintGrid(reopened, 60)), Array.from(buildPrintGrid(state, 60)));
  assert.equal(connectedComponents(reopened, 60).count, connectedComponents(state, 60).count);
  // 重新打开后仍可继续领域操作
  relocateCut(reopened, reopened.cuts[0].id);
  assert.equal(cutStatus(reopened, reopened.cuts[0]), 'anchored');
});

test('导入校验拒绝坏数据', () => {
  assert.throws(() => importState('not json'), /JSON/);
  assert.throws(() => importState(JSON.stringify({ ...validDraft(), version: 99 })), /版本/);
  assert.throws(() => importState(JSON.stringify({ ...validDraft(), mode: 'blue' })), /mode/);
  assert.throws(() => importState(JSON.stringify({ ...validDraft(), cuts: [{ id: 'c:1', from: { x: 1 }, to: { x: 2, y: 2 }, width: 4 }] })), /起止点/);
  assert.throws(() => importState(JSON.stringify({ ...validDraft(), cuts: [{ id: 'c:1', from: { x: 1, y: 1 }, to: { x: 2, y: 2 }, width: 0 }] })), /宽度/);
});

function validDraft() {
  return {
    version: 1,
    sealSize: 200,
    mode: MODES.RED,
    instances: [],
    cuts: [],
    nextId: 1,
  };
}

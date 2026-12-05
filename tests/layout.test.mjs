// SVG 版面几何测试（不依赖 DOM）：列坐标、词片顺序、省并双来源汇合、
// 停顿片占位、音步括号与候选小条。
import { describe, test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { lessonToState, scanState, indexDictionary } from '../js/engine.mjs';
import { computeBoardLayout, stripGeometry, BOARD } from '../js/layout.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(here, '..');
const readJson = (p) => readFile(path.join(root, p), 'utf8').then(JSON.parse);

const data = await readJson('data/dictionary.json');
const materials = await readJson('data/lesson-materials.json');
const index = indexDictionary(data);
const lessonById = (id) => materials.groups.flatMap((g) => g.lessons).find((l) => l.id === id);

function layoutFor(lessonId, meterOverride) {
  let state = lessonToState(lessonById(lessonId), data);
  if (meterOverride) state = { ...state, meterId: meterOverride };
  const scan = scanState(state, index);
  const viewing = scan.exactCandidates[0] || scan.bestCandidates[0] || scan.candidates[0];
  const model = computeBoardLayout(state, scan, viewing);
  return { state, scan, viewing, model };
}

describe('computeBoardLayout', () => {
  test('省音材料：合并槽占一列，两条来源连接线汇到同一列', () => {
    const { model, viewing } = layoutFor('eli-la-amara');
    assert.equal(viewing.slots.length, 3); // 合并槽 + ma + ra
    assert.equal(model.columns.length, 3);
    const mergedCol = model.columns[0];
    assert.equal(mergedCol.slot.kind, 'merged');
    assert.equal(mergedCol.slot.sources.length, 2);

    const connToMerged = model.connectors.filter((c) => c.slotIndex === 0);
    assert.equal(connToMerged.length, 2);
    assert.notEqual(connToMerged[0].uid, connToMerged[1].uid);
    // 两条线终点都是该列中心
    for (const c of connToMerged) assert.ok(c.d.includes(`${mergedCol.cx}`));

    // 两个词片都在，且颜色映射覆盖两个来源 uid
    assert.equal(model.chips.filter((c) => c.kind === 'word').length, 2);
    for (const src of mergedCol.slot.sources) assert.ok(model.colorByUid.has(src.uid));

    // 坐标自洽：所有列中心在宽度内，高度为正
    assert.ok(model.width >= 320);
    assert.ok(model.height > 300);
    for (const col of model.columns) {
      assert.ok(col.cx > 0 && col.cx < model.width);
    }
    // 省音控件存在且标记为已省并
    const pill = model.boundaryPills[0];
    assert.equal(pill.elided, true);
    assert.equal(pill.key, 'eli-la-amara-w0>>eli-la-amara-w1');
  });

  test('普通异读行：每槽一列、音步括号按 2 音节分组', () => {
    const { model } = layoutFor('var-rosa-luna');
    assert.equal(model.columns.length, 4);
    assert.equal(model.feet.length, 2);
    assert.equal(model.feet[0].label, '第 1 音步 · 弱→强');
    assert.equal(model.feet[1].label, '第 2 音步 · 弱→强');
    // 每个单音节槽恰好一条来源线
    assert.equal(model.connectors.length, 4);
    // 一个词间间隙按钮位置
    assert.equal(model.gaps.length, 1);
    assert.ok(model.gaps[0].x > model.chips[0].x);
    assert.ok(model.gaps[0].x < model.chips[1].x + model.chips[1].w);
  });

  test('停顿材料：停顿渲染为独立片，词间省音边界为 0，间隙按钮数正确', () => {
    const { model } = layoutFor('pau-rosa-luna');
    assert.equal(model.chips.length, 3); // rosa / pause / luna
    assert.deepEqual(model.chips.map((c) => c.kind), ['word', 'pause', 'word']);
    assert.equal(model.chips[1].pauseType, 'caesura');
    assert.equal(model.boundaryPills.length, 0);
    assert.equal(model.gaps.length, 2); // rosa|pause 与 pause|luna 各一个 + 按钮
  });

  test('六音节带顿行：列数 6、音步 3、停顿片位置正确', () => {
    const { model } = layoutFor('pau-la-rosa-luna-sol');
    assert.equal(model.columns.length, 6);
    assert.equal(model.feet.length, 3);
    assert.equal(model.chips.length, 5); // 4 词 + 1 停顿
    assert.equal(model.chips[2].kind, 'pause'); // la, rosa, ‖, luna, sol
  });

  test('最小偏离行：偏离列被几何标记为不匹配', () => {
    const { model, scan } = layoutFor('var-la-rosa', 'trochaic');
    assert.equal(scan.bestScore, 1);
    const bad = model.columns.filter((c) => !c.matched);
    assert.equal(bad.length, 1);
    assert.equal(bad[0].index, 0);
  });

  test('chip 宽度随词文本与锁定状态变化', () => {
    const { model } = layoutFor('var-amara-luna');
    const amaraChip = model.chips.find((c) => c.text === 'amara');
    const laChip = model.chips.find((c) => c.text === 'luna');
    assert.ok(amaraChip.w > laChip.w);
    assert.equal(amaraChip.y, BOARD.chipY);
    assert.equal(amaraChip.h, BOARD.chipH);
  });
});

describe('stripGeometry 候选小条', () => {
  test('列数与候选音节一致，偏离列带 mismatch', () => {
    const state = lessonToState(lessonById('var-la-rosa'), data);
    const scan = scanState({ ...state, meterId: 'trochaic' }, index);
    const cand = scan.bestCandidates[0];
    const geo = stripGeometry(cand);
    assert.equal(geo.cols.length, cand.slots.length);
    assert.equal(geo.cols.filter((c) => c.mismatch).length, cand.score);
    assert.ok(geo.width > 0 && geo.height === 46);
  });
});

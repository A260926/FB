// 材料完整性 + 三组课堂材料的公开参考值回归。
import { describe, test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { execFileSync } from 'node:child_process';
import { lessonToState, scanState, indexDictionary, setMeterId } from '../js/engine.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(here, '..');
const readJson = (p) => readFile(path.join(root, p), 'utf8').then(JSON.parse);

const dictionary = await readJson('data/dictionary.json');
const materials = await readJson('data/lesson-materials.json');
const sample = await readJson('fixtures/sample.json');
const index = indexDictionary(dictionary);

describe('合成词典 data/dictionary.json', () => {
  test('结构完整：规则、停顿类型与词条可读', () => {
    assert.ok(dictionary.words.length >= 16);
    assert.ok(dictionary.elisionRules.length >= 2);
    assert.ok(dictionary.pauseTypes.length >= 2);
    assert.equal(new Set(dictionary.words.map((w) => w.id)).size, dictionary.words.length);
    assert.equal(new Set(dictionary.words.map((w) => w.text)).size, dictionary.words.length);
  });

  test('每个词至少一种读法，音节与重音合法', () => {
    for (const w of dictionary.words) {
      assert.ok(w.id && w.text && w.gloss, `${w.id} 缺字段`);
      assert.ok(Array.isArray(w.readings) && w.readings.length >= 1, `${w.id} 无读法`);
      for (const r of w.readings) {
        assert.ok(r.id && r.label, `${w.id} 读法缺 id/label`);
        assert.ok(Array.isArray(r.syllables) && r.syllables.length >= 1, `${r.id} 无音节`);
        const stresses = r.syllables.map((s) => s.stress);
        assert.ok(stresses.every((s) => s === 0 || s === 1), `${r.id} 重音只能是 0/1`);
        assert.ok(r.syllables.every((s) => typeof s.text === 'string' && s.text && typeof s.vowel === 'string' && s.vowel));
      }
    }
  });

  test('词边缘字母与边缘音节元音在元音位置一致（省音判定基础）', () => {
    const vowels = new Set(['a', 'e', 'i', 'o', 'u']);
    for (const w of dictionary.words) {
      const firstReading = w.readings[0];
      const firstV = firstReading.syllables[0].vowel;
      const lastV = firstReading.syllables[firstReading.syllables.length - 1].vowel;
      if (vowels.has(w.edgeVowels.start)) assert.equal(w.edgeVowels.start, firstV, `${w.text} 首边缘元音`);
      if (vowels.has(w.edgeVowels.end)) assert.equal(w.edgeVowels.end, lastV, `${w.text} 尾边缘元音`);
    }
  });

  test('种子材料检查脚本仍然通过', () => {
    const out = execFileSync(process.execPath, ['tools/check-materials.mjs'], { cwd: root, encoding: 'utf8' });
    assert.match(out, /INPUT_MATERIAL_OK/);
  });

  test('fixtures/sample.json 的公开约定字段保持不变', () => {
    assert.ok(Array.isArray(sample.words) && sample.words.length === 2);
    assert.deepEqual(sample.meter, [0, 1]);
    assert.deepEqual(sample.expectedFirstWordStress, [0]);
  });
});

describe('三组课堂材料与参考值', () => {
  test('恰好包含异读、省音、停顿三个组，每组至少 3 条', () => {
    assert.deepEqual(materials.groups.map((g) => g.id), ['group-variant', 'group-elision', 'group-pause']);
    for (const g of materials.groups) assert.ok(g.lessons.length >= 3, `${g.id} 材料不足`);
  });

  for (const group of materials.groups) {
    for (const lesson of group.lessons) {
      test(`材料 ${lesson.id} 的引用词与参考匹配可复现`, () => {
        for (const wid of lesson.words) assert.ok(index.byId.has(wid), `${lesson.id} 引用未知词 ${wid}`);
        for (const e of lesson.elisions ?? []) {
          const [a, b] = e.betweenWords;
          assert.ok(a >= 0 && a < lesson.words.length && b >= 0 && b < lesson.words.length);
          assert.ok(index.rulesById.has(e.ruleId));
        }
        for (const p of lesson.pauses ?? []) assert.ok(p.afterWord >= 0 && p.afterWord < lesson.words.length);

        const state = lessonToState(lesson, dictionary);
        assert.equal(state.meterId, lesson.meterId);
        const scan = scanState(state, index);
        assert.ok(scan.ok, scan.error);

        const ref = lesson.reference;
        if (ref.bestScore !== undefined) assert.equal(scan.bestScore, ref.bestScore, `${lesson.id} bestScore`);
        if (ref.exact) {
          assert.equal(scan.exactCandidates.length, ref.exact.length, `${lesson.id} 完全匹配组数`);
          const actual = scan.exactCandidates.map((c) =>
            Object.fromEntries(c.assignment.map((a) => [a.wordId, a.readingId])));
          for (const want of ref.exact) {
            assert.ok(actual.some((got) => Object.entries(want).every(([w, r]) => got[w] === r)),
              `${lesson.id} 缺少参考匹配 ${JSON.stringify(want)}；实际 ${JSON.stringify(actual)}`);
          }
        }
        if (ref.best) {
          const actualBest = scan.bestCandidates.map((c) =>
            Object.fromEntries(c.assignment.map((a) => [a.wordId, a.readingId])));
          for (const want of ref.best) {
            assert.ok(actualBest.some((got) => Object.entries(want).every(([w, r]) => got[w] === r)),
              `${lesson.id} 缺少参考最优 ${JSON.stringify(want)}`);
          }
        }
        if (ref.pauseCount !== undefined) assert.equal(scan.pauses.length, ref.pauseCount);
        if (ref.elidedSlots !== undefined) {
          const c0 = scan.candidates[0];
          assert.equal(c0.slots.filter((s) => s.kind === 'merged').length, ref.elidedSlots);
        }
        if (ref.mergedSources) {
          const merged = scan.candidates[0].slots.find((s) => s.kind === 'merged');
          assert.ok(merged, `${lesson.id} 应有省并槽`);
          assert.deepEqual(merged.sources.map((s) => s.wordId), ref.mergedSources[0]);
        }
        if (ref.mismatchAt !== undefined) {
          const best = scan.bestCandidates[0];
          assert.ok(best.mismatches.some((m) => m.index === ref.mismatchAt), `${lesson.id} 偏离位置`);
          const mm = best.mismatches.find((m) => m.index === ref.mismatchAt);
          const slot = best.slots[mm.index];
          assert.ok(slot.sources.some((s) => s.wordId === ref.mismatchSourceWord), `${lesson.id} 偏离来源词`);
        }
        if (ref.crossMeterExact) {
          const switched = scanState(setMeterId(state, ref.crossMeterExact.meterId), index);
          const got = switched.exactCandidates.map((c) =>
            Object.fromEntries(c.assignment.map((a) => [a.wordId, a.readingId])));
          for (const want of ref.crossMeterExact.exact) {
            assert.ok(got.some((g) => Object.entries(want).every(([w, r]) => g[w] === r)),
              `${lesson.id} 跨模板参考失败：${JSON.stringify(got)}`);
          }
        }
      });
    }
  }
});

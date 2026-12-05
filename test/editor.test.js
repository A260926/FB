import test from 'node:test';
import assert from 'node:assert/strict';
import {
  canAdd,
  countRoles,
  insertMorpheme,
  refsToMorphemeString,
  removeMorpheme,
  validateRefs,
} from '../src/editor.js';
import { MAX_AFFIXES } from '../src/engine.js';

const root = (id = 'pan') => ({ role: 'root', entryId: id });
const pref = (id = 'ka') => ({ role: 'prefix', entryId: id });
const suf = (id = 'ba') => ({ role: 'suffix', entryId: id });

test('editor enforces prefix → root → suffix order', () => {
  let refs = insertMorpheme([], 'prefix', 'ka');
  assert.deepEqual(refs, [], 'no prefix before a root exists');

  refs = insertMorpheme([], 'root', 'pan');
  refs = insertMorpheme(refs, 'suffix', 'ba');
  refs = insertMorpheme(refs, 'prefix', 'ka');
  assert.deepEqual(refs, [pref('ka'), root('pan'), suf('ba')]);

  // a second prefix goes closest to the root
  refs = insertMorpheme(refs, 'prefix', 'ma');
  assert.deepEqual(refs, [pref('ka'), pref('ma'), root('pan'), suf('ba')]);

  // suffixes append left to right (the three-affix cap is respected exactly)
  assert.equal(countRoles(refs).affix, 3);
  const full = insertMorpheme(refs, 'suffix', 'ni');
  assert.deepEqual(full, refs, 'fourth affix is rejected at the cap');

  const twoAffixes = [pref('ka'), root('pan'), suf('ba')];
  assert.deepEqual(insertMorpheme(twoAffixes, 'suffix', 'ni'), [
    pref('ka'),
    root('pan'),
    suf('ba'),
    suf('ni'),
  ]);
});

test('editor caps the affix count at MAX_AFFIXES', () => {
  let refs = [root('pan')];
  refs = insertMorpheme(refs, 'prefix', 'ka');
  refs = insertMorpheme(refs, 'prefix', 'ma');
  refs = insertMorpheme(refs, 'suffix', 'ba');
  assert.deepEqual(countRoles(refs), { prefix: 2, root: 1, suffix: 1, affix: 3 });
  const capped = insertMorpheme(refs, 'suffix', 'ni');
  assert.deepEqual(capped, refs, 'fourth affix is rejected');
  assert.equal(canAdd(refs, 'suffix'), false);
  assert.equal(canAdd(refs, 'root'), false);
});

test('editor replaces an existing root instead of duplicating it', () => {
  const refs = insertMorpheme([pref('ka'), root('pan'), suf('ba')], 'root', 'pam');
  assert.deepEqual(refs, [pref('ka'), root('pam'), suf('ba')]);
  assert.equal(countRoles(refs).root, 1);
});

test('editor removal and validation', () => {
  const refs = [pref('ka'), root('pan'), suf('ba')];
  assert.deepEqual(removeMorpheme(refs, 0), [root('pan'), suf('ba')]);
  assert.deepEqual(removeMorpheme(refs, 99), refs);
  assert.equal(validateRefs(refs), null);
  assert.equal(validateRefs([]), '请先选择一个词根。');
  assert.equal(validateRefs([pref('ka'), suf('ba')]), '词素序列必须恰好包含一个词根（当前 0 个）。');
  assert.equal(
    validateRefs([pref('ka'), root('pan'), suf('ba'), suf('ni'), suf('sa'), suf('ku')]),
    `词缀最多 ${MAX_AFFIXES} 个（当前 5 个）。`,
  );
  // order violations cannot be produced by the editor, but validation catches
  // hand-built refs too.
  assert.equal(validateRefs([suf('ba'), root('pan')]), '词根前的词素必须是前缀。');
  assert.equal(validateRefs([root('pan'), pref('ka')]), '词根后的词素必须是后缀。');
});

test('morpheme string rendering uses dictionary forms', () => {
  const forms = { ka: 'ka', pan: 'pan', ba: 'ba' };
  const text = refsToMorphemeString([pref('ka'), root('pan'), suf('ba')], (ref) => forms[ref.entryId]);
  assert.equal(text, 'ka+pan+ba');
});

/**
 * Tests for the Savi morphology engine and the shipped practice materials.
 *
 * Run with: npm test   (or: node --test)
 *
 * The tests deliberately rebuild expected values with the public fixtures and
 * the rule engine only; they do not read any cached analysis.
 */
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import {
  MAX_AFFIXES,
  MorphologyError,
  analyze,
  applyRules,
  buildInitialSegments,
  charTokens,
  enumerateMorphemeSequences,
  filterAnalysesByRoot,
  findEntry,
  generate,
  generateFromString,
  parseMorphemeString,
  resolveMorphemes,
  surfaceOf,
  tokenizeRule,
  uniqueRoots,
} from '../src/engine.js';

const savi = JSON.parse(await readFile(new URL('../data/savi.json', import.meta.url), 'utf8'));
const sample = JSON.parse(await readFile(new URL('../fixtures/sample.json', import.meta.url), 'utf8'));

const roleOf = (id) =>
  savi.prefixes.some((e) => e.id === id) ? 'prefix' : savi.suffixes.some((e) => e.id === id) ? 'suffix' : 'root';
const refsOf = (ids) => ids.map((id) => ({ role: roleOf(id), entryId: id }));

function morphemeIds(analysis) {
  return analysis.morphemes.map((m) => m.entryId);
}

function sortedIds(analyses) {
  return analyses.map((a) => morphemeIds(a).join('+')).sort();
}

/* ------------------------------------------------------------------ */
/* Other rule shapes                                                   */
/* ------------------------------------------------------------------ */

test('metathesis keeps the identity of the moved characters', () => {
  const data = {
    roots: [{ id: 'kita', form: 'kita' }],
    prefixes: [],
    suffixes: [{ id: 'a', form: 'a' }],
    rules: [{ id: 'swap', find: 'ta', replace: 'at' }],
  };
  const generated = generate(data, [{ role: 'root', entryId: 'kita' }, { role: 'suffix', entryId: 'a' }]);
  assert.equal(generated.surface, 'kiata');
  const [k, i, a1, t, suffixA] = generated.finalSegments;
  assert.equal(k.char, 'k');
  assert.equal(i.char, 'i');
  assert.equal(a1.char, 'a');
  assert.equal(a1.morphemeId, 'kita');
  assert.equal(a1.charIndex, 3);
  assert.equal(t.char, 't');
  assert.equal(t.morphemeId, 'kita');
  assert.equal(t.charIndex, 2);
  assert.equal(suffixA.morphemeId, 'a');
  assert.equal(suffixA.charIndex, 0);
});

test('insertion marks new characters as rule-inserted while keeping neighbours sourced', () => {
  const data = {
    roots: [{ id: 'kasa', form: 'kasa' }],
    prefixes: [],
    suffixes: [],
    rules: [{ id: 'ep', find: 's', replace: 'sx' }],
  };
  const generated = generate(data, [{ role: 'root', entryId: 'kasa' }]);
  assert.equal(generated.surface, 'kasxa');
  const inserted = generated.finalSegments.find((s) => s.char === 'x');
  assert.ok(inserted);
  assert.equal(inserted.origin, 'inserted');
  assert.equal(inserted.morphemeId, 'kasa');
  assert.equal(inserted.charIndex, null);
  const after = generated.finalSegments[4];
  assert.equal(after.char, 'a');
  assert.equal(after.morphemeId, 'kasa');
  assert.equal(after.charIndex, 3);
});

test('rules apply strictly in the configured order', () => {
  const data = {
    roots: [{ id: 'apa', form: 'apa' }],
    prefixes: [],
    suffixes: [],
    rules: [
      { id: 'first', find: 'p', replace: 'b' },
      { id: 'second', find: 'b', replace: 'v' },
    ],
  };
  const generated = generate(data, [{ role: 'root', entryId: 'apa' }]);
  assert.equal(generated.surface, 'ava');
  assert.ok(generated.steps[0].changed);
  assert.ok(generated.steps[1].changed);
  const reverse = generate({ ...data, rules: [...data.rules].reverse() }, [{ role: 'root', entryId: 'apa' }]);
  assert.equal(reverse.surface, 'aba');
  assert.ok(!reverse.steps[0].changed);
  assert.ok(reverse.steps[1].changed);
});

/* ------------------------------------------------------------------ */
/* Fixture                                                             */
/* ------------------------------------------------------------------ */

test('public fixture generates the documented surface with cross-boundary provenance', () => {
  const data = {
    roots: [{ id: 'pan', form: 'pan' }],
    prefixes: [],
    suffixes: [{ id: 'ba', form: 'ba' }],
    rules: [{ id: 'r1', name: 'sample', find: 'n+b', replace: 'm+b' }],
  };
  const generated = generate(data, [
    { role: 'root', entryId: 'pan' },
    { role: 'suffix', entryId: 'ba' },
  ]);
  assert.equal(generated.surface, sample.expectedSurface);
  const final = generated.finalSegments;
  assert.equal(final.map((s) => s.char).join(''), 'pamba');
  // the rewritten m still belongs to the root and keeps its original index
  assert.equal(final[2].morphemeId, sample.root);
  assert.equal(final[2].charIndex, 2);
  assert.equal(final[2].sourceId, 'lex-0-2');
  assert.equal(final[2].origin, 'changed');
  assert.equal(final[2].char, 'm');
  // the b belongs to the suffix
  assert.equal(final[3].morphemeId, sample.suffix);
  assert.equal(final[3].charIndex, 0);
  assert.equal(final[3].sourceId, 'lex-1-0');
});

/* ------------------------------------------------------------------ */
/* Rule tokenisation                                                   */
/* ------------------------------------------------------------------ */

test('rule tokeniser accepts the boundary mark only between characters', () => {
  const tokens = tokenizeRule('n+b');
  assert.deepEqual(
    tokens.map((t) => t.type),
    ['char', 'boundary', 'char'],
  );
  assert.deepEqual(charTokens(tokens).map((t) => t.value), ['n', 'b']);
  assert.throws(() => tokenizeRule('+ab'), MorphologyError);
  assert.throws(() => tokenizeRule('ab+'), MorphologyError);
  assert.throws(() => tokenizeRule('a++b'), MorphologyError);
  assert.throws(() => tokenizeRule('+'), MorphologyError);
  assert.throws(() => tokenizeRule(''), MorphologyError);
});

/* ------------------------------------------------------------------ */
/* Provenance                                                          */
/* ------------------------------------------------------------------ */

test('every surface character keeps a morpheme and an original character index', () => {
  const generated = generate(savi, refsOf(['pan', 'ba']));
  for (const segment of generated.finalSegments) {
    assert.ok(segment.morphemeId, `missing morpheme for ${segment.char}`);
    assert.ok(segment.role === 'root' || segment.role === 'prefix' || segment.role === 'suffix');
    if (segment.origin !== 'inserted') {
      assert.equal(typeof segment.charIndex, 'number');
      assert.ok(segment.charIndex >= 0);
    }
  }
  const root = findEntry(savi, 'root', 'pan');
  const suffix = findEntry(savi, 'suffix', 'ba');
  const panChars = Array.from(root.form);
  const baChars = Array.from(suffix.form);
  for (const segment of generated.finalSegments) {
    if (segment.morphemeId === 'pan' && segment.origin !== 'inserted') {
      assert.ok(segment.charIndex < panChars.length);
    }
    if (segment.morphemeId === 'ba' && segment.origin !== 'inserted') {
      assert.ok(segment.charIndex < baChars.length);
    }
  }
});

test('deletion does not shift the source indices of later characters', () => {
  const generated = generate(savi, refsOf(['mera', 'a', 'ni']));
  assert.equal(generated.surface, 'merani');
  // mera keeps its 0..3 indices
  assert.deepEqual(
    generated.finalSegments.slice(0, 4).map((s) => `${s.char}:${s.morphemeId}/${s.charIndex}`),
    ['m:mera/0', 'e:mera/1', 'r:mera/2', 'a:mera/3'],
  );
  // ni keeps 0..1 even though suffix a lost one character
  const niSegments = generated.finalSegments.filter((s) => s.morphemeId === 'ni');
  assert.deepEqual(
    niSegments.map((s) => `${s.char}:${s.charIndex}`),
    ['n:0', 'i:1'],
  );
  const deletionStep = generated.steps.find((step) => step.ruleId === 'r4');
  assert.ok(deletionStep);
  assert.ok(deletionStep.matches.length > 0);
  const deleted = deletionStep.matches.flatMap((m) => m.deletedSegments);
  assert.equal(deleted.length, 1);
  assert.equal(deleted[0].morphemeId, 'a');
  assert.equal(deleted[0].char, 'a');
});

test('a deletion at the very start of a morpheme leaves later suffixes untouched', () => {
  const generated = generate(savi, refsOf(['ma', 'asa', 'ni']));
  assert.equal(generated.surface, 'masani');
  const rootSegments = generated.finalSegments.filter((s) => s.morphemeId === 'asa');
  assert.deepEqual(
    rootSegments.map((s) => `${s.char}:${s.charIndex}`),
    ['s:1', 'a:2'],
  );
  const niSegments = generated.finalSegments.filter((s) => s.morphemeId === 'ni');
  assert.deepEqual(
    niSegments.map((s) => `${s.char}:${s.charIndex}`),
    ['n:0', 'i:1'],
  );
  const step = generated.steps.find((s) => s.ruleId === 'r4');
  assert.equal(step.matches.length, 1);
  assert.equal(step.matches[0].deletedSegments.length, 1);
  assert.equal(step.matches[0].deletedSegments[0].morphemeId, 'asa');
  assert.equal(step.matches[0].deletedSegments[0].charIndex, 0);
});

test('applying rules manually matches generate()', () => {
  const refs = refsOf(['mera', 'a', 'ni']);
  const morphemes = resolveMorphemes(savi, refs);
  const initial = buildInitialSegments(morphemes);
  assert.equal(surfaceOf(initial), 'meraani');
  const { segments } = applyRules(initial, savi.rules);
  assert.equal(surfaceOf(segments), 'merani');
});

/* ------------------------------------------------------------------ */
/* Cross-boundary rules                                                */
/* ------------------------------------------------------------------ */

test('cross-boundary rules only fire where the morpheme actually changes', () => {
  // rule n+b needs a boundary: root tan + suffix ba (n is immediately before the boundary)
  const data = {
    roots: [{ id: 'tan', form: 'tan' }],
    prefixes: [],
    suffixes: [{ id: 'ba', form: 'ba' }],
    rules: [{ id: 'r1', find: 'n+b', replace: 'm+b' }],
  };
  assert.equal(generate(data, [{ role: 'root', entryId: 'tan' }, { role: 'suffix', entryId: 'ba' }]).surface, 'tamba');

  // a root-internal n+b is untouched by a boundary-marked rule
  const internal = {
    roots: [{ id: 'tanb', form: 'tanb' }],
    prefixes: [],
    suffixes: [{ id: 'a', form: 'a' }],
    rules: [{ id: 'r1', find: 'n+b', replace: 'm+b' }],
  };
  assert.equal(generate(internal, [{ role: 'root', entryId: 'tanb' }, { role: 'suffix', entryId: 'a' }]).surface, 'tanba');

  // the same rule without a boundary mark does fire inside a morpheme
  const internalNoBoundary = {
    roots: [{ id: 'tanb', form: 'tanb' }],
    prefixes: [],
    suffixes: [{ id: 'a', form: 'a' }],
    rules: [{ id: 'r1', find: 'nb', replace: 'mb' }],
  };
  assert.equal(generate(internalNoBoundary, [{ role: 'root', entryId: 'tanb' }, { role: 'suffix', entryId: 'a' }]).surface, 'tamba');
});

test('savi cross-boundary practice items keep the documented surfaces', () => {
  for (const item of savi.practice.filter((p) => p.kind === 'cross-boundary' || p.kind === 'deletion')) {
    const generated = generateFromString(savi, item.morphemes.join('+'));
    assert.equal(generated.surface, item.expectedSurface, item.label);
  }
});

/* ------------------------------------------------------------------ */
/* Homographs                                                          */
/* ------------------------------------------------------------------ */

test('homograph surfaces retain all competing analyses', () => {
  for (const item of savi.practice.filter((p) => p.kind === 'homograph')) {
    const result = analyze(savi, item.surface);
    assert.deepEqual(sortedIds(result.analyses), item.expectedAnalyses.map((ids) => ids.join('+')).sort(), item.label);
    assert.equal(result.analyses.length, item.expectedAnalyses.length, item.label);
  }
});

test('pamba has root pan via assimilation and root pam unchanged, both retained', () => {
  const result = analyze(savi, 'pamba');
  const analyses = sortedIds(result.analyses);
  assert.ok(analyses.includes('pan+ba'));
  assert.ok(analyses.includes('pam+ba'));
  const panAnalysis = result.analyses.find((a) => morphemeIds(a).join('+') === 'pan+ba');
  const assimilation = panAnalysis.generation.steps.find((s) => s.ruleId === 'r1');
  assert.ok(assimilation.changed);
  const pamAnalysis = result.analyses.find((a) => morphemeIds(a).join('+') === 'pam+ba');
  assert.ok(pamAnalysis.generation.steps.every((s) => !s.changed));
});

/* ------------------------------------------------------------------ */
/* Independent analysis                                                */
/* ------------------------------------------------------------------ */
test('analysis of an independent surface input is not a generation cache', () => {
  // Never generated during this test: start straight from a surface string.
  const result = analyze(savi, 'tazba');
  assert.ok(result.analyses.length >= 1);
  const analysis = result.analyses[0];
  const independent = generate(savi, refsOf(morphemeIds(analysis)));
  assert.equal(independent.surface, 'tazba');
  assert.equal(independent.surface, analysis.generation.surface);
  // provenance is computed afresh
  assert.equal(analysis.generation.finalSegments.length, 'tazba'.length);
  assert.equal(analysis.generation.finalSegments.map((s) => s.char).join(''), 'tazba');
  // analysing twice from a cold start yields identical candidates and
  // identical provenance; nothing is carried over between calls.
  const again = analyze(savi, 'tazba');
  assert.deepEqual(sortedIds(again.analyses), sortedIds(result.analyses));
  assert.deepEqual(
    again.analyses.map((a) => a.generation.finalSegments.map((s) => `${s.sourceId}|${s.morphemeId}|${s.charIndex}`)),
    result.analyses.map((a) => a.generation.finalSegments.map((s) => `${s.sourceId}|${s.morphemeId}|${s.charIndex}`)),
  );
});

test('a chain of rules still shares one rule semantics between generate and analyze', () => {
  const refs = [
    { role: 'prefix', entryId: 'ka' },
    { role: 'root', entryId: 'pan' },
    { role: 'suffix', entryId: 'ba' },
  ];
  const generated = generate(savi, refs);
  assert.equal(generated.surface, 'kapamba');
  const result = analyze(savi, generated.surface);
  const analysis = result.analyses.find((a) => morphemeIds(a).join('+') === 'ka+pan+ba');
  assert.ok(analysis);
  // rule steps are identical objects by value: same find/replace order
  assert.deepEqual(
    analysis.generation.steps.map((s) => [s.ruleId, s.find, s.replace, s.changed, s.matches.length]),
    generated.steps.map((s) => [s.ruleId, s.find, s.replace, s.changed, s.matches.length]),
  );
  // and the two-but-one segment provenance agrees
  assert.deepEqual(
    analysis.generation.finalSegments.map((s) => `${s.char}:${s.morphemeId}/${s.charIndex}`),
    generated.finalSegments.map((s) => `${s.char}:${s.morphemeId}/${s.charIndex}`),
  );
});

test('analysis agrees with generation for every generated dictionary word', () => {
  const ids = ['pan', 'pam', 'tas', 'ta', 'saku', 'mera', 'nala', 'ruma', 'kita', 'tupu', 'kapan', 'vesa', 'numi'];
  for (const rootId of ids) {
    const generated = generate(savi, [{ role: 'root', entryId: rootId }]);
    const result = analyze(savi, generated.surface);
    const match = result.analyses.find((a) => morphemeIds(a).join('+') === rootId);
    assert.ok(match, `root ${rootId} (${generated.surface}) should analyse back to itself`);
    assert.equal(match.generation.surface, generated.surface);
  }
});

/* ------------------------------------------------------------------ */
/* Locking                                                             */
/* ------------------------------------------------------------------ */

test('locking a root only prunes incompatible paths', () => {
  const result = analyze(savi, 'pamba');
  assert.equal(result.analyses.length, 4);
  assert.deepEqual(
    result.rootOptions.map((r) => r.entryId).sort(),
    ['pam', 'pan'],
  );
  const locked = filterAnalysesByRoot(result.analyses, 'pan');
  assert.equal(locked.length, 2);
  assert.deepEqual(sortedIds(locked), ['pan+ba', 'pan+ba+a']);
  // the surviving analysis objects are unchanged, same rule semantics
  for (const analysis of locked) {
    assert.equal(analysis.surface, 'pamba');
    assert.equal(analysis.generation.surface, 'pamba');
    assert.equal(analysis.generation.steps.length, savi.rules.length);
  }
  // locking an unrelated root yields no candidates, not invented ones
  assert.deepEqual(filterAnalysesByRoot(result.analyses, 'ruma'), []);
});

test('lock to one root keeps every compatible morpheme combination', () => {
  const result = analyze(savi, 'tasa');
  assert.equal(result.analyses.length, 4);
  const locked = filterAnalysesByRoot(result.analyses, 'ta');
  assert.equal(locked.length, 3);
  assert.deepEqual(sortedIds(locked), ['ta+a+sa', 'ta+sa', 'ta+sa+a']);
  assert.equal(filterAnalysesByRoot(result.analyses, 'tas').length, 1);
  assert.deepEqual(
    uniqueRoots(result.analyses).map((r) => r.entryId).sort(),
    ['ta', 'tas'],
  );
});

/* ------------------------------------------------------------------ */
/* Limits                                                              */
/* ------------------------------------------------------------------ */
test('enumerated search space is finite and bounded to three affixes', () => {
  let count = 0;
  for (const _ of enumerateMorphemeSequences(savi)) count += 1;
  assert.ok(count > 0);
  const expected = expectedSequenceCount(savi.roots.length, savi.prefixes.length, savi.suffixes.length, MAX_AFFIXES);
  assert.equal(count, expected);

  for (const refs of enumerateMorphemeSequences(savi)) {
    assert.equal(refs.filter((r) => r.role === 'root').length, 1);
    assert.ok(refs.filter((r) => r.role !== 'root').length <= MAX_AFFIXES);
    const rootIndex = refs.findIndex((r) => r.role === 'root');
    for (let i = 0; i < rootIndex; i += 1) assert.equal(refs[i].role, 'prefix');
    for (let i = rootIndex + 1; i < refs.length; i += 1) assert.equal(refs[i].role, 'suffix');
  }
});

/** Independent count: roots × number of ordered prefix/suffix pairs within the cap. */
function expectedSequenceCount(rootCount, prefixCount, suffixCount, cap) {
  let pairs = 0;
  for (let p = 0; p <= cap && p <= prefixCount; p += 1) {
    for (let s = 0; s <= cap - p && s <= suffixCount; s += 1) {
      pairs += permutations(prefixCount, p) * permutations(suffixCount, s);
    }
  }
  return rootCount * pairs;
}

function permutations(n, k) {
  let total = 1;
  for (let i = 0; i < k; i += 1) total *= n - i;
  return total;
}

test('analysis rejects impossible inputs cleanly', () => {
  const result = analyze(savi, '');
  assert.deepEqual(result.analyses, []);
  assert.equal(result.searched, 0);
  const tooMany = refsOf(['ka', 'ma', 'pan', 'ba', 'ni']);
  assert.throws(() => generate(savi, tooMany), MorphologyError);
  assert.throws(() => generate(savi, [{ role: 'root', entryId: 'pan' }, { role: 'prefix', entryId: 'ka' }]), MorphologyError);
  assert.throws(() => parseMorphemeString(savi, 'ka+pan+nope'), MorphologyError);
});
/**
 * Savi morphology engine
 *
 * A surface form is built from morphemes (prefixes, one root, suffixes) and
 * then passed through an ordered list of rewrite rules. Every character
 * carries stable provenance: the morpheme it came from and its original
 * character index inside that morpheme. Rules may replace or delete
 * characters, or insert new ones, without ever renumbering the provenance
 * of untouched characters.
 */

export const MAX_AFFIXES = 3;
export const DEFAULT_SEARCH_LIMIT = 50000;
export const BOUNDARY_MARK = '+';

export class MorphologyError extends Error {
  constructor(message) {
    super(message);
    this.name = 'MorphologyError';
  }
}

/* ------------------------------------------------------------------ */
/* Rule tokenisation                                                   */
/* ------------------------------------------------------------------ */

/**
 * Split a rule string into character and boundary tokens.
 * The boundary mark `+` is zero-width and may only occur between two
 * characters.
 */
export function tokenizeRule(text, { kind = 'find' } = {}) {
  if (typeof text !== 'string') {
    throw new MorphologyError(`规则${kind === 'find' ? '匹配' : '替换'}串必须是字符串`);
  }
  const tokens = [];
  for (const ch of Array.from(text)) {
    if (ch === BOUNDARY_MARK) tokens.push({ type: 'boundary' });
    else tokens.push({ type: 'char', value: ch });
  }
  if (kind === 'find') {
    if (!tokens.some((t) => t.type === 'char')) {
      throw new MorphologyError('匹配串不能为空');
    }
    if (tokens[0].type === 'boundary' || tokens[tokens.length - 1].type === 'boundary') {
      throw new MorphologyError('匹配串的边界符 + 必须位于两个字符之间');
    }
    for (let i = 1; i < tokens.length; i += 1) {
      if (tokens[i].type === 'boundary' && tokens[i - 1].type === 'boundary') {
        throw new MorphologyError('匹配串不能包含连续的边界符 ++');
      }
    }
  } else {
    if (tokens[0]?.type === 'boundary' || tokens[tokens.length - 1]?.type === 'boundary') {
      throw new MorphologyError('替换串的边界符 + 必须位于两个字符之间');
    }
    for (let i = 1; i < tokens.length; i += 1) {
      if (tokens[i].type === 'boundary' && tokens[i - 1].type === 'boundary') {
        throw new MorphologyError('替换串不能包含连续的边界符 ++');
      }
    }
  }
  return tokens;
}

export function charTokens(tokens) {
  return tokens.filter((t) => t.type === 'char');
}

/* ------------------------------------------------------------------ */
/* Dictionary helpers                                                  */
/* ------------------------------------------------------------------ */

export function findEntry(data, role, id) {
  const list =
    role === 'root' ? data.roots : role === 'prefix' ? data.prefixes : role === 'suffix' ? data.suffixes : null;
  if (!list) throw new MorphologyError(`未知词素角色：${role}`);
  return list.find((entry) => entry.id === id) ?? null;
}

export function resolveMorphemes(data, refs) {
  if (!Array.isArray(refs) || refs.length === 0) {
    throw new MorphologyError('词素序列不能为空');
  }
  const rootCount = refs.filter((r) => r.role === 'root').length;
  if (rootCount !== 1) throw new MorphologyError(`词素序列必须恰好包含一个词根（当前 ${rootCount} 个）`);
  const affixCount = refs.length - 1;
  const maxAffixes = Math.min(MAX_AFFIXES, Number(data.maxAffixes ?? MAX_AFFIXES));
  if (affixCount > maxAffixes) {
    throw new MorphologyError(`词缀最多 ${maxAffixes} 个（当前 ${affixCount} 个）`);
  }
  const rootIndex = refs.findIndex((r) => r.role === 'root');
  for (let i = 0; i < rootIndex; i += 1) {
    if (refs[i].role !== 'prefix') throw new MorphologyError('词根前的词素必须是前缀');
  }
  for (let i = rootIndex + 1; i < refs.length; i += 1) {
    if (refs[i].role !== 'suffix') throw new MorphologyError('词根后的词素必须是后缀');
  }
  return refs.map((ref, index) => {
    const entry = findEntry(data, ref.role, ref.entryId);
    if (!entry) throw new MorphologyError(`词典中没有该${ref.role}：${ref.entryId}`);
    if (!entry.form) throw new MorphologyError(`词素 ${entry.id} 缺少形式`);
    return {
      role: ref.role,
      entryId: entry.id,
      form: entry.form,
      gloss: entry.gloss,
      pos: entry.pos ?? null,
      index,
      key: `${index}:${ref.role}:${entry.id}`,
    };
  });
}

/* ------------------------------------------------------------------ */
/* Initial sequence                                                    */
/* ------------------------------------------------------------------ */

export function buildInitialSegments(morphemes) {
  const segments = [];
  for (let mi = 0; mi < morphemes.length; mi += 1) {
    const morpheme = morphemes[mi];
    const chars = Array.from(morpheme.form);
    for (let ci = 0; ci < chars.length; ci += 1) {
      const id = `lex-${mi}-${ci}`;
      segments.push({
        id,
        char: chars[ci],
        morphemeKey: morpheme.key,
        morphemeIndex: mi,
        morphemeId: morpheme.entryId,
        role: morpheme.role,
        gloss: morpheme.gloss,
        charIndex: ci,
        sourceId: null,
        sourceChar: chars[ci],
        origin: 'lexeme',
        inserted: false,
        ruleId: null,
        history: [{ stage: 'lexeme', id, char: chars[ci] }],
      });
    }
  }
  return segments;
}

/* ------------------------------------------------------------------ */
/* Rule matching                                                       */
/* ------------------------------------------------------------------ */

function matchAt(sequence, start, tokens) {
  let j = start;
  const patternChars = [];
  for (let t = 0; t < tokens.length; t += 1) {
    const token = tokens[t];
    if (token.type === 'boundary') {
      // A zero-width boundary in the pattern must coincide with an actual
      // change of morpheme between the characters on either side.
      if (j <= start || j >= sequence.length) return null;
      if (sequence[j - 1].morphemeKey === sequence[j].morphemeKey) return null;
    } else {
      if (j >= sequence.length) return null;
      if (sequence[j].char !== token.value) return null;
      patternChars.push({ index: j, segment: sequence[j] });
      j += 1;
    }
  }
  return { start, end: j, patternChars };
}

/**
 * Align replacement characters with matched pattern characters.
 *
 * The preferred alignment is a longest common subsequence, which naturally
 * treats a metathesis (ab → ba) as moving the same characters rather than as
 * two substitutions. Pure substitutions (n → m) have no common characters,
 * so for equal-length replacements that share no common subsequence we fall
 * back to a positional one-for-one alignment: each replacement keeps the
 * identity of the character it replaces. Unequal lengths always use the
 * common subsequence, so an insertion or deletion never shifts the
 * provenance of untouched characters.
 */
function alignReplacement(patternChars, replacementChars) {
  const n = patternChars.length;
  const m = replacementChars.length;
  if (n === 0 || m === 0) return [];

  // Classic LCS. Rule strings are very short, so O(n*m) is fine.
  const dp = Array.from({ length: n + 1 }, () => Array(m + 1).fill(0));
  for (let i = n - 1; i >= 0; i -= 1) {
    for (let j = m - 1; j >= 0; j -= 1) {
      dp[i][j] =
        patternChars[i].segment.char === replacementChars[j].value
          ? dp[i + 1][j + 1] + 1
          : Math.max(dp[i + 1][j], dp[i][j + 1]);
    }
  }
  const pairs = [];
  let i = 0;
  let j = 0;
  while (i < n && j < m) {
    if (patternChars[i].segment.char === replacementChars[j].value) {
      pairs.push([i, j]);
      i += 1;
      j += 1;
    } else if (dp[i + 1][j] >= dp[i][j + 1]) {
      i += 1;
    } else {
      j += 1;
    }
  }

  if (m === n) {
    if (pairs.length < m) {
      // Either a true substitution (n → m) or a metathesis (ta → at). Both
      // keep one-for-one identity. If the two strings use the same multiset
      // of characters, match equal characters (moved characters keep their
      // source); otherwise align positionally.
      const sameMultiset = [...patternChars.map((p) => p.segment.char)].sort().join('') ===
        [...replacementChars.map((r) => r.value)].sort().join('');
      if (!sameMultiset) {
        return Array.from({ length: n }, (_, k) => [k, k]);
      }
      const pairsByChar = [];
      const used = new Set();
      for (let r = 0; r < m; r += 1) {
        for (let p = 0; p < n; p += 1) {
          if (!used.has(p) && patternChars[p].segment.char === replacementChars[r].value) {
            used.add(p);
            pairsByChar.push([p, r]);
            break;
          }
        }
      }
      if (pairsByChar.length === m) return pairsByChar.sort((x, y) => x[1] - y[1]);
      return Array.from({ length: n }, (_, k) => [k, k]);
    }
  }
  return pairs;
}

function materializeReplacement(sequence, match, rule, matchOrdinal, ruleIndex) {
  const replacementChars = charTokens(rule.replaceTokens);
  const patternChars = match.patternChars;
  const pairs = alignReplacement(patternChars, replacementChars);
  const replToPattern = new Map(pairs.map(([p, r]) => [r, p]));
  const alignedReplacementIndices = pairs.map(([, r]) => r);
  const mappedPatternIndices = new Set(pairs.map(([p]) => p));

  const nearestAligned = (replIndex) => {
    let bestPrev = -1;
    let bestNext = -1;
    for (const r of alignedReplacementIndices) {
      if (r < replIndex) bestPrev = r;
      else if (r > replIndex && bestNext === -1) bestNext = r;
    }
    return bestPrev !== -1 ? bestPrev : bestNext;
  };

  const outputSegments = [];
  for (let k = 0; k < replacementChars.length; k += 1) {
    const value = replacementChars[k].value;
    let sourceSegment;
    let aligned = false;
    if (replToPattern.has(k)) {
      sourceSegment = patternChars[replToPattern.get(k)].segment;
      aligned = true;
    } else {
      const nearest = nearestAligned(k);
      if (nearest !== -1) sourceSegment = patternChars[replToPattern.get(nearest)].segment;
      else sourceSegment = patternChars[0].segment;
    }
    const id = `r${ruleIndex}-m${matchOrdinal}-c${k}`;
    outputSegments.push({
      id,
      char: value,
      morphemeKey: sourceSegment.morphemeKey,
      morphemeIndex: sourceSegment.morphemeIndex,
      morphemeId: sourceSegment.morphemeId,
      role: sourceSegment.role,
      gloss: sourceSegment.gloss,
      charIndex: aligned ? sourceSegment.charIndex : null,
      sourceId: sourceSegment.id,
      sourceChar: sourceSegment.char,
      origin: aligned ? (sourceSegment.char === value ? 'preserved' : 'changed') : 'inserted',
      inserted: aligned ? sourceSegment.inserted === true : true,
      ruleId: rule.id,
      history: [
        ...(sourceSegment.history ?? []),
        { stage: `rule:${rule.id}`, id, char: value },
      ],
    });
  }

  const deletedSegments = patternChars
    .filter((_, pIndex) => !mappedPatternIndices.has(pIndex))
    .map((pc) => pc.segment);

  return {
    outputSegments,
    deletedSegments,
    insertedSegments: outputSegments.filter((s) => s.origin === 'inserted'),
    pairs,
  };
}

/**
 * Apply every rule once, in order, scanning left to right. Matches are
 * non-overlapping within a rule pass; the output of one rule is the input of
 * the next. No rule is re-applied to its own output.
 */
export function applyRules(initialSegments, rules) {
  const prepared = rules.map((rule, index) => ({
    ...rule,
    index,
    findTokens: tokenizeRule(rule.find, { kind: 'find' }),
    replaceTokens: tokenizeRule(rule.replace, { kind: 'replace' }),
  }));
  for (const rule of prepared) {
    if (charTokens(rule.replaceTokens).length === 0) {
      throw new MorphologyError(`规则 ${rule.id} 的替换串不能为空`);
    }
  }

  let sequence = initialSegments.slice();
  const steps = [];

  for (const rule of prepared) {
    const before = sequence;
    const after = [];
    const matches = [];
    let i = 0;
    let matchOrdinal = 0;
    while (i < sequence.length) {
      const match = matchAt(sequence, i, rule.findTokens);
      if (!match) {
        after.push(sequence[i]);
        i += 1;
        continue;
      }
      const built = materializeReplacement(sequence, match, rule, matchOrdinal, rule.index);
      after.push(...built.outputSegments);
      matches.push({
        ruleId: rule.id,
        start: match.start,
        end: match.end,
        find: rule.find,
        replace: rule.replace,
        patternSegments: match.patternChars.map((pc) => pc.segment),
        outputSegments: built.outputSegments,
        deletedSegments: built.deletedSegments,
        insertedSegments: built.insertedSegments,
        mapping: built.outputSegments.map((s) => ({
          outputId: s.id,
          sourceId: s.sourceId,
          morphemeId: s.morphemeId,
          charIndex: s.charIndex,
          origin: s.origin,
        })),
      });
      matchOrdinal += 1;
      i = match.end;
    }
    sequence = after;
    steps.push({
      ruleId: rule.id,
      ruleName: rule.name,
      ruleIndex: rule.index,
      find: rule.find,
      replace: rule.replace,
      description: rule.description ?? '',
      before,
      after,
      matches,
      changed: matches.length > 0,
    });
  }

  return { segments: sequence, steps };
}

export function surfaceOf(segments) {
  return segments.map((s) => s.char).join('');
}

/* ------------------------------------------------------------------ */
/* Generation                                                          */
/* ------------------------------------------------------------------ */

export function generate(data, refs) {
  const morphemes = resolveMorphemes(data, refs);
  const initialSegments = buildInitialSegments(morphemes);
  const { segments, steps } = applyRules(initialSegments, data.rules ?? []);
  return {
    surface: surfaceOf(segments),
    morphemes,
    initialSegments,
    steps,
    finalSegments: segments,
    affixCount: morphemes.length - 1,
    root: morphemes.find((m) => m.role === 'root'),
    prefixes: morphemes.filter((m) => m.role === 'prefix'),
    suffixes: morphemes.filter((m) => m.role === 'suffix'),
  };
}

export function parseMorphemeString(data, text) {
  const parts = String(text ?? '')
    .split(BOUNDARY_MARK)
    .map((part) => part.trim())
    .filter(Boolean);
  if (parts.length === 0) throw new MorphologyError('请输入词素串，例如 ka+pan+ba');
  const refs = parts.map((part) => {
    const matches = [];
    for (const [role, list] of [
      ['root', data.roots],
      ['prefix', data.prefixes],
      ['suffix', data.suffixes],
    ]) {
      for (const entry of list) {
        if (entry.form === part || entry.id === part) matches.push({ role, entryId: entry.id });
      }
    }
    if (matches.length === 0) throw new MorphologyError(`词典中没有词素「${part}」`);
    if (matches.length > 1) throw new MorphologyError(`词素「${part}」在词典中有多种角色，请检查词典`);
    return matches[0];
  });
  // Validate the shape up front so the editor never holds an un-generatable
  // ref list. resolveMorphemes repeats these checks for direct API use.
  const rootIndex = refs.findIndex((ref) => ref.role === 'root');
  const rootCount = refs.filter((ref) => ref.role === 'root').length;
  if (rootCount !== 1) throw new MorphologyError('词素串必须恰好包含一个词根');
  const cap = Math.min(MAX_AFFIXES, Number(data.maxAffixes ?? MAX_AFFIXES));
  if (refs.length - 1 > cap) throw new MorphologyError(`词缀最多 ${cap} 个`);
  for (let i = 0; i < refs.length; i += 1) {
    if (i < rootIndex && refs[i].role !== 'prefix') throw new MorphologyError('词根前的词素必须是前缀');
    if (i > rootIndex && refs[i].role !== 'suffix') throw new MorphologyError('词根后的词素必须是后缀');
  }
  return refs;
}

export function generateFromString(data, text) {
  return generate(data, parseMorphemeString(data, text));
}

/* ------------------------------------------------------------------ */
/* Finite enumeration and analysis                                     */
/* ------------------------------------------------------------------ */

/** All ordered subsets of `items` with at most `max` members. */
function orderedSubsets(items, max) {
  const results = [];
  const used = new Set();
  const visit = (current) => {
    results.push(current.slice());
    if (current.length === max) return;
    for (let i = 0; i < items.length; i += 1) {
      if (used.has(i)) continue;
      used.add(i);
      current.push(items[i]);
      visit(current);
      current.pop();
      used.delete(i);
    }
  };
  visit([]);
  return results;
}

export function* enumerateMorphemeSequences(data, maxAffixes = MAX_AFFIXES) {
  const cap = Math.min(MAX_AFFIXES, maxAffixes, Number(data.maxAffixes ?? MAX_AFFIXES));
  const prefixSequences = orderedSubsets(data.prefixes ?? [], cap);
  const suffixSequences = orderedSubsets(data.suffixes ?? [], cap);
  for (const root of data.roots ?? []) {
    for (const prefixes of prefixSequences) {
      for (const suffixes of suffixSequences) {
        if (prefixes.length + suffixes.length > cap) continue;
        const refs = [
          ...prefixes.map((entry) => ({ role: 'prefix', entryId: entry.id })),
          { role: 'root', entryId: root.id },
          ...suffixes.map((entry) => ({ role: 'suffix', entryId: entry.id })),
        ];
        yield refs;
      }
    }
  }
}

/**
 * Independently analyse a surface string. Every morpheme sequence within the
 * finite search space (one dictionary root, at most three affixes) is
 * generated with exactly the same rule engine used by `generate`, and every
 * exact match is retained. Nothing is read from a generation cache.
 */
export function analyze(data, surfaceInput, options = {}) {
  const surface = String(surfaceInput ?? '').trim();
  const searchLimit = options.searchLimit ?? DEFAULT_SEARCH_LIMIT;
  const maxAffixes = Math.min(MAX_AFFIXES, Number(options.maxAffixes ?? MAX_AFFIXES), Number(data.maxAffixes ?? MAX_AFFIXES));
  const analyses = [];
  let searched = 0;
  let truncated = false;

  if (surface.length > 0) {
    for (const refs of enumerateMorphemeSequences(data, maxAffixes)) {
      searched += 1;
      if (searched > searchLimit) {
        truncated = true;
        break;
      }
      const generation = generate(data, refs);
      if (generation.surface !== surface) continue;
      const id = generation.morphemes
        .map((m) => `${m.role}:${m.entryId}`)
        .join('+');
      analyses.push({
        id,
        surface,
        root: generation.root,
        prefixes: generation.prefixes,
        suffixes: generation.suffixes,
        affixCount: generation.affixCount,
        morphemes: generation.morphemes,
        generation,
      });
    }
  }

  analyses.sort((a, b) => {
    if (a.affixCount !== b.affixCount) return a.affixCount - b.affixCount;
    return a.id.localeCompare(b.id);
  });

  return {
    surface,
    analyses,
    searched,
    truncated,
    maxAffixes,
    rootOptions: uniqueRoots(analyses),
  };
}

export function uniqueRoots(analyses) {
  const roots = new Map();
  for (const analysis of analyses) {
    if (!roots.has(analysis.root.entryId)) roots.set(analysis.root.entryId, analysis.root);
  }
  return [...roots.values()];
}

/**
 * Size of the finite candidate space: roots × ordered prefix/suffix choices
 * with at most `maxAffixes` affixes in total. Used for the UI's search note.
 */
export function estimateSearchSize(data, maxAffixes = MAX_AFFIXES) {
  const cap = Math.min(MAX_AFFIXES, Number(data.maxAffixes ?? MAX_AFFIXES));
  const prefixCount = data.prefixes?.length ?? 0;
  const suffixCount = data.suffixes?.length ?? 0;
  let pairs = 0;
  for (let p = 0; p <= cap; p += 1) {
    for (let s = 0; s <= cap - p; s += 1) {
      pairs += permutations(prefixCount, p) * permutations(suffixCount, s);
    }
  }
  return (data.roots?.length ?? 0) * pairs;
}

function permutations(n, k) {
  if (k > n) return 0;
  let total = 1;
  for (let i = 0; i < k; i += 1) total *= n - i;
  return total;
}

/**
 * Keep only candidates compatible with the locked root. This is pure pruning:
 * it never regenerates, alters rules, or rewrites a surface.
 */
export function filterAnalysesByRoot(analyses, rootId) {
  if (rootId == null || rootId === '') return analyses.slice();
  return analyses.filter((analysis) => analysis.root.entryId === rootId);
}

/* ------------------------------------------------------------------ */
/* Display helpers                                                     */
/* ------------------------------------------------------------------ */

export function morphemeLabel(morpheme) {
  const roleName = morpheme.role === 'root' ? '词根' : morpheme.role === 'prefix' ? '前缀' : '后缀';
  return `${roleName} ${morpheme.entryId}${morpheme.gloss ? `（${morpheme.gloss}）` : ''}`;
}

export function analysisLabel(analysis) {
  return analysis.morphemes
    .map((m) => {
      const marker = m.role === 'root' ? 'ROOT' : m.role === 'prefix' ? 'PREF' : 'SUF';
      return `${marker}:${m.entryId}`;
    })
    .join(' + ');
}

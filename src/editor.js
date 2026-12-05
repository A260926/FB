/**
 * Pure helpers for the morpheme editor. Keeping the ordering rules here (and
 * out of the DOM code) makes the editor behaviour testable.
 *
 * Canonical order is always: prefixes (in the order chosen), one root, then
 * suffixes (in the order chosen). Clicking a prefix appends it after the
 * existing prefixes (i.e. closest to the root); clicking a suffix appends it
 * at the end.
 */
import { MAX_AFFIXES } from './engine.js';

export function countRoles(refs) {
  return {
    prefix: refs.filter((ref) => ref.role === 'prefix').length,
    root: refs.filter((ref) => ref.role === 'root').length,
    suffix: refs.filter((ref) => ref.role === 'suffix').length,
    affix: refs.filter((ref) => ref.role !== 'root').length,
  };
}

export function insertMorpheme(refs, role, entryId, maxAffixes = MAX_AFFIXES) {
  const next = refs.map((ref) => ({ ...ref }));
  const counts = countRoles(next);
  if (role === 'root') {
    if (counts.root > 0) {
      const index = next.findIndex((ref) => ref.role === 'root');
      next[index] = { role, entryId };
      return next;
    }
    next.splice(counts.prefix, 0, { role, entryId });
    return next;
  }
  if (role !== 'prefix' && role !== 'suffix') return next;
  if (counts.affix >= maxAffixes) return next;
  if (counts.root === 0) return next;
  if (role === 'prefix') {
    next.splice(counts.prefix, 0, { role, entryId });
  } else {
    next.push({ role, entryId });
  }
  return next;
}

export function removeMorpheme(refs, index) {
  if (index < 0 || index >= refs.length) return refs.map((ref) => ({ ...ref }));
  const next = refs.map((ref) => ({ ...ref }));
  next.splice(index, 1);
  return next;
}

export function canAdd(refs, role, maxAffixes = MAX_AFFIXES) {
  const counts = countRoles(refs);
  if (role === 'root') return counts.root === 0;
  if (role === 'prefix' || role === 'suffix') {
    return counts.root > 0 && counts.affix < maxAffixes;
  }
  return false;
}

/** Validate the canonical shape and return a human-readable problem, or null. */
export function validateRefs(refs, maxAffixes = MAX_AFFIXES) {
  const counts = countRoles(refs);
  if (refs.length === 0) return '请先选择一个词根。';
  if (counts.root !== 1) return `词素序列必须恰好包含一个词根（当前 ${counts.root} 个）。`;
  if (counts.affix > maxAffixes) return `词缀最多 ${maxAffixes} 个（当前 ${counts.affix} 个）。`;
  const rootIndex = refs.findIndex((ref) => ref.role === 'root');
  for (let i = 0; i < rootIndex; i += 1) {
    if (refs[i].role !== 'prefix') return '词根前的词素必须是前缀。';
  }
  for (let i = rootIndex + 1; i < refs.length; i += 1) {
    if (refs[i].role !== 'suffix') return '词根后的词素必须是后缀。';
  }
  return null;
}

/** Convert refs to the display morpheme string using the dictionary forms. */
export function refsToMorphemeString(refs, formOf) {
  return refs.map((ref) => formOf(ref)).join('+');
}

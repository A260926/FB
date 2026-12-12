use crate::common::{grapheme_clusters, FastVec, ScoreMatrix};
use ahash::AHashMap;
use std::cmp;
use std::hash::{Hash, Hasher};

/// Number of slots in the stack-backed position table. The dedup workload
/// only compares short names (a handful of distinct graphemes per side) and
/// even 40-50 character addresses stay far below this; the table therefore
/// performs no heap allocation on the measured batch. Inputs longer than the
/// safe load factor transparently use a heap map instead.
const POS_TABLE_SLOTS: usize = 256;
const POS_TABLE_STACK_LIMIT: usize = 224;

/// Tiny deterministic FNV-1a hasher; only used to choose probe slots, the
/// table always resolves collisions by equality so results are unaffected.
struct FnvHasher(u64);

impl FnvHasher {
    fn new() -> Self {
        FnvHasher(0xcbf2_9ce4_8422_2325)
    }
}

impl Hasher for FnvHasher {
    fn finish(&self) -> u64 {
        self.0
    }
    fn write(&mut self, bytes: &[u8]) {
        for b in bytes {
            self.0 ^= *b as u64;
            self.0 = self.0.wrapping_mul(0x0000_0100_0000_01b3);
        }
    }
}

/// Open-addressing last-position table stored on the stack. Keys are
/// references into the first string's vector.
struct StackPos<'a, T: Hash + Eq> {
    keys: [Option<&'a T>; POS_TABLE_SLOTS],
    vals: [usize; POS_TABLE_SLOTS],
    used: [bool; POS_TABLE_SLOTS],
}

impl<'a, T: Hash + Eq> StackPos<'a, T> {
    fn new() -> Self {
        Self {
            keys: [None; POS_TABLE_SLOTS],
            vals: [0; POS_TABLE_SLOTS],
            used: [false; POS_TABLE_SLOTS],
        }
    }

    fn slot_for(key: &T) -> usize {
        let mut hasher = FnvHasher::new();
        key.hash(&mut hasher);
        (hasher.finish() as usize) % POS_TABLE_SLOTS
    }

    fn get(&self, key: &T) -> usize {
        let mut p = Self::slot_for(key);
        for _ in 0..POS_TABLE_SLOTS {
            if !self.used[p] {
                return 0;
            }
            if let Some(stored) = self.keys[p] {
                if stored == key {
                    return self.vals[p];
                }
            }
            p = (p + 1) % POS_TABLE_SLOTS;
        }
        0
    }

    /// Insert or overwrite; returns `false` only if the table is full (which
    /// cannot happen while the caller respects [`POS_TABLE_STACK_LIMIT`]).
    fn insert(&mut self, key: &'a T, pos: usize) -> bool {
        let mut p = Self::slot_for(key);
        for _ in 0..POS_TABLE_SLOTS {
            if !self.used[p] {
                self.used[p] = true;
                self.keys[p] = Some(key);
                self.vals[p] = pos;
                return true;
            }
            if let Some(stored) = self.keys[p] {
                if stored == key {
                    self.vals[p] = pos;
                    return true;
                }
            }
            p = (p + 1) % POS_TABLE_SLOTS;
        }
        false
    }
}

/// Last-position map for Damerau-Levenshtein transpositions.
///
/// The original implementation used an `AHashMap` plus `defaultdict`-style
/// side insertions of every lookup key with value 0; those zero entries never
/// influence the result (a character absent from the first string has last
/// position 0), so storing only the first string's positions is equivalent.
/// For workload-sized inputs the table lives entirely on the stack; very large
/// inputs fall back to the heap map to keep semantics for arbitrary Unicode.
enum PosTable<'a, T: Hash + Eq> {
    Stack(StackPos<'a, T>),
    Heap(AHashMap<&'a T, usize>),
}

impl<'a, T: Hash + Eq> PosTable<'a, T> {
    fn for_len(len1: usize) -> Self {
        if len1 <= POS_TABLE_STACK_LIMIT {
            PosTable::Stack(StackPos::new())
        } else {
            PosTable::Heap(AHashMap::with_capacity(len1))
        }
    }

    fn get(&self, key: &T) -> usize {
        match self {
            PosTable::Stack(table) => table.get(key),
            PosTable::Heap(map) => map.get(key).copied().unwrap_or(0),
        }
    }

    fn insert(&mut self, key: &'a T, pos: usize) {
        match self {
            PosTable::Stack(table) => {
                if !table.insert(key, pos) {
                    // Defensive fallback for an unexpectedly full stack table.
                    let mut heap = AHashMap::with_capacity(POS_TABLE_SLOTS);
                    for p in 0..POS_TABLE_SLOTS {
                        if table.used[p] {
                            if let Some(k) = table.keys[p] {
                                heap.insert(k, table.vals[p]);
                            }
                        }
                    }
                    heap.insert(key, pos);
                    *self = PosTable::Heap(heap);
                }
            }
            PosTable::Heap(map) => {
                map.insert(key, pos);
            }
        }
    }
}

pub fn vec_levenshtein_distance<T: PartialEq>(v1: &FastVec<T>, v2: &FastVec<T>) -> usize {
    let rows = v1.len() + 1;
    let cols = v2.len() + 1;

    if rows == 1 {
        return cols - 1;
    } else if cols == 1 {
        return rows - 1;
    }

    // Rolling-row dynamic programming. Only the previous and current rows are
    // needed; both buffers are reused across iterations (and stay inline for
    // the short strings in the workload), instead of cloning the previous row
    // and allocating a fresh zeroed row on every pass.
    let mut prev: FastVec<usize> = (0..cols).collect();
    let mut cur: FastVec<usize> = FastVec::new();
    cur.resize(cols, 0);

    for r in 1..rows {
        cur[0] = r;
        for c in 1..cols {
            // deletion cost or insertion cost
            let del_or_ins = cmp::min(prev[c] + 1, cur[c - 1] + 1);
            let edit = prev[c - 1] + (if v1[r - 1] == v2[c - 1] { 0 } else { 1 });
            cur[c] = cmp::min(del_or_ins, edit);
        }
        std::mem::swap(&mut prev, &mut cur);
    }

    // last element of bottom row
    prev[cols - 1]
}

pub fn vec_damerau_levenshtein_distance<T: Eq + Hash>(
    v1: &FastVec<T>,
    v2: &FastVec<T>,
) -> usize {
    let len1 = v1.len();
    let len2 = v2.len();
    let infinite = len1 + len2;

    let mut item_position = PosTable::for_len(len1);

    // distance matrix
    // try using a flat array instead of a 2d vec for speed; the fixed-size
    // inline storage removes the per-call heap allocation for workload-sized
    // strings and falls back to a heap Vec for larger matrices.
    let mut score: ScoreMatrix = ScoreMatrix::new();
    score.resize((len1 + 2) * (len2 + 2), 0);
    let idx = |i: usize, j: usize| (len2 + 2) * i + j;

    score[0] = infinite;
    for i in 0..=len1 {
        score[idx(i + 1, 0)] = infinite;
        score[idx(i + 1, 1)] = i;
    }
    for i in 0..=len2 {
        score[idx(0, i + 1)] = infinite;
        score[idx(1, i + 1)] = i;
    }

    for i in 1..len1 + 1 {
        let mut db = 0;
        for j in 1..len2 + 1 {
            let i1 = item_position.get(&v2[j - 1]);
            let j1 = db;
            let mut cost = 1;
            if v1[i - 1] == v2[j - 1] {
                cost = 0;
                db = j;
            }

            // min of the four options
            score[idx(i + 1, j + 1)] = cmp::min(
                // substitution & insertion
                cmp::min(score[idx(i, j)] + cost, score[idx(i + 1, j)] + 1),
                cmp::min(
                    // deletion & transposition
                    score[idx(i, j + 1)] + 1,
                    score[idx(i1, j1)] + (i - i1 - 1) + 1 + (j - j1 - 1),
                ),
            )
        }
        // store the position of this character for transpositions
        item_position.insert(&v1[i - 1], i);
    }

    score[idx(len1 + 1, len2 + 1)]
}

pub fn levenshtein_distance(s1: &str, s2: &str) -> usize {
    if s1 == s2 {
        return 0;
    }

    let us1 = grapheme_clusters(s1);
    let us2 = grapheme_clusters(s2);

    vec_levenshtein_distance(&us1, &us2)
}

pub fn damerau_levenshtein_distance(s1: &str, s2: &str) -> usize {
    if s1 == s2 {
        return 0;
    }

    let us1 = grapheme_clusters(s1);
    let us2 = grapheme_clusters(s2);

    vec_damerau_levenshtein_distance(&us1, &us2)
}

#[cfg(test)]
mod test {
    use super::*;
    use crate::testutils::testutils;
    #[test]
    fn test_levenshtein() {
        testutils::test_distance_func("testdata/levenshtein.csv", levenshtein_distance);
    }

    #[test]
    fn test_damerau_levenshtein() {
        testutils::test_distance_func(
            "testdata/damerau_levenshtein.csv",
            damerau_levenshtein_distance,
        );
    }
}

use hashbrown::HashMap;

use super::TEXT_TRIGRAMS_SIZE;
use super::Trigram;
use crate::core::LowercaseText;
use crate::utils::is_stop_char;

pub struct TrigramsWithPositions {
    pub(crate) _total_trigrams: u32,
    pub(crate) trigram_positions: HashMap<Trigram, u32>,
}

#[inline]
pub fn get_trigrams_with_positions(text: &LowercaseText) -> TrigramsWithPositions {
    let CountResult {
        total_trigrams,
        trigram_occurances,
    } = count(text);
    let trigram_positions = trigram_occurances_to_positions(trigram_occurances);
    TrigramsWithPositions {
        _total_trigrams: total_trigrams,
        trigram_positions,
    }
}

#[inline]
#[allow(clippy::unnecessary_sort_by)]
fn trigram_occurances_to_positions(
    trigram_occurances: HashMap<Trigram, u32>,
) -> HashMap<Trigram, u32> {
    // Sort in descending order by number of occurrences and trigrams
    let mut count_vec: Vec<_> = trigram_occurances
        .into_iter()
        .map(|(trigram, count)| (count, trigram))
        .collect();
    count_vec.sort_unstable_by(|a, b| b.cmp(a));

    count_vec
        .into_iter()
        .take(TEXT_TRIGRAMS_SIZE) // we're interested only in the first 600 (2 * MAX_TRIGRAM_DISTANCE)
        .enumerate()
        .map(|(i, (_, trigram))| (trigram, i as u32))
        .collect()
}

struct CountResult {
    total_trigrams: u32,
    trigram_occurances: HashMap<Trigram, u32>,
}

#[inline]
fn count(text: &LowercaseText) -> CountResult {
    let hash_capacity = calculate_initial_hash_capacity(text);
    let mut trigram_occurances: HashMap<Trigram, u32> = HashMap::with_capacity(hash_capacity);
    let mut total_trigrams = 0;

    // iterate through the string and count trigrams
    let mut chars_iter = text
        .chars()
        .map(to_trigram_char)
        //.flat_map(char::to_lowercase)
        .chain(Some(' '));
    let mut c1 = ' ';
    // unwrap is safe, because we always chain a space character on the end of the iterator
    let mut c2 = chars_iter.next().unwrap();
    for cur_char in chars_iter {
        let c3 = cur_char;
        if !(c2 == ' ' && (c1 == ' ' || c3 == ' ')) {
            let trigram = Trigram(c1, c2, c3);
            let count = trigram_occurances.entry(trigram).or_insert(0);
            *count += 1;
            total_trigrams += 1;
        }
        c1 = c2;
        c2 = c3;
    }

    CountResult {
        total_trigrams,
        trigram_occurances,
    }
}

// Convert punctuations and digits to a space.
#[inline]
fn to_trigram_char(ch: char) -> char {
    if is_stop_char(ch) { ' ' } else { ch }
}

// In order to improve performance, define the initial capacity for trigrams hash map,
// based on the size of the input text.
#[inline]
fn calculate_initial_hash_capacity(text: &str) -> usize {
    const MAX_INITIAL_HASH_CAPACITY: usize = 2048;

    let len = text.len();
    if len > MAX_INITIAL_HASH_CAPACITY {
        MAX_INITIAL_HASH_CAPACITY
    } else {
        len
    }
}

// ============================================================================
// Allocation-free trigram index for the hot detection path.
//
// A `Trigram` is three Unicode scalar values (each < 2^21), so it packs
// losslessly into a `u64`. For the short messages the service mostly sees,
// all counting and rank tables live in fixed-size stack arrays; unusually
// large/diverse inputs fall back to the original hashbrown pipeline.
// ============================================================================

const PACK_BITS: u32 = 21;
const PACK_MASK: u64 = (1 << PACK_BITS) - 1;
const PACK_THIRD_SHIFT: u32 = PACK_BITS * 2;
const EMPTY_KEY: u64 = u64::MAX;

pub(crate) const STACK_COUNT_CAP: usize = 1024;
pub(crate) const STACK_POS_CAP: usize = 1024;

#[inline]
pub(crate) fn pack_trigram(trigram: Trigram) -> u64 {
    (trigram.0 as u64)
        | ((trigram.1 as u64) << PACK_BITS)
        | ((trigram.2 as u64) << PACK_THIRD_SHIFT)
}

#[inline]
fn unpack_trigram(key: u64) -> Trigram {
    Trigram(
        char::from_u32((key & PACK_MASK) as u32).expect("packed char is a valid scalar"),
        char::from_u32(((key >> PACK_BITS) & PACK_MASK) as u32).expect("packed char is a valid scalar"),
        char::from_u32(((key >> PACK_THIRD_SHIFT) & PACK_MASK) as u32).expect("packed char is a valid scalar"),
    )
}

#[inline]
fn probe_index(key: u64, cap_mask: usize) -> usize {
    // One multiplicative mix; the selected bits come from the middle/high part
    // of the product so structured trigram keys spread across the table.
    let mixed = key.wrapping_mul(0x9e37_79b9_7f4a_7c15);
    ((mixed >> 40) as usize) & cap_mask
}

/// Fixed-capacity count table with linear probing.
pub(crate) struct StackCountTable<const CAP: usize> {
    keys: [u64; CAP],
    counts: [u32; CAP],
    len: usize,
}

impl<const CAP: usize> StackCountTable<CAP> {
    fn new() -> Self {
        Self {
            keys: [EMPTY_KEY; CAP],
            counts: [0; CAP],
            len: 0,
        }
    }

    /// Increments the count of `key`. Returns `false` when the table reaches
    /// its load limit and the caller should use the heap fallback.
    fn bump(&mut self, key: u64) -> bool {
        if self.len * 10 >= CAP * 7 {
            return false;
        }
        let cap_mask = CAP - 1;
        let mut idx = probe_index(key, cap_mask);
        loop {
            let slot_key = self.keys[idx];
            if slot_key == EMPTY_KEY {
                self.keys[idx] = key;
                self.counts[idx] = 1;
                self.len += 1;
                return true;
            }
            if slot_key == key {
                self.counts[idx] += 1;
                return true;
            }
            idx = (idx + 1) & cap_mask;
        }
    }

    fn entries(&self) -> impl Iterator<Item = (u64, u32)> + '_ {
        self.keys
            .iter()
            .zip(self.counts.iter())
            .filter_map(|(key, count)| (*key != EMPTY_KEY).then_some((*key, *count)))
    }
}

/// Fixed-capacity trigram -> rank table.
pub(crate) struct StackPosTable<const CAP: usize> {
    keys: [u64; CAP],
    ranks: [u32; CAP],
    len: usize,
}

impl<const CAP: usize> StackPosTable<CAP> {
    fn new() -> Self {
        Self {
            keys: [EMPTY_KEY; CAP],
            ranks: [0; CAP],
            len: 0,
        }
    }

    pub(crate) fn len(&self) -> usize {
        self.len
    }

    fn insert(&mut self, key: u64, rank: u32) {
        let cap_mask = CAP - 1;
        let mut idx = probe_index(key, cap_mask);
        loop {
            let slot_key = self.keys[idx];
            if slot_key == EMPTY_KEY {
                self.keys[idx] = key;
                self.ranks[idx] = rank;
                self.len += 1;
                return;
            }
            if slot_key == key {
                self.ranks[idx] = rank;
                return;
            }
            idx = (idx + 1) & cap_mask;
        }
    }

    pub(crate) fn get(&self, key: u64) -> Option<u32> {
        let cap_mask = CAP - 1;
        let mut idx = probe_index(key, cap_mask);
        loop {
            let slot_key = self.keys[idx];
            if slot_key == EMPTY_KEY {
                return None;
            }
            if slot_key == key {
                return Some(self.ranks[idx]);
            }
            idx = (idx + 1) & cap_mask;
        }
    }
}

/// The text trigram rank index used by distance calculation.
pub(crate) enum TextPositions {
    Stack(StackPosTable<STACK_POS_CAP>),
    Heap(HashMap<Trigram, u32>),
}

impl TextPositions {
    pub(crate) fn len(&self) -> usize {
        match self {
            TextPositions::Stack(table) => table.len(),
            TextPositions::Heap(map) => map.len(),
        }
    }
}

/// Builds the text trigram rank index with the exact same counting, sorting
/// and top-600 ranking as [`get_trigrams_with_positions`], but without heap
/// allocations for inputs that fit the stack tables.
pub(crate) fn build_text_positions(text: &str) -> TextPositions {
    let mut count_table = StackCountTable::<STACK_COUNT_CAP>::new();
    let mut overflow = false;

    // Fused equivalent of `text.to_lowercase().chars().map(to_trigram_char)`:
    // `str::to_lowercase` is exactly the concatenation of `char::to_lowercase`.
    let mut chars_iter = text
        .chars()
        .flat_map(char::to_lowercase)
        .map(to_trigram_char)
        .chain(Some(' '));
    let mut c1 = ' ';
    // unwrap is safe, because we always chain a space character on the end of the iterator
    let mut c2 = chars_iter.next().unwrap();
    for cur_char in chars_iter {
        let c3 = cur_char;
        if !(c2 == ' ' && (c1 == ' ' || c3 == ' ')) {
            let trigram = Trigram(c1, c2, c3);
            if !count_table.bump(pack_trigram(trigram)) {
                overflow = true;
                break;
            }
        }
        c1 = c2;
        c2 = c3;
    }

    if overflow {
        // Rare path (very large / highly diverse text): reuse the original
        // hashbrown implementation to keep behaviour identical.
        let lowercase_text = LowercaseText::new(text);
        let TrigramsWithPositions {
            trigram_positions, ..
        } = get_trigrams_with_positions(&lowercase_text);
        return TextPositions::Heap(trigram_positions);
    }

    // Sort in descending order by (occurrences, trigram), exactly like
    // `trigram_occurances_to_positions`. The (count, trigram) key is unique.
    let mut count_vec = [(0u32, Trigram(' ', ' ', ' ')); STACK_COUNT_CAP];
    let mut unique_count = 0usize;
    for (key, count) in count_table.entries() {
        count_vec[unique_count] = (count, unpack_trigram(key));
        unique_count += 1;
    }
    drop(count_table);

    count_vec[..unique_count].sort_unstable_by(|a, b| b.cmp(a));

    let mut positions = StackPosTable::<STACK_POS_CAP>::new();
    for (i, (_, trigram)) in count_vec[..unique_count]
        .iter()
        .take(TEXT_TRIGRAMS_SIZE)
        .enumerate()
    {
        positions.insert(pack_trigram(*trigram), i as u32);
    }

    TextPositions::Stack(positions)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn assert_valuable_trigram_chars(chars: &[char]) {
        for &ch in chars.iter() {
            assert_eq!(to_trigram_char(ch), ch);
        }
    }

    fn assert_not_valuable_trigram_chars(chars: &[char]) {
        for &ch in chars.iter() {
            assert_eq!(to_trigram_char(ch), ' ');
        }
    }

    #[test]
    fn test_to_trigram_char() {
        // valuable chars, that matters
        assert_valuable_trigram_chars(&['a', 'z', 'A', 'Z', 'Ж', 'ß']);

        // punctuations, digits, etc..
        //
        // 0x00 - 0x40
        assert_not_valuable_trigram_chars(&['\t', '\n', ' ', '.', '0', '9', ',', '@']);
        // 0x5B - 0x60
        assert_not_valuable_trigram_chars(&['[', ']', '^', '\\', '`']);
        // 0x7B - 0x7E
        assert_not_valuable_trigram_chars(&['[', '|', '{', '}', '~']);
    }

    fn assert_count(text: &str, pairs: &[(&str, u32)]) {
        let lowercase_text = LowercaseText::new(text);
        let CountResult {
            total_trigrams: _,
            trigram_occurances,
        } = count(&lowercase_text);
        for &(trigram_str, expected_n) in pairs.iter() {
            let chars: Vec<char> = trigram_str.chars().collect();
            let trigram = Trigram(chars[0], chars[1], chars[2]);
            let actual_n = trigram_occurances[&trigram];
            assert_eq!(
                actual_n, expected_n,
                "trigram '{:?}' expected to occur {} times, got {}",
                trigram, expected_n, actual_n
            );
        }
        assert_eq!(trigram_occurances.len(), pairs.len());
    }

    #[test]
    fn test_count() {
        assert_count("", &[]);
        assert_count(",", &[]);
        assert_count("a", &[(" a ", 1)]);
        assert_count("-a-", &[(" a ", 1)]);
        assert_count("yes", &[(" ye", 1), ("yes", 1), ("es ", 1)]);
        assert_count(
            "Give - IT...",
            &[
                (" gi", 1),
                ("giv", 1),
                ("ive", 1),
                ("ve ", 1),
                (" it", 1),
                ("it ", 1),
            ],
        );
    }

    #[test]
    fn test_get_trigrams_with_positions() {
        let lowercase_text = LowercaseText::new("xaaaaabbbb    d");
        let TrigramsWithPositions {
            _total_trigrams,
            trigram_positions,
        } = get_trigrams_with_positions(&lowercase_text);

        assert_eq!(trigram_positions[&Trigram('a', 'a', 'a')], 0);
        assert_eq!(trigram_positions[&Trigram('b', 'b', 'b')], 1);
        assert_eq!(_total_trigrams, 11);
    }
}

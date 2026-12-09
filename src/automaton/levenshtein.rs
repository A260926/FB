use std::cmp;
use std::collections::hash_map::DefaultHasher;
use std::collections::HashSet;
use std::fmt;
use std::hash::{Hash, Hasher};

use crate::automaton::Automaton;

const DEFAULT_STATE_LIMIT: usize = 10_000;

/// Maximum number of Unicode scalar values (Rust `char`s) that a query may
/// have for the allocation-free, fixed-width DP row carried by every
/// automaton state.
///
/// Queries longer than this are rejected through the same
/// [`LevenshteinError::TooManyStates`] guard as automata whose reachable
/// state graph grows past the configured limit. Spelling-correction queries
/// in practice are far shorter; the explicit long-query limit test uses
/// queries of a couple hundred characters, which hit this bound (and the
/// reachable-state guard) before any search is attempted.
const MAX_QUERY_CHARS: usize = 127;
/// Number of entries in the inline DP row: one distance per query prefix,
/// including the empty prefix.
const ROW_LEN: usize = MAX_QUERY_CHARS + 1;

/// An error that occurred while building a Levenshtein automaton.
///
/// This error is only defined when the `levenshtein` crate feature is enabled.
#[derive(Debug)]
pub enum LevenshteinError {
    /// If construction of the automaton reaches some hard-coded limit
    /// on the number of states, then this error is returned.
    ///
    /// The number given is the limit that was exceeded.
    TooManyStates(usize),
}

impl fmt::Display for LevenshteinError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match *self {
            LevenshteinError::TooManyStates(size_limit) => write!(
                f,
                "Levenshtein automaton exceeds size limit of \
                           {} states",
                size_limit
            ),
        }
    }
}

impl std::error::Error for LevenshteinError {}

/// A Unicode aware Levenshtein automaton for running efficient fuzzy queries.
///
/// This is only defined when the `levenshtein` crate feature is enabled.
///
/// A Levenshtein automata is one way to search any finite state transducer
/// for keys that *approximately* match a given query. A Levenshtein automaton
/// approximates this by returning all keys within a certain edit distance of
/// the query. The edit distance is defined by the number of insertions,
/// deletions and substitutions required to turn the query into the key.
/// Insertions, deletions and substitutions are based on
/// **Unicode characters** (where each character is a single Unicode scalar
/// value, i.e. a Rust `char`), not on UTF-8 bytes.
///
/// The automaton is byte based (as required by the [`Automaton`] trait, since
/// the underlying FST is byte oriented): every state carries the current
/// Levenshtein dynamic-programming row together with a small incremental
/// UTF-8 decoder. A DP row is only advanced once a complete UTF-8 sequence
/// has been consumed, so accented Latin letters, Greek, Cyrillic, CJK and
/// emoji are all counted as single characters exactly as a codepoint-wise
/// edit distance would. A byte stream that is not valid UTF-8 transitions
/// into a permanent dead state, so keys containing invalid UTF-8 can never
/// be returned for any query or distance.
///
/// Unlike a materialized 256-wide transition table, the per-path state is a
/// small `Copy` value with an inline row: constructing a query allocates only
/// the owned query string and a bounded reachability check used to enforce
/// the state limit, and searching performs no per-edge allocation.
///
/// # Example
///
/// This example shows how to find all keys within an edit distance of `1`
/// from `foo`.
///
/// ```rust
/// use fst::automaton::Levenshtein;
/// use fst::{IntoStreamer, Streamer, Set};
///
/// fn main() {
///     let keys = vec!["fa", "fo", "fob", "focus", "foo", "food", "foul"];
///     let set = Set::from_iter(keys).unwrap();
///
///     let lev = Levenshtein::new("foo", 1).unwrap();
///     let mut stream = set.search(&lev).into_stream();
///
///     let mut keys = vec![];
///     while let Some(key) = stream.next() {
///         keys.push(key.to_vec());
///     }
///     assert_eq!(keys, vec![
///         "fo".as_bytes(),   // 1 deletion
///         "fob".as_bytes(),  // 1 substitution
///         "foo".as_bytes(),  // 0 insertions/deletions/substitutions
///         "food".as_bytes(), // 1 insertion
///     ]);
/// }
/// ```
///
/// This example only uses ASCII characters, but it will work equally well
/// on Unicode characters.
pub struct Levenshtein {
    query: String,
    /// `query.chars().count()`, kept as a `u8` because it is bounded by
    /// [`MAX_QUERY_CHARS`].
    nchars: u8,
    dist: usize,
}

impl Levenshtein {
    /// Create a new Levenshtein query.
    ///
    /// The query finds all matching terms that are at most `distance`
    /// edit operations from `query`. (An edit operation may be an insertion,
    /// a deletion or a substitution.)
    ///
    /// If the underlying automaton becomes too big, then an error is returned.
    /// Use `new_with_limit` to raise the limit dynamically.
    ///
    /// A `Levenshtein` value satisfies the `Automaton` trait, which means it
    /// can be used with the `search` method of any finite state transducer.
    pub fn new(
        query: &str,
        distance: u32,
    ) -> Result<Levenshtein, LevenshteinError> {
        Self::new_with_limit(query, distance, DEFAULT_STATE_LIMIT)
    }

    /// Create a new Levenshtein query, but pass the state limit yourself.
    ///
    /// The query finds all matching terms that are at most `distance`
    /// edit operations from `query`. (An edit operation may be an insertion,
    /// a deletion or a substitution.)
    ///
    /// If the underlying automaton becomes too big, then an error is returned.
    /// This limit can be configured with `state_limit`.
    ///
    /// A `Levenshtein` value satisfies the `Automaton` trait, which means it
    /// can be used with the `search` method of any finite state transducer.
    pub fn new_with_limit(
        query: &str,
        distance: u32,
        state_limit: usize,
    ) -> Result<Levenshtein, LevenshteinError> {
        let nchars = query.chars().count();
        if nchars > MAX_QUERY_CHARS {
            return Err(LevenshteinError::TooManyStates(state_limit));
        }
        let dist = distance as usize;
        let chars: Vec<char> = query.chars().collect();
        check_state_limit(&chars, dist, state_limit)?;
        Ok(Levenshtein { query: query.to_owned(), nchars: nchars as u8, dist })
    }
}

impl fmt::Debug for Levenshtein {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(
            f,
            "Levenshtein(query: {:?}, distance: {:?})",
            self.query, self.dist
        )
    }
}

/// The automaton state carried along one path through the FST.
///
/// `row[i]` is the current Levenshtein DP value for the prefix of the query
/// of length `i` against the Unicode codepoints consumed so far on this
/// path. Values needed for spelling correction stay far below `u8::MAX`
/// (explored depths are within `query length + distance`); larger values
/// saturate at `255`, which cannot affect any `distance <= 254` decision
/// used by callers.
///
/// This type is exposed so that [`Automaton::State`] can be named by
/// callers using `search_with_state`; ordinary `search` use never needs to
/// mention it.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct LevState {
    row: [u8; ROW_LEN],
    dec: Utf8Decoder,
    /// Set when the byte stream on this path turned out not to be valid
    /// UTF-8. Such a path can never correspond to a dictionary key expressed
    /// in Unicode, so it stays dead forever.
    dead: bool,
}

/// Incremental UTF-8 decoder state for one FST byte path.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct Utf8Decoder {
    /// Number of continuation bytes still expected for the codepoint in
    /// progress. `0` means the next byte starts a new codepoint.
    need: u8,
    /// Smallest scalar value the current sequence may encode (used to reject
    /// overlong encodings): `0x80`, `0x800` or `0x10000`.
    min_cp: u32,
    /// Accumulated payload bits of the codepoint in progress.
    acc: u32,
}

impl Utf8Decoder {
    #[inline]
    fn idle() -> Utf8Decoder {
        Utf8Decoder { need: 0, min_cp: 0, acc: 0 }
    }
}

impl LevState {
    fn dead() -> LevState {
        LevState { row: [0; ROW_LEN], dec: Utf8Decoder::idle(), dead: true }
    }
}

impl Automaton for Levenshtein {
    type State = LevState;

    #[inline]
    fn start(&self) -> LevState {
        let mut row = [0u8; ROW_LEN];
        for i in 0..=self.nchars as usize {
            // The initial DP row is [0, 1, ..., n] (distance of each query
            // prefix from the empty input).
            row[i] = i as u8;
        }
        LevState { row, dec: Utf8Decoder::idle(), dead: false }
    }

    #[inline]
    fn is_match(&self, state: &LevState) -> bool {
        if state.dead || state.dec.need != 0 {
            // A decoder mid-sequence means the key ends on an incomplete
            // (hence invalid) UTF-8 sequence.
            return false;
        }
        state.row[self.nchars as usize] as usize <= self.dist
    }

    #[inline]
    fn can_match(&self, state: &LevState) -> bool {
        if state.dead {
            return false;
        }
        // Necessary condition for any future match: some query-prefix row
        // entry is within the edit budget. If the alignment reaching the
        // current byte prefix already costs more than `dist` for every query
        // prefix, no extension of the key can get back within the budget
        // (any alignment of the full key crosses the current prefix column).
        state.row[..=self.nchars as usize]
            .iter()
            .any(|&v| v as usize <= self.dist)
    }

    #[inline]
    fn accept(&self, state: &LevState, byte: u8) -> LevState {
        if state.dead {
            return *state;
        }

        let dec = state.dec;
        if dec.need == 0 {
            if byte < 0x80 {
                // ASCII is a complete one-byte codepoint.
                return self.advance(state, byte as u32);
            }
            // Leading byte of a two-byte sequence (C2..DF). C0/C1 are
            // overlong and rejected below by the catch-all.
            if (0xC2..=0xDF).contains(&byte) {
                let mut next = *state;
                next.dec = Utf8Decoder {
                    need: 1,
                    min_cp: 0x80,
                    acc: (byte & 0x1F) as u32,
                };
                return next;
            }
            // Leading byte of a three-byte sequence (E0..EF).
            if (0xE0..=0xEF).contains(&byte) {
                let mut next = *state;
                next.dec = Utf8Decoder {
                    need: 2,
                    min_cp: 0x800,
                    acc: (byte & 0x0F) as u32,
                };
                return next;
            }
            // Leading byte of a four-byte sequence (F0..F4).
            if (0xF0..=0xF4).contains(&byte) {
                let mut next = *state;
                next.dec = Utf8Decoder {
                    need: 3,
                    min_cp: 0x1_0000,
                    acc: (byte & 0x07) as u32,
                };
                return next;
            }
            // Stray continuation byte (80..BF) at a codepoint boundary,
            // overlong lead (C0..C1) or an invalid lead (F5..FF).
            return LevState::dead();
        }

        // A continuation byte is required.
        if !(0x80..=0xBF).contains(&byte) {
            return LevState::dead();
        }
        let acc = (dec.acc << 6) | (byte & 0x3F) as u32;
        let need = dec.need - 1;
        if need != 0 {
            let mut next = *state;
            next.dec = Utf8Decoder { need, min_cp: dec.min_cp, acc };
            return next;
        }

        // The sequence is complete: validate that it encodes a legal Unicode
        // scalar value (rejects overlong encodings, surrogates and values
        // above U+10FFFF).
        if acc < dec.min_cp
            || acc > 0x10_FFFF
            || (0xD800..=0xDFFF).contains(&acc)
        {
            return LevState::dead();
        }
        self.advance(state, acc)
    }
}

impl Levenshtein {
    /// Advance the DP row by one decoded Unicode codepoint.
    ///
    /// This is the standard Levenshtein row recurrence:
    /// `next[i] = min(next[i-1] + 1, row[i] + 1, row[i-1] + cost)`.
    #[inline]
    fn advance(&self, state: &LevState, codepoint: u32) -> LevState {
        let mut row = [0u8; ROW_LEN];

        // next[0] = row[0] + 1 (insertion of the consumed codepoint into
        // the empty query prefix).
        let mut cur_left = state.row[0] as usize + 1;
        row[0] = saturate_u8(cur_left);
        // state[i], carried across iterations.
        let mut old_diag = state.row[0] as usize;

        for (i, query_char) in self.query.chars().enumerate() {
            let cost = usize::from(query_char as u32 != codepoint);
            let from_left = cur_left + 1; // next[i] + deletion
            let from_above = state.row[i + 1] as usize + 1; // row[i+1] + insertion
            let from_diag = old_diag + cost; // row[i] + match/substitution
            let value = cmp::min(cmp::min(from_left, from_above), from_diag);
            row[i + 1] = saturate_u8(value);
            old_diag = state.row[i + 1] as usize;
            cur_left = value;
        }

        LevState { row, dec: Utf8Decoder::idle(), dead: false }
    }
}

#[inline]
fn saturate_u8(value: usize) -> u8 {
    cmp::min(value, u8::MAX as usize) as u8
}

/// Bounded reachability check for the state-limit guard.
///
/// Enumerates the distinct clamped Levenshtein DP rows reachable from the
/// initial row by consuming either a generic mismatch codepoint (cost 1 at
/// every query column) or each query character exactly. The number of
/// distinct rows is the size of the compact character-level automaton that
/// the streaming evaluator implements conceptually.
///
/// The enumeration is allocation-frugal: rows live in one flat arena and
/// deduplication uses 64-bit fingerprints, so a query that stays under the
/// limit costs only a handful of allocations regardless of row count.
fn check_state_limit(
    query: &[char],
    dist: usize,
    state_limit: usize,
) -> Result<(), LevenshteinError> {
    let n = query.len();
    let stride = n + 1;

    let mut arena: Vec<usize> = Vec::new();
    let mut seen: HashSet<u64> = HashSet::new();
    let mut pending: Vec<usize> = Vec::new();
    let mut row_buf = [0usize; ROW_LEN];
    let mut step_buf = [0usize; ROW_LEN];

    // Initial row: [0, 1, ..., n].
    arena.extend(0..=n);
    seen.insert(fingerprint(&arena[..stride]));
    pending.push(0);

    while let Some(offset) = pending.pop() {
        if seen.len() > state_limit {
            return Err(LevenshteinError::TooManyStates(state_limit));
        }
        // Copy the row out of the arena so the arena can be appended to
        // while transitions are considered.
        row_buf[..stride].copy_from_slice(&arena[offset..offset + stride]);
        let row = &row_buf[..stride];

        // A codepoint that is not any query character is a mismatch at
        // every column.
        let len = guard_step(row, query, None, dist, &mut step_buf);
        consider_row(
            &mut arena,
            &mut seen,
            &mut pending,
            &step_buf[..len],
            dist,
        );

        // Exact transitions for each query character. The `row[i] > dist`
        // skip mirrors the standard construction: a query column already
        // farther than the budget cannot contribute a useful exact edge.
        for (i, &c) in query.iter().enumerate() {
            if row[i] > dist {
                continue;
            }
            let len = guard_step(row, query, Some(c), dist, &mut step_buf);
            consider_row(
                &mut arena,
                &mut seen,
                &mut pending,
                &step_buf[..len],
                dist,
            );
        }
    }
    Ok(())
}

/// One DP row transition for the guard enumeration, with values clamped to
/// `dist + 1` so the reachable graph stays finite and small.
fn guard_step(
    row: &[usize],
    query: &[char],
    codepoint: Option<char>,
    dist: usize,
    out: &mut [usize; ROW_LEN],
) -> usize {
    let n = query.len();
    let cap = dist.saturating_add(1);
    out[0] = cmp::min(row[0] + 1, cap);
    for (i, &qc) in query.iter().enumerate() {
        let cost = usize::from(codepoint != Some(qc));
        let value =
            cmp::min(cmp::min(out[i] + 1, row[i + 1] + 1), row[i] + cost);
        out[i + 1] = cmp::min(value, cap);
    }
    n + 1
}

fn consider_row(
    arena: &mut Vec<usize>,
    seen: &mut HashSet<u64>,
    pending: &mut Vec<usize>,
    row: &[usize],
    dist: usize,
) {
    // Drop rows from which no match can ever be reached.
    if !row.iter().any(|&v| v <= dist) {
        return;
    }
    if seen.insert(fingerprint(row)) {
        let offset = arena.len();
        arena.extend_from_slice(row);
        pending.push(offset);
    }
}

fn fingerprint(row: &[usize]) -> u64 {
    let mut hasher = DefaultHasher::new();
    row.hash(&mut hasher);
    hasher.finish()
}

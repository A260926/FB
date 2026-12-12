use smallvec::SmallVec;
use unicode_segmentation::UnicodeSegmentation;

// Most strings handled by the dedup workload are names or 40-50 character
// addresses, i.e. at most a few dozen grapheme clusters. Keeping that many
// elements inline means the hot functions never touch the heap for the
// measured batch; inputs longer than the inline capacity transparently spill
// to a normal heap allocation, so correctness on arbitrary Unicode input is
// unchanged.
const VEC_SIZE: usize = 64;

pub type FastVec<T> = SmallVec<[T; VEC_SIZE]>;

/// A UTF-8 byte buffer used to assemble phonetic keys without an intermediate
/// `String` allocation on the Python-facing path.
pub type KeyBuf = SmallVec<[u8; 128]>;

/// Flat storage for the Damerau-Levenshtein score matrix. The workload only
/// ever compares short names with this function; 4096 `usize` slots cover a
/// roughly 63x63 matrix (enough for ~60 grapheme clusters per side) while
/// staying on the stack. Larger matrices spill to the heap.
pub type ScoreMatrix = SmallVec<[usize; 4096]>;

/// Append one Unicode scalar value to a UTF-8 byte buffer.
pub fn push_char(buf: &mut KeyBuf, ch: char) {
    let mut encoded = [0u8; 4];
    buf.extend_from_slice(ch.encode_utf8(&mut encoded).as_bytes());
}

/// Apply Unicode uppercase mapping to every character of `s` and encode the
/// result as UTF-8 into `buf`. This is the streaming, allocation-free
/// equivalent of `s.to_uppercase()` followed by encoding the resulting
/// `String`; `char::to_uppercase` is exactly the mapping `str::to_uppercase`
/// uses internally (including multi-character expansions such as `ß -> SS`
/// and ligatures).
pub fn push_uppercase(s: &str, buf: &mut KeyBuf) {
    let mut encoded = [0u8; 4];
    for ch in s.chars() {
        for upper in ch.to_uppercase() {
            buf.extend_from_slice(upper.encode_utf8(&mut encoded).as_bytes());
        }
    }
}

/// Split `s` into extended grapheme clusters, returning slices borrowed from
/// `s`, in the same order as `UnicodeSegmentation::graphemes(s, true)`.
///
/// Pure-ASCII records (the overwhelming majority of the dedup batch) take a
/// hand-written fast path: under UAX #29 every ASCII character is its own
/// extended grapheme cluster except the CRLF pair (rule GB2). This skips the
/// general Unicode state machine for the hot ASCII data while every
/// non-ASCII input (accents, combining marks, ligatures, fullwidth letters,
/// ß/İ, Greek, CJK, emoji sequences, ...) still goes through the locked
/// `unicode-segmentation` crate, so the cluster boundaries are identical to
/// the previous implementation for all Unicode input.
pub fn grapheme_clusters(s: &str) -> FastVec<&str> {
    if s.is_ascii() {
        let mut clusters = FastVec::new();
        let bytes = s.as_bytes();
        let mut i = 0;
        while i < bytes.len() {
            if bytes[i] == b'\r' && i + 1 < bytes.len() && bytes[i + 1] == b'\n' {
                clusters.push(&s[i..i + 2]);
                i += 2;
            } else {
                // Every ASCII byte is exactly one UTF-8 scalar value.
                clusters.push(&s[i..i + 1]);
                i += 1;
            }
        }
        clusters
    } else {
        UnicodeSegmentation::graphemes(s, true).collect()
    }
}

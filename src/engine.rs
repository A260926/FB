//! Allocation-free version part comparison engine.
//!
//! The comparison logic previously lived in [`crate::version`] and drove
//! `Peekable` iterators over `Vec<Part>` values. The text branch called
//! `str::to_lowercase`, which allocates two `String`s per text/text pair, and
//! the GNU number/text tie-break formatted numbers into new `String`s.
//!
//! This module keeps the exact same ordering rules, but evaluates them over
//! iterators of [`Part`] without allocating:
//!
//! * text is case-folded as a streaming character iterator that mirrors
//!   `str::to_lowercase` (including its context-sensitive Final_Sigma rule,
//!   described by the tables in [`crate::sigma_data`]);
//! * the GNU number/text string tie-break compares the canonical decimal
//!   representation of a number written into a small stack buffer against the
//!   borrowed text slice;
//! * the raw-string entry point ([`compare_strings`]) streams the default
//!   manifest tokenization directly, so the static [`crate::compare`] /
//!   [`crate::compare_to`] functions do not need a `Vec<Part>` either.

use std::char::ToLowercase;
use std::cmp::Ordering;
use std::str::CharIndices;

use crate::part::Part;
use crate::sigma_data::{CASED_RANGES, IGNORABLE_RANGES};
use crate::Cmp;

/// Compare two already-parsed part slices (the `Version::parts` path) with
/// the default (non-GNU) rules. Direct indexed access keeps the hot ranking
/// loop tight; semantics are identical to [`compare_part_sequence`].
#[inline(always)]
pub(crate) fn compare_slices(left: &[Part<'_>], right: &[Part<'_>]) -> Cmp {
    compare_slices_inner::<false>(left, right)
}

/// Compare two parsed part slices with GNU ordering enabled.
#[inline(always)]
pub(crate) fn compare_slices_gnu(left: &[Part<'_>], right: &[Part<'_>]) -> Cmp {
    compare_slices_inner::<true>(left, right)
}

#[inline(always)]
fn compare_slices_inner<const GNU: bool>(left: &[Part<'_>], right: &[Part<'_>]) -> Cmp {
    let mut i = 0usize;
    let mut j = 0usize;

    while i < left.len() && j < right.len() {
        let lp = left[i];
        let rp = right[j];
        i += 1;
        j += 1;

        if let Some(ordering) = compare_pair::<GNU>(lp, rp) {
            return Cmp::from(ordering);
        }
    }

    if i == left.len() && j == right.len() {
        return Cmp::Eq;
    }

    if j == right.len() {
        // `right` is exhausted; the remaining tail of `left` decides.
        for part in &left[i..] {
            match *part {
                Part::Number(0) => continue,
                Part::Text(_) => return Cmp::Lt,
                Part::Number(_) => return Cmp::Gt,
            }
        }
        Cmp::Eq
    } else {
        // `left` is exhausted; the remaining tail of `right` decides with the
        // swapped/flipped orientation of the original recursive comparison.
        for part in &right[j..] {
            match *part {
                Part::Number(0) => continue,
                Part::Text(_) => return Cmp::Gt,
                Part::Number(_) => return Cmp::Lt,
            }
        }
        Cmp::Eq
    }
}

/// Compare two streaming part sequences (the raw-string path) with the default
/// rules (GNU ordering is off for the static string API).
///
/// The two iterators are walked in lock-step. When one sequence is exhausted
/// first, the remaining tail of the longer sequence is handled with the same
/// rules as the original recursive, swapped iterator comparison:
///
/// * trailing `Part::Number(0)` parts are skipped;
/// * a trailing `Part::Text(_)` makes the side carrying it smaller;
/// * any other trailing `Part::Number(_)` makes the side carrying it larger.
#[inline]
pub(crate) fn compare_part_sequence<'a, 'b, I, J>(mut left: I, mut right: J) -> Cmp
where
    I: Iterator<Item = Part<'a>>,
    J: Iterator<Item = Part<'b>>,
{
    loop {
        match (left.next(), right.next()) {
            (Some(lp), Some(rp)) => {
                if let Some(ordering) = compare_pair::<false>(lp, rp) {
                    return Cmp::from(ordering);
                }
            }

            // `right` is exhausted; `left` still has the current (and following)
            // trailing parts.
            (Some(lp), None) => {
                for part in std::iter::once(lp).chain(left) {
                    match part {
                        Part::Number(0) => continue,
                        Part::Text(_) => return Cmp::Lt,
                        Part::Number(_) => return Cmp::Gt,
                    }
                }
                return Cmp::Eq;
            }

            // `left` is exhausted; `right` is longer. The original implementation
            // recursed with swapped iterators and flipped the result, which turns
            // the tail rules around.
            (None, Some(rp)) => {
                for part in std::iter::once(rp).chain(right) {
                    match part {
                        Part::Number(0) => continue,
                        Part::Text(_) => return Cmp::Gt,
                        Part::Number(_) => return Cmp::Lt,
                    }
                }
                return Cmp::Eq;
            }

            (None, None) => return Cmp::Eq,
        }
    }
}

/// Compare a single aligned pair of parts.
///
/// Returns `None` when the pair is equal or the comparison must continue with
/// the next position (this covers the non-GNU mixed type combination, which the
/// old matcher left as a catch-all `continue`, and a GNU tie that is
/// undecided). Returns `Some(ordering)` for a decisive result.
#[inline]
fn compare_pair<const GNU: bool>(left: Part<'_>, right: Part<'_>) -> Option<Ordering> {
    match (left, right) {
        (Part::Number(l), Part::Number(r)) => match l.cmp(&r) {
            Ordering::Equal => None,
            ordering => Some(ordering),
        },

        (Part::Text(l), Part::Text(r)) => match cmp_text_ci(l, r) {
            Ordering::Equal => None,
            ordering => Some(ordering),
        },

        // GNU ordering has a special number/text comparison. The bindings stay
        // positional (`lhs` is the left pair member, `rhs` the right one) so the
        // helper receives arguments in comparison order for either variant mix.
        (lhs @ Part::Number(_), rhs @ Part::Text(_))
        | (lhs @ Part::Text(_), rhs @ Part::Number(_))
            if GNU =>
        {
            compare_gnu_number_text(lhs, rhs)
        }

        // Mixed number/text without GNU ordering (or any other combination):
        // the old comparison simply advanced to the next part.
        _ => None,
    }
}

/// Allocation-free equivalent of the old `compare_gnu_number_text`.
///
/// The numeric values are compared first. When they are equal and at least one
/// side is a leading-zero text part, the canonical decimal strings are
/// compared byte-wise (`"2"` vs `"02"`), matching `String::cmp`.
#[inline]
fn compare_gnu_number_text(left: Part<'_>, right: Part<'_>) -> Option<Ordering> {
    let left_num = match left {
        Part::Number(n) => n,
        Part::Text(t) => t.parse::<i32>().ok()?,
    };
    let right_num = match right {
        Part::Number(n) => n,
        Part::Text(t) => t.parse::<i32>().ok()?,
    };

    match left_num.cmp(&right_num) {
        Ordering::Equal => {}
        ordering => return Some(ordering),
    }

    // Either value must have a leading zero on the text side.
    if !matches!(left, Part::Text(t) if t.starts_with('0'))
        && !matches!(right, Part::Text(t) if t.starts_with('0'))
    {
        return None;
    }

    // Compare the exact strings the old code built with `format!`/`to_string`.
    // Text parts already borrow the original slice (identical to the `String`
    // the old code allocated); number parts are rendered into stack buffers.
    let mut left_buf = [0u8; 16];
    let mut right_buf = [0u8; 16];
    let left_bytes: &[u8] = match left {
        Part::Text(text) => text.as_bytes(),
        Part::Number(number) => number_decimal_bytes(number, &mut left_buf),
    };
    let right_bytes: &[u8] = match right {
        Part::Text(text) => text.as_bytes(),
        Part::Number(number) => number_decimal_bytes(number, &mut right_buf),
    };

    match left_bytes.cmp(right_bytes) {
        Ordering::Equal => None,
        ordering => Some(ordering),
    }
}

/// Render an `i32` as its canonical decimal bytes into `buf`.
///
/// An `i32` decimal representation is at most 11 bytes (minus sign plus 10
/// digits), so a 16-byte buffer is always sufficient.
#[inline]
fn number_decimal_bytes(number: i32, buf: &mut [u8; 16]) -> &[u8] {
    let negative = number < 0;
    let mut value = number.unsigned_abs();
    let mut pos = buf.len();

    loop {
        pos -= 1;
        buf[pos] = b'0' + (value % 10) as u8;
        value /= 10;
        if value == 0 {
            break;
        }
    }

    if negative {
        pos -= 1;
        buf[pos] = b'-';
    }

    &buf[pos..]
}

/// Case-insensitive text comparison that matches
/// `left.to_lowercase().cmp(&right.to_lowercase())` without allocating.
#[inline]
pub(crate) fn cmp_text_ci(left: &str, right: &str) -> Ordering {
    // Pure ASCII labels (the common case in version strings) fold directly
    // over bytes; Unicode lowercasing is identity for ASCII.
    if left.is_ascii() && right.is_ascii() {
        return cmp_ascii_lowercase(left.as_bytes(), right.as_bytes());
    }

    let mut left_chars = FoldChars::new(left);
    let mut right_chars = FoldChars::new(right);

    loop {
        match (left_chars.next(), right_chars.next()) {
            (Some(l), Some(r)) => match l.cmp(&r) {
                Ordering::Equal => continue,
                ordering => return ordering,
            },
            (Some(_), None) => return Ordering::Greater,
            (None, Some(_)) => return Ordering::Less,
            (None, None) => return Ordering::Equal,
        }
    }
}

/// Byte-wise lexicographic comparison after ASCII lowercasing.
#[inline]
fn cmp_ascii_lowercase(left: &[u8], right: &[u8]) -> Ordering {
    for (l, r) in left.iter().zip(right.iter()) {
        match l.to_ascii_lowercase().cmp(&r.to_ascii_lowercase()) {
            Ordering::Equal => continue,
            ordering => return ordering,
        }
    }
    left.len().cmp(&right.len())
}

/// Streaming view of the lowercase mapping of a string.
///
/// Every source character is mapped through [`char::to_lowercase`] (the same
/// tables `str::to_lowercase` uses), with the context-sensitive Final_Sigma
/// special case applied to `U+03A3`. Mapped characters are yielded one at a
/// time so multi-character expansions (such as `İ` -> `i` + combining dot)
/// need no backing `String`.
struct FoldChars<'a> {
    source: CharIndices<'a>,
    original: &'a str,
    expansion: Option<ToLowercase>,
}

impl<'a> FoldChars<'a> {
    fn new(value: &'a str) -> Self {
        FoldChars {
            source: value.char_indices(),
            original: value,
            expansion: None,
        }
    }
}

impl<'a> Iterator for FoldChars<'a> {
    type Item = char;

    fn next(&mut self) -> Option<char> {
        // Drain the multi-character lowercase expansion of the current source
        // character before advancing.
        if let Some(expansion) = self.expansion.as_mut() {
            if let Some(mapped) = expansion.next() {
                return Some(mapped);
            }
            self.expansion = None;
        }

        loop {
            let (byte_index, ch) = self.source.next()?;

            if ch == '\u{03A3}' {
                // Greek capital sigma uses the context-sensitive final form.
                return Some(if sigma_is_final(self.original, byte_index) {
                    '\u{03C2}'
                } else {
                    '\u{03C3}'
                });
            }

            let mut mapped = ch.to_lowercase();
            if let Some(first) = mapped.next() {
                self.expansion = Some(mapped);
                return Some(first);
            }
            // A lowercase mapping is never empty; keep scanning defensively.
        }
    }
}

/// Look up a code point in a sorted, disjoint `(start, end)` inclusive range
/// table.
#[inline]
fn in_ranges(ranges: &[(u32, u32)], ch: char) -> bool {
    let value = ch as u32;
    ranges
        .binary_search_by(|(start, end)| {
            if value < *start {
                Ordering::Greater // probed range lies above the target
            } else if value > *end {
                Ordering::Less // probed range lies below the target
            } else {
                Ordering::Equal
            }
        })
        .is_ok()
}

/// The Final_Sigma decision used by `str::to_lowercase` on the supported
/// toolchain: a capital sigma is rendered as final sigma when a cased
/// character precedes it (skipping case-ignorable characters) and no cased
/// character follows it (likewise skipping case-ignorable characters).
fn sigma_is_final(value: &str, sigma_byte_index: usize) -> bool {
    let mut preceding_cased = false;
    for ch in value[..sigma_byte_index].chars().rev() {
        if in_ranges(IGNORABLE_RANGES, ch) {
            continue;
        }
        preceding_cased = in_ranges(CASED_RANGES, ch);
        break;
    }

    let sigma_len = '\u{03A3}'.len_utf8();
    let mut following_cased = false;
    for ch in value[sigma_byte_index + sigma_len..].chars() {
        if in_ranges(IGNORABLE_RANGES, ch) {
            continue;
        }
        following_cased = in_ranges(CASED_RANGES, ch);
        break;
    }

    preceding_cased && !following_cased
}

/// Streaming equivalent of [`crate::version::split_version_str`] with the
/// default manifest (no depth limit, text parts kept, GNU ordering off).
///
/// It yields exactly the same [`Part`] values the parsing path produces, but
/// never allocates the `Vec<Part>` (or any intermediate string).
struct PartStream<'a> {
    split: std::str::Split<'a, fn(char) -> bool>,
    /// Second part (`Part::Text`) of a token split into number + text.
    pending_text: Option<Part<'a>>,
}

fn is_version_separator(ch: char) -> bool {
    !ch.is_alphanumeric()
}

impl<'a> PartStream<'a> {
    fn new(version: &'a str) -> Self {
        PartStream {
            split: version.split(is_version_separator as fn(char) -> bool),
            pending_text: None,
        }
    }
}

impl<'a> Iterator for PartStream<'a> {
    type Item = Part<'a>;

    fn next(&mut self) -> Option<Part<'a>> {
        if let Some(pending) = self.pending_text.take() {
            return Some(pending);
        }

        loop {
            let part = self.split.next()?;

            // Skip empty parts, exactly like the parser.
            if part.is_empty() {
                continue;
            }

            // A plain integer token becomes a number (GNU leading-zero handling
            // is disabled for the default manifest used by the string API).
            if let Ok(number) = part.parse::<i32>() {
                return Some(Part::Number(number));
            }

            // Numbers suffixed by text are split into a number and a text part.
            // The quirky digit-prefix/next-character scan below is kept
            // verbatim from `split_version_str` to preserve identical segments.
            let split_at = part
                .char_indices()
                .take(part.len() - 1)
                .take_while(|(_, c)| c.is_ascii_digit())
                .map(|(i, _)| (i, part.chars().nth(i + 1).unwrap()))
                .filter(|(_, b)| b.is_alphabetic())
                .map(|(i, _)| i)
                .next();

            if let Some(at) = split_at {
                if let Ok(number) = part[..=at].parse::<i32>() {
                    self.pending_text = Some(Part::Text(&part[at + 1..]));
                    return Some(Part::Number(number));
                }
                return Some(Part::Text(part));
            }

            return Some(Part::Text(part));
        }
    }
}

/// Quick validity check mirroring the final rule of `split_version_str`:
/// a string is accepted when it yields no parts at all (empty/separator-only,
/// which parses to an empty `Version`) or at least one number part.
///
/// The scan stops as soon as the first number part is produced; real version
/// strings almost always start with a numeric component, so this costs a
/// single token in the hot workload.
fn has_number_part(version: &str) -> bool {
    let mut produced_any_part = false;
    for part in PartStream::new(version) {
        produced_any_part = true;
        if matches!(part, Part::Number(_)) {
            return true;
        }
    }
    // No number: valid only when nothing was parsed (empty version).
    !produced_any_part
}

/// Compare two raw version strings using the default configuration.
///
/// This is the allocation-free implementation behind
/// [`crate::compare`] / [`crate::compare_to`]. A short validity probe replaces
/// the full `Vec<Part>` parse that the old static API performed for both
/// strings, after which the shared engine streams just the parts the
/// comparison needs.
#[inline]
pub(crate) fn compare_strings(left: &str, right: &str) -> Result<Cmp, ()> {
    if !has_number_part(left) || !has_number_part(right) {
        return Err(());
    }

    Ok(compare_part_sequence(
        PartStream::new(left),
        PartStream::new(right),
    ))
}

#[cfg(test)]
mod tests {
    use super::*;

    /// The streaming case fold must order exactly like `str::to_lowercase`
    /// (the old comparison's text branch), including Final_Sigma and the
    /// Turkish/Greek non-ASCII labels called out in the workload.
    #[test]
    fn text_ci_matches_std_lowercase_ordering() {
        let strings = [
            "rc",
            "RC",
            "Rc",
            "beta",
            "BETA",
            "dfsg",
            "ubuntu",
            "SNAPSHOT",
            "Alpha",
            "Σ",
            "ΣΣ",
            "ΣΣΣ",
            "AΣ",
            "A.Σ",
            "A,Σ",
            "ΑΒΓΣ",
            "ΑΒΓΣΕ",
            "ΕΛΛΗΝΙΚΑ",
            "ΣΥΝΤΑΓΗ",
            "ΤΟΥΡΚΙΚΑ",
            "Τürkİye",
            "TÜRKİYE",
            "İstanbul",
            "ıstanbul",
            "I",
            "i",
            "İ",
            "Ω",
            "µ",
            "K",
            "Kelvin K",
            "ﬀ",
            "ﬁ",
            "ǅ",
            "ǆ",
            "aΣ\u{0301}",
            "Σ\u{0301}A",
            "σΣ",
            "ςΣ",
            "Σσ",
        ];

        for a in strings {
            for b in strings {
                assert_eq!(
                    cmp_text_ci(a, b),
                    a.to_lowercase().cmp(&b.to_lowercase()),
                    "text comparison mismatch for {a:?} vs {b:?}"
                );
            }
        }

        // Explicit Final_Sigma ordering checks (ς U+03C2 sorts before σ U+03C3).
        assert_eq!(cmp_text_ci("ΣΣ", "σσ"), Ordering::Less);
        assert_eq!(cmp_text_ci("ΣΣ", "σς"), Ordering::Equal);
        assert_eq!(cmp_text_ci("AΣ", "aσ"), Ordering::Less);
        assert_eq!(cmp_text_ci("AΣ", "aς"), Ordering::Equal);
    }

    #[test]
    fn text_ci_fuzz_matches_std() {
        // Deterministic small fuzz over a Unicode-heavy alphabet.
        let alphabet: Vec<char> = "abcABC012 ._-ΣσςİıΑΒΓαβγΤÜöç\u{0301}\u{200B}"
            .chars()
            .collect();
        let mut state = 0x1234_5678u64;
        let mut rnd = || {
            state = state
                .wrapping_mul(6364136223846793005)
                .wrapping_add(1442695040888963407);
            (state >> 33) as usize
        };
        let mut make = || -> String {
            let len = rnd() % 24 + 1;
            (0..len).map(|_| alphabet[rnd() % alphabet.len()]).collect()
        };

        for _ in 0..3000 {
            let a = make();
            let b = make();
            assert_eq!(
                cmp_text_ci(&a, &b),
                a.to_lowercase().cmp(&b.to_lowercase()),
                "fuzz text mismatch for {a:?} vs {b:?}"
            );
        }
    }

    #[test]
    fn slice_tail_rules_match_legacy() {
        use Part::{Number as N, Text as T};

        assert_eq!(
            compare_slices(&[N(1), N(2), N(3)], &[N(1), N(2), N(4)]),
            Cmp::Lt
        );
        assert_eq!(compare_slices(&[N(1)], &[N(1), N(0), N(0)]), Cmp::Eq);
        assert_eq!(
            compare_slices(&[N(1), N(2)], &[N(1), N(2), N(3), N(4)]),
            Cmp::Lt
        );
        assert_eq!(
            compare_slices(&[N(1), N(2), N(3), N(4)], &[N(1), N(2)]),
            Cmp::Gt
        );
        assert_eq!(
            compare_slices(&[N(1), N(3)], &[N(1), N(2), T("alpha")]),
            Cmp::Gt
        );
        assert_eq!(compare_slices(&[N(1), T("alpha")], &[N(1)]), Cmp::Lt);
        assert_eq!(compare_slices(&[N(1)], &[N(1), T("alpha")]), Cmp::Gt);
        assert_eq!(compare_slices(&[], &[]), Cmp::Eq);
        assert_eq!(compare_slices(&[], &[N(0), N(0)]), Cmp::Eq);
        assert_eq!(compare_slices(&[], &[N(1)]), Cmp::Lt);
        assert_eq!(compare_slices(&[N(1)], &[]), Cmp::Gt);
    }

    #[test]
    fn gnu_number_text_tie_break() {
        use Part::{Number as N, Text as T};

        // Numeric difference wins before the string tie-break.
        assert_eq!(compare_slices_gnu(&[N(1)], &[T("02")]), Cmp::Lt);
        // Equal numeric value with a leading-zero text side: canonical decimal
        // bytes compare ("2" > "02"), matching the old format!-based path.
        assert_eq!(compare_slices_gnu(&[N(2)], &[T("02")]), Cmp::Gt);
        assert_eq!(compare_slices_gnu(&[T("02")], &[N(2)]), Cmp::Lt);
        // No leading zero: the GNU helper is undecided and comparison continues.
        assert_eq!(compare_slices_gnu(&[N(2)], &[T("2")]), Cmp::Eq);
        // Without GNU, mixed types are skipped at this position.
        assert_eq!(compare_slices(&[N(2)], &[T("02")]), Cmp::Eq);
    }

    #[test]
    fn raw_string_validity_and_results() {
        assert_eq!(compare_strings("abc", "1.0"), Err(()));
        assert_eq!(compare_strings("1.0", "abc"), Err(()));
        assert_eq!(compare_strings("alpha.dev.snapshot", "1"), Err(()));
        assert_eq!(compare_strings("", ""), Ok(Cmp::Eq));
        assert_eq!(compare_strings("", "0.0"), Ok(Cmp::Eq));
        assert_eq!(compare_strings("", "0.1"), Ok(Cmp::Lt));
        // Default manifest does not apply the GNU leading-zero text rule.
        assert_eq!(compare_strings("1.02", "1.2"), Ok(Cmp::Eq));
        assert_eq!(compare_strings("1.2.3", "1.2.3.alpha"), Ok(Cmp::Gt));
        assert_eq!(compare_strings("1.2.3", "1.2.4"), Ok(Cmp::Lt));
        assert_eq!(compare_strings("7.2p1", "7.1"), Ok(Cmp::Gt));
    }
}

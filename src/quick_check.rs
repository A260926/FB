use crate::fast_tables;
use crate::stream_safe;
use crate::tables;
use crate::UnicodeNormalization;

/// QuickCheck quickly determines if a string is normalized, it can return
/// `Maybe`
///
/// The QuickCheck algorithm can quickly determine if a text is or isn't
/// normalized without any allocations in many cases, but it has to be able to
/// return `Maybe` when a full decomposition and recomposition is necessary.
#[derive(Debug, Eq, PartialEq)]
pub enum IsNormalized {
    /// The text is definitely normalized.
    Yes,
    /// The text is definitely not normalized.
    No,
    /// The text may be normalized.
    Maybe,
}

const QC_NO: u8 = 1;
const QC_MAYBE: u8 = 2;
const STARTER: u8 = 1 << 5;
const COMPOSITION_SECOND: u8 = 1 << 4;

/// Decode the UTF-8 scalar at `i`. Only called on non-ASCII lead bytes of a
/// `&str`, so the sequence is guaranteed to be valid UTF-8.
#[inline(always)]
fn decode_utf8(bytes: &[u8], i: usize) -> (char, usize) {
    let b0 = bytes[i];
    if b0 < 0xE0 {
        let cp = ((b0 as u32 & 0x1f) << 6) | (bytes[i + 1] as u32 & 0x3f);
        (char::from_u32(cp).unwrap(), i + 2)
    } else if b0 < 0xF0 {
        let cp = ((b0 as u32 & 0x0f) << 12)
            | ((bytes[i + 1] as u32 & 0x3f) << 6)
            | (bytes[i + 2] as u32 & 0x3f);
        (char::from_u32(cp).unwrap(), i + 3)
    } else {
        let cp = ((b0 as u32 & 0x07) << 18)
            | ((bytes[i + 1] as u32 & 0x3f) << 12)
            | ((bytes[i + 2] as u32 & 0x3f) << 6)
            | (bytes[i + 3] as u32 & 0x3f);
        (char::from_u32(cp).unwrap(), i + 4)
    }
}

// https://unicode.org/reports/tr15/#Detecting_Normalization_Forms
//
// `shift` selects the quick-check pair packed in `fast_tables::props`:
// NFC = 0, NFKC = 2, NFD = 4, NFKD = 6.
#[inline]
#[allow(unused_assignments)] // the final `seg_maybe = false` is never re-read
fn quick_check_str(s: &str, shift: u32, stream_safe: bool) -> IsNormalized {
    // Decomposition forms never compose across a ccc-0 boundary, so every
    // starter can end a verification segment. Composition forms can (e.g.
    // Hangul L+V and LV+T are all starters), so there the boundary is only
    // safe when the next starter cannot be the second component of any
    // composition.
    let composition_form = shift <= 2;

    let bytes = s.as_bytes();
    let n = bytes.len();
    let mut i = 0;
    let mut last_cc = 0u8;
    let mut nonstarter_count = 0usize;
    let mut result = IsNormalized::Yes;

    // Byte range of the segment whose `Maybe` characters still need an
    // authoritative comparison.
    let mut seg_start = 0usize;
    let mut seg_maybe = false;

    // For composition forms, two starters only merge when `compose` actually
    // maps the running starter run's composee plus the new starter to a single
    // character, and only when no non-starter has intervened (a non-starter
    // blocks the next starter from the current composee).
    let mut run_composee: Option<char> = None;

    macro_rules! close_segment {
        ($end:expr) => {
            // Stream-safe callers re-run the authoritative whole-string
            // comparison whenever the scan reports `Maybe`, so resolving the
            // segments during the scan would be duplicated work.
            if !stream_safe && seg_maybe {
                if !verify_segment(&s[seg_start..$end], shift) {
                    return IsNormalized::No;
                }
                seg_maybe = false;
            }
        };
    }

    while i < n {
        // For ASCII we know it's always allowed and a starter. Scanning the
        // byte stream directly also skips per-char UTF-8 decoder bookkeeping.
        if bytes[i] < 0x80 {
            // ASCII is never a composition second component, so it is always
            // a safe boundary for every form.
            close_segment!(i);
            // The ASCII character itself starts the next segment.
            seg_start = i;
            run_composee = Some(bytes[i] as char);
            last_cc = 0;
            nonstarter_count = 0;
            i += 1;
            continue;
        }

        let (ch, next) = decode_utf8(bytes, i);

        let props = fast_tables::props(ch);
        let flags = props as u8;
        let cc = if flags & STARTER != 0 {
            0
        } else {
            (props >> 8) as u8
        };
        if last_cc > cc && cc != 0 {
            return IsNormalized::No;
        }
        let qc = ((props >> 16) as u8 >> shift) & 0x3;
        if qc == QC_NO {
            return IsNormalized::No;
        }

        if cc == 0 {
            // The boundary is unsafe only if this starter actually composes
            // with the current starter run. The bit-4 flag keeps `compose`
            // off the hot path for ordinary starters.
            let merges = composition_form
                && flags & COMPOSITION_SECOND != 0
                && match run_composee {
                    Some(prev) => crate::normalize::compose(prev, ch).is_some(),
                    None => false,
                };
            if !merges {
                close_segment!(i);
                seg_start = i;
                run_composee = Some(ch);
            } else if let Some(prev) = run_composee {
                // Extend the run with its composed result; the `Some` case was
                // just established above.
                run_composee = Some(crate::normalize::compose(prev, ch).unwrap_or(ch));
            }
            if qc == QC_MAYBE {
                result = IsNormalized::Maybe;
                seg_maybe = true;
            }
        } else {
            // A non-starter blocks the next starter from this composee.
            run_composee = None;
            if qc == QC_MAYBE {
                result = IsNormalized::Maybe;
                seg_maybe = true;
            }
        }

        if stream_safe {
            // The common case is a character with the generic classification:
            // starters contribute nothing and plain nonstarters contribute one.
            let (leading, trailing, decomp_len) = match fast_tables::stream_safe_special(ch) {
                Some(t) => t,
                None => {
                    let ns = if cc != 0 { 1u8 } else { 0u8 };
                    (ns, ns, 1)
                }
            };

            // If we're above `MAX_NONSTARTERS`, we're definitely *not*
            // stream-safe normalized.
            if nonstarter_count + leading as usize > stream_safe::MAX_NONSTARTERS {
                return IsNormalized::No;
            }
            if leading as usize == decomp_len as usize {
                nonstarter_count += decomp_len as usize;
            } else {
                nonstarter_count = trailing as usize;
            }
        }

        last_cc = cc;
        i = next;
    }

    close_segment!(n);

    if stream_safe {
        // Stream-safe verification of a `Maybe` additionally depends on
        // nonstarter counts that can carry across starter boundaries, so the
        // authoritative whole-string comparison is left to the caller.
        result
    } else {
        // Every `Maybe` has now been resolved against its own segment.
        IsNormalized::Yes
    }
}

// Compare a segment with its own normalization without allocating. A segment
// containing no quick-check `No` character and exactly one character is always
// already normalized: a standalone character whose quick-check value is not
// `No` normalizes to itself.
#[inline]
fn verify_segment(segment: &str, shift: u32) -> bool {
    if segment.chars().count() == 1 {
        return true;
    }
    match shift {
        0 => segment.chars().eq(segment.chars().nfc()),
        2 => segment.chars().eq(segment.chars().nfkc()),
        4 => segment.chars().eq(segment.chars().nfd()),
        _ => segment.chars().eq(segment.chars().nfkd()),
    }
}

// Iterator-based fallback retained for the public generic quick-check API.
#[inline]
fn quick_check<F, I>(s: I, is_allowed: F, stream_safe: bool) -> IsNormalized
where
    I: Iterator<Item = char>,
    F: Fn(char) -> IsNormalized,
{
    let mut last_cc = 0u8;
    let mut nonstarter_count = 0;
    let mut result = IsNormalized::Yes;
    for ch in s {
        // For ASCII we know it's always allowed and a starter
        if ch <= '\x7f' {
            last_cc = 0;
            nonstarter_count = 0;
            continue;
        }

        // Otherwise, lookup the combining class and QC property
        let props = fast_tables::props(ch);
        let flags = props as u8;
        let cc = if flags & STARTER != 0 {
            0
        } else {
            (props >> 8) as u8
        };
        if last_cc > cc && cc != 0 {
            return IsNormalized::No;
        }
        match is_allowed(ch) {
            IsNormalized::Yes => (),
            IsNormalized::No => return IsNormalized::No,
            IsNormalized::Maybe => {
                result = IsNormalized::Maybe;
            }
        }
        if stream_safe {
            let (leading, trailing, decomp_len) = match fast_tables::stream_safe_special(ch) {
                Some(t) => t,
                None => {
                    let ns = if cc != 0 { 1u8 } else { 0u8 };
                    (ns, ns, 1)
                }
            };

            // If we're above `MAX_NONSTARTERS`, we're definitely *not*
            // stream-safe normalized.
            if nonstarter_count + leading as usize > stream_safe::MAX_NONSTARTERS {
                return IsNormalized::No;
            }
            if leading as usize == decomp_len as usize {
                nonstarter_count += decomp_len as usize;
            } else {
                nonstarter_count = trailing as usize;
            }
        }
        last_cc = cc;
    }
    result
}

/// Quickly check if a string is in NFC, potentially returning
/// `IsNormalized::Maybe` if further checks are necessary.  In this case a check
/// like `s.chars().nfc().eq(s.chars())` should suffice.
#[inline]
pub fn is_nfc_quick<I: Iterator<Item = char>>(s: I) -> IsNormalized {
    quick_check(s, tables::qc_nfc, false)
}

/// Quickly check if a string is in NFKC.
#[inline]
pub fn is_nfkc_quick<I: Iterator<Item = char>>(s: I) -> IsNormalized {
    quick_check(s, tables::qc_nfkc, false)
}

/// Quickly check if a string is in NFD.
#[inline]
pub fn is_nfd_quick<I: Iterator<Item = char>>(s: I) -> IsNormalized {
    quick_check(s, tables::qc_nfd, false)
}

/// Quickly check if a string is in NFKD.
#[inline]
pub fn is_nfkd_quick<I: Iterator<Item = char>>(s: I) -> IsNormalized {
    quick_check(s, tables::qc_nfkd, false)
}

/// Quickly check if a string is Stream-Safe NFC.
#[inline]
pub fn is_nfc_stream_safe_quick<I: Iterator<Item = char>>(s: I) -> IsNormalized {
    quick_check(s, tables::qc_nfc, true)
}

/// Quickly check if a string is Stream-Safe NFD.
#[inline]
pub fn is_nfd_stream_safe_quick<I: Iterator<Item = char>>(s: I) -> IsNormalized {
    quick_check(s, tables::qc_nfd, true)
}

/// Authoritatively check if a string is in NFC.
#[inline]
pub fn is_nfc(s: &str) -> bool {
    match quick_check_str(s, 0, false) {
        IsNormalized::Yes => true,
        IsNormalized::No => false,
        IsNormalized::Maybe => s.chars().eq(s.chars().nfc()),
    }
}

/// Authoritatively check if a string is in NFKC.
#[inline]
pub fn is_nfkc(s: &str) -> bool {
    match quick_check_str(s, 2, false) {
        IsNormalized::Yes => true,
        IsNormalized::No => false,
        IsNormalized::Maybe => s.chars().eq(s.chars().nfkc()),
    }
}

/// Authoritatively check if a string is in NFD.
#[inline]
pub fn is_nfd(s: &str) -> bool {
    match quick_check_str(s, 4, false) {
        IsNormalized::Yes => true,
        IsNormalized::No => false,
        IsNormalized::Maybe => s.chars().eq(s.chars().nfd()),
    }
}

/// Authoritatively check if a string is in NFKD.
#[inline]
pub fn is_nfkd(s: &str) -> bool {
    match quick_check_str(s, 6, false) {
        IsNormalized::Yes => true,
        IsNormalized::No => false,
        IsNormalized::Maybe => s.chars().eq(s.chars().nfkd()),
    }
}

/// Authoritatively check if a string is Stream-Safe NFC.
#[inline]
pub fn is_nfc_stream_safe(s: &str) -> bool {
    match quick_check_str(s, 0, true) {
        IsNormalized::Yes => true,
        IsNormalized::No => false,
        IsNormalized::Maybe => s.chars().eq(s.chars().stream_safe().nfc()),
    }
}

/// Authoritatively check if a string is Stream-Safe NFD.
#[inline]
pub fn is_nfd_stream_safe(s: &str) -> bool {
    match quick_check_str(s, 4, true) {
        IsNormalized::Yes => true,
        IsNormalized::No => false,
        IsNormalized::Maybe => s.chars().eq(s.chars().stream_safe().nfd()),
    }
}

#[cfg(test)]
mod tests {
    use super::{is_nfc_stream_safe_quick, is_nfd_stream_safe_quick, IsNormalized};

    #[test]
    fn test_stream_safe_nfd() {
        let okay = "Da\u{031b}\u{0316}\u{0317}\u{0318}\u{0319}\u{031c}\u{031d}\u{0300}\u{0301}\u{0302}\u{0303}\u{0304}\u{0305}\u{0306}\u{0307}\u{0308}\u{0309}\u{030a}\u{030b}\u{030c}\u{030d}\u{030e}\u{030f}\u{0310}\u{0311}\u{0312}\u{0313}\u{0314}\u{0315}\u{031a}ngerzone";
        assert_eq!(is_nfd_stream_safe_quick(okay.chars()), IsNormalized::Yes);

        let too_much = "Da\u{031b}\u{0316}\u{0317}\u{0318}\u{0319}\u{031c}\u{031d}\u{031e}\u{0300}\u{0301}\u{0302}\u{0303}\u{0304}\u{0305}\u{0306}\u{0307}\u{0308}\u{0309}\u{030a}\u{030b}\u{030c}\u{030d}\u{030e}\u{030f}\u{0310}\u{0311}\u{0312}\u{0313}\u{0314}\u{0315}\u{031a}ngerzone";
        assert_eq!(is_nfd_stream_safe_quick(too_much.chars()), IsNormalized::No);
    }

    #[test]
    fn test_stream_safe_nfc() {
        let okay = "ok\u{e0}\u{031b}\u{0316}\u{0317}\u{0318}\u{0319}\u{031c}\u{031d}\u{0301}\u{0302}\u{0303}\u{0304}\u{0305}\u{0306}\u{0307}\u{0308}\u{0309}\u{030a}\u{030b}\u{030c}\u{030d}\u{030e}\u{030f}\u{0310}\u{0311}\u{0312}\u{0313}\u{0314}\u{0315}\u{031a}y";
        assert_eq!(is_nfc_stream_safe_quick(okay.chars()), IsNormalized::Maybe);

        let too_much = "not ok\u{e0}\u{031b}\u{0316}\u{0317}\u{0318}\u{0319}\u{031c}\u{031d}\u{031e}\u{0301}\u{0302}\u{0303}\u{0304}\u{0305}\u{0306}\u{0307}\u{0308}\u{0309}\u{030a}\u{030b}\u{030c}\u{030d}\u{030e}\u{030f}\u{0310}\u{0311}\u{0312}\u{0313}\u{0314}\u{0315}\u{031a}y";
        assert_eq!(is_nfc_stream_safe_quick(too_much.chars()), IsNormalized::No);
    }
}

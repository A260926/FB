use crate::common::{push_char, push_uppercase, KeyBuf};
use smallvec::SmallVec;
use unicode_normalization::UnicodeNormalization;

pub fn isvowel(s: char) -> bool {
    matches!(s, 'A' | 'E' | 'I' | 'O' | 'U')
}

fn is_iey(s: char) -> bool {
    matches!(s, 'I' | 'E' | 'Y')
}

/// The Metaphone state machine. `v` is the uppercase, NFKD-decomposed
/// character sequence AFTER the leading-prefix skip (which is applied by the
/// caller on the pre-decomposition uppercase string, matching the original
/// implementation).
fn metaphone_run(v: &[char], out: &mut KeyBuf) {
    let mut ret: SmallVec<[char; 64]> = SmallVec::new();

    let mut i = 0;
    while i < v.len() {
        let c = v[i];
        let next = if i + 1 < v.len() { v[i + 1] } else { '*' };
        let nextnext = if i + 2 < v.len() { v[i + 2] } else { '*' };

        // skip doubles except for CC
        if c == next && c != 'C' {
            i += 1;
            continue;
        }

        match c {
            'A' | 'E' | 'I' | 'O' | 'U' => {
                if i == 0 || v[i - 1] == ' ' {
                    ret.push(c);
                }
            }
            'B' => {
                if (i == 0 || v[i - 1] != 'M') || next != '*' {
                    ret.push('B');
                }
            }
            'C' => {
                if next == 'I' && nextnext == 'A' || next == 'H' {
                    i += 1;
                    ret.push('X');
                } else if is_iey(next) {
                    i += 1;
                    ret.push('S');
                } else {
                    ret.push('K');
                }
            }
            'D' => {
                if next == 'G' && is_iey(nextnext) {
                    i += 2;
                    ret.push('J');
                } else {
                    ret.push('T');
                }
            }
            'F' | 'J' | 'L' | 'M' | 'N' | 'R' => {
                ret.push(c);
            }
            'G' => {
                if is_iey(next) {
                    ret.push('J');
                // '*' (end of string) is not a vowel, so a trailing GH also silences the G
                } else if (next == 'H' && !isvowel(nextnext)) || (next == 'N' && nextnext == '*') {
                    i += 1;
                } else {
                    ret.push('K');
                }
            }
            'H' => {
                if i == 0 || isvowel(next) || !isvowel(v[i - 1]) {
                    ret.push('H');
                }
            }
            'K' => {
                if i == 0 || v[i - 1] != 'C' {
                    ret.push('K');
                }
            }
            'P' => {
                if next == 'H' {
                    i += 1;
                    ret.push('F');
                } else {
                    ret.push('P');
                }
            }
            'Q' => {
                ret.push('K');
            }
            'S' => {
                if next == 'H' {
                    i += 1;
                    ret.push('X');
                } else if next == 'I' && (nextnext == 'O' || nextnext == 'A') {
                    i += 2;
                    ret.push('X');
                } else {
                    ret.push('S');
                }
            }
            'T' => {
                if next == 'I' && (nextnext == 'O' || nextnext == 'A') {
                    ret.push('X');
                } else if next == 'H' {
                    i += 1;
                    ret.push('0');
                } else if next != 'C' || nextnext != 'H' {
                    ret.push('T');
                }
            }
            'V' => {
                ret.push('F');
            }
            'W' => {
                if i == 0 && next == 'H' {
                    i += 1;
                    ret.push('W');
                } else if isvowel(next) {
                    ret.push('W');
                }
            }
            'X' => {
                if i == 0 {
                    if next == 'H' || (next == 'I' && (nextnext == 'O' || nextnext == 'A')) {
                        ret.push('X');
                    } else {
                        ret.push('S');
                    }
                } else {
                    ret.push('K');
                    ret.push('S');
                }
            }
            'Y' => {
                if isvowel(next) {
                    ret.push('Y');
                }
            }
            'Z' => {
                ret.push('S');
            }
            ' ' => {
                if !ret.is_empty() && ret[ret.len() - 1] != ' ' {
                    ret.push(' ');
                }
            }
            _ => {}
        };
        i += 1;
    }

    for k in ret {
        push_char(out, k);
    }
}

/// Write the Metaphone key of `s` as UTF-8 into `out`.
///
/// Same state machine as [`metaphone`]; the ASCII majority takes a direct
/// uppercase path, while every other input keeps the exact
/// `to_uppercase -> prefix check -> NFKD` pipeline of the original code.
pub fn metaphone_into(s: &str, out: &mut KeyBuf) {
    if s.is_empty() {
        return;
    }

    if s.is_ascii() {
        // For ASCII input uppercase maps each byte to one ASCII char and NFKD
        // is the identity, so the working sequence is built directly. The
        // prefix check on the uppercase sequence is equivalent to checking
        // the char vector.
        let mut v: SmallVec<[char; 64]> = s.chars().map(|c| c.to_ascii_uppercase()).collect();
        if v.starts_with(&['K', 'N'])
            || v.starts_with(&['G', 'N'])
            || v.starts_with(&['P', 'N'])
            || v.starts_with(&['W', 'R'])
            || v.starts_with(&['A', 'E'])
        {
            v.remove(0);
        }
        metaphone_run(&v, out);
        return;
    }

    let mut upper = KeyBuf::new();
    push_uppercase(s, &mut upper);
    let upper_str = std::str::from_utf8(&upper).expect("uppercased input is valid UTF-8");
    let mut v: SmallVec<[char; 64]> = upper_str.nfkd().collect();

    // The original prefix test runs on the uppercase string BEFORE NFKD
    // decomposition; e.g. "Kñight" uppercases to "KÑight" and must not match
    // "KN" even though NFKD turns Ñ into N + combining mark.
    if upper_str.starts_with("KN")
        || upper_str.starts_with("GN")
        || upper_str.starts_with("PN")
        || upper_str.starts_with("WR")
        || upper_str.starts_with("AE")
    {
        v.remove(0);
    }

    metaphone_run(&v, out);
}

pub fn metaphone(s: &str) -> String {
    let mut out = KeyBuf::new();
    metaphone_into(s, &mut out);
    String::from_utf8(out.into_vec()).expect("metaphone output is valid UTF-8")
}

#[cfg(test)]
mod test {
    use super::*;
    use crate::testutils::testutils;
    #[test]
    fn test_metaphone() {
        testutils::test_str_func("testdata/metaphone.csv", metaphone);
    }
}

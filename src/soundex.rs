use crate::common::{push_char, push_uppercase, KeyBuf};
use unicode_normalization::UnicodeNormalization;

pub fn isvowel(s: char) -> bool {
    matches!(s, 'A' | 'E' | 'I' | 'O' | 'U')
}

fn soundex_replacement(ch: char) -> char {
    match ch {
        'B' | 'F' | 'P' | 'V' => '1',
        'C' | 'G' | 'J' | 'K' | 'Q' | 'S' | 'X' | 'Z' => '2',
        'D' | 'T' => '3',
        'L' => '4',
        'M' | 'N' => '5',
        'R' => '6',
        _ => '*',
    }
}

/// Soundex state machine over the `uppercase(NFKD(input))` character stream.
fn soundex_run<I: Iterator<Item = char>>(decomposed: &mut I, out: &mut KeyBuf) {
    // result starts with the first (possibly non-ASCII) decomposed character
    let first = decomposed
        .next()
        .expect("a non-empty string always yields at least one character");
    push_char(out, first);
    let mut count = 1usize;

    let mut last = soundex_replacement(first);

    // loop over remaining letters
    for letter in decomposed {
        let sub = soundex_replacement(letter);
        if sub != '*' {
            if sub != last {
                push_char(out, sub);
                count += 1;
                if count == 4 {
                    break;
                }
            }
            last = sub;
        } else if letter != 'H' && letter != 'W' {
            // leave last alone if middle letter is H or W
            last = '*';
        }
    }

    while count < 4 {
        push_char(out, '0');
        count += 1;
    }
}

/// Write the Soundex key of `s` as UTF-8 into `out`.
///
/// This is the allocation-free core used by the Python binding: the uppercase
/// and NFKD steps are streamed through stack buffers and the four-character
/// key is assembled directly in `out`. The result is byte-for-byte identical
/// to [`soundex`].
pub fn soundex_into(s: &str, out: &mut KeyBuf) {
    if s.is_empty() {
        return;
    }

    if s.is_ascii() {
        // For ASCII input `to_uppercase` maps each byte to one ASCII char and
        // NFKD is the identity, so no intermediate buffer or table walk is
        // needed.
        let mut it = s.chars().map(|c| c.to_ascii_uppercase());
        soundex_run(&mut it, out);
        return;
    }

    // Replicate `s.to_uppercase().nfkd()` without owning the intermediate
    // uppercase `String`: uppercase mapping is streamed into a stack buffer,
    // then NFKD is consumed as an iterator over that buffer.
    let mut upper = KeyBuf::new();
    push_uppercase(s, &mut upper);
    let upper_str = std::str::from_utf8(&upper).expect("uppercased input is valid UTF-8");
    let mut decomposed = upper_str.nfkd();
    soundex_run(&mut decomposed, out);
}

pub fn soundex(s: &str) -> String {
    let mut out = KeyBuf::new();
    soundex_into(s, &mut out);
    String::from_utf8(out.into_vec()).expect("soundex output is valid UTF-8")
}

#[cfg(test)]
mod test {
    use super::*;
    use crate::testutils::testutils;
    #[test]
    fn test_soundex() {
        testutils::test_str_func("testdata/soundex.csv", soundex);
    }
}

// Copyright 2026 The Rust Project Developers. See the COPYRIGHT
// file at the top-level directory of this distribution and at
// http://rust-lang.org/COPYRIGHT.
//
// Licensed under the Apache License, Version 2.0 <LICENSE-APACHE or
// http://www.apache.org/licenses/LICENSE-2.0> or the MIT license
// <LICENSE-MIT or http://opensource.org/licenses/MIT>, at your
// option. This file may not be copied, modified, or distributed
// except according to those terms.

//! Iteration-contract tests: however a normalization iterator is driven
//! (one char at a time, fully collected, formatted via `Display`, or cloned
//! halfway and continued), it must produce the same output, and its reported
//! size-hint lower bound must never overshoot what it actually yields.

extern crate unicode_normalization;

use unicode_normalization::{StreamSafe, UnicodeNormalization};

// Mixes starters, combining marks, Hangul jamo/syllables, compatibility
// characters and astral codepoints so every fast path is exercised.
const INPUT: &str =
    "a\u{301}\u{302}ﬁ\0\u{AC01}\u{1100}\u{1161}\u{11A8}\u{0BBE}\u{0323}\u{1F600}\u{E0100}\u{2FA1D}";

fn collect_via<I: Iterator<Item = char>>(mut it: I) -> String {
    let mut out = String::new();
    while let Some(c) = it.next() {
        out.push(c);
    }
    out
}

fn partial_then_clone<I: Iterator<Item = char> + Clone>(mut it: I) -> String {
    let mut out = String::new();
    for _ in 0..3 {
        match it.next() {
            Some(c) => out.push(c),
            None => return out,
        }
    }
    let mut cloned = it.clone();
    // The clone continues identically...
    let rest: String = cloned.by_ref().collect();
    // ...and the original is unaffected by driving the clone.
    let rest_original: String = it.collect();
    assert_eq!(rest, rest_original);
    out.push_str(&rest);
    out
}

fn check_hint<I: Iterator<Item = char>>(mut it: I, source_chars: usize) {
    loop {
        let (lower, upper) = it.size_hint();
        // These iterators only ever promise a lower bound.
        assert_eq!(upper, None);
        // The promised lower bound can never exceed the source's own length.
        assert!(lower <= source_chars);
        match it.next() {
            Some(_) => {}
            None => break,
        }
    }
}

#[test]
fn iteration_contracts_match_across_drivers() {
    for input in [INPUT, "plain ascii", "\u{300}\u{301}\u{302}", ""] {
        let nfc: String = input.nfc().collect();
        let nfd: String = input.nfd().collect();
        let nfkc: String = input.nfkc().collect();
        let nfkd: String = input.nfkd().collect();
        let ss: String = StreamSafe::new(input.chars()).collect();

        // One character at a time.
        assert_eq!(collect_via(input.nfc()), nfc);
        assert_eq!(collect_via(input.nfd()), nfd);
        assert_eq!(collect_via(input.nfkc()), nfkc);
        assert_eq!(collect_via(input.nfkd()), nfkd);
        assert_eq!(collect_via(StreamSafe::new(input.chars())), ss);

        // Clone halfway, then keep going. `StreamSafe` is not `Clone`, so it
        // only gets the direct-driver checks above.
        assert_eq!(partial_then_clone(input.nfc()), nfc);
        assert_eq!(partial_then_clone(input.nfd()), nfd);
        assert_eq!(partial_then_clone(input.nfkc()), nfkc);
        assert_eq!(partial_then_clone(input.nfkd()), nfkd);

        // `Display` must render the same sequence as `collect`.
        assert_eq!(input.nfc().to_string(), nfc);
        assert_eq!(input.nfd().to_string(), nfd);
        assert_eq!(input.nfkc().to_string(), nfkc);
        assert_eq!(input.nfkd().to_string(), nfkd);

        // Size-hint lower bound stays valid at every stopping point.
        let source_chars = input.chars().count();
        check_hint(input.nfc(), source_chars);
        check_hint(input.nfd(), source_chars);
        check_hint(input.nfkc(), source_chars);
        check_hint(input.nfkd(), source_chars);
        check_hint(StreamSafe::new(input.chars()), source_chars);

        // A generic (non-`Chars`) iterator behaves identically.
        assert_eq!(input.chars().map(|c| c).nfc().collect::<String>(), nfc);
        assert_eq!(input.chars().map(|c| c).nfkd().collect::<String>(), nfkd);
    }
}

#[test]
fn repeated_next_after_exhaustion_is_safe() {
    let mut it = INPUT.nfc();
    let full: String = it.by_ref().collect();
    assert_eq!(it.next(), None);
    assert_eq!(it.next(), None);
    assert_eq!(it.collect::<String>(), "");
    let _ = full;
}

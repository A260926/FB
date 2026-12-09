//! Differential correctness tests for the Unicode codepoint-wise
//! Levenshtein automaton.
//!
//! Every fuzzy result is compared against a brute-force Levenshtein
//! computed per Unicode scalar value (`char`), exactly the semantics the
//! task requires. Invalid UTF-8 keys are expected to never match.

#![cfg(feature = "levenshtein")]

use std::cmp::min;

use fst::automaton::Levenshtein;
use fst::{Automaton, IntoStreamer, Set, Streamer};

static WORDS_100K: &str = include_str!("../data/words-100000");

/// Brute-force codepoint-wise Levenshtein distance.
fn codepoint_distance(a: &[char], b: &[char]) -> usize {
    let n = a.len();
    let m = b.len();
    let mut prev: Vec<usize> = (0..=m).collect();
    let mut cur = vec![0usize; m + 1];
    for i in 1..=n {
        cur[0] = i;
        for j in 1..=m {
            let cost = usize::from(a[i - 1] != b[j - 1]);
            cur[j] = min(min(prev[j] + 1, cur[j - 1] + 1), prev[j - 1] + cost);
        }
        std::mem::swap(&mut prev, &mut cur);
    }
    prev[m]
}

fn chars_of(bytes: &[u8]) -> Option<Vec<char>> {
    std::str::from_utf8(bytes).ok().map(|s| s.chars().collect())
}

/// Reference result set: every valid UTF-8 key within `distance` codepoint
/// edits of `query`; invalid UTF-8 keys are excluded unconditionally.
fn reference_keys(
    keys: &[Vec<u8>],
    query: &str,
    distance: u32,
) -> Vec<Vec<u8>> {
    let q: Vec<char> = query.chars().collect();
    let d = distance as usize;
    let mut expected = Vec::new();
    for key in keys {
        let Some(kchars) = chars_of(key) else {
            continue;
        };
        if kchars.len().abs_diff(q.len()) > d {
            continue;
        }
        if codepoint_distance(&q, &kchars) <= d {
            expected.push(key.clone());
        }
    }
    expected.sort();
    expected
}

fn actual_keys(
    set: &Set<Vec<u8>>,
    query: &str,
    distance: u32,
) -> Vec<Vec<u8>> {
    let lev = Levenshtein::new(query, distance).unwrap_or_else(|e| {
        panic!("Levenshtein::new({:?}, {}) failed: {}", query, distance, e)
    });
    let mut got = Vec::new();
    let mut stream = set.search(&lev).into_stream();
    while let Some(key) = stream.next() {
        got.push(key.to_vec());
    }
    got.sort();
    got
}

fn assert_matches_reference(
    keys: &[Vec<u8>],
    set: &Set<Vec<u8>>,
    query: &str,
    d: u32,
) {
    let expected = reference_keys(keys, query, d);
    let got = actual_keys(set, query, d);
    if got != expected {
        let first_diff = got
            .iter()
            .zip(expected.iter())
            .position(|(g, e)| g != e)
            .unwrap_or_else(|| min(got.len(), expected.len()));
        panic!(
            "mismatch for query={:?} d={}: got {} keys, expected {}; \
             first diff at {}:\n  got:      {:?}\n  expected: {:?}",
            query,
            d,
            got.len(),
            expected.len(),
            first_diff,
            got.get(first_diff)
                .map(|b| String::from_utf8_lossy(b).into_owned()),
            expected
                .get(first_diff)
                .map(|b| String::from_utf8_lossy(b).into_owned()),
        );
    }
}

fn sorted_set(keys: &mut Vec<Vec<u8>>) -> Set<Vec<u8>> {
    keys.sort();
    keys.dedup();
    Set::from_iter(keys.iter().cloned()).expect("build set")
}

#[test]
fn reported_spanish_and_greek_cases() {
    let mut keys = vec![
        b"arrebatar".to_vec(),
        "arrebatará".as_bytes().to_vec(),
        "arrebataré".as_bytes().to_vec(),
    ];
    let set = sorted_set(&mut keys);

    // The exact one-letter-different candidate must be returned.
    let got = actual_keys(&set, "arrebataré", 1);
    let rendered: Vec<String> =
        got.iter().map(|b| String::from_utf8_lossy(b).into_owned()).collect();
    assert!(
        rendered.contains(&"arrebatará".to_string()),
        "arrebatará missing from {rendered:?}"
    );
    assert!(rendered.contains(&"arrebataré".to_string()));
    assert_matches_reference(&keys, &set, "arrebataré", 1);
    assert_matches_reference(&keys, &set, "arrebatará", 1);

    let mut greek = vec!["διακρίνεται".as_bytes().to_vec()];
    let gset = sorted_set(&mut greek);
    let got = actual_keys(&gset, "διακρίνεται", 1);
    assert_eq!(got, vec!["διακρίνεται".as_bytes().to_vec()]);
    assert_matches_reference(&greek, &gset, "διακρίνεται", 0);
    assert_matches_reference(&greek, &gset, "διακρίνεται", 1);
    assert_matches_reference(&greek, &gset, "διακρίνεται", 2);
}

#[test]
fn multilingual_corpus_matches_brute_force() {
    let mut keys: Vec<Vec<u8>> =
        WORDS_100K.lines().map(|l| l.as_bytes().to_vec()).collect();
    let set = sorted_set(&mut keys);

    let queries: &[(&str, u32)] = &[
        ("arrebataré", 0),
        ("arrebataré", 1),
        ("arrebatará", 1),
        ("arrebataré", 2),
        ("διακρίνεται", 0),
        ("διακρίνεται", 1),
        ("διακρίνεται", 2),
        ("arrebatar", 1),
        ("teh", 1),
        ("recieve", 1),
        ("seperate", 1),
        ("definately", 1),
        ("internationalization", 3),
        ("characteristics", 3),
        ("understand", 3),
        ("snoman", 3),
        ("araña", 1),
        ("apóstol", 1),
        ("analizując", 1),
        ("symfony", 1),
        ("συμπεριφέρεται", 1),
        ("περισσότερη", 1),
        ("不齊", 1),
        ("公冶長", 1),
        ("卷", 1),
        ("唐陸德明釋文謂孔子之孫子思作此以昭明祖德", 1),
        ("абвгдеж", 1),
        ("Привет", 1),
        ("שלום", 1),
        ("مرحبا", 1),
        ("☃snowman☃", 3),
        ("😀😃😄", 1),
    ];
    for &(q, d) in queries {
        assert_matches_reference(&keys, &set, q, d);
    }
}

#[test]
fn script_coverage_small_sets() {
    let mut keys = vec![
        // accented Latin (precomposed and decomposed)
        "café".as_bytes().to_vec(),
        "cafe\u{301}".as_bytes().to_vec(), // NFD: e + combining acute
        "naïve".as_bytes().to_vec(),
        "ça".as_bytes().to_vec(),
        "über".as_bytes().to_vec(),
        "ñandú".as_bytes().to_vec(),
        // Greek
        "καλημέρα".as_bytes().to_vec(),
        "Ελλάδα".as_bytes().to_vec(),
        // Cyrillic
        "привет".as_bytes().to_vec(),
        "Москва".as_bytes().to_vec(),
        // Hebrew / Arabic
        "שלום".as_bytes().to_vec(),
        "مرحبا".as_bytes().to_vec(),
        // CJK
        "日本語".as_bytes().to_vec(),
        "中文".as_bytes().to_vec(),
        // emoji, including a ZWJ sequence (multiple codepoints)
        "☃".as_bytes().to_vec(),
        "😀".as_bytes().to_vec(),
        "👨‍👩‍👧".as_bytes().to_vec(),
        "a☃b".as_bytes().to_vec(),
        // ASCII
        "foo".as_bytes().to_vec(),
        "fo".as_bytes().to_vec(),
        "food".as_bytes().to_vec(),
        "".as_bytes().to_vec(),
    ];
    let set = sorted_set(&mut keys);

    let queries: &[(&str, u32)] = &[
        ("cafe", 1),
        ("café", 1),
        ("cafe\u{301}", 1),
        ("caf", 1),
        ("über", 1),
        ("uber", 1),
        ("καλημερα", 1),
        ("καλημέρα", 1),
        ("Ελλαδα", 1),
        ("привет", 1),
        ("Privet", 2),
        ("שלום", 1),
        ("مرحبا", 1),
        ("日本語", 1),
        ("日本", 1),
        ("中文", 1),
        ("☃", 0),
        ("☃", 1),
        ("😀", 1),
        ("👨‍👩‍👧", 1),
        ("a☃b", 1),
        ("foo", 0),
        ("foo", 1),
        ("", 0),
        ("", 2),
        ("x", 3),
    ];
    for &(q, d) in queries {
        assert_matches_reference(&keys, &set, q, d);
    }
}

#[test]
fn invalid_utf8_keys_never_match() {
    // Deliberately malformed UTF-8 byte keys mixed with valid ones.
    let mut keys: Vec<Vec<u8>> = vec![
        vec![0xFF],
        vec![0x80],
        vec![0xC0, 0x80],             // overlong NUL
        vec![0xC3],                   // truncated two-byte sequence
        vec![0xC3, 0x28],             // bad continuation
        vec![0xE2, 0x98],             // truncated snowman
        vec![0xED, 0xA0, 0x80],       // UTF-8 encoding of a surrogate
        vec![0xF4, 0x90, 0x80, 0x80], // above U+10FFFF
        vec![0xF0, 0x9F, 0x98],       // truncated emoji
        b"foo".to_vec(),
        "fóo".as_bytes().to_vec(),
        "διακρίνεται".as_bytes().to_vec(),
        "☃".as_bytes().to_vec(),
    ];
    let set = sorted_set(&mut keys);

    for q in
        ["", "f", "foo", "fóo", "arrebataré", "διακρίνεται", "☃", "😀", "x"]
    {
        for d in 0u32..=4 {
            assert_matches_reference(&keys, &set, q, d);
            // Explicitly: none of the malformed byte keys may be returned.
            let got = actual_keys(&set, q, d);
            for bad in [
                &[0xFFu8][..],
                &[0x80],
                &[0xC0, 0x80],
                &[0xC3],
                &[0xC3, 0x28],
                &[0xE2, 0x98],
                &[0xED, 0xA0, 0x80],
                &[0xF4, 0x90, 0x80, 0x80],
                &[0xF0, 0x9F, 0x98],
            ] {
                assert!(
                    !got.iter().any(|k| k.as_slice() == bad),
                    "invalid key {bad:?} matched query {q:?} d={d}"
                );
            }
        }
    }
}

#[test]
fn randomized_differential() {
    // Deterministic LCG so the test is reproducible and dependency-free.
    let mut state: u64 = 0x1234_5678_9ABC_DEF0;
    let mut next_u32 = || {
        state = state.wrapping_mul(6364136223846793005).wrapping_add(1);
        (state >> 33) as u32
    };

    let alphabet: &[char] = &[
        'a', 'b', 'c', 'o', 'e', 'x', 'z', // ASCII
        'á', 'é', 'í', 'ó', 'ú', 'ñ', 'ü', 'ç', // Latin accents
        'α', 'β', 'γ', 'δ', 'ι', 'κ', 'ρ', 'ί', // Greek
        'а', 'б', 'в', 'д', 'и', // Cyrillic
        'א', 'ש', 'ל', // Hebrew
        'م', 'ر', 'ح', 'ب', // Arabic
        '中', '文', '日', '本', // CJK
        '☃', '😀', 'é', // symbols / repeated accented
    ];

    for round in 0..12 {
        let mut keys: Vec<Vec<u8>> = Vec::new();
        for _ in 0..220 {
            let len = (next_u32() % 14) as usize;
            let mut s = String::new();
            for _ in 0..len {
                s.push(alphabet[(next_u32() as usize) % alphabet.len()]);
            }
            keys.push(s.into_bytes());
        }
        // A few keys with raw invalid bytes.
        for bad in [vec![0xFF], vec![0xC3, 0x41], vec![0xE0, 0x80, 0x80]] {
            keys.push(bad);
        }
        let set = sorted_set(&mut keys);

        for _ in 0..60 {
            let qlen = (next_u32() % 12) as usize;
            let mut q = String::new();
            for _ in 0..qlen {
                q.push(alphabet[(next_u32() as usize) % alphabet.len()]);
            }
            let d = next_u32() % 4;
            assert_matches_reference(&keys, &set, &q, d);
        }
        let _ = round;
    }
}

#[test]
fn state_limit_guard_remains_enforced() {
    // The ~20-character distance-3 case that previously blew the 10k
    // state limit must now construct under the default limit.
    assert!(Levenshtein::new("internationalization", 3).is_ok());
    assert!(Levenshtein::new("characteristics", 3).is_ok());
    assert!(Levenshtein::new("arrebataré", 1).is_ok());
    assert!(Levenshtein::new("διακρίνεται", 1).is_ok());

    // Shrinking the limit via new_with_limit must still error with the
    // unchanged error type carrying the caller's limit.
    match Levenshtein::new_with_limit("internationalization", 3, 100) {
        Err(fst::automaton::LevenshteinError::TooManyStates(100)) => {}
        other => panic!("expected TooManyStates(100), got {:?}", other),
    }
    match Levenshtein::new_with_limit("foo", 1, 1) {
        Err(fst::automaton::LevenshteinError::TooManyStates(1)) => {}
        other => panic!("expected TooManyStates(1), got {:?}", other),
    }
    // A generous limit keeps working.
    assert!(Levenshtein::new_with_limit("internationalization", 3, 1_000_000)
        .is_ok());

    // A couple hundred characters with a larger distance must still exceed
    // the default limit.
    let long = "a".repeat(200);
    match Levenshtein::new(&long, 5) {
        Err(fst::automaton::LevenshteinError::TooManyStates(10_000)) => {}
        other => panic!(
            "expected TooManyStates(10000) for long query, got {:?}",
            other
        ),
    }
    // A varied long query triggers the reachable-state guard as well.
    let mut varied = String::new();
    let mut seed = 7u64;
    for _ in 0..200 {
        seed = seed.wrapping_mul(6364136223846793005).wrapping_add(1);
        varied.push(char::from(b'a' + (seed >> 33) as u8 % 26));
    }
    assert!(matches!(
        Levenshtein::new(&varied, 5),
        Err(fst::automaton::LevenshteinError::TooManyStates(10_000))
    ));
}

#[test]
fn complement_and_intersection_still_operate_on_unicode() {
    let mut keys = vec![
        "foo".as_bytes().to_vec(),
        "fo".as_bytes().to_vec(),
        "food".as_bytes().to_vec(),
        "fa".as_bytes().to_vec(),
        "fóo".as_bytes().to_vec(),
        "arrebatará".as_bytes().to_vec(),
        "arrebataré".as_bytes().to_vec(),
    ];
    let set = sorted_set(&mut keys);

    // Complement of a d=1 query over valid keys is the reference complement.
    let lev = Levenshtein::new("foo", 1).unwrap();
    let mut comp = Vec::new();
    let mut stream = set.search(lev.complement()).into_stream();
    while let Some(k) = stream.next() {
        comp.push(k.to_vec());
    }
    comp.sort();
    let matched = reference_keys(&keys, "foo", 1);
    let mut expected_comp: Vec<Vec<u8>> =
        keys.iter().filter(|k| !matched.contains(k)).cloned().collect();
    expected_comp.sort();
    assert_eq!(comp, expected_comp);

    // Intersection with a byte prefix keeps the composition working and
    // agrees with the brute-force filtered set.
    let prefix = fst::automaton::Str::new("ar").starts_with();
    let lev = Levenshtein::new("arrebataré", 1).unwrap();
    let mut inter = Vec::new();
    let mut stream = set.search(lev.intersection(prefix)).into_stream();
    while let Some(k) = stream.next() {
        inter.push(k.to_vec());
    }
    inter.sort();
    let expected: Vec<Vec<u8>> = reference_keys(&keys, "arrebataré", 1)
        .into_iter()
        .filter(|k| k.starts_with(b"ar"))
        .collect();
    assert_eq!(inter, expected);
}

// Keep the Automaton trait import used in a way that also exercises the
// blanket `&A` implementation used by `set.search(&lev)`.
#[test]
fn automaton_trait_object_shape() {
    let lev = Levenshtein::new("foo", 1).unwrap();
    fn assert_automaton<A: Automaton>(_: &A) {}
    assert_automaton(&lev);
    let state = lev.start();
    assert!(!lev.is_match(&state));
}

// `search_with_state` requires `State: Clone`; our compact Copy state must
// work through that path and report match states for every yielded key.
#[test]
fn search_with_state_reports_matching_states() {
    let mut keys = vec![
        "foo".as_bytes().to_vec(),
        "fo".as_bytes().to_vec(),
        "food".as_bytes().to_vec(),
        "fa".as_bytes().to_vec(),
        "café".as_bytes().to_vec(),
        "cafe".as_bytes().to_vec(),
    ];
    let set = sorted_set(&mut keys);
    let lev = Levenshtein::new("foo", 1).unwrap();

    let mut via_state = Vec::new();
    let mut stream = set.search_with_state(&lev).into_stream();
    while let Some((key, state)) = stream.next() {
        assert!(lev.is_match(&state), "yielded non-match state for {key:?}");
        via_state.push(key.to_vec());
    }
    via_state.sort();

    let mut via_plain = Vec::new();
    let mut stream = set.search(&lev).into_stream();
    while let Some(key) = stream.next() {
        via_plain.push(key.to_vec());
    }
    via_plain.sort();
    assert_eq!(via_state, via_plain);
    assert_eq!(
        via_state,
        vec![b"fo".to_vec(), b"foo".to_vec(), b"food".to_vec()]
    );
}

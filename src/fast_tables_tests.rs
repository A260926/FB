// Copyright 2026 The Rust Project Developers. See the COPYRIGHT
// file at the top-level directory of this distribution and at
// http://rust-lang.org/COPYRIGHT.
//
// Licensed under the Apache License, Version 2.0 <LICENSE-APACHE or
// http://www.apache.org/licenses/LICENSE-2.0> or the MIT license
// <LICENSE-MIT or http://opensource.org/licenses/MIT>, at your
// option. This file may not be copied, modified, or distributed
// except according to those terms.

//! Exhaustive verification that the packed `fast_tables` data and the
//! stream-safe classification built from it agree, for every Unicode
//! codepoint, with the original minimal-perfect-hash lookups and generated
//! quick-check functions.

// The test harness always links std even when the crate itself is no_std;
// the `extern crate` declaration itself lives at the crate root (see lib.rs).

use crate::fast_tables;
use crate::lookups;
use crate::quick_check::IsNormalized;
use crate::stream_safe;
use crate::tables;

fn qc_bits(v: &IsNormalized) -> u8 {
    match v {
        IsNormalized::Yes => 0,
        IsNormalized::No => 1,
        IsNormalized::Maybe => 2,
    }
}

#[test]
fn fast_tables_match_generated_lookups_for_every_codepoint() {
    let mut bad_qc = 0;
    let mut bad_ccc = 0;
    let mut bad_ss = 0;
    for cp in 0..=0x10FFFFu32 {
        let c = match char::from_u32(cp) {
            Some(c) => c,
            None => continue,
        };
        let props = fast_tables::props(c);
        let want = [
            tables::qc_nfc(c),
            tables::qc_nfkc(c),
            tables::qc_nfd(c),
            tables::qc_nfkd(c),
        ];
        let qc_byte = (props >> 16) as u8;
        for (k, w) in want.iter().enumerate() {
            let got = (qc_byte >> (2 * k)) & 0x3;
            if got != qc_bits(w) {
                bad_qc += 1;
                if bad_qc <= 10 {
                    println!(
                        "QC mismatch U+{:04X} form {}: got {} want {:?}",
                        cp, k, got, w
                    );
                }
            }
        }
        let ccc_old = lookups::canonical_combining_class(c);
        let ccc_new = {
            let starter = props as u8 & (1 << 5) != 0;
            if starter {
                0
            } else {
                (props >> 8) as u8
            }
        };
        if ccc_old != ccc_new {
            bad_ccc += 1;
            if bad_ccc <= 10 {
                println!(
                    "ccc mismatch U+{:04X}: got {} want {}",
                    cp, ccc_new, ccc_old
                );
            }
        }
        // Original classify_nonstarters logic, inlined from the pre-fast-path
        // implementation.
        let old = if crate::normalize::is_hangul_syllable(c) {
            stream_safe::Decomposition {
                leading_nonstarters: 0,
                trailing_nonstarters: 0,
                decomposition_len: crate::normalize::hangul_decomposition_length(c),
            }
        } else if let Some(decomp) = lookups::compatibility_fully_decomposed(c)
            .or_else(|| lookups::canonical_fully_decomposed(c))
        {
            stream_safe::Decomposition {
                leading_nonstarters: tables::stream_safe_leading_nonstarters(c),
                trailing_nonstarters: lookups::stream_safe_trailing_nonstarters(c),
                decomposition_len: decomp.len(),
            }
        } else {
            let ns = if lookups::canonical_combining_class(c) != 0 {
                1
            } else {
                0
            };
            stream_safe::Decomposition {
                leading_nonstarters: ns,
                trailing_nonstarters: ns,
                decomposition_len: 1,
            }
        };
        let new = if c <= '\x7f' {
            stream_safe::Decomposition {
                leading_nonstarters: 0,
                trailing_nonstarters: 0,
                decomposition_len: 1,
            }
        } else if crate::normalize::is_hangul_syllable(c) {
            stream_safe::Decomposition {
                leading_nonstarters: 0,
                trailing_nonstarters: 0,
                decomposition_len: crate::normalize::hangul_decomposition_length(c),
            }
        } else if let Some((l, t, d)) = fast_tables::stream_safe_special(c) {
            stream_safe::Decomposition {
                leading_nonstarters: l as usize,
                trailing_nonstarters: t as usize,
                decomposition_len: d as usize,
            }
        } else {
            let ns = if ccc_new != 0 { 1 } else { 0 };
            stream_safe::Decomposition {
                leading_nonstarters: ns,
                trailing_nonstarters: ns,
                decomposition_len: 1,
            }
        };
        if old.leading_nonstarters != new.leading_nonstarters
            || old.trailing_nonstarters != new.trailing_nonstarters
            || old.decomposition_len != new.decomposition_len
        {
            bad_ss += 1;
            if bad_ss <= 10 {
                println!(
                    "ss mismatch U+{:04X}: old ({},{},{}) new ({},{},{})",
                    cp,
                    old.leading_nonstarters,
                    old.trailing_nonstarters,
                    old.decomposition_len,
                    new.leading_nonstarters,
                    new.trailing_nonstarters,
                    new.decomposition_len
                );
            }
        }
    }
    assert_eq!((bad_qc, bad_ccc, bad_ss), (0, 0, 0));
}

#[test]
fn composition_second_flag_covers_decomposition_components() {
    // Every last component of a canonical decomposition, plus the Hangul V/T
    // jamo ranges, must be marked as a possible composition second component.
    let mut bad = 0;
    for cp in 0..=0x10FFFFu32 {
        let c = match char::from_u32(cp) {
            Some(c) => c,
            None => continue,
        };
        if let Some(decomp) = lookups::canonical_fully_decomposed(c) {
            if let Some(&last) = decomp.last() {
                if fast_tables::props(last) as u8 & (1 << 4) == 0 {
                    bad += 1;
                    if bad <= 10 {
                        println!("unmarked decomposition component U+{:04X}", last as u32);
                    }
                }
            }
        }
    }
    for cp in (0x1161..=0x1175).chain(0x11A8..=0x11C2) {
        let c = char::from_u32(cp).unwrap();
        if fast_tables::props(c) as u8 & (1 << 4) == 0 {
            bad += 1;
            if bad <= 10 {
                println!("unmarked Hangul jamo U+{:04X}", cp);
            }
        }
    }
    assert_eq!(bad, 0);
}

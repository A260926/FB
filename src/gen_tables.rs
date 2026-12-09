// Generator for the compact property tables in `fast_tables.rs`.
//
// This module is compiled only for tests and its entry point is `#[ignore]`,
// so a normal `cargo test` never runs it. Refresh the generated tables with:
//
//     cargo test --release generate_fast_tables -- --ignored --nocapture
//
// Every value is derived from the existing minimal-perfect-hash lookups and
// the existing `tables::qc_*` functions, so the supported Unicode version and
// every property value stay exactly in sync with the rest of the crate.

// The test harness always links std even when the crate itself is no_std;
// the `extern crate` declaration itself lives at the crate root (see lib.rs).
use std::prelude::v1::*;

use crate::lookups;
use crate::normalize::{decompose_compatible, is_hangul_syllable};
use crate::quick_check::IsNormalized;
use crate::tables;
use std::collections::HashMap;
use std::fmt::Write as _;
use std::fs;

const PAGE_SHIFT: u32 = 8;
const PAGE_SIZE: usize = 1 << PAGE_SHIFT;
const NUM_PAGES: usize = 0x110000 / PAGE_SIZE;

fn qc_bits(v: IsNormalized) -> u8 {
    match v {
        IsNormalized::Yes => 0,
        IsNormalized::No => 1,
        IsNormalized::Maybe => 2,
    }
}

#[test]
#[ignore]
fn generate_fast_tables() {
    // Per-codepoint packed rows, gathered before being split into pages.
    let mut qc_row = vec![0u8; 0x110000];
    let mut flag_row = vec![0u8; 0x110000];
    let mut ccc_row = vec![0u8; 0x110000];
    let mut ss_special = Vec::new();
    let mut composition_second = vec![false; 0x110000];

    // Hangul composition second components: V jamo (L+V -> LV syllable)
    // and T jamo (LV+T -> LVT syllable). These have ccc 0 and do not appear
    // in the MPH tables, so mark them explicitly.
    for cp in 0x1161..=0x1175 {
        composition_second[cp] = true;
    }
    for cp in 0x11A8..=0x11C2 {
        composition_second[cp] = true;
    }

    for cp in 0..=0x10FFFFu32 {
        let c = match char::from_u32(cp) {
            Some(c) => c,
            None => continue,
        };
        let ccc = lookups::canonical_combining_class(c);
        ccc_row[cp as usize] = ccc;

        // QC properties must be recorded for Hangul syllables too: they are
        // NFD/NFKD quick-check `No`, even though their decomposition and
        // stream-safe classification are handled algorithmically.
        let qc = qc_bits(tables::qc_nfc(c))
            | (qc_bits(tables::qc_nfkc(c)) << 2)
            | (qc_bits(tables::qc_nfd(c)) << 4)
            | (qc_bits(tables::qc_nfkd(c)) << 6);
        qc_row[cp as usize] = qc;

        let mut flags = 0u8;
        if let Some(decomp) = lookups::canonical_fully_decomposed(c) {
            flags |= 1 << 0;
            // The last component of a canonical decomposition is a possible
            // second component of a canonical composition.
            if let Some(&last) = decomp.last() {
                composition_second[last as usize] = true;
            }
        }
        if lookups::compatibility_fully_decomposed(c).is_some() {
            flags |= 1 << 1;
        }
        if lookups::cjk_compat_variants_fully_decomposed(c).is_some() {
            flags |= 1 << 2;
        }

        // Stream-safe classification of Hangul syllables is produced
        // algorithmically by the hot path (`is_hangul_syllable` branch), so do
        // not enumerate them in the special table.
        if !is_hangul_syllable(c) {
            // Recompute the classification straight from the original MPH
            // lookups rather than calling `stream_safe::classify_nonstarters`,
            // so regeneration never depends on previously generated output.
            let nfkd_len = {
                let mut n = 0usize;
                decompose_compatible(c, |_| n += 1);
                n
            };
            let (leading, trailing, len) = match lookups::compatibility_fully_decomposed(c)
                .or_else(|| lookups::canonical_fully_decomposed(c))
            {
                Some(_) => (
                    tables::stream_safe_leading_nonstarters(c),
                    lookups::stream_safe_trailing_nonstarters(c),
                    nfkd_len,
                ),
                None => {
                    let ns = if ccc != 0 { 1 } else { 0 };
                    (ns, ns, 1)
                }
            };
            let default = if ccc != 0 {
                (1usize, 1usize, 1usize)
            } else {
                (0, 0, 1)
            };
            let actual = (leading, trailing, len);
            if actual != default {
                flags |= 1 << 3;
                ss_special.push((cp, leading, trailing, len));
            }
        }
        flag_row[cp as usize] = flags;
    }

    // Bit 4: character can occur as the second component of some canonical
    // composition (including Hangul V/T jamo handled above). Folded into the
    // flag page table after the full scan so every decomposition is seen.
    for cp in 0..0x110000usize {
        if composition_second[cp] {
            flag_row[cp] |= 1 << 4;
        }
        // Bit 5: starter, i.e. canonical combining class 0. Hangul syllables
        // are skipped above and handled algorithmically in the hot paths.
        if ccc_row[cp] == 0 {
            flag_row[cp] |= 1 << 5;
        }
    }

    // Pack every per-codepoint byte into one word: flags in bits 0..8,
    // canonical combining class in 8..16 and the four quick-check pairs in
    // 16..24. One page lookup then yields all of them.
    let prop_row: Vec<u32> = (0..0x110000)
        .map(|cp| flag_row[cp] as u32 | ((ccc_row[cp] as u32) << 8) | ((qc_row[cp] as u32) << 16))
        .collect();

    // BMP codepoints are reached directly with one load; astral planes keep
    // the interning page scheme because their contents are sparse.
    const BMP: usize = 0x10000;
    let bmp_row = &prop_row[..BMP];

    let astral_rows = &prop_row[BMP..];
    let num_astral_pages = astral_rows.len() / PAGE_SIZE;
    let mut prop_pages: HashMap<Vec<u32>, u16> = HashMap::new();
    let mut prop_store: Vec<Vec<u32>> = Vec::new();
    let mut prop_index = Vec::with_capacity(num_astral_pages);
    for p in 0..num_astral_pages {
        let slice = astral_rows[p * PAGE_SIZE..(p + 1) * PAGE_SIZE].to_vec();
        let next = prop_pages.len() as u16 + 1;
        let id = *prop_pages.entry(slice.clone()).or_insert_with(|| {
            prop_store.push(slice);
            next
        });
        prop_index.push(id);
    }

    let mut out = String::new();
    out.push_str(
        "// Copyright 2012-2015 The Rust Project Developers. See the COPYRIGHT\n\
         // file at the top-level directory of this distribution and at\n\
         // http://rust-lang.org/COPYRIGHT.\n\
         //\n\
         // Licensed under the Apache License, Version 2.0 <LICENSE-APACHE or\n\
         // http://www.apache.org/licenses/LICENSE-2.0> or the MIT license\n\
         // <LICENSE-MIT or http://opensource.org/licenses/MIT>, at your\n\
         // option. This file may not be copied, modified, or distributed\n\
         // except according to those terms.\n\n\
         // @generated by `cargo test --release generate_fast_tables -- --ignored`\n\
         // (see src/gen_tables.rs). Do not edit by hand; every value is derived\n\
         // from the MPH lookups and qc_* functions elsewhere in this crate.\n\n\
         // Each table item carries `#[rustfmt::skip]` so the dense layout\n\
         // survives `cargo fmt` and regeneration stays byte-stable.\n\n",
    );

    writeln!(&mut out, "#[rustfmt::skip]").unwrap();
    writeln!(&mut out, "pub(crate) const BMP_PROPS: [u32; {}] = [", BMP).unwrap();
    for chunk in bmp_row.chunks(8) {
        out.push_str("    ");
        for v in chunk {
            write!(&mut out, "0x{:08x}, ", v).unwrap();
        }
        out.push('\n');
    }
    out.push_str("];\n\n");

    writeln!(&mut out, "#[rustfmt::skip]").unwrap();
    writeln!(&mut out, "pub(crate) const ASTRAL_PAGE_INDEX: &[u16] = &[").unwrap();
    for chunk in prop_index.chunks(16) {
        out.push_str("    ");
        for v in chunk {
            write!(&mut out, "{}, ", v).unwrap();
        }
        out.push('\n');
    }
    out.push_str("];\n\n");

    writeln!(&mut out, "#[rustfmt::skip]").unwrap();
    writeln!(&mut out, "pub(crate) const ASTRAL_PAGES: &[&[u32]] = &[").unwrap();
    out.push_str("    &[0u32; 256],\n");
    for page in &prop_store {
        out.push_str("    &[");
        for (i, v) in page.iter().enumerate() {
            if i % 8 == 0 {
                out.push_str("\n        ");
            }
            write!(&mut out, "0x{:08x}, ", v).unwrap();
        }
        out.push_str("\n    ],\n");
    }
    out.push_str("];\n\n");

    writeln!(&mut out, "#[rustfmt::skip]").unwrap();
    writeln!(&mut out, "pub(crate) const SS_CP: &[char] = &[").unwrap();
    for chunk in ss_special.chunks(12) {
        out.push_str("    ");
        for (cp, _, _, _) in chunk {
            write!(&mut out, "'\\u{{{:04X}}}', ", cp).unwrap();
        }
        out.push('\n');
    }
    out.push_str("];\n\n");

    for (name, field) in [("SS_LEADING", 1usize), ("SS_TRAILING", 2), ("SS_LEN", 3)] {
        writeln!(&mut out, "#[rustfmt::skip]").unwrap();
        writeln!(&mut out, "pub(crate) const {}: &[u8] = &[", name).unwrap();
        for chunk in ss_special.chunks(16) {
            out.push_str("    ");
            for row in chunk {
                let value = match field {
                    1 => row.1,
                    2 => row.2,
                    _ => row.3,
                };
                write!(&mut out, "{}, ", value).unwrap();
            }
            out.push('\n');
        }
        out.push_str("];\n\n");
    }

    out.push_str(
        "\
/// Packed properties for one codepoint: flags (bits 0..8), canonical
/// combining class (bits 8..16), quick-check pairs (bits 16..24).
///
/// BMP codepoints resolve with a single indexed load; astral codepoints use
/// the interning page table, which covers 0x10000..=0x10FFFF.
#[inline]
pub(crate) fn props(c: char) -> u32 {
    let cp = c as usize;
    if cp < 0x10000 {
        BMP_PROPS[cp]
    } else {
        let p = (cp - 0x10000) >> 8;
        ASTRAL_PAGES[ASTRAL_PAGE_INDEX[p] as usize][cp & 0xff]
    }
}

/// Canonical combining class.
#[inline]
pub(crate) fn ccc(c: char) -> u8 {
    (props(c) >> 8) as u8
}

/// Stream-safe classification for characters whose NFKD nonstarter counts
/// differ from the generic default; `None` means use the ccc-based default.
#[inline]
pub(crate) fn stream_safe_special(c: char) -> Option<(u8, u8, u8)> {
    match SS_CP.binary_search(&c) {
        Ok(i) => Some((SS_LEADING[i], SS_TRAILING[i], SS_LEN[i])),
        Err(_) => None,
    }
}
",
    );

    let manifest = env!("CARGO_MANIFEST_DIR");
    let path = std::path::Path::new(manifest).join("src/fast_tables.rs");
    fs::write(path, out).unwrap();
    println!("fast_tables.rs regenerated");
}

// Copyright 2019 The Rust Project Developers. See the COPYRIGHT
// file at the top-level directory of this distribution and at
// http://rust-lang.org/COPYRIGHT.
//
// Licensed under the Apache License, Version 2.0 <LICENSE-APACHE or
// http://www.apache.org/licenses/LICENSE-2.0> or the MIT license
// <LICENSE-MIT or http://opensource.org/licenses/MIT>, at your
// option. This file may not be copied, modified, or distributed
// except according to those terms.

//! Lookups of unicode properties using minimal perfect hashing.

use crate::perfect_hash::mph_lookup;
use crate::tables::*;

/// Look up the canonical combining class for a codepoint.
///
/// The value returned is as defined in the Unicode Character Database.
///
/// This is the low byte of the packed direct property table over every Unicode
/// scalar value; the table is generated from the same data as the
/// minimal-perfect-hash tables and returns exactly the same value (zero for
/// codepoints with no combining class).
#[inline]
pub fn canonical_combining_class(c: char) -> u8 {
    crate::props_table::NORMALIZATION_PROPS[c as u32 as usize] as u8
}

pub(crate) fn composition_table(c1: char, c2: char) -> Option<char> {
    if c1 < '\u{10000}' && c2 < '\u{10000}' {
        // Compact first-component index generated from the same BMP
        // composition pairs as the minimal-perfect-hash table.
        let info = crate::compose_table::COMPOSE_FIRST_INFO[c1 as u32 as usize];
        if info != 0 {
            let count = (info & 0xffff) as usize;
            let offset = (info >> 16) as usize;
            let key2 = c2 as u32;
            for &(second, result) in &crate::compose_table::COMPOSE_PAIRS[offset..offset + count] {
                if second == key2 {
                    return Some(result);
                }
                if second > key2 {
                    break; // pairs are sorted by second component
                }
            }
        }
        None
    } else {
        composition_table_astral(c1, c2)
    }
}

/// Whether `compose(k, ch)` is guaranteed to be `None` without evaluating the
/// full composition lookup. Used on the hot starter-to-starter path: Hangul
/// composition is handled separately and the BMP first-component index has no
/// descriptor for `k`, so no BMP pair can match.
#[inline]
pub(crate) fn composition_definitely_misses(k: char, ch: char) -> bool {
    // The first-component index only covers BMP pairs; astral pairs are
    // handled by `composition_table_astral`, so never shortcut those.
    if k as u32 >= 0x10000 || ch as u32 >= 0x10000 {
        return false;
    }
    fn hangul_related(c: char) -> bool {
        let u = c as u32;
        (0x1100..=0x11FF).contains(&u) || (0xAC00..=0xD7AF).contains(&u)
    }
    if hangul_related(k) || hangul_related(ch) {
        return false;
    }
    crate::compose_table::COMPOSE_FIRST_INFO[k as u32 as usize] == 0
}

pub(crate) fn canonical_fully_decomposed(c: char) -> Option<&'static [char]> {
    // Compact direct index generated from the same canonical decomposition
    // data as the minimal-perfect-hash table (which remains in `tables`).
    let idx = crate::decomp_table::CANON_DECOMP_INDEX[c as u32 as usize] as usize;
    if idx == 0 {
        None
    } else {
        let (start, len) = crate::decomp_table::CANON_DECOMP_ENTRIES[idx - 1];
        Some(&crate::decomp_table::CANON_DECOMP_CHARS[start as usize..][..len as usize])
    }
}

pub(crate) fn compatibility_fully_decomposed(c: char) -> Option<&'static [char]> {
    let idx = crate::decomp_table::COMPAT_DECOMP_INDEX[c as u32 as usize] as usize;
    if idx == 0 {
        None
    } else {
        let (start, len) = crate::decomp_table::COMPAT_DECOMP_ENTRIES[idx - 1];
        Some(&crate::decomp_table::COMPAT_DECOMP_CHARS[start as usize..][..len as usize])
    }
}

pub(crate) fn cjk_compat_variants_fully_decomposed(c: char) -> Option<&'static [char]> {
    mph_lookup(
        c.into(),
        CJK_COMPAT_VARIANTS_DECOMPOSED_SALT,
        CJK_COMPAT_VARIANTS_DECOMPOSED_KV,
        pair_lookup_fk,
        pair_lookup_fv_opt,
        None,
    )
    .map(|(start, len)| &CJK_COMPAT_VARIANTS_DECOMPOSED_CHARS[start as usize..][..len as usize])
}

/// Return whether the given character is a combining mark (`General_Category=Mark`)
pub fn is_combining_mark(c: char) -> bool {
    mph_lookup(
        c.into(),
        COMBINING_MARK_SALT,
        COMBINING_MARK_KV,
        bool_lookup_fk,
        bool_lookup_fv,
        false,
    )
}

pub fn stream_safe_trailing_nonstarters(c: char) -> usize {
    mph_lookup(
        c.into(),
        TRAILING_NONSTARTERS_SALT,
        TRAILING_NONSTARTERS_KV,
        u8_lookup_fk,
        u8_lookup_fv,
        0,
    ) as usize
}

/// Extract the key in a 24 bit key and 8 bit value packed in a u32.
#[inline]
fn u8_lookup_fk(kv: u32) -> u32 {
    kv >> 8
}

/// Extract the value in a 24 bit key and 8 bit value packed in a u32.
#[inline]
fn u8_lookup_fv(kv: u32) -> u8 {
    (kv & 0xff) as u8
}

/// Extract the key for a boolean lookup.
#[inline]
fn bool_lookup_fk(kv: u32) -> u32 {
    kv
}

/// Extract the value for a boolean lookup.
#[inline]
fn bool_lookup_fv(_kv: u32) -> bool {
    true
}

/// Extract the key in a pair.
#[inline]
fn pair_lookup_fk<T>(kv: (u32, T)) -> u32 {
    kv.0
}

/// Extract the value in a pair, returning an option.
#[inline]
fn pair_lookup_fv_opt<T>(kv: (u32, T)) -> Option<T> {
    Some(kv.1)
}

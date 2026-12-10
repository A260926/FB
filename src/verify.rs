// Copyright 2026 The Rust Project Developers. See the COPYRIGHT file
// at the top-level directory of this distribution and at
// http://rust-lang.org/COPYRIGHT.
//
// Licensed under the Apache License, Version 2.0 <LICENSE-APACHE or
// http://www.apache.org/licenses/LICENSE-2.0> or the MIT license
// <LICENSE-MIT or http://opensource.org/licenses/MIT>, at your
// option. This file may not be copied, modified, or distributed
// except according to those terms.

//! Fast authoritative normalization checks.
//!
//! The generic iterator pipeline (decomposition buffer + canonical sorting +
//! recomposition state machine) is the fully general implementation and stays
//! as the fallback for every input that the fused fast path cannot prove.
//!
//! The fast path handles the common case of documents whose characters have
//! *identity* decompositions for the selected form (the direct decomposition
//! index is zero) and whose combining-class sequence is already in canonical
//! order. Under those two preconditions the decomposition/sorting stage emits
//! the original characters unchanged, so the recomposition state machine can
//! be driven directly over `str::Chars` with no decomposition buffer and the
//! precondition checks are fused into the same traversal as the comparison.

use core::str::Chars;
use tinyvec::TinyVec;

use crate::lookups::canonical_combining_class;
use crate::quick_check::{
    is_nfc_quick, is_nfd_quick, is_nfkc_quick, is_nfkd_quick, IsNormalized,
};
use crate::UnicodeNormalization;

/// One of the four normalization forms.
#[derive(Clone, Copy, PartialEq, Eq)]
pub(crate) enum Form {
    Nfc,
    Nfkc,
    Nfd,
    Nfkd,
}

impl Form {
    /// Whether the form applies compatibility decomposition (NFKC/NFKD).
    #[inline]
    fn compatible(self) -> bool {
        matches!(self, Form::Nfkc | Form::Nfkd)
    }

    /// Whether the form recomposes after decomposition (NFC/NFKC).
    #[inline]
    fn compose(self) -> bool {
        matches!(self, Form::Nfc | Form::Nfkc)
    }

    /// Direct decomposition-index table that decides identity expansions.
    #[inline]
    fn decomp_index(self, c: char) -> u16 {
        let cp = c as u32 as usize;
        if self.compatible() {
            crate::decomp_table::COMPAT_DECOMP_INDEX[cp]
        } else {
            crate::decomp_table::CANON_DECOMP_INDEX[cp]
        }
    }
}

/// Authoritative check: try the fused single-pass verifier first (one tight
/// traversal for the common identity/ordered case); any input outside its
/// preconditions is handed to the packed QuickCheck plus the general iterator
/// pipeline, which is the original implementation.
pub(crate) fn check(s: &str, form: Form) -> bool {
    fused_check(s, form).unwrap_or_else(|| legacy_check(s, form))
}

/// The original authoritative implementations, used whenever the fused path's
/// preconditions do not hold.
fn legacy_check(s: &str, form: Form) -> bool {
    match form {
        Form::Nfc => match is_nfc_quick(s.chars()) {
            IsNormalized::Yes => true,
            IsNormalized::No => false,
            IsNormalized::Maybe => s.chars().eq(s.chars().nfc()),
        },
        Form::Nfkc => match is_nfkc_quick(s.chars()) {
            IsNormalized::Yes => true,
            IsNormalized::No => false,
            IsNormalized::Maybe => s.chars().eq(s.chars().nfkc()),
        },
        Form::Nfd => match is_nfd_quick(s.chars()) {
            IsNormalized::Yes => true,
            IsNormalized::No => false,
            IsNormalized::Maybe => s.chars().eq(s.chars().nfd()),
        },
        Form::Nfkd => match is_nfkd_quick(s.chars()) {
            IsNormalized::Yes => true,
            IsNormalized::No => false,
            IsNormalized::Maybe => s.chars().eq(s.chars().nfkd()),
        },
    }
}

/// Fused check for identity-decomposition, canonically ordered text.
///
/// Returns `None` when the fast path's preconditions are violated (a character
/// with a real decomposition, or a combining-class inversion); the caller
/// then runs the general implementation.
fn fused_check(s: &str, form: Form) -> Option<bool> {
    if !form.compose() {
        // NFD/NFKD: a single precondition scan is the whole check.
        let mut last_cc = 0u8;
        for ch in s.chars() {
            if form.decomp_index(ch) != 0 {
                return None;
            }
            if ch <= '\x7f' {
                last_cc = 0;
                continue;
            }
            let cc = canonical_combining_class(ch);
            if last_cc > cc && cc != 0 {
                return None;
            }
            last_cc = cc;
        }
        // Identity decompositions and canonical ordering mean the form is the
        // identity on this string.
        return Some(true);
    }

    // NFC/NFKC: one fused traversal runs the precondition checks and the
    // recomposition state machine while comparing against the input. As soon
    // as a precondition fails we abort and let the general pipeline handle
    // the input; otherwise drain both streams to completion so the verdict is
    // exact.
    let mut input = s.chars();
    let mut norm = LeanCompose::new(s, form);
    let mut equal = true;
    loop {
        let a = input.next();
        let b = norm.next();
        if !norm.preconditions_hold {
            return None;
        }
        match (a, b) {
            (Some(x), Some(y)) => {
                if x != y {
                    equal = false;
                }
            }
            (None, None) => break,
            _ => equal = false,
        }
    }
    Some(equal)
}

#[derive(Clone)]
enum ComposeState {
    Composing,
    Purging(usize),
    Finished(usize),
}

/// Lean recomposition iterator over identity-decomposition text.
///
/// This is the `Recompositions` state machine with the `Decompositions` buffer
/// layer removed: while `preconditions_hold` stays true, the decomposition
/// stage emits the input characters in order. The per-character identity and
/// ordering checks are fused into the pull loop.
struct LeanCompose<'a> {
    input: Chars<'a>,
    form: Form,
    state: ComposeState,
    buffer: TinyVec<[char; 4]>,
    composee: Option<char>,
    last_ccc: Option<u8>,
    /// Tracks the CCC ordering rule across raw characters.
    last_cc: u8,
    /// False once a non-identity decomposition or an ordering inversion is
    /// encountered; the caller then discards the result and uses the general
    /// pipeline.
    preconditions_hold: bool,
}

impl<'a> LeanCompose<'a> {
    #[inline]
    fn new(s: &'a str, form: Form) -> Self {
        LeanCompose {
            input: s.chars(),
            form,
            state: ComposeState::Composing,
            buffer: TinyVec::new(),
            composee: None,
            last_ccc: None,
            last_cc: 0,
            preconditions_hold: true,
        }
    }

    /// Fused precondition + combining-class lookup for a raw input character.
    #[inline]
    fn observe(&mut self, ch: char) -> u8 {
        if self.form.decomp_index(ch) != 0 {
            self.preconditions_hold = false;
        }
        if ch <= '\x7f' {
            self.last_cc = 0;
            return 0;
        }
        let cc = canonical_combining_class(ch);
        if self.last_cc > cc && cc != 0 {
            self.preconditions_hold = false;
        }
        self.last_cc = cc;
        cc
    }
}

impl<'a> Iterator for LeanCompose<'a> {
    type Item = char;

    #[inline]
    fn next(&mut self) -> Option<char> {
        use ComposeState::*;

        loop {
            match self.state {
                Composing => {
                    while let Some(ch) = self.input.next() {
                        let ch_class = self.observe(ch);
                        let k = match self.composee {
                            None => {
                                if ch_class != 0 {
                                    return Some(ch);
                                }
                                self.composee = Some(ch);
                                continue;
                            }
                            Some(k) => k,
                        };
                        match self.last_ccc {
                            None => {
                                // Two ASCII starters never compose; hottest
                                // path for ASCII-heavy documents.
                                if k <= '\x7f' && ch <= '\x7f' {
                                    self.composee = Some(ch);
                                    return Some(k);
                                }
                                // Fast path for a following non-ASCII starter
                                // that cannot compose with `composee`.
                                if ch_class == 0
                                    && crate::lookups::composition_definitely_misses(k, ch)
                                {
                                    self.composee = Some(ch);
                                    return Some(k);
                                }
                                match crate::normalize::compose(k, ch) {
                                    Some(r) => {
                                        self.composee = Some(r);
                                        continue;
                                    }
                                    None => {
                                        if ch_class == 0 {
                                            self.composee = Some(ch);
                                            return Some(k);
                                        }
                                        self.buffer.push(ch);
                                        self.last_ccc = Some(ch_class);
                                    }
                                }
                            }
                            Some(l_class) => {
                                if l_class >= ch_class {
                                    // `ch` is blocked from `composee`
                                    if ch_class == 0 {
                                        self.composee = Some(ch);
                                        self.last_ccc = None;
                                        self.state = Purging(0);
                                        return Some(k);
                                    }
                                    self.buffer.push(ch);
                                    self.last_ccc = Some(ch_class);
                                    continue;
                                }
                                match crate::normalize::compose(k, ch) {
                                    Some(r) => {
                                        self.composee = Some(r);
                                        continue;
                                    }
                                    None => {
                                        self.buffer.push(ch);
                                        self.last_ccc = Some(ch_class);
                                    }
                                }
                            }
                        }
                    }
                    self.state = Finished(0);
                    if self.composee.is_some() {
                        return self.composee.take();
                    }
                }
                Purging(next) => match self.buffer.get(next).cloned() {
                    None => {
                        self.buffer.clear();
                        self.state = Composing;
                    }
                    s => {
                        self.state = Purging(next + 1);
                        return s;
                    }
                },
                Finished(next) => match self.buffer.get(next).cloned() {
                    None => {
                        self.buffer.clear();
                        return self.composee.take();
                    }
                    s => {
                        self.state = Finished(next + 1);
                        return s;
                    }
                },
            }
        }
    }
}

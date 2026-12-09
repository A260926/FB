// Copyright 2012-2015 The Rust Project Developers. See the COPYRIGHT
// file at the top-level directory of this distribution and at
// http://rust-lang.org/COPYRIGHT.
//
// Licensed under the Apache License, Version 2.0 <LICENSE-APACHE or
// http://www.apache.org/licenses/LICENSE-2.0> or the MIT license
// <LICENSE-MIT or http://opensource.org/licenses/MIT>, at your
// option. This file may not be copied, modified, or distributed
// except according to those terms.
use core::fmt::{self, Write};
use core::iter::{Fuse, FusedIterator};
use core::ops::Range;
use tinyvec::TinyVec;

use crate::fast_tables;
use crate::lookups;
use crate::normalize::is_hangul_syllable;

#[derive(Clone)]
enum DecompositionType {
    Canonical,
    Compatible,
}

// Flag bit in `fast_tables::props` for the kind of decomposition requested.
const CANONICAL_DECOMP: u8 = 1 << 0;
const COMPAT_DECOMP: u8 = 1 << 1;
const COMPOSITION_SECOND: u8 = 1 << 4;
const STARTER: u8 = 1 << 5;

/// External iterator for a string decomposition's characters.
#[derive(Clone)]
pub struct Decompositions<I> {
    kind: DecompositionType,
    iter: Fuse<I>,

    // One character read directly by the recomposition layer's passthrough
    // fast path and handed back for the normal pipeline to process.
    raw_pushback: Option<char>,

    // This buffer stores pairs of (canonical combining class, character),
    // pushed onto the end in text order.
    //
    // It's divided into up to three sections:
    // 1) A prefix that is free space;
    // 2) "Ready" characters which are sorted and ready to emit on demand;
    // 3) A "pending" block which stills needs more characters for us to be able
    //    to sort in canonical order and is not safe to emit.
    buffer: TinyVec<[(u8, char); 4]>,
    ready: Range<usize>,
}

impl<I: Iterator<Item = char>> Decompositions<I> {
    /// Create a new decomposition iterator for canonical decompositions (NFD)
    ///
    /// Note that this iterator can also be obtained by directly calling [`.nfd()`](crate::UnicodeNormalization::nfd)
    /// on the iterator.
    #[inline]
    pub fn new_canonical(iter: I) -> Decompositions<I> {
        Decompositions {
            kind: self::DecompositionType::Canonical,
            iter: iter.fuse(),
            raw_pushback: None,
            buffer: TinyVec::new(),
            ready: 0..0,
        }
    }

    /// Create a new decomposition iterator for compatability decompositions (NFkD)
    ///
    /// Note that this iterator can also be obtained by directly calling [`.nfkd()`](crate::UnicodeNormalization::nfkd)
    /// on the iterator.
    #[inline]
    pub fn new_compatible(iter: I) -> Decompositions<I> {
        Decompositions {
            kind: self::DecompositionType::Compatible,
            iter: iter.fuse(),
            raw_pushback: None,
            buffer: TinyVec::new(),
            ready: 0..0,
        }
    }

    // Read one raw source character, consuming a character the recomposition
    // layer pushed back first.
    #[inline]
    fn source_next(&mut self) -> Option<char> {
        self.raw_pushback.take().or_else(|| self.iter.next())
    }

    // Hand a character read with `pull_raw` back to the normal pipeline.
    #[inline]
    pub(crate) fn push_raw(&mut self, ch: char) {
        debug_assert!(self.raw_pushback.is_none());
        self.raw_pushback = Some(ch);
    }

    // Read directly from the source. Only valid while the decomposition
    // buffers are empty, i.e. in the recomposition layer's steady state.
    #[inline]
    pub(crate) fn pull_raw(&mut self) -> Option<char> {
        if !self.is_steady() {
            return None;
        }
        self.iter.next()
    }

    // No buffered, pending or pushed-back characters: every emitted character
    // so far has been fully consumed by the recomposition layer.
    #[inline]
    pub(crate) fn is_steady(&self) -> bool {
        self.raw_pushback.is_none() && self.buffer.is_empty() && self.ready == (0..0)
    }

    // Whether the character passes through this decomposition unchanged:
    // ASCII always does, and so do Hangul syllables, whose canonical
    // decomposition (L V [T]) always recomposes back into the same syllable
    // and whose leading L jamo can never be the second component of a
    // composition with the preceding character. Otherwise the character must
    // be a starter with neither a relevant decomposition nor a
    // composition-second role.
    #[inline]
    pub(crate) fn is_passthrough(&self, ch: char) -> bool {
        if ch <= '\x7f' || is_hangul_syllable(ch) {
            return true;
        }
        let flags = fast_tables::props(ch) as u8;
        flags & (STARTER | self.decomp_flag() | COMPOSITION_SECOND) == STARTER
    }

    #[inline]
    fn decomp_flag(&self) -> u8 {
        match self.kind {
            // NFKD applies both compatibility and canonical decompositions.
            DecompositionType::Canonical => CANONICAL_DECOMP,
            DecompositionType::Compatible => CANONICAL_DECOMP | COMPAT_DECOMP,
        }
    }

    // Push a fully decomposed character, using its already-loaded packed
    // properties. ASCII and ordinary starters (no decomposition, ccc 0) skip
    // every additional table lookup.
    #[inline]
    fn push_back(&mut self, ch: char, props: u32) {
        if ch <= '\x7f' {
            self.sort_pending();
            self.buffer.push((0, ch));
            self.ready.end = self.buffer.len();
            return;
        }

        let flags = props as u8;
        if flags & STARTER != 0 && flags & self.decomp_flag() == 0 {
            // A plain starter with no decomposition: it closes the pending
            // block and needs no combining-class lookup.
            self.sort_pending();
            self.buffer.push((0, ch));
            self.ready.end = self.buffer.len();
            return;
        }

        let class = (props >> 8) as u8;
        if class == 0 {
            self.sort_pending();
            self.buffer.push((class, ch));
            self.ready.end = self.buffer.len();
        } else {
            self.buffer.push((class, ch));
        }
    }

    #[inline]
    fn sort_pending(&mut self) {
        // Already-normalized text emits its combining marks in non-decreasing
        // canonical combining class order, so the sort can be skipped in that
        // common case. `sort_by_key` is stable, preserving text order within a
        // combining class when a reorder really is needed.
        let pending = &self.buffer[self.ready.end..];
        let needs_sort = pending.windows(2).any(|w| w[0].0 > w[1].0);
        if needs_sort {
            self.buffer[self.ready.end..].sort_by_key(|k| k.0);
        }
    }

    #[inline]
    fn reset_buffer(&mut self) {
        // Equivalent to `self.buffer.drain(0..self.ready.end)`
        // but faster than drain() if the buffer is a SmallVec or TinyVec
        let pending = self.buffer.len() - self.ready.end;
        for i in 0..pending {
            self.buffer[i] = self.buffer[i + self.ready.end];
        }
        self.buffer.truncate(pending);
        self.ready = 0..0;
    }

    #[inline]
    fn increment_next_ready(&mut self) {
        let next = self.ready.start + 1;
        if next == self.ready.end {
            self.reset_buffer();
        } else {
            self.ready.start = next;
        }
    }
}

impl<I: Iterator<Item = char>> Iterator for Decompositions<I> {
    type Item = char;

    #[inline]
    fn next(&mut self) -> Option<char> {
        let decomp_flag = self.decomp_flag();
        while self.ready.end == 0 {
            // Direct-yield fast path: with an empty buffer, an ASCII character
            // or a plain starter that does not decompose passes straight
            // through without touching the TinyVec. The state stays empty, so
            // this is exactly equivalent to buffering and unbuffering it.
            if self.buffer.is_empty() {
                let ch = self.source_next()?;
                if ch <= '\x7f' {
                    return Some(ch);
                }
                if is_hangul_syllable(ch) {
                    super::char::decompose_canonical(ch, |d| {
                        self.push_back(d, fast_tables::props(d))
                    });
                    continue;
                }
                let props = fast_tables::props(ch);
                let flags = props as u8;
                if flags & STARTER != 0 && flags & decomp_flag == 0 {
                    return Some(ch);
                }
                if flags & decomp_flag == 0 {
                    self.push_back(ch, props);
                    continue;
                }
                let decomposed = match self.kind {
                    DecompositionType::Canonical => lookups::canonical_fully_decomposed(ch),
                    DecompositionType::Compatible => {
                        // A character may have only a canonical decomposition,
                        // which still applies under NFKD.
                        lookups::compatibility_fully_decomposed(ch)
                            .or_else(|| lookups::canonical_fully_decomposed(ch))
                    }
                };
                if let Some(decomposed) = decomposed {
                    for &d in decomposed {
                        self.push_back(d, fast_tables::props(d));
                    }
                } else {
                    self.push_back(ch, props);
                }
                continue;
            }

            match self.source_next() {
                Some(ch) => {
                    // Fast path: ASCII never decomposes and is always a starter.
                    if ch <= '\x7f' {
                        self.sort_pending();
                        self.buffer.push((0, ch));
                        self.ready.end = self.buffer.len();
                        continue;
                    }

                    // Hangul syllables have algorithmic decompositions that
                    // are not represented in the property tables.
                    if is_hangul_syllable(ch) {
                        super::char::decompose_canonical(ch, |d| {
                            self.push_back(d, fast_tables::props(d))
                        });
                        continue;
                    }

                    let props = fast_tables::props(ch);
                    let flags = props as u8;
                    if flags & decomp_flag == 0 {
                        // No decomposition for this form: push the character
                        // itself, reusing the starter fast path inside.
                        self.push_back(ch, props);
                    } else {
                        let decomposed = match self.kind {
                            DecompositionType::Canonical => lookups::canonical_fully_decomposed(ch),
                            DecompositionType::Compatible => {
                                // A character may have only a canonical
                                // decomposition, which still applies under
                                // NFKD.
                                lookups::compatibility_fully_decomposed(ch)
                                    .or_else(|| lookups::canonical_fully_decomposed(ch))
                            }
                        };
                        if let Some(decomposed) = decomposed {
                            for &d in decomposed {
                                self.push_back(d, fast_tables::props(d));
                            }
                        } else {
                            self.push_back(ch, props);
                        }
                    }
                }
                None => {
                    if self.buffer.is_empty() {
                        return None;
                    } else {
                        self.sort_pending();
                        self.ready.end = self.buffer.len();

                        // This implementation means that we can call `next`
                        // on an exhausted iterator; the last outer `next` call
                        // will result in an inner `next` call. To make this
                        // safe, we use `fuse`.
                        break;
                    }
                }
            }
        }

        // We can assume here that, if `self.ready.end` is greater than zero,
        // it's also greater than `self.ready.start`. That's because we only
        // increment `self.ready.start` inside `increment_next_ready`, and
        // whenever it reaches equality with `self.ready.end`, we reset both
        // to zero, maintaining the invariant that:
        //      self.ready.start < self.ready.end || self.ready.end == self.ready.start == 0
        //
        // This less-than-obviously-safe implementation is chosen for performance,
        // minimizing the number & complexity of branches in `next` in the common
        // case of buffering then unbuffering a single character with each call.
        let (_, ch) = self.buffer[self.ready.start];
        self.increment_next_ready();
        Some(ch)
    }

    fn size_hint(&self) -> (usize, Option<usize>) {
        let (lower, _) = self.iter.size_hint();
        (lower, None)
    }
}

impl<I: Iterator<Item = char> + FusedIterator> FusedIterator for Decompositions<I> {}

impl<I: Iterator<Item = char> + Clone> fmt::Display for Decompositions<I> {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
        for c in self.clone() {
            f.write_char(c)?;
        }
        Ok(())
    }
}

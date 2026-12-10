use memchr::{memchr, memchr2};

use crate::records::ByteRecordBuilder;
use crate::searcher::Searcher;

#[derive(Debug, Clone, Copy)]
pub enum ReadResult {
    InputEmpty,
    Cr,
    Lf,
    Record,
    End,
}

#[derive(Debug, Clone, Copy)]
enum ReadState {
    Unquoted,
    Quoted,
    Quote,
}

// NOTE: funnily enough, knowing the delimiter is not required to split the records,
// but since we expose a single unified `struct` here, it is simpler to include it.
// NOTE: I tried to remove the `record_was_read` and to keep this information
// as a new `ReadState` variant, but it resulted in slightly worse codegen.
#[derive(Debug)]
pub(crate) struct CoreReader {
    pub(crate) delimiter: u8,
    pub(crate) quote: u8,
    state: ReadState,
    record_was_read: bool,
    // Whether the parser is at a position where a quote would be handled by
    // the "opening quote" fast path. This has to be tracked explicitly because
    // the input can be cut anywhere: at a chunk boundary, `pos == 0` does not
    // mean we are at a field start. It is only true at the beginning of a
    // record and right after a closing quote (where the whole-buffer parser
    // would also take the fast path). It is false in the middle of a field, so
    // that a quote landing at the start of a chunk is treated exactly like the
    // whole-buffer parser treats a quote in the middle of an unquoted field.
    fast_quote: bool,
    // Set when a record was terminated by a `\r` that happened to be the last
    // byte of the current chunk (this can only occur right after a closing
    // quote). We cannot know yet whether the `\n` of a CRLF follows, so that
    // decision is deferred to the next chunk.
    pending_cr: bool,
    searcher: Searcher,
}

impl CoreReader {
    pub(crate) fn new(delimiter: u8, quote: u8) -> Self {
        Self {
            delimiter,
            quote,
            state: ReadState::Unquoted,
            // Must be true at the beginning to avoid counting one record for empty input
            record_was_read: true,
            fast_quote: true,
            pending_cr: false,
            searcher: Searcher::new(delimiter, b'\n', quote),
        }
    }

    /// Restore the reader to its freshly-created state.
    ///
    /// Useful when input has to be parsed again from the beginning after having
    /// been partially consumed (e.g. `TotalReader` rewinding to re-emit the
    /// first record when headers are disabled).
    pub(crate) fn reset(&mut self) {
        self.state = ReadState::Unquoted;
        self.record_was_read = true;
        self.fast_quote = true;
        self.pending_cr = false;
    }

    pub(crate) fn split_record(&mut self, input: &[u8]) -> (ReadResult, usize) {
        use ReadState::*;

        let input_len = input.len();

        if input_len == 0 {
            if !self.record_was_read {
                self.record_was_read = true;
                return (ReadResult::Record, 0);
            }

            return (ReadResult::End, 0);
        }

        if self.record_was_read {
            if input[0] == b'\n' {
                return (ReadResult::Lf, 1);
            } else if input[0] == b'\r' {
                return (ReadResult::Cr, 1);
            }
        }

        self.record_was_read = false;

        let mut pos: usize = 0;

        while pos < input_len {
            match self.state {
                Unquoted => {
                    // Fast path for quoted field start
                    if input[pos] == self.quote {
                        self.state = Quoted;
                        pos += 1;
                        continue;
                    }

                    // Here we are moving to next quote or end of line
                    if let Some(offset) = memchr2(b'\n', self.quote, &input[pos..]) {
                        pos += offset;

                        let byte = input[pos];

                        pos += 1;

                        if byte == b'\n' {
                            self.record_was_read = true;
                            return (ReadResult::Record, pos);
                        }

                        // Here, `byte` is guaranteed to be a quote
                        self.state = Quoted;
                    } else {
                        break;
                    }
                }
                Quoted => {
                    // Here we moving to next quote
                    if let Some(offset) = memchr(self.quote, &input[pos..]) {
                        pos += offset + 1;
                        self.state = Quote;
                    } else {
                        break;
                    }
                }
                Quote => {
                    let byte = input[pos];

                    pos += 1;

                    if byte == self.quote {
                        self.state = Quoted;
                    } else if byte == b'\n' {
                        self.record_was_read = true;
                        self.state = Unquoted;
                        return (ReadResult::Record, pos);
                    } else if byte == b'\r' && pos + 1 < input_len && input[pos + 1] == b'\n' {
                        self.record_was_read = true;
                        self.state = Unquoted;
                        return (ReadResult::Record, pos + 1);
                    } else {
                        self.state = Unquoted;
                    }
                }
            }
        }

        (ReadResult::InputEmpty, input_len)
    }

    pub(crate) fn split_record_and_find_separators(
        &mut self,
        input: &[u8],
        seps_offset: usize,
        seps: &mut Vec<usize>,
    ) -> (ReadResult, usize) {
        use ReadState::*;

        let input_len = input.len();

        if input_len == 0 {
            if !self.record_was_read {
                self.record_was_read = true;
                return (ReadResult::Record, 0);
            }

            return (ReadResult::End, 0);
        }

        if self.record_was_read {
            if input[0] == b'\n' {
                return (ReadResult::Lf, 1);
            } else if input[0] == b'\r' {
                return (ReadResult::Cr, 1);
            }
        }

        self.record_was_read = false;

        let mut pos: usize = 0;

        while pos < input_len {
            match self.state {
                Unquoted => {
                    // Fast path for quoted field start
                    if input[pos] == self.quote {
                        self.state = Quoted;
                        pos += 1;
                        continue;
                    }

                    // Here we are moving to next quote or end of line
                    let mut last_offset: usize = 0;

                    for offset in self.searcher.search(&input[pos..]) {
                        last_offset = offset + 1;

                        let byte = input[pos + offset];

                        if byte == self.delimiter {
                            seps.push(seps_offset + pos + offset);
                            continue;
                        }

                        if byte == b'\n' {
                            self.record_was_read = true;
                            return (ReadResult::Record, pos + last_offset);
                        }

                        // Here, `byte` is guaranteed to be a quote
                        self.state = Quoted;
                        break;
                    }

                    if last_offset > 0 {
                        pos += last_offset;
                    } else {
                        break;
                    }
                }
                Quoted => {
                    // Here we moving to next quote
                    if let Some(offset) = memchr(self.quote, &input[pos..]) {
                        pos += offset + 1;
                        self.state = Quote;
                    } else {
                        break;
                    }
                }
                Quote => {
                    let byte = input[pos];

                    pos += 1;

                    if byte == self.quote {
                        self.state = Quoted;
                    } else if byte == self.delimiter {
                        seps.push(seps_offset + pos - 1);
                        self.state = Unquoted;
                    } else if byte == b'\n' {
                        self.record_was_read = true;
                        self.state = Unquoted;
                        return (ReadResult::Record, pos);
                    } else if byte == b'\r' && pos + 1 < input_len && input[pos + 1] == b'\n' {
                        self.record_was_read = true;
                        self.state = Unquoted;
                        return (ReadResult::Record, pos + 1);
                    } else {
                        self.state = Unquoted;
                    }
                }
            }
        }

        (ReadResult::InputEmpty, input_len)
    }

    // NOTE: this variant uses less branching and processes the comma mask separately,
    // before considering other structural chars like quotes and newlines. It is
    // supposedly faster, but in practice, for the copying variant, it is detrimental
    // or moot. Next step would be to test a two-step process involving processing a
    // large chunk of bytes, branchlessly, to find structural chars, then applying
    // the branching state-machine over found chars.

    // pub(crate) fn split_record_and_find_separators(
    //     &mut self,
    //     input: &[u8],
    //     seps_offset: usize,
    //     seps: &mut Vec<usize>,
    // ) -> (ReadResult, usize) {
    //     use ReadState::*;

    //     let input_len = input.len();

    //     if input_len == 0 {
    //         if !self.record_was_read {
    //             self.record_was_read = true;
    //             return (ReadResult::Record, 0);
    //         }

    //         return (ReadResult::End, 0);
    //     }

    //     if self.record_was_read {
    //         if input[0] == b'\n' {
    //             return (ReadResult::Lf, 1);
    //         } else if input[0] == b'\r' {
    //             return (ReadResult::Cr, 1);
    //         }
    //     }

    //     self.record_was_read = false;

    //     let mut pos: usize = 0;

    //     while pos < input_len {
    //         match self.state {
    //             Unquoted => {
    //                 // Fast path for quoted field start
    //                 if input[pos] == self.quote {
    //                     self.state = Quoted;
    //                     pos += 1;
    //                     continue;
    //                 }

    //                 // Here we are moving to next quote or end of line
    //                 while pos < input_len {
    //                     let (read, (delimiter_mask, structural_mask)) =
    //                         self.searcher.process_chunk(&input[pos..]);

    //                     for offset in delimiter_mask.into_iter() {
    //                         seps.push(seps_offset + pos + offset);
    //                     }

    //                     if let Some(offset) = structural_mask.into_first_offset() {
    //                         let byte = input[pos + offset];

    //                         if byte == b'\n' {
    //                             self.record_was_read = true;
    //                             return (ReadResult::Record, pos + offset + 1);
    //                         }

    //                         // Here, `byte` is guaranteed to be a quote
    //                         self.state = Quoted;
    //                         pos += offset + 1;
    //                         break;
    //                     } else {
    //                         pos += read;
    //                     }
    //                 }
    //             }
    //             Quoted => {
    //                 // Here we moving to next quote
    //                 if let Some(offset) = memchr(self.quote, &input[pos..]) {
    //                     pos += offset + 1;
    //                     self.state = Quote;
    //                 } else {
    //                     break;
    //                 }
    //             }
    //             Quote => {
    //                 let byte = input[pos];

    //                 pos += 1;

    //                 if byte == self.quote {
    //                     self.state = Quoted;
    //                 } else if byte == self.delimiter {
    //                     seps.push(seps_offset + pos - 1);
    //                     self.state = Unquoted;
    //                 } else if byte == b'\n' {
    //                     self.record_was_read = true;
    //                     self.state = Unquoted;
    //                     return (ReadResult::Record, pos);
    //                 } else if byte == b'\r' && pos + 1 < input_len && input[pos + 1] == b'\n' {
    //                     self.record_was_read = true;
    //                     self.state = Unquoted;
    //                     return (ReadResult::Record, pos + 1);
    //                 } else {
    //                     self.state = Unquoted;
    //                 }
    //             }
    //         }
    //     }

    //     (ReadResult::InputEmpty, input_len)
    // }

    // NOTE: this variant used to perform a single iterated search to do all the
    // work, without changing speed, and wrapping the state machine inside the
    // search breakpoints, i.e. when hitting a structural char.

    // pub(crate) fn split_record_and_find_separators(
    //     &mut self,
    //     input: &[u8],
    //     seps_offset: usize,
    //     seps: &mut Vec<usize>,
    // ) -> (ReadResult, usize) {
    //     use ReadState::*;

    //     if input.is_empty() {
    //         if !self.record_was_read {
    //             self.record_was_read = true;
    //             return (ReadResult::Record, 0);
    //         }

    //         return (ReadResult::End, 0);
    //     }

    //     if self.record_was_read {
    //         if input[0] == b'\n' {
    //             return (ReadResult::Lf, 1);
    //         } else if input[0] == b'\r' {
    //             return (ReadResult::Cr, 1);
    //         }
    //     }

    //     self.record_was_read = false;

    //     for offset in self.searcher.search(input) {
    //         let byte = input[offset];

    //         match self.state {
    //             Unquoted => {
    //                 if byte == self.delimiter {
    //                     seps.push(seps_offset + offset);
    //                 } else if byte == self.quote {
    //                     self.state = Quoted;
    //                 } else {
    //                     self.record_was_read = true;
    //                     return (ReadResult::Record, offset);
    //                 }
    //             }
    //             Quoted => {
    //                 if byte == self.quote {
    //                     self.state = Quote;
    //                 }
    //             }
    //             Quote => {
    //                 if byte == self.quote {
    //                     self.state = Quoted;
    //                 } else if byte == self.delimiter {
    //                     seps.push(seps_offset + offset);
    //                     self.state = Unquoted;
    //                 } else {
    //                     self.record_was_read = true;
    //                     self.state = Unquoted;
    //                     return (ReadResult::Record, offset);
    //                 }
    //             }
    //         }
    //     }

    //     (ReadResult::InputEmpty, input.len())
    // }

    pub(crate) fn read_record(
        &mut self,
        input: &[u8],
        record_builder: &mut ByteRecordBuilder,
    ) -> (ReadResult, usize) {
        use ReadState::*;

        let input_len = input.len();

        if input_len == 0 {
            if !self.record_was_read {
                self.fast_quote = true;

                // NOTE: when a record was terminated by a `\r` at the end of
                // the stream, its final field has already been finalized (the
                // decision was only deferred to check for a `\n` that never
                // came). The whole-buffer parser returns that record here
                // without marking the stream as cleanly ended, so a subsequent
                // call yields an empty record, and we mirror that exactly.
                if self.pending_cr {
                    self.pending_cr = false;
                    return (ReadResult::Record, 0);
                }

                self.record_was_read = true;

                // NOTE: this is required to handle streams not ending with a newline
                record_builder.finalize_record();
                return (ReadResult::Record, 0);
            }

            return (ReadResult::End, 0);
        }

        let mut pos: usize = 0;

        // The previous record ended with a `\r` that was the last byte of the
        // preceding chunk (this can only happen right after a closing quote).
        // The record has been built but not returned yet: whether the `\n` of
        // a CRLF follows decides what this call has to consume, exactly like
        // the whole-buffer parser would have decided.
        if self.pending_cr {
            self.pending_cr = false;

            if input[0] == b'\n' {
                // CRLF split across chunks: the `\n` belongs to the previous
                // record terminator and must be swallowed.
                self.record_was_read = true;
                self.fast_quote = true;
                return (ReadResult::Record, 1);
            }

            // Bare `\r`: the record is now complete and is returned as such.
            // Note that unlike a CRLF, a bare `\r` does not let the parser
            // skip a following empty line.
            self.record_was_read = false;
            self.fast_quote = true;
            return (ReadResult::Record, 0);
        }

        if self.record_was_read {
            if input[pos] == b'\n' {
                return (ReadResult::Lf, pos + 1);
            } else if input[pos] == b'\r' {
                return (ReadResult::Cr, pos + 1);
            }
        }

        self.record_was_read = false;

        // NOTE: `fast_quote` records whether the current position is a genuine
        // field start where the whole-buffer parser takes its "opening quote"
        // fast path (i.e. the very beginning of a record, or right after a
        // delimiter that followed a closing quote). It cannot be derived from
        // `pos == 0` because `input` is an arbitrary chunk of the stream: a
        // chunk boundary must never turn a mid-field quote into an opening
        // quote. Conversely, the flag survives across calls so that a quoted
        // field spanning several chunks is still parsed correctly.

        while pos < input_len {
            match self.state {
                Unquoted => {
                    if self.fast_quote && input[pos] == self.quote {
                        self.state = Quoted;
                        self.fast_quote = false;
                        pos += 1;
                        continue;
                    }

                    // From here on we are inside an unquoted field's bytes.
                    self.fast_quote = false;

                    // Here we are moving to next quote or end of line
                    let mut last_offset: usize = 0;

                    for offset in self.searcher.search(&input[pos..]) {
                        last_offset = offset + 1;

                        let byte = input[pos + offset];

                        // NOTE: we don't copy here yet to avoid slowing down
                        // because of multiple tiny copies.
                        if byte == self.delimiter {
                            record_builder.finalize_field_preemptively(offset);
                            continue;
                        }

                        if byte == b'\n' {
                            record_builder.extend_from_slice(&input[pos..pos + offset]);
                            record_builder.finalize_record();
                            self.record_was_read = true;
                            self.fast_quote = true;
                            return (ReadResult::Record, pos + last_offset);
                        }

                        // Here, `byte` is guaranteed to be a quote
                        self.state = Quoted;
                        record_builder.bump();
                        break;
                    }

                    if last_offset > 0 {
                        record_builder.extend_from_slice(&input[pos..pos + last_offset]);
                        pos += last_offset;
                    } else {
                        break;
                    }
                }
                Quoted => {
                    // Here we are moving to the next quote
                    if let Some(offset) = memchr(self.quote, &input[pos..]) {
                        record_builder.extend_from_slice(&input[pos..pos + offset]);
                        pos += offset + 1;

                        // NOTE: we do not resolve the byte following the quote
                        // right away but go through the `Quote` state instead,
                        // because that byte may not be part of this chunk. The
                        // state survives across chunks, which makes the parser
                        // insensitive to where the stream is cut.
                        self.state = Quote;
                    } else {
                        break;
                    }
                }
                Quote => {
                    // We are right after a closing quote and about to resolve
                    // the byte that follows it, exactly like the whole-buffer
                    // parser does inline. Unlike that parser, the byte may not
                    // be part of this chunk; in that case the loop simply ends
                    // and the state survives to the next call.
                    if pos == input_len {
                        break;
                    }

                    let byte = input[pos];

                    if byte == self.quote {
                        // Escaped quote: emit a single one and resume the
                        // quoted field.
                        record_builder.push_byte(byte);
                        pos += 1;
                        self.state = Quoted;
                    } else if byte == self.delimiter {
                        record_builder.finalize_field();
                        pos += 1;
                        self.state = Unquoted;
                        self.fast_quote = true;
                    } else if byte == b'\n' {
                        record_builder.finalize_field();
                        pos += 1;
                        self.state = Unquoted;
                        self.record_was_read = true;
                        self.fast_quote = true;
                        return (ReadResult::Record, pos);
                    } else if byte == b'\r' {
                        record_builder.finalize_field();
                        pos += 1;
                        self.state = Unquoted;
                        self.fast_quote = true;

                        if pos < input_len {
                            if input[pos] == b'\n' {
                                // CRLF entirely within this chunk.
                                self.record_was_read = true;
                                pos += 1;
                            } else {
                                // Bare `\r`: the record is complete, but unlike
                                // a CRLF it does not allow skipping a following
                                // empty line.
                                self.record_was_read = false;
                            }

                            return (ReadResult::Record, pos);
                        }

                        // The `\r` is the last byte of this chunk: whether it
                        // starts a CRLF can only be decided on the next call,
                        // so the record is not returned yet. This mirrors the
                        // whole-buffer parser, which also resolves this inline
                        // and, at EOF, ends up with a bare `\r` terminator. The
                        // field has already been finalized above, so the
                        // empty-input branch will only have to return the
                        // record.
                        self.record_was_read = false;
                        self.pending_cr = true;
                        self.state = Unquoted;
                        return (ReadResult::InputEmpty, pos);
                    } else {
                        // Anything else after the closing quote is parsed again
                        // as regular unquoted data. The byte has not been
                        // consumed so that the `Unquoted` state handles it just
                        // like the whole-buffer parser does.
                        self.state = Unquoted;
                        self.fast_quote = false;
                    }
                }
            }
        }

        record_builder.extend_from_slice(&input[pos..]);

        (ReadResult::InputEmpty, input_len)
    }
}

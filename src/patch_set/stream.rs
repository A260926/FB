//! Push-based parsing of unified diffs that arrive in pieces.
//!
//! [`PatchStream`] accepts input in arbitrarily sized chunks (as read from a
//! socket, a pipe or a child process) and hands every file patch to a
//! callback as soon as it is known to be complete.

use alloc::vec::Vec;

use super::FilePatch;
use super::PatchSetParseError;
use super::error::PatchSetParseErrorKind;
use super::parse::extract_file_op_unidiff;
use super::parse::find_patch_start;
use crate::patch::parse::ParseOpts;
use crate::patch::parse::parse_one;

const MBOX_PREFIX: &[u8] = b"From ";

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum Stage {
    /// Not enough bytes yet to tell whether the input is mbox formatted.
    Start,
    /// Inside the email headers / commit message of `git format-patch` output.
    Mbox,
    /// Patch content.
    Body,
}

/// Incremental parser for unified diffs.
///
/// Feeding the whole input in any number of chunks produces the same
/// sequence of results as
/// [`PatchSet::parse_bytes`](super::PatchSet::parse_bytes) with
/// [`ParseOptions::unidiff()`](super::ParseOptions::unidiff) over the
/// concatenated input.
///
/// ```
/// use diffy::patch_set::PatchStream;
///
/// let input = b"--- a\n+++ b\n@@ -1 +1 @@\n-old\n+new\n";
/// let mut stream = PatchStream::new();
/// let mut n = 0;
/// for chunk in input.chunks(3) {
///     stream.feed(chunk, |patch| {
///         patch.unwrap();
///         n += 1;
///     });
/// }
/// stream.finish(|patch| {
///     patch.unwrap();
///     n += 1;
/// });
/// assert_eq!(n, 1);
/// ```
pub struct PatchStream {
    buf: Vec<u8>,
    stage: Stage,
    /// Absolute offset (in the patch content) of `buf[0]`.
    base: usize,
    /// Length of the buffered prefix that was last handed to the parser.
    parsed: usize,
    found_any: bool,
}

impl Default for PatchStream {
    fn default() -> Self {
        Self::new()
    }
}

impl PatchStream {
    /// Creates a parser for standard unified diff input.
    pub fn new() -> Self {
        Self {
            buf: Vec::new(),
            stage: Stage::Start,
            base: 0,
            parsed: 0,
            found_any: false,
        }
    }

    /// Appends `chunk` and reports every file patch that is now complete.
    pub fn feed<F>(&mut self, chunk: &[u8], mut on_patch: F)
    where
        F: FnMut(Result<FilePatch<'_, [u8]>, PatchSetParseError>),
    {
        self.buf.extend_from_slice(chunk);
        self.pump(false, &mut on_patch);
    }

    /// Signals end of input and reports whatever is left.
    pub fn finish<F>(mut self, mut on_patch: F)
    where
        F: FnMut(Result<FilePatch<'_, [u8]>, PatchSetParseError>),
    {
        self.pump(true, &mut on_patch);
        if !self.found_any {
            let err = PatchSetParseError::new(PatchSetParseErrorKind::NoPatchesFound, 0..0);
            on_patch(Err(err));
        }
    }

    fn pump<F>(&mut self, eof: bool, on_patch: &mut F)
    where
        F: FnMut(Result<FilePatch<'_, [u8]>, PatchSetParseError>),
    {
        if self.stage == Stage::Start && !self.detect_mbox(eof) {
            return;
        }
        if self.stage == Stage::Mbox && !self.skip_mbox_preamble(eof) {
            return;
        }

        loop {
            // Only whole lines are handed to the parser; a trailing partial
            // line is kept for the next call.
            let avail = if eof {
                self.buf.len()
            } else {
                match self.buf.iter().rposition(|&b| b == b'\n') {
                    Some(idx) => idx + 1,
                    None => return,
                }
            };
            if avail == 0 || (!eof && avail == self.parsed) {
                return;
            }

            let input = &self.buf[..avail];
            let Some(start) = find_patch_start(input) else {
                if eof {
                    self.buf.clear();
                } else {
                    self.parsed = avail;
                }
                return;
            };

            let (result, consumed) = parse_one(&input[start..], ParseOpts::default());
            let end = start + consumed;
            if !eof && result.is_err() && end == avail {
                // The patch runs past what we have; wait for more input.
                self.parsed = avail;
                return;
            }

            self.found_any = true;
            let abs_start = self.base + start;
            let item = match result {
                Ok(patch) => {
                    match extract_file_op_unidiff(patch.original_path(), patch.modified_path()) {
                        Ok(op) => Ok(FilePatch::new(op, patch, None, None)),
                        Err(mut e) => {
                            e.set_span(abs_start..abs_start);
                            Err(e)
                        }
                    }
                }
                Err(e) => Err(e.into()),
            };
            on_patch(item);

            self.buf.drain(..end);
            self.base += end;
            self.parsed = 0;
        }
    }

    /// Decides whether the input is `git format-patch` (mbox) output.
    fn detect_mbox(&mut self, eof: bool) -> bool {
        let n = self.buf.len().min(MBOX_PREFIX.len());
        if self.buf[..n] != MBOX_PREFIX[..n] {
            self.stage = Stage::Body;
            return true;
        }
        if n < MBOX_PREFIX.len() {
            if eof {
                self.stage = Stage::Body;
                return true;
            }
            return false;
        }
        self.stage = Stage::Mbox;
        true
    }

    /// Drops the email headers and commit message up to the first `---` line.
    fn skip_mbox_preamble(&mut self, eof: bool) -> bool {
        let mut offset = 0;
        for line in self.buf.split_inclusive(|&b| b == b'\n') {
            if !line.ends_with(b"\n") && !eof {
                break;
            }
            offset += line.len();
            let content = line
                .strip_suffix(b"\n")
                .map(|l| l.strip_suffix(b"\r").unwrap_or(l));
            if content == Some(b"---".as_slice()) {
                self.buf.drain(..offset);
                self.stage = Stage::Body;
                return true;
            }
        }
        if eof {
            // No separator: the whole input is patch content.
            self.stage = Stage::Body;
            return true;
        }
        false
    }
}

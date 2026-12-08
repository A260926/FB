//! Push-based parsing of unified diffs that arrive in pieces.
//!
//! [`PatchStream`] accepts input in arbitrarily sized chunks (as read from a
//! socket, a pipe or a child process) and hands every file patch to a
//! callback as soon as it is known to be complete.
//!
//! # Why a state machine
//!
//! A unified diff patch is not self-terminating: whether a patch ends at a
//! given line can depend on the line that *follows* (another `@@ ` hunk
//! header, a `\ No newline at end of file` marker, more hunk lines). So the
//! stream cannot just re-run [`parse_one`] over the buffered prefix and
//! report whatever succeeds — that parses a strict prefix of the real patch
//! whenever the buffer happens to end between two lines of it.
//!
//! Instead, a resumable machine mirrors the control flow of
//! [`PatchSet::parse_bytes`](super::PatchSet::parse_bytes) line by line,
//! tracking exactly the state the whole-buffer parser would have built up
//! (header flags, hunk line counts, no-newline markers). A patch is reported
//! at the first offset where its parse is decided by a complete line — or by
//! end of input — and can therefore no longer change when more input
//! arrives. The reported patch itself is produced by running the real
//! [`parse_one`] over that final span, so the emitted sequence is identical
//! to whole-buffer parsing by construction. Each input line is examined a
//! constant number of times, so total work stays linear in the input size
//! regardless of chunking.

use alloc::vec::Vec;

use super::FilePatch;
use super::PatchSetParseError;
use super::error::PatchSetParseErrorKind;
use super::parse::extract_file_op_unidiff;
use super::parse::find_patch_start;
use crate::patch::NO_NEWLINE_AT_EOF;
use crate::patch::parse::ParseOpts;
use crate::patch::parse::hunk_header;
use crate::patch::parse::parse_filename;
use crate::patch::parse::parse_one;

const MBOX_PREFIX: &[u8] = b"From ";

/// Consumed input is dropped only once at least this many bytes can go, so
/// that compaction stays amortized linear.
const COMPACT_THRESHOLD: usize = 64 * 1024;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum Stage {
    /// Not enough bytes yet to tell whether the input is mbox formatted.
    Start,
    /// Inside the email headers / commit message of `git format-patch` output.
    Mbox,
    /// Patch content.
    Body,
}

/// What the patch-level machine is doing at `pos`.
///
/// The states and their transitions mirror `parse_one` (with default
/// options) closely enough to predict the offset at which it would stop,
/// without building the patch itself.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum State {
    /// Skipping lines until a `--- ` or `+++ ` header line shows up.
    FindPatchStart,
    /// Consuming `--- `/`+++ ` header lines.
    Headers {
        seen_original: bool,
        seen_modified: bool,
    },
    /// Between hunks; the next line either starts a hunk or ends the patch.
    Hunks,
    /// Inside a hunk body.
    Hunk(HunkState),
}

/// Per-hunk machine state, mirroring `hunk_lines()` in
/// [`crate::patch::parse`].
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
struct HunkState {
    expected_old: usize,
    expected_new: usize,
    old_count: usize,
    new_count: usize,
    no_newline_context: bool,
    no_newline_delete: bool,
    no_newline_insert: bool,
    /// Kind of the most recent content line, which a following
    /// `\ No newline at end of file` marker would apply to.
    last: Option<LineKind>,
}

impl HunkState {
    fn new(expected_old: usize, expected_new: usize) -> Self {
        Self {
            expected_old,
            expected_new,
            old_count: 0,
            new_count: 0,
            no_newline_context: false,
            no_newline_delete: false,
            no_newline_insert: false,
            last: None,
        }
    }

    fn is_complete(&self) -> bool {
        self.old_count >= self.expected_old && self.new_count >= self.expected_new
    }

    fn counts_match(&self) -> bool {
        self.old_count == self.expected_old && self.new_count == self.expected_new
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum LineKind {
    Context,
    Delete,
    Insert,
}

/// The result of running the machine over the available input.
enum Step {
    /// The machine cannot make progress with the input currently available.
    Wait,
    /// A patch spanning `start..stop` (buffer-relative) is final and must
    /// be reported.
    Emit { start: usize, stop: usize },
}

/// Line-oriented re-implementation of the `PatchSet` unidiff parse loop.
///
/// See the [module documentation](self) for why this exists. The machine
/// only predicts *where* the parse of the current patch stops; the reported
/// result is recomputed from that span with [`parse_one`].
struct Machine {
    /// Buffer-relative offset of the next byte to look at.
    pos: usize,
    /// Buffer-relative offset of the start of the current patch.
    patch_start: usize,
    state: State,
    /// Whether a patch start was ever found (for `NoPatchesFound`).
    found_any: bool,
}

impl Machine {
    fn new() -> Self {
        Self {
            pos: 0,
            patch_start: 0,
            state: State::FindPatchStart,
            found_any: false,
        }
    }

    /// Runs the machine over `buf[..avail]`, where `avail` is the end of
    /// the usable input: the end of the last complete line, or the end of
    /// the buffer when `eof` is set.
    fn step(&mut self, buf: &[u8], avail: usize, eof: bool) -> Step {
        loop {
            match self.state {
                State::FindPatchStart => {
                    // `find_patch_start` sees the same lines as the
                    // whole-buffer scan, including a final unterminated
                    // line when `avail` reaches the end of the buffer.
                    let Some(start) = find_patch_start(&buf[self.pos..avail]) else {
                        self.pos = avail;
                        return Step::Wait;
                    };
                    self.found_any = true;
                    self.patch_start = self.pos + start;
                    self.pos += start;
                    self.state = State::Headers {
                        seen_original: false,
                        seen_modified: false,
                    };
                }
                State::Headers {
                    seen_original,
                    seen_modified,
                } => {
                    let (line, next) = match next_line(buf, self.pos, avail, eof) {
                        Line::Some(line, next) => (line, next),
                        Line::End => return self.finish_patch(self.pos),
                        Line::NeedInput => return Step::Wait,
                    };
                    if line.starts_with(b"--- ") {
                        // MultipleOriginalHeaders
                        if seen_original {
                            return self.finish_patch(self.pos);
                        }
                        if parse_filename("--- ", line).is_err() {
                            return self.finish_patch(next);
                        }
                        self.state = State::Headers {
                            seen_original: true,
                            seen_modified,
                        };
                        self.pos = next;
                    } else if line.starts_with(b"+++ ") {
                        // MultipleModifiedHeaders
                        if seen_modified {
                            return self.finish_patch(self.pos);
                        }
                        if parse_filename("+++ ", line).is_err() {
                            return self.finish_patch(next);
                        }
                        self.state = State::Headers {
                            seen_original,
                            seen_modified: true,
                        };
                        self.pos = next;
                    } else {
                        self.state = State::Hunks;
                    }
                }
                State::Hunks => {
                    let (line, next) = match next_line(buf, self.pos, avail, eof) {
                        Line::Some(line, next) => (line, next),
                        Line::End => return self.finish_patch(self.pos),
                        Line::NeedInput => return Step::Wait,
                    };
                    if !line.starts_with(b"@@ ") {
                        return self.finish_patch(self.pos);
                    }
                    match hunk_header(line) {
                        Ok((old_range, new_range, _)) => {
                            self.pos = next;
                            self.state =
                                State::Hunk(HunkState::new(old_range.len(), new_range.len()));
                        }
                        // The hunk header line itself is malformed.
                        Err(_) => return self.finish_patch(next),
                    }
                }
                State::Hunk(mut hunk) => {
                    let (line, next) = match next_line(buf, self.pos, avail, eof) {
                        Line::Some(line, next) => (line, next),
                        Line::End => {
                            // HunkMismatch
                            if !hunk.counts_match() {
                                return self.finish_patch(self.pos);
                            }
                            self.state = State::Hunks;
                            continue;
                        }
                        Line::NeedInput => return Step::Wait,
                    };
                    match classify_hunk_line(&mut hunk, line) {
                        HunkLine::Content(kind) => {
                            match kind {
                                LineKind::Context => {
                                    hunk.old_count += 1;
                                    hunk.new_count += 1;
                                }
                                LineKind::Delete => hunk.old_count += 1,
                                LineKind::Insert => hunk.new_count += 1,
                            }
                            hunk.last = Some(kind);
                            self.pos = next;
                            self.state = State::Hunk(hunk);
                        }
                        HunkLine::NoNewlineMarker => {
                            self.pos = next;
                            self.state = State::Hunk(hunk);
                        }
                        HunkLine::EndOfHunk => {
                            // HunkMismatch
                            if !hunk.counts_match() {
                                return self.finish_patch(self.pos);
                            }
                            self.state = State::Hunks;
                        }
                        HunkLine::Stop => return self.finish_patch(self.pos),
                    }
                }
            }
        }
    }

    /// The current patch is final through `stop`; report it and go back to
    /// scanning for the next one.
    fn finish_patch(&mut self, stop: usize) -> Step {
        let start = self.patch_start;
        self.pos = stop;
        self.state = State::FindPatchStart;
        Step::Emit { start, stop }
    }
}

/// What a line inside a hunk body turns out to be, mirroring the branch
/// order of `hunk_lines()`.
enum HunkLine {
    /// A content line of the given kind.
    Content(LineKind),
    /// A `\ No newline at end of file` marker.
    NoNewlineMarker,
    /// The hunk body ends before this line.
    EndOfHunk,
    /// The whole patch ends before this line (a parse error follows).
    Stop,
}

/// Classifies one hunk body line and updates the no-newline flags, exactly
/// like `hunk_lines()` does. Line counts are left to the caller.
fn classify_hunk_line(hunk: &mut HunkState, line: &[u8]) -> HunkLine {
    let hunk_complete = hunk.is_complete();
    if line.starts_with(b"@") {
        HunkLine::EndOfHunk
    } else if hunk.no_newline_context {
        // ExpectedEndOfHunk
        if hunk_complete {
            HunkLine::EndOfHunk
        } else {
            HunkLine::Stop
        }
    } else if line.starts_with(b" ") || line.starts_with(b"\n") {
        if hunk_complete {
            HunkLine::EndOfHunk
        } else {
            HunkLine::Content(LineKind::Context)
        }
    } else if line.starts_with(b"-") {
        // TooManyDeletedLines
        if hunk.no_newline_delete {
            HunkLine::Stop
        } else if hunk_complete {
            HunkLine::EndOfHunk
        } else {
            HunkLine::Content(LineKind::Delete)
        }
    } else if line.starts_with(b"+") {
        // TooManyInsertedLines
        if hunk.no_newline_insert {
            HunkLine::Stop
        } else if hunk_complete {
            HunkLine::EndOfHunk
        } else {
            HunkLine::Content(LineKind::Insert)
        }
    } else if line.starts_with(NO_NEWLINE_AT_EOF.as_bytes()) {
        match hunk.last {
            // UnexpectedNoNewlineMarker
            None => HunkLine::Stop,
            Some(kind) => {
                let flag = match kind {
                    LineKind::Context => &mut hunk.no_newline_context,
                    LineKind::Delete => &mut hunk.no_newline_delete,
                    LineKind::Insert => &mut hunk.no_newline_insert,
                };
                // A marker on an already-stripped line fails to strip the
                // newline a second time: MissingNewline.
                if *flag {
                    HunkLine::Stop
                } else {
                    *flag = true;
                    HunkLine::NoNewlineMarker
                }
            }
        }
    } else {
        // UnexpectedHunkLine
        if hunk_complete {
            HunkLine::EndOfHunk
        } else {
            HunkLine::Stop
        }
    }
}

/// The line starting at `pos`, within the usable input `buf[..avail]`.
enum Line<'a> {
    /// A line and the offset just past it. At end of input this may be a
    /// final line without a trailing newline.
    Some(&'a [u8], usize),
    /// End of input reached (only when `eof`).
    End,
    /// The line is not complete yet (only when not `eof`).
    NeedInput,
}

fn next_line<'a>(buf: &'a [u8], pos: usize, avail: usize, eof: bool) -> Line<'a> {
    if pos == avail {
        return if eof { Line::End } else { Line::NeedInput };
    }
    let end = line_end(buf, pos, avail);
    Line::Some(&buf[pos..end], end)
}

/// Returns the offset just past the line starting at `pos`.
///
/// Callers guarantee `pos < avail`, and that `avail` is either the end of
/// the last complete line in `buf` or (at end of input) `buf.len()`.
fn line_end(buf: &[u8], pos: usize, avail: usize) -> usize {
    debug_assert!(pos < avail && avail <= buf.len());
    match buf[pos..avail].iter().position(|&b| b == b'\n') {
        Some(i) => pos + i + 1,
        // Only reachable at end of input: the final line has no newline.
        None => avail,
    }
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
    /// Input bytes not yet dropped. Everything before the machine's current
    /// patch (or scan position) is dead and may be dropped once enough of
    /// it piles up.
    buf: Vec<u8>,
    /// Offset of `buf[0]` within the patch content, i.e. after any email
    /// preamble. Used to report absolute error spans.
    base: usize,
    stage: Stage,
    /// Mbox stage: offset up to which lines were checked for the `---`
    /// separator. Nothing is dropped in this stage: without a separator
    /// the whole input turns out to be patch content.
    mbox_scanned: usize,
    machine: Machine,
    /// Offset of the last `\n` known to be in `buf`, if any. Tracked
    /// incrementally so that small chunks don't turn the newline search
    /// into a quadratic scan.
    last_newline: Option<usize>,
    /// Bytes at the front of `buf` already searched for `\n`.
    newline_scanned: usize,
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
            base: 0,
            stage: Stage::Start,
            mbox_scanned: 0,
            machine: Machine::new(),
            last_newline: None,
            newline_scanned: 0,
        }
    }

    /// Appends `chunk` and reports every file patch that is now complete.
    pub fn feed<F>(&mut self, chunk: &[u8], mut on_patch: F)
    where
        F: FnMut(Result<FilePatch<'_, [u8]>, PatchSetParseError>),
    {
        self.compact();
        self.buf.extend_from_slice(chunk);
        if let Some(i) = self.buf[self.newline_scanned..]
            .iter()
            .rposition(|&b| b == b'\n')
        {
            self.last_newline = Some(self.newline_scanned + i);
        }
        self.newline_scanned = self.buf.len();
        self.pump(false, &mut on_patch);
    }

    /// Signals end of input and reports whatever is left.
    pub fn finish<F>(mut self, mut on_patch: F)
    where
        F: FnMut(Result<FilePatch<'_, [u8]>, PatchSetParseError>),
    {
        self.pump(true, &mut on_patch);
        if !self.machine.found_any {
            let err = PatchSetParseError::new(PatchSetParseErrorKind::NoPatchesFound, 0..0);
            on_patch(Err(err));
        }
    }

    fn pump<F>(&mut self, eof: bool, on_patch: &mut F)
    where
        F: FnMut(Result<FilePatch<'_, [u8]>, PatchSetParseError>),
    {
        if !self.ensure_body(eof) {
            return;
        }
        let avail = self.avail(eof);
        loop {
            let Step::Emit { start, stop } = self.machine.step(&self.buf, avail, eof) else {
                return;
            };
            self.emit(start, stop, on_patch);
        }
    }

    /// Reports the patch spanning `start..stop` in `buf`.
    ///
    /// The span is final: [`parse_one`] stops there no matter what input
    /// follows, so its result is the same as over the complete input.
    fn emit<F>(&self, start: usize, stop: usize, on_patch: &mut F)
    where
        F: FnMut(Result<FilePatch<'_, [u8]>, PatchSetParseError>),
    {
        let (result, consumed) = parse_one(&self.buf[start..], ParseOpts::default());
        debug_assert_eq!(start + consumed, stop, "machine lost sync with parse_one");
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
    }

    /// The end of the usable input: the end of the last complete line, or
    /// the end of the buffer at end of input.
    fn avail(&self, eof: bool) -> usize {
        if eof {
            self.buf.len()
        } else {
            self.last_newline.map_or(0, |p| p + 1)
        }
    }

    /// Drives the input through mbox detection and preamble stripping.
    ///
    /// Returns `true` once the machine may run on patch content.
    fn ensure_body(&mut self, eof: bool) -> bool {
        loop {
            match self.stage {
                Stage::Body => return true,
                Stage::Start => {
                    let n = self.buf.len().min(MBOX_PREFIX.len());
                    if self.buf[..n] != MBOX_PREFIX[..n] {
                        self.stage = Stage::Body;
                    } else if n < MBOX_PREFIX.len() {
                        if eof {
                            self.stage = Stage::Body;
                        } else {
                            return false;
                        }
                    } else {
                        self.stage = Stage::Mbox;
                    }
                }
                Stage::Mbox => {
                    if self.skip_mbox_preamble(eof) {
                        self.stage = Stage::Body;
                    } else {
                        return false;
                    }
                }
            }
        }
    }

    /// Drops the email headers and commit message up to the first `---`
    /// separator line, mirroring `strip_email_preamble`.
    ///
    /// Returns `false` when more input is needed to find the separator.
    fn skip_mbox_preamble(&mut self, eof: bool) -> bool {
        let avail = self.avail(eof);
        while self.mbox_scanned < avail {
            let end = line_end(&self.buf, self.mbox_scanned, avail);
            let line = &self.buf[self.mbox_scanned..end];
            self.mbox_scanned = end;
            let content = line
                .strip_suffix(b"\n")
                .map(|l| l.strip_suffix(b"\r").unwrap_or(l));
            if content == Some(b"---".as_slice()) {
                // Error spans are relative to the patch content, so the
                // preamble simply goes away without touching `base`.
                self.drop_prefix(end);
                self.mbox_scanned = 0;
                return true;
            }
        }
        if eof {
            // No separator: the whole input is patch content.
            self.mbox_scanned = 0;
            return true;
        }
        false
    }

    /// Drops already-consumed input once enough of it piles up, keeping
    /// total buffer movement linear.
    fn compact(&mut self) {
        if self.stage != Stage::Body {
            return;
        }
        let dead = match self.machine.state {
            State::FindPatchStart => self.machine.pos,
            _ => self.machine.patch_start,
        };
        if dead >= COMPACT_THRESHOLD || (dead > 0 && dead >= self.buf.len() / 2) {
            self.drop_prefix(dead);
            self.base += dead;
            self.machine.pos -= dead;
            if self.machine.state != State::FindPatchStart {
                self.machine.patch_start -= dead;
            }
        }
    }

    /// Drops `n` bytes from the front of the buffer.
    fn drop_prefix(&mut self, n: usize) {
        self.buf.drain(..n);
        self.last_newline = self.last_newline.and_then(|p| p.checked_sub(n));
        self.newline_scanned -= n;
    }
}

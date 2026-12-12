//! Utilities to split IMAP bytes into line and literal fragments.
//!
//! These utilities can be used to fragment a stream of IMAP bytes into lines (with metadata) and
//! literals (before actually doing detailed IMAP parsing).
//!
//! This approach has multiple advantages: It separates literal handling from IMAP parsing and sets
//! clear message boundaries even in the presence of malformed messages. Consequently, malformed
//! messages can be reliably discarded. (A naive implementation of byte discardment may lead to
//! adventurous (security) issues, such as, literal data being interpreted as command or response.)
//! Further, this two-layered approach allows to more easily guard against excessive memory
//! allocation by malevolant actors.
//!
//! # Example
//!
//! ```rust,ignore
//! # use std::io::{stdin, Read};
//! #
//! # use imap_codec::{
//! #     fragmentizer::Fragmentizer,
//! #     imap_types::utils::escape_byte_string,
//! # };
//! #
//! # fn read_bytes() -> &'static [u8] { b"" }
//! #
//! # fn main() {
//! let mut fragmentizer = Fragmentizer::new(1024);
//!
//! loop {
//!     match fragmentizer.progress() {
//!         Some(fragment_info) => {
//!             let fragment_bytes = fragmentizer.fragment_bytes(fragment_info);
//!
//!             if fragmentizer.is_message_complete() {
//!                 let message_bytes = fragmentizer.message_bytes();
//!             }
//!         }
//!         None => {
//!             let received = read_bytes();
//!             fragmentizer.enqueue_bytes(received);
//!         }
//!     }
//! }
//! # }
//! ```
use alloc::{boxed::Box, collections::VecDeque, vec::Vec};
use core::ops::Range;

use imap_types::{
    core::{LiteralMode, Tag},
    secret::Secret,
};

use crate::decode::Decoder;

/// Maximum byte length of a literal announcement that can be recognized:
/// `{` + 10 digits (up to `u32::MAX`) + optional `+` + `}` = 13 bytes.
const ANNOUNCEMENT_MAX_LEN: usize = 13;
/// Size of the rolling content suffix retained by [`LineParser`]. It is slightly larger than
/// [`ANNOUNCEMENT_MAX_LEN`] so that an announcement preceded by further content is still detected.
const TAIL_CAP: usize = 16;
const _: () = assert!(TAIL_CAP >= ANNOUNCEMENT_MAX_LEN);

/// Splits IMAP bytes into line and literal fragments.
///
/// The `Fragmentizer` prevents excessive memory allocation through a configurable maximum message size.
/// Correct fragmentation is ensured even for messages exceeding the allowed message size.
///
/// If the message size is exceeded,
/// [`Fragmentizer::decode_message`] will fail and
/// [`Fragmentizer::message_bytes`] will emit truncated message bytes.
/// However, fragmentation will seamlessly continue with the following message.
#[derive(Clone, Debug)]
pub struct Fragmentizer {
    /// Enqueued bytes that are not parsed by [`Fragmentizer::progress`] yet. Bytes are drained
    /// on every call of [`Fragmentizer::progress`], so its size stays bounded by the amount of
    /// bytes enqueued between two calls (typically a single socket read).
    unparsed_buffer: VecDeque<u8>,
    /// Upper limit for the size of parsed messages.
    max_message_size: Option<u32>,
    /// Whether the size limit is exceeded for the current message.
    max_message_size_exceeded: bool,
    /// The current message was poisoned. The message will still be parsed, but the decoding
    /// will fail.
    message_poisoned: bool,
    /// Retained bytes of the current message. At most `max_message_size` bytes are retained;
    /// further bytes are still consumed (so framing continues) but not stored here.
    message_buffer: Vec<u8>,
    /// Parser for the next fragment of the current message. Is `None` if no fragment is expected
    /// because the message is complete.
    parser: Option<Parser>,
}

impl Fragmentizer {
    /// Creates a `Fragmentizer` with a maximum message size.
    ///
    /// The maximum message size is bounded by `max_message_size` to prevent excessive memory allocation.
    pub fn new(max_message_size: u32) -> Self {
        Self {
            unparsed_buffer: VecDeque::new(),
            max_message_size: Some(max_message_size),
            max_message_size_exceeded: false,
            message_poisoned: false,
            message_buffer: Vec::new(),
            parser: Some(Parser::Line(LineParser::new(0))),
        }
    }

    /// Creates a `Fragmentizer` without a maximum message size.
    ///
    /// <div class="warning">
    /// This is dangerous because it allows an attacker to allocate an excessive amount of memory
    /// by sending a huge message.
    /// </div>
    pub fn without_max_message_size() -> Self {
        Self {
            unparsed_buffer: VecDeque::new(),
            max_message_size: None,
            max_message_size_exceeded: false,
            message_poisoned: false,
            message_buffer: Vec::new(),
            parser: Some(Parser::Line(LineParser::new(0))),
        }
    }

    /// Continue parsing the current message until the next fragment is detected.
    ///
    /// Returns `None` if more bytes need to be enqueued via [`Fragmentizer::enqueue_bytes`].
    /// If [`Fragmentizer::is_message_complete`] returns true after this function was called,
    /// then the message was fully parsed. The following call of this function will then start
    /// the next message.
    pub fn progress(&mut self) -> Option<FragmentInfo> {
        let parser = match &mut self.parser {
            Some(parser) => {
                // Continue current message
                parser
            }
            None => {
                // Start next message
                self.max_message_size_exceeded = false;
                self.message_poisoned = false;
                self.message_buffer.clear();
                self.parser.insert(Parser::Line(LineParser::new(0)))
            }
        };

        // Progress fragment
        let (parsed_byte_count, fragment) = match parser {
            Parser::Line(parser) => parser.parse(&self.unparsed_buffer),
            Parser::Literal(parser) => parser.parse(&self.unparsed_buffer),
        };
        self.dequeue_parsed_bytes(parsed_byte_count);

        if let Some(fragment) = fragment {
            self.parser = match fragment {
                // Finish current message
                FragmentInfo::Line {
                    announcement: None, ..
                } => None,
                // Next fragment will be a literal
                FragmentInfo::Line {
                    end,
                    announcement: Some(LiteralAnnouncement { length, .. }),
                    ..
                } => Some(Parser::Literal(LiteralParser::new(end, length))),
                // Next fragment will be a line
                FragmentInfo::Literal { end, .. } => Some(Parser::Line(LineParser::new(end))),
            }
        }

        fragment
    }

    /// Enqueues more byte that can be parsed by [`Fragmentizer::progress`].
    ///
    /// Note that the message size limit is not enforced on the enqueued bytes. You can control
    /// the size of the enqueued bytes by only calling this function if more bytes are necessary.
    /// More bytes are necessary if [`Fragmentizer::progress`] returns `None`.
    pub fn enqueue_bytes(&mut self, bytes: &[u8]) {
        self.unparsed_buffer.extend(bytes);
    }

    /// Returns the bytes for a fragment of the current message.
    pub fn fragment_bytes(&self, fragment_info: FragmentInfo) -> &[u8] {
        let (start, end) = match fragment_info {
            FragmentInfo::Line { start, end, .. } => (start, end),
            FragmentInfo::Literal { start, end } => (start, end),
        };
        let start = start.min(self.message_buffer.len());
        let end = end.min(self.message_buffer.len());
        &self.message_buffer[start..end]
    }

    /// Returns whether the current message was fully parsed.
    ///
    /// If it returns true then it makes sense to call [`Fragmentizer::decode_message`]
    /// to decode the message. Alternatively, you can access all bytes of the message via
    /// [`Fragmentizer::message_bytes`].
    pub fn is_message_complete(&self) -> bool {
        self.parser.is_none()
    }

    /// Returns the bytes of the current message.
    ///
    /// Note that the bytes might be incomplete:
    /// - The message might not be fully parsed yet and [`Fragmentizer::progress`] need to be
    ///   called. You can check whether the message is complete via
    ///   [`Fragmentizer::is_message_complete`].
    /// - The size limit might be exceeded and bytes might be dropped. You can check this
    ///   via [`Fragmentizer::is_max_message_size_exceeded`]
    pub fn message_bytes(&self) -> &[u8] {
        &self.message_buffer
    }

    /// Returns whether the size limit is exceeded for the current message.
    pub fn is_max_message_size_exceeded(&self) -> bool {
        self.max_message_size_exceeded
    }

    /// Returns whether the current message was explicitly poisoned.
    pub fn is_message_poisoned(&self) -> bool {
        self.message_poisoned
    }

    /// Skips the current message and starts the next message immediately.
    ///
    /// Warning: Using this method might be dangerous. If client and server don't
    /// agree at which point a message is skipped, then the client or server might
    /// treat untrusted bytes (e.g. literal bytes) as IMAP messages. Currently the
    /// only valid use-case is a server that rejects synchronizing literals from the
    /// client. Otherwise consider using [`Fragmentizer::poison_message`].
    pub fn skip_message(&mut self) {
        self.max_message_size_exceeded = false;
        self.message_poisoned = false;
        self.message_buffer.clear();
        self.parser = Some(Parser::Line(LineParser::new(0)));
    }

    /// Poisons the current message to prevent its decoding.
    ///
    /// When this function is called the fragments of the current message are parsed normally, but
    /// [`Fragmentizer::decode_message`] is guaranteed to fail and return
    /// [`DecodeMessageError::MessagePoisoned`]. This allows to skip malformed messages (e.g.
    /// a message with an unexpected line ending) safely without the risk of treating untrusted
    /// bytes (e.g. literal bytes) as IMAP messages
    pub fn poison_message(&mut self) {
        self.message_poisoned = true;
    }

    /// Tries to decode the [`Tag`] for the current message.
    ///
    /// Note that decoding the [`Tag`] is on best effort basis. Some message types don't have
    /// a [`Tag`] and without context you can't know whether this function will succeed. However,
    /// this function is useful if the message is incomplete or malformed and you want to decode
    /// the [`Tag`] in order to send a response.
    pub fn decode_tag(&self) -> Option<Tag> {
        parse_tag(&self.message_buffer)
    }

    /// Tries to decode the current message with the given decoder.
    ///
    /// You usually want to call this method once [`Fragmentizer::is_message_complete`] returns
    /// true. Which decoder should be used depends on the state of the IMAP conversation. The
    /// caller is responsible for tracking this state and choosing the decoder.
    pub fn decode_message<'a, C: Decoder>(
        &'a self,
        codec: &C,
    ) -> Result<C::Message<'a>, DecodeMessageError<'a, C>> {
        if self.max_message_size_exceeded {
            return Err(DecodeMessageError::MessageTooLong {
                initial: Secret::new(&self.message_buffer),
            });
        }

        if self.message_poisoned {
            return Err(DecodeMessageError::MessagePoisoned {
                discarded: Secret::new(&self.message_buffer),
            });
        }

        let (remainder, message) = match codec.decode(&self.message_buffer) {
            Ok(res) => res,
            Err(err) => return Err(DecodeMessageError::DecodingFailure(err)),
        };

        if !remainder.is_empty() {
            return Err(DecodeMessageError::DecodingRemainder {
                message,
                remainder: Secret::new(remainder),
            });
        }

        Ok(message)
    }

    /// Drains the parsed prefix of `unparsed_buffer`, retaining at most the bytes that still
    /// fit into the size-limited `message_buffer`. Bytes that don't fit are discarded (and the
    /// size-limit flag is set) but still consumed, so framing continues seamlessly with the
    /// following message and memory usage stays bounded by the configured message size.
    fn dequeue_parsed_bytes(&mut self, parsed_byte_count: usize) {
        let retain = match self.max_message_size {
            _ if self.max_message_size_exceeded => 0,
            Some(max_message_size) => {
                let room = (max_message_size as usize).saturating_sub(self.message_buffer.len());
                room.min(parsed_byte_count)
            }
            None => parsed_byte_count,
        };

        // Copy the retained prefix slice-wise instead of byte by byte.
        let (front, back) = self.unparsed_buffer.as_slices();
        if retain <= front.len() {
            self.message_buffer.extend_from_slice(&front[..retain]);
        } else {
            self.message_buffer.extend_from_slice(front);
            self.message_buffer
                .extend_from_slice(&back[..retain - front.len()]);
        }

        if retain < parsed_byte_count {
            self.max_message_size_exceeded = true;
        }

        self.unparsed_buffer.drain(..parsed_byte_count);
    }
}

/// Stateful parser for the next fragment.
#[derive(Clone, Debug)]
enum Parser {
    Line(LineParser),
    Literal(LiteralParser),
}

/// Stateful parser for the next line fragment.
///
/// The parser must produce the same [`FragmentInfo`] regardless of how the bytes of a line are
/// split across reads. To this end it keeps a rolling suffix of the line's content (so that a
/// literal announcement at the end of the line is recognizable even if its bytes arrive one by
/// one) and tracks whether a trailing `\r` might be the beginning of a split `\r\n` pair.
/// The suffix is only maintained once a line is known to span more than one read; a line that
/// fits into a single buffer is scanned directly.
#[derive(Clone, Debug)]
struct LineParser {
    /// Where we started parsing the line.
    start: usize,
    /// Until where we parsed the line.
    end: usize,
    /// State needed only while a line spans more than one buffer. It is allocated lazily, so
    /// the common case of a line that fits into a single buffer keeps this parser (and the
    /// surrounding [`Parser`] enum) pointer-sized.
    split: Option<Box<LineTail>>,
}

impl LineParser {
    fn new(start: usize) -> Self {
        Self {
            start,
            end: start,
            split: None,
        }
    }

    fn parse(&mut self, unprocessed_bytes: &VecDeque<u8>) -> (usize, Option<FragmentInfo>) {
        let (front, back) = unprocessed_bytes.as_slices();

        let newline = match memchr::memchr(b'\n', front) {
            Some(position) => Some(position),
            None => memchr::memchr(b'\n', back).map(|position| front.len() + position),
        };

        match newline {
            None => self.parse_without_newline(unprocessed_bytes, front, back),
            Some(position) => {
                let parsed_byte_count = position + 1;
                self.end += parsed_byte_count;

                match self.split.as_mut() {
                    None => {
                        // Fast path: the whole line is contained in the current buffer. Inspect
                        // its end directly, exactly like a one-shot implementation would.
                        let (announcement, ending) =
                            parse_line_ending(unprocessed_bytes.range(..parsed_byte_count).rev());

                        let parsed_line = FragmentInfo::Line {
                            start: self.start,
                            end: self.end,
                            announcement,
                            ending,
                        };
                        (parsed_byte_count, Some(parsed_line))
                    }
                    Some(tail) => {
                        // Slow path: the line spans more than one buffer.
                        let (announcement, ending) =
                            tail.finish_line(unprocessed_bytes, front, back, position);

                        let parsed_line = FragmentInfo::Line {
                            start: self.start,
                            end: self.end,
                            announcement,
                            ending,
                        };
                        (parsed_byte_count, Some(parsed_line))
                    }
                }
            }
        }
    }

    /// Handles a buffer that does not contain the line ending. The whole buffer belongs to the
    /// current line and makes it span more than one read, so a suffix buffer is allocated and
    /// the relevant content bytes are retained.
    #[inline(never)]
    fn parse_without_newline(
        &mut self,
        unprocessed_bytes: &VecDeque<u8>,
        front: &[u8],
        back: &[u8],
    ) -> (usize, Option<FragmentInfo>) {
        let parsed_byte_count = unprocessed_bytes.len();
        if parsed_byte_count > 0 {
            let tail = self.split.get_or_insert_with(LineTail::new);
            let ends_with_cr = logical_byte(unprocessed_bytes, parsed_byte_count - 1) == b'\r';
            // A `\r` deferred by the previous buffer is ordinary content because the line did
            // not end with `\r\n`.
            if tail.cr_pending {
                tail.push(&[b'\r']);
            }
            // A trailing `\r` might begin a `\r\n` pair that completes in a later read.
            let content_len = parsed_byte_count - usize::from(ends_with_cr);
            tail.absorb(front, back, content_len);
            tail.cr_pending = ends_with_cr;
        }
        self.end += parsed_byte_count;
        (parsed_byte_count, None)
    }
}

/// Cold state for a line whose bytes are spread across more than one buffer. It is held behind
/// a [`Box`] in [`LineParser`] and only allocated for such lines.
#[derive(Clone, Debug)]
struct LineTail {
    /// Rolling suffix of the line's content bytes (excluding its line ending). Only the last
    /// [`TAIL_CAP`] bytes are retained because a recognizable literal announcement is at most
    /// [`ANNOUNCEMENT_MAX_LEN`] bytes long.
    tail: [u8; TAIL_CAP],
    /// Number of valid bytes in `tail`.
    tail_len: usize,
    /// The last consumed byte was a `\r` whose role (line ending vs. ordinary content) is not
    /// yet known because the terminating `\n` hasn't arrived.
    cr_pending: bool,
}

impl LineTail {
    fn new() -> Box<Self> {
        Box::new(Self {
            tail: [0; TAIL_CAP],
            tail_len: 0,
            cr_pending: false,
        })
    }

    /// Retains the last [`TAIL_CAP`] bytes of the first `limit` logical bytes of the two
    /// contiguous slices. A deferred `\r` that turned out to be content is pushed separately.
    fn absorb(&mut self, front: &[u8], back: &[u8], limit: usize) {
        let front_len = front.len().min(limit);
        let back_len = limit.saturating_sub(front.len());
        self.push(&front[..front_len]);
        self.push(&back[..back_len]);
    }

    /// Appends `bytes` to the rolling content suffix, discarding the oldest bytes once the
    /// fixed capacity is exceeded. Works on slices only and never allocates.
    fn push(&mut self, bytes: &[u8]) {
        if bytes.len() >= TAIL_CAP {
            // The new bytes alone fill the whole suffix; everything retained before is stale.
            self.tail.copy_from_slice(&bytes[bytes.len() - TAIL_CAP..]);
            self.tail_len = TAIL_CAP;
            return;
        }

        let total = self.tail_len + bytes.len();
        if total > TAIL_CAP {
            // Make room by dropping the oldest retained bytes.
            let drop = total - TAIL_CAP;
            self.tail.copy_within(drop..self.tail_len, 0);
            self.tail_len -= drop;
        }

        let end = self.tail_len + bytes.len();
        self.tail[self.tail_len..end].copy_from_slice(bytes);
        self.tail_len = end;
    }

    /// Inspects the retained content suffix and extracts an optional literal announcement
    /// (`{<length>}` or `{<length>+}`). Only used for lines that span multiple reads.
    fn parse_announcement(&self) -> Option<LiteralAnnouncement> {
        let mut reversed = self.tail[..self.tail_len].iter().rev();
        let last = reversed.next();
        parse_announcement_rev(last, reversed)
    }

    /// Finishes a line whose earlier bytes arrived in previous buffers. Combines the retained
    /// suffix with the remaining content of the current buffer and detects the line ending and
    /// an optional literal announcement. The `\n` is at logical index `position`.
    #[inline(never)]
    fn finish_line(
        &mut self,
        unprocessed_bytes: &VecDeque<u8>,
        front: &[u8],
        back: &[u8],
        position: usize,
    ) -> (Option<LiteralAnnouncement>, LineEnding) {
        // The byte directly in front of `\n` decides the line ending; it may stem from a
        // previous read (`cr_pending`) if the `\r\n` pair was split.
        let ends_with_cr = if position == 0 {
            self.cr_pending
        } else {
            logical_byte(unprocessed_bytes, position - 1) == b'\r'
        };

        // Content excludes the line ending entirely: `position` content bytes for a bare LF,
        // `position - 1` when a `\r` precedes the `\n`. When the `\r\n` was split across reads
        // (`position == 0`), there is no content in this buffer.
        let content_len = if ends_with_cr {
            position.saturating_sub(1)
        } else {
            position
        };
        // A deferred `\r` is only ordinary content if it is not itself the line-ending `\r`
        // (which happens when the `\n` lands at position 0 after a split `\r\n`).
        let pending_is_content = !(position == 0 && ends_with_cr);
        if self.cr_pending && pending_is_content {
            self.push(&[b'\r']);
        }
        self.absorb(front, back, content_len);
        self.cr_pending = false;

        (
            self.parse_announcement(),
            if ends_with_cr {
                LineEnding::CrLf
            } else {
                LineEnding::Lf
            },
        )
    }
}

/// Returns the logical byte at `index` of a [`VecDeque`], spanning its two contiguous slices.
fn logical_byte(buffer: &VecDeque<u8>, index: usize) -> u8 {
    let (front, back) = buffer.as_slices();
    if index < front.len() {
        front[index]
    } else {
        back[index - front.len()]
    }
}

/// Inspects the end of a complete line (given in reverse order, starting with `\n`) and
/// extracts the line ending and an optional literal announcement (`{<length>}` or
/// `{<length>+}`). This is the exact one-shot scan; it is used on the fast path where the whole
/// line is contained in a single buffer. Kept out of line so the hot `LineParser::parse` stays
/// small enough to optimize well.
#[inline(never)]
fn parse_line_ending<'a>(
    mut reversed: impl Iterator<Item = &'a u8>,
) -> (Option<LiteralAnnouncement>, LineEnding) {
    // Skip `\n`.
    reversed.next();

    let mut next = reversed.next();
    let ending = if next == Some(&b'\r') {
        next = reversed.next();
        LineEnding::CrLf
    } else {
        LineEnding::Lf
    };

    (parse_announcement_rev(next, reversed), ending)
}

/// Recognizes a literal announcement while walking the bytes before the line ending backwards.
/// `last` is the first byte to inspect (the byte directly before the line ending).
#[inline(never)]
fn parse_announcement_rev<'a>(
    last: Option<&'a u8>,
    mut reversed: impl Iterator<Item = &'a u8>,
) -> Option<LiteralAnnouncement> {
    if last != Some(&b'}') {
        return None;
    }

    let mut next = reversed.next();
    let mode = if next == Some(&b'+') {
        next = reversed.next();
        LiteralMode::NonSync
    } else {
        LiteralMode::Sync
    };

    // Collect digits (reversed). An announcement holds at most the 10 digits of a u32.
    let mut digits = [0u8; 10];
    let mut digit_count = 0;
    while let Some(&byte) = next {
        if !byte.is_ascii_digit() {
            break;
        }
        if digit_count == digits.len() {
            // More digits than fit into a u32: cannot be a valid announcement.
            return None;
        }
        digits[digit_count] = byte;
        digit_count += 1;
        next = reversed.next();
    }

    if digit_count == 0 || next != Some(&b'{') {
        return None;
    }

    let mut length: u32 = 0;
    for &digit in digits[..digit_count].iter().rev() {
        length = length
            .checked_mul(10)
            .and_then(|length| length.checked_add((digit - b'0') as u32))?;
    }

    Some(LiteralAnnouncement { mode, length })
}

/// Stateful parser for the next literal fragment.
#[derive(Clone, Debug)]
struct LiteralParser {
    /// Where we started parsing the literal.
    start: usize,
    /// Until where we parsed the literal.
    end: usize,
    /// Remaining bytes we need to parse. Tracked as `u64` so that announced lengths up to
    /// `u32::MAX` never wrap, even if the literal arrives in many small reads.
    remaining: u64,
}

impl LiteralParser {
    fn new(start: usize, length: u32) -> Self {
        Self {
            start,
            end: start,
            remaining: length as u64,
        }
    }

    fn parse(&mut self, unprocessed_bytes: &VecDeque<u8>) -> (usize, Option<FragmentInfo>) {
        let available = unprocessed_bytes.len();
        let remaining = usize::try_from(self.remaining).unwrap_or(usize::MAX);
        let parsed_byte_count = available.min(remaining);
        self.end += parsed_byte_count;
        self.remaining -= parsed_byte_count as u64;

        if self.remaining > 0 {
            // Not enough bytes yet
            return (parsed_byte_count, None);
        }

        let parsed_literal = FragmentInfo::Literal {
            start: self.start,
            end: self.end,
        };

        (parsed_byte_count, Some(parsed_literal))
    }
}

/// Describes a fragment of the current message found by [`Fragmentizer::progress`].
///
/// The corresponding bytes can be retrieved via [`Fragmentizer::fragment_bytes`]
/// until [`Fragmentizer::is_message_complete`] returns true. After that the
/// next call of [`Fragmentizer::progress`] will start the next message.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum FragmentInfo {
    /// The fragment is a line.
    Line {
        /// Inclusive start index relative to the current message.
        start: usize,
        /// Exclusive end index relative to the current message.
        end: usize,
        /// Whether the next fragment will be a literal.
        announcement: Option<LiteralAnnouncement>,
        /// The detected ending sequence for this line.
        ending: LineEnding,
    },
    /// The fragment is a literal.
    Literal {
        /// Inclusive start index relative to the current message.
        start: usize,
        /// Exclusive end index relative to the current message.
        end: usize,
    },
}

impl FragmentInfo {
    /// The index range relative to the current message.
    pub fn range(self) -> Range<usize> {
        match self {
            FragmentInfo::Line { start, end, .. } => start..end,
            FragmentInfo::Literal { start, end } => start..end,
        }
    }
}

/// Used by a line to announce a literal following the line.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct LiteralAnnouncement {
    /// The mode of the announced literal.
    pub mode: LiteralMode,
    /// The length of the announced literal in bytes.
    pub length: u32,
}

/// The character sequence used for ending a line.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum LineEnding {
    /// The line ends with the character `\n`.
    Lf,
    /// The line ends with the character sequence `\r\n`.
    CrLf,
}

/// An error returned by [`Fragmentizer::decode_message`].
#[derive(Clone, Debug, Eq, PartialEq)]
pub enum DecodeMessageError<'a, C: Decoder> {
    /// The decoder failed decoding the message.
    DecodingFailure(C::Error<'a>),
    /// Not all bytes of the message were used when decoding the message.
    DecodingRemainder {
        /// The decoded message.
        message: C::Message<'a>,
        /// The unused bytes.
        remainder: Secret<&'a [u8]>,
    },
    /// Max message size was exceeded and bytes were dropped.
    MessageTooLong { initial: Secret<&'a [u8]> },
    /// The message was explicitly poisoned to prevent decoding.
    MessagePoisoned { discarded: Secret<&'a [u8]> },
}

fn parse_tag(message_bytes: &[u8]) -> Option<Tag> {
    let mut bytes = message_bytes.iter().enumerate();
    let sp = loop {
        let (i, byte) = bytes.next()?;
        match byte {
            // A tag is always delimited by SP
            b' ' => break i,
            // End of line reached
            b'\n' => return None,
            // Parse more bytes
            _ => continue,
        }
    };

    Tag::try_from(&message_bytes[..sp]).ok()
}

#[cfg(test)]
mod tests {
    use alloc::{collections::VecDeque, vec::Vec};
    use core::panic;

    use imap_types::{
        command::{Command, CommandBody},
        core::{LiteralMode, Tag},
        secret::Secret,
    };

    use super::{
        FragmentInfo, Fragmentizer, LineEnding, LineParser, LiteralAnnouncement, parse_tag,
    };
    use crate::{
        CommandCodec, ResponseCodec, decode::ResponseDecodeError, fragmentizer::DecodeMessageError,
    };

    #[test]
    fn fragmentizer_progress_nothing() {
        let mut fragmentizer = Fragmentizer::without_max_message_size();

        let fragment_info = fragmentizer.progress();

        assert_eq!(fragment_info, None);
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert!(!fragmentizer.is_message_complete());

        fragmentizer.enqueue_bytes(&[]);
        let fragment_info = fragmentizer.progress();

        assert_eq!(fragment_info, None);
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert!(!fragmentizer.is_message_complete());
    }

    #[test]
    fn fragmentizer_progress_single_message() {
        let mut fragmentizer = Fragmentizer::without_max_message_size();
        fragmentizer.enqueue_bytes(b"* OK ...\r\n");

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 0,
                end: 10,
                announcement: None,
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b"* OK ...\r\n");
        assert!(fragmentizer.is_message_complete());

        let fragment_info = fragmentizer.progress();

        assert_eq!(fragment_info, None);
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert!(!fragmentizer.is_message_complete());
    }

    #[test]
    fn fragmentizer_progress_multiple_messages() {
        let mut fragmentizer = Fragmentizer::without_max_message_size();
        fragmentizer.enqueue_bytes(b"A1 OK ...\r\n");
        fragmentizer.enqueue_bytes(b"A2 BAD ...\r\n");

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 0,
                end: 11,
                announcement: None,
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b"A1 OK ...\r\n");
        assert!(fragmentizer.is_message_complete());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 0,
                end: 12,
                announcement: None,
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(
            fragmentizer.fragment_bytes(fragment_info),
            b"A2 BAD ...\r\n"
        );
        assert!(fragmentizer.is_message_complete());

        let fragment_info = fragmentizer.progress();

        assert_eq!(fragment_info, None);
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert!(!fragmentizer.is_message_complete());
    }

    #[test]
    fn fragmentizer_progress_multiple_messages_with_lf() {
        let mut fragmentizer = Fragmentizer::without_max_message_size();
        fragmentizer.enqueue_bytes(b"A1 NOOP\n");
        fragmentizer.enqueue_bytes(b"A2 LOGIN {5}\n");
        fragmentizer.enqueue_bytes(b"ABCDE");
        fragmentizer.enqueue_bytes(b" EFGIJ\n");

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 0,
                end: 8,
                announcement: None,
                ending: LineEnding::Lf,
            }
        );
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b"A1 NOOP\n");
        assert!(fragmentizer.is_message_complete());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 0,
                end: 13,
                announcement: Some(LiteralAnnouncement {
                    mode: LiteralMode::Sync,
                    length: 5
                }),
                ending: LineEnding::Lf,
            }
        );
        assert_eq!(
            fragmentizer.fragment_bytes(fragment_info),
            b"A2 LOGIN {5}\n"
        );
        assert!(!fragmentizer.is_message_complete());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(fragment_info, FragmentInfo::Literal { start: 13, end: 18 });
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b"ABCDE");
        assert!(!fragmentizer.is_message_complete());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 18,
                end: 25,
                announcement: None,
                ending: LineEnding::Lf,
            }
        );
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b" EFGIJ\n");
        assert!(fragmentizer.is_message_complete());

        let fragment_info = fragmentizer.progress();

        assert_eq!(fragment_info, None);
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert!(!fragmentizer.is_message_complete());
    }

    #[test]
    fn fragmentizer_progress_message_with_multiple_literals() {
        let mut fragmentizer = Fragmentizer::without_max_message_size();
        fragmentizer.enqueue_bytes(b"A1 LOGIN {5}\r\n");
        fragmentizer.enqueue_bytes(b"ABCDE");
        fragmentizer.enqueue_bytes(b" {5}\r\n");
        fragmentizer.enqueue_bytes(b"FGHIJ");
        fragmentizer.enqueue_bytes(b"\r\n");

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 0,
                end: 14,
                announcement: Some(LiteralAnnouncement {
                    mode: LiteralMode::Sync,
                    length: 5,
                }),
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(
            fragmentizer.fragment_bytes(fragment_info),
            b"A1 LOGIN {5}\r\n"
        );
        assert!(!fragmentizer.is_message_complete());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(fragment_info, FragmentInfo::Literal { start: 14, end: 19 });
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b"ABCDE");
        assert!(!fragmentizer.is_message_complete());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 19,
                end: 25,
                announcement: Some(LiteralAnnouncement {
                    mode: LiteralMode::Sync,
                    length: 5,
                }),
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b" {5}\r\n");
        assert!(!fragmentizer.is_message_complete());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(fragment_info, FragmentInfo::Literal { start: 25, end: 30 });
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b"FGHIJ");
        assert!(!fragmentizer.is_message_complete());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 30,
                end: 32,
                announcement: None,
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b"\r\n");
        assert!(fragmentizer.is_message_complete());

        let fragment_info = fragmentizer.progress();

        assert_eq!(fragment_info, None);
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert!(!fragmentizer.is_message_complete());
    }

    #[test]
    fn fragmentizer_progress_message_and_skip_after_literal_announcement() {
        let mut fragmentizer = Fragmentizer::without_max_message_size();
        fragmentizer.enqueue_bytes(b"A1 LOGIN {5}\r\n");
        fragmentizer.enqueue_bytes(b"A2 NOOP\r\n");

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 0,
                end: 14,
                announcement: Some(LiteralAnnouncement {
                    mode: LiteralMode::Sync,
                    length: 5,
                }),
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(
            fragmentizer.fragment_bytes(fragment_info),
            b"A1 LOGIN {5}\r\n"
        );
        assert!(!fragmentizer.is_message_complete());

        fragmentizer.skip_message();

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 0,
                end: 9,
                announcement: None,
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b"A2 NOOP\r\n");
        assert!(fragmentizer.is_message_complete());

        let fragment_info = fragmentizer.progress();

        assert_eq!(fragment_info, None);
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert!(!fragmentizer.is_message_complete());
    }

    #[track_caller]
    fn assert_is_line(
        unprocessed_bytes: &[u8],
        line_byte_count: usize,
        expected_announcement: Option<LiteralAnnouncement>,
        expected_ending: LineEnding,
    ) {
        let mut line_parser = LineParser::new(0);
        let unprocessed_bytes = unprocessed_bytes.iter().copied().collect();

        let (parsed_byte_count, fragment_info) = line_parser.parse(&unprocessed_bytes);

        assert_eq!(parsed_byte_count, line_byte_count);

        let Some(FragmentInfo::Line {
            start,
            end,
            announcement,
            ending,
        }) = fragment_info
        else {
            panic!("Unexpected fragment: {fragment_info:?}");
        };

        assert_eq!(start, 0);
        assert_eq!(end, line_byte_count);
        assert_eq!(announcement, expected_announcement);
        assert_eq!(ending, expected_ending);
    }

    #[test]
    fn fragmentizer_progress_multiple_messages_longer_than_max_size() {
        let mut fragmentizer = Fragmentizer::new(17);
        fragmentizer.enqueue_bytes(b"A1 NOOP\r\n");
        fragmentizer.enqueue_bytes(b"A2 LOGIN ABCDE EFGIJ\r\n");
        fragmentizer.enqueue_bytes(b"A3 LOGIN {5}\r\n");
        fragmentizer.enqueue_bytes(b"ABCDE");
        fragmentizer.enqueue_bytes(b" EFGIJ\r\n");
        fragmentizer.enqueue_bytes(b"A4 LOGIN A B\r\n");

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 0,
                end: 9,
                announcement: None,
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b"A1 NOOP\r\n");
        assert_eq!(fragmentizer.message_bytes(), b"A1 NOOP\r\n");
        assert!(fragmentizer.is_message_complete());
        assert!(!fragmentizer.is_max_message_size_exceeded());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 0,
                end: 22,
                announcement: None,
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(
            fragmentizer.fragment_bytes(fragment_info),
            b"A2 LOGIN ABCDE EF"
        );
        assert_eq!(fragmentizer.message_bytes(), b"A2 LOGIN ABCDE EF");
        assert!(fragmentizer.is_message_complete());
        assert!(fragmentizer.is_max_message_size_exceeded());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 0,
                end: 14,
                announcement: Some(LiteralAnnouncement {
                    mode: LiteralMode::Sync,
                    length: 5
                }),
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(
            fragmentizer.fragment_bytes(fragment_info),
            b"A3 LOGIN {5}\r\n"
        );
        assert_eq!(fragmentizer.message_bytes(), b"A3 LOGIN {5}\r\n");
        assert!(!fragmentizer.is_message_complete());
        assert!(!fragmentizer.is_max_message_size_exceeded());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(fragment_info, FragmentInfo::Literal { start: 14, end: 19 });
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b"ABC");
        assert_eq!(fragmentizer.message_bytes(), b"A3 LOGIN {5}\r\nABC");
        assert!(!fragmentizer.is_message_complete());
        assert!(fragmentizer.is_max_message_size_exceeded());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 19,
                end: 27,
                announcement: None,
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b"");
        assert_eq!(fragmentizer.message_bytes(), b"A3 LOGIN {5}\r\nABC");
        assert!(fragmentizer.is_message_complete());
        assert!(fragmentizer.is_max_message_size_exceeded());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 0,
                end: 14,
                announcement: None,
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(
            fragmentizer.fragment_bytes(fragment_info),
            b"A4 LOGIN A B\r\n"
        );
        assert_eq!(fragmentizer.message_bytes(), b"A4 LOGIN A B\r\n");
        assert!(fragmentizer.is_message_complete());
        assert!(!fragmentizer.is_max_message_size_exceeded());

        let fragment_info = fragmentizer.progress();

        assert_eq!(fragment_info, None);
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert!(!fragmentizer.is_message_complete());
        assert!(!fragmentizer.is_max_message_size_exceeded());
    }

    #[test]
    fn fragmentizer_progress_messages_with_zero_max_size() {
        let mut fragmentizer = Fragmentizer::new(0);
        fragmentizer.enqueue_bytes(b"A1 NOOP\r\n");
        fragmentizer.enqueue_bytes(b"A2 LOGIN ABCDE EFGIJ\r\n");
        fragmentizer.enqueue_bytes(b"A3 LOGIN {5}\r\n");
        fragmentizer.enqueue_bytes(b"ABCDE");
        fragmentizer.enqueue_bytes(b" EFGIJ\r\n");

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 0,
                end: 9,
                announcement: None,
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b"");
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert!(fragmentizer.is_message_complete());
        assert!(fragmentizer.is_max_message_size_exceeded());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 0,
                end: 22,
                announcement: None,
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b"");
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert!(fragmentizer.is_message_complete());
        assert!(fragmentizer.is_max_message_size_exceeded());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 0,
                end: 14,
                announcement: Some(LiteralAnnouncement {
                    mode: LiteralMode::Sync,
                    length: 5
                }),
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b"");
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert!(!fragmentizer.is_message_complete());
        assert!(fragmentizer.is_max_message_size_exceeded());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(fragment_info, FragmentInfo::Literal { start: 14, end: 19 });
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b"");
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert!(!fragmentizer.is_message_complete());
        assert!(fragmentizer.is_max_message_size_exceeded());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 19,
                end: 27,
                announcement: None,
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b"");
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert!(fragmentizer.is_message_complete());
        assert!(fragmentizer.is_max_message_size_exceeded());

        let fragment_info = fragmentizer.progress();

        assert_eq!(fragment_info, None);
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert!(!fragmentizer.is_message_complete());
        assert!(!fragmentizer.is_max_message_size_exceeded());
    }

    #[test]
    fn fragmentizer_decode_message() {
        let command_codec = CommandCodec::new();
        let response_codec = ResponseCodec::new();

        let mut fragmentizer = Fragmentizer::new(10);
        fragmentizer.enqueue_bytes(b"A1 NOOP\r\n");
        fragmentizer.enqueue_bytes(b"A2 LOGIN ABCDE EFGIJ\r\n");

        fragmentizer.progress();
        assert_eq!(
            fragmentizer.decode_message(&command_codec),
            Ok(Command::new("A1", CommandBody::Noop).unwrap()),
        );
        assert_eq!(
            fragmentizer.decode_message(&response_codec),
            Err(DecodeMessageError::DecodingFailure(
                ResponseDecodeError::Failed { offset: 3 }
            )),
        );

        fragmentizer.progress();
        assert_eq!(
            fragmentizer.decode_message(&response_codec),
            Err(DecodeMessageError::MessageTooLong {
                initial: Secret::new(b"A2 LOGIN A"),
            }),
        );
    }

    #[test]
    fn fragmentizer_poison_message() {
        let command_codec = CommandCodec::new();

        let mut fragmentizer = Fragmentizer::without_max_message_size();
        fragmentizer.enqueue_bytes(b"A1 NOOP\r\n");
        fragmentizer.enqueue_bytes(b"A2 LOGIN {5}\r\n");
        fragmentizer.enqueue_bytes(b"ABCDE");
        fragmentizer.enqueue_bytes(b" EFGIJ\r\n");

        assert!(!fragmentizer.is_message_poisoned());

        fragmentizer.poison_message();

        assert!(fragmentizer.is_message_poisoned());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 0,
                end: 9,
                announcement: None,
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b"A1 NOOP\r\n");
        assert_eq!(fragmentizer.message_bytes(), b"A1 NOOP\r\n");
        assert!(fragmentizer.is_message_complete());
        assert!(fragmentizer.is_message_poisoned());

        let decode_err = fragmentizer.decode_message(&command_codec).unwrap_err();

        assert_eq!(
            decode_err,
            DecodeMessageError::MessagePoisoned {
                discarded: Secret::new(fragmentizer.message_bytes())
            }
        );

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 0,
                end: 14,
                announcement: Some(LiteralAnnouncement {
                    mode: LiteralMode::Sync,
                    length: 5
                }),
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(
            fragmentizer.fragment_bytes(fragment_info),
            b"A2 LOGIN {5}\r\n"
        );
        assert_eq!(fragmentizer.message_bytes(), b"A2 LOGIN {5}\r\n");
        assert!(!fragmentizer.is_message_complete());
        assert!(!fragmentizer.is_message_poisoned());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(fragment_info, FragmentInfo::Literal { start: 14, end: 19 });
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b"ABCDE");
        assert_eq!(fragmentizer.message_bytes(), b"A2 LOGIN {5}\r\nABCDE");
        assert!(!fragmentizer.is_message_complete());
        assert!(!fragmentizer.is_message_poisoned());

        fragmentizer.poison_message();
        assert!(fragmentizer.is_message_poisoned());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 19,
                end: 27,
                announcement: None,
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b" EFGIJ\r\n");
        assert_eq!(
            fragmentizer.message_bytes(),
            b"A2 LOGIN {5}\r\nABCDE EFGIJ\r\n"
        );
        assert!(fragmentizer.is_message_complete());
        assert!(fragmentizer.is_message_poisoned());

        let decode_err = fragmentizer.decode_message(&command_codec).unwrap_err();

        assert_eq!(
            decode_err,
            DecodeMessageError::MessagePoisoned {
                discarded: Secret::new(fragmentizer.message_bytes())
            }
        );

        let fragment_info = fragmentizer.progress();

        assert_eq!(fragment_info, None);
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert!(!fragmentizer.is_message_complete());
        assert!(!fragmentizer.is_message_poisoned());
    }

    #[test]
    fn fragmentizer_poison_too_long_message() {
        let command_codec = CommandCodec::new();

        let mut fragmentizer = Fragmentizer::new(5);
        fragmentizer.enqueue_bytes(b"A1 NOOP\r\n");

        assert!(!fragmentizer.is_message_poisoned());

        fragmentizer.poison_message();

        assert!(fragmentizer.is_message_poisoned());

        let fragment_info = fragmentizer.progress().unwrap();

        assert_eq!(
            fragment_info,
            FragmentInfo::Line {
                start: 0,
                end: 9,
                announcement: None,
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(fragmentizer.fragment_bytes(fragment_info), b"A1 NO");
        assert_eq!(fragmentizer.message_bytes(), b"A1 NO");
        assert!(fragmentizer.is_message_complete());
        assert!(fragmentizer.is_max_message_size_exceeded());
        assert!(fragmentizer.is_message_poisoned());

        let decode_err = fragmentizer.decode_message(&command_codec).unwrap_err();

        assert_eq!(
            decode_err,
            DecodeMessageError::MessageTooLong {
                initial: Secret::new(b"A1 NO")
            }
        );

        let fragment_info = fragmentizer.progress();

        assert_eq!(fragment_info, None);
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert_eq!(fragmentizer.message_bytes(), b"");
        assert!(!fragmentizer.is_message_complete());
        assert!(!fragmentizer.is_max_message_size_exceeded());
        assert!(!fragmentizer.is_message_poisoned());
    }

    #[track_caller]
    fn assert_not_line(not_a_line_bytes: &[u8]) {
        let mut line_parser = LineParser::new(0);
        let not_a_line_bytes = not_a_line_bytes.iter().copied().collect();

        let (parsed_byte_count, fragment_info) = line_parser.parse(&not_a_line_bytes);

        assert_eq!(parsed_byte_count, not_a_line_bytes.len());
        assert_eq!(fragment_info, None);
    }

    #[test]
    fn parse_line_examples() {
        assert_not_line(b"");
        assert_not_line(b"foo");

        assert_is_line(b"\n", 1, None, LineEnding::Lf);
        assert_is_line(b"\r\n", 2, None, LineEnding::CrLf);
        assert_is_line(b"\n\r", 1, None, LineEnding::Lf);
        assert_is_line(b"foo\n", 4, None, LineEnding::Lf);
        assert_is_line(b"foo\r\n", 5, None, LineEnding::CrLf);
        assert_is_line(b"foo\n\r", 4, None, LineEnding::Lf);
        assert_is_line(b"foo\nbar\n", 4, None, LineEnding::Lf);
        assert_is_line(b"foo\r\nbar\r\n", 5, None, LineEnding::CrLf);
        assert_is_line(b"\r\nfoo\r\n", 2, None, LineEnding::CrLf);
        assert_is_line(
            b"{1}\r\n",
            5,
            Some(LiteralAnnouncement {
                length: 1,
                mode: LiteralMode::Sync,
            }),
            LineEnding::CrLf,
        );
        assert_is_line(
            b"{1}\n",
            4,
            Some(LiteralAnnouncement {
                length: 1,
                mode: LiteralMode::Sync,
            }),
            LineEnding::Lf,
        );
        assert_is_line(
            b"foo {1}\r\n",
            9,
            Some(LiteralAnnouncement {
                length: 1,
                mode: LiteralMode::Sync,
            }),
            LineEnding::CrLf,
        );
        assert_is_line(
            b"foo {2} {1}\r\n",
            13,
            Some(LiteralAnnouncement {
                length: 1,
                mode: LiteralMode::Sync,
            }),
            LineEnding::CrLf,
        );
        assert_is_line(b"foo {1} \r\n", 10, None, LineEnding::CrLf);
        assert_is_line(b"foo \n {1}\r\n", 5, None, LineEnding::Lf);
        assert_is_line(b"foo {1} foo\r\n", 13, None, LineEnding::CrLf);
        assert_is_line(b"foo {1\r\n", 8, None, LineEnding::CrLf);
        assert_is_line(b"foo 1}\r\n", 8, None, LineEnding::CrLf);
        assert_is_line(b"foo { 1}\r\n", 10, None, LineEnding::CrLf);
        assert_is_line(
            b"foo {{1}\r\n",
            10,
            Some(LiteralAnnouncement {
                length: 1,
                mode: LiteralMode::Sync,
            }),
            LineEnding::CrLf,
        );
        assert_is_line(
            b"foo {42}\r\n",
            10,
            Some(LiteralAnnouncement {
                length: 42,
                mode: LiteralMode::Sync,
            }),
            LineEnding::CrLf,
        );
        assert_is_line(
            b"foo {42+}\r\n",
            11,
            Some(LiteralAnnouncement {
                length: 42,
                mode: LiteralMode::NonSync,
            }),
            LineEnding::CrLf,
        );
        assert_is_line(
            b"foo +{42}\r\n",
            11,
            Some(LiteralAnnouncement {
                length: 42,
                mode: LiteralMode::Sync,
            }),
            LineEnding::CrLf,
        );
        assert_is_line(b"foo {+}\r\n", 9, None, LineEnding::CrLf);
        assert_is_line(b"foo {42++}\r\n", 12, None, LineEnding::CrLf);
        assert_is_line(b"foo {+42+}\r\n", 12, None, LineEnding::CrLf);
        assert_is_line(b"foo {+42}\r\n", 11, None, LineEnding::CrLf);
        assert_is_line(b"foo {42}+\r\n", 11, None, LineEnding::CrLf);
        assert_is_line(b"foo {-42}\r\n", 11, None, LineEnding::CrLf);
        assert_is_line(b"foo {42-}\r\n", 11, None, LineEnding::CrLf);
        assert_is_line(
            b"foo {4294967295}\r\n",
            18,
            Some(LiteralAnnouncement {
                length: 4294967295,
                mode: LiteralMode::Sync,
            }),
            LineEnding::CrLf,
        );
        assert_is_line(b"foo {4294967296}\r\n", 18, None, LineEnding::CrLf);
    }

    #[test]
    fn parse_line_corner_case() {
        // According to the IMAP RFC, this line does not announce a literal.
        // We thought intensively about this corner case and asked different people.
        // Our conclusion: This corner case is an oversight of the RFC authors and
        // doesn't appear in the wild. We ignore it for now. If this becomes an issue
        // in practice then we should implement a detection for "* OK", "* NO" and
        // "* BAD".
        // See https://github.com/duesee/imap-codec/issues/432#issuecomment-1962427538
        assert_is_line(
            b"* OK {1}\r\n",
            10,
            Some(LiteralAnnouncement {
                length: 1,
                mode: LiteralMode::Sync,
            }),
            LineEnding::CrLf,
        );
    }

    #[test]
    fn parse_tag_examples() {
        assert_eq!(parse_tag(b"1 NOOP\r\n"), Tag::try_from("1").ok());
        assert_eq!(parse_tag(b"12 NOOP\r\n"), Tag::try_from("12").ok());
        assert_eq!(parse_tag(b"123 NOOP\r\n"), Tag::try_from("123").ok());
        assert_eq!(parse_tag(b"1234 NOOP\r\n"), Tag::try_from("1234").ok());
        assert_eq!(parse_tag(b"12345 NOOP\r\n"), Tag::try_from("12345").ok());

        assert_eq!(parse_tag(b"A1 NOOP\r\n"), Tag::try_from("A1").ok());
        assert_eq!(parse_tag(b"A1 NOOP"), Tag::try_from("A1").ok());
        assert_eq!(parse_tag(b"A1 "), Tag::try_from("A1").ok());
        assert_eq!(parse_tag(b"A1  "), Tag::try_from("A1").ok());
        assert_eq!(parse_tag(b"A1 \r\n"), Tag::try_from("A1").ok());
        assert_eq!(parse_tag(b"A1 \n"), Tag::try_from("A1").ok());
        assert_eq!(parse_tag(b"A1"), None);
        assert_eq!(parse_tag(b"A1\r\n"), None);
        assert_eq!(parse_tag(b"A1\n"), None);
        assert_eq!(parse_tag(b" \r\n"), None);
        assert_eq!(parse_tag(b"\r\n"), None);
        assert_eq!(parse_tag(b""), None);
        assert_eq!(parse_tag(b" A1 NOOP\r\n"), None);
    }

    /// One recorded fragment plus the state observed right after producing it.
    #[derive(Debug, PartialEq, Eq)]
    struct RecordedFragment {
        info: FragmentInfo,
        bytes: Vec<u8>,
        complete: bool,
        exceeded: bool,
        message_bytes: Vec<u8>,
    }

    /// Drives a `Fragmentizer` over `input` using the given periodic read size and records every
    /// fragment. This mirrors how bytes arrive from a socket in real deployments.
    fn fragmentize_chunked(
        input: &[u8],
        read_size: usize,
        max_message_size: u32,
    ) -> Vec<RecordedFragment> {
        let mut fragmentizer = Fragmentizer::new(max_message_size);
        let mut recorded = Vec::new();
        let mut offset = 0;

        loop {
            match fragmentizer.progress() {
                Some(info) => recorded.push(RecordedFragment {
                    info,
                    bytes: fragmentizer.fragment_bytes(info).to_vec(),
                    complete: fragmentizer.is_message_complete(),
                    exceeded: fragmentizer.is_max_message_size_exceeded(),
                    message_bytes: fragmentizer.message_bytes().to_vec(),
                }),
                None => {
                    if offset >= input.len() {
                        break;
                    }
                    let end = (offset + read_size).min(input.len());
                    fragmentizer.enqueue_bytes(&input[offset..end]);
                    offset = end;
                }
            }
        }

        recorded
    }

    #[test]
    fn fragmentizer_is_independent_of_read_size() {
        const TRANSCRIPT: &[u8] = b"A1 CAPABILITY\r\n\
A2 LOGIN {5}\r\nalice {8}\r\nwonder{}\r\n\
A3 SELECT INBOX\r\n\
A4 APPEND INBOX (\\Seen) {34+}\r\nSubject: hello\r\n\r\nsee you at {9}\r\n\r\n\
A5 APPEND Drafts {14}\r\nline1\r\nline2\r\n\r\n\
A6 LOGOUT\r\n";

        let reference = fragmentize_chunked(TRANSCRIPT, TRANSCRIPT.len(), 64 * 1024);
        assert_eq!(reference.iter().filter(|f| f.complete).count(), 6);

        // Every possible periodic read size must produce the exact same fragments, in order.
        for read_size in 1..TRANSCRIPT.len() {
            assert_eq!(
                fragmentize_chunked(TRANSCRIPT, read_size, 64 * 1024),
                reference,
                "fragmentization differs for read size {read_size}",
            );
        }
    }

    #[test]
    fn fragmentizer_detects_announcement_when_split_across_reads() {
        // Each byte arrives on its own. The literal announcement and the `\r\n` pair are split
        // across several reads, yet the line must still be recognized as announcing a literal.
        let input = b"A1 LOGIN {5}\r\nABCDE tail\r\n";
        let recorded = fragmentize_chunked(input, 1, 64 * 1024);

        assert_eq!(
            recorded[0].info,
            FragmentInfo::Line {
                start: 0,
                end: 14,
                announcement: Some(LiteralAnnouncement {
                    mode: LiteralMode::Sync,
                    length: 5,
                }),
                ending: LineEnding::CrLf,
            }
        );
        assert_eq!(
            recorded[1].info,
            FragmentInfo::Literal { start: 14, end: 19 }
        );
        assert!(recorded[2].complete);
    }

    #[test]
    fn fragmentizer_detects_split_crlf() {
        // Feed `\r` and `\n` in separate reads; the line must still report a CRLF ending.
        let mut fragmentizer = Fragmentizer::without_max_message_size();
        fragmentizer.enqueue_bytes(b"A1 NOOP\r");

        assert_eq!(fragmentizer.progress(), None);

        fragmentizer.enqueue_bytes(b"\n");
        let info = fragmentizer.progress().unwrap();
        assert_eq!(
            info,
            FragmentInfo::Line {
                start: 0,
                end: 9,
                announcement: None,
                ending: LineEnding::CrLf,
            }
        );
    }

    #[test]
    fn line_parser_matches_oneshot_for_arbitrary_cuts() {
        // Differential check of the incremental LineParser against itself given the full buffer.
        let cases: &[&[u8]] = &[
            b"foo {42}\r\n",
            b"foo {42+}\r\n",
            b"foo {4294967295}\r\n",
            b"foo {4294967296}\r\n",
            b"A1 LOGIN {5}\n",
            b"just a line\r\n",
            b"no ending yet",
            b"\r\n",
        ];

        for case in cases {
            let whole: VecDeque<u8> = case.iter().copied().collect();
            let (_, whole_fragment) = LineParser::new(0).parse(&whole);

            // Replay the same bytes through a single parser in one-byte chunks.
            let mut incremental = LineParser::new(0);
            let mut incremental_fragment = None;
            for &byte in case.iter() {
                let chunk: VecDeque<u8> = [byte].into_iter().collect();
                let (_, fragment) = incremental.parse(&chunk);
                if let Some(fragment) = fragment {
                    assert!(incremental_fragment.is_none());
                    incremental_fragment = Some(fragment);
                }
            }

            assert_eq!(incremental_fragment, whole_fragment, "case {case:?}");
        }
    }

    #[test]
    fn fragmentizer_recovers_after_oversized_message_under_split_reads() {
        let mut input = b"A1 ".to_vec();
        input.extend(core::iter::repeat(b'q').take(50));
        input.extend_from_slice(b"\r\nA2 OK\r\n");

        let reference = fragmentize_chunked(&input, input.len(), 17);
        // The same result must be obtained when the oversized message arrives byte by byte.
        assert_eq!(fragmentize_chunked(&input, 1, 17), reference);

        let completed: Vec<_> = reference.iter().filter(|f| f.complete).collect();
        assert_eq!(completed.len(), 2);
        assert!(completed[0].exceeded);
        assert!(!completed[1].exceeded);
        assert_eq!(completed[1].bytes, b"A2 OK\r\n");
    }

    #[test]
    fn fragmentizer_buffers_at_most_the_message_limit() {
        // Even for a message that is orders of magnitude larger than the limit, the retained
        // message bytes never exceed the configured limit and framing still finishes.
        let limit = 64u32;
        let mut fragmentizer = Fragmentizer::new(limit);
        fragmentizer.enqueue_bytes(b"A1 ");
        for _ in 0..100 {
            fragmentizer.enqueue_bytes(&[b'x'; 128]);
            while fragmentizer.progress().is_some() {}
        }
        assert!(fragmentizer.message_bytes().len() <= limit as usize);
        assert!(fragmentizer.is_max_message_size_exceeded());

        // Terminate the oversized message and start a new one.
        fragmentizer.enqueue_bytes(b"\r\nA2 NOOP\r\n");
        let mut completed = 0;
        let mut last_message = Vec::new();
        while let Some(_) = fragmentizer.progress() {
            if fragmentizer.is_message_complete() {
                completed += 1;
                last_message = fragmentizer.message_bytes().to_vec();
            }
        }
        // The terminating line completes the oversized message, then `A2 NOOP` is framed anew.
        assert_eq!(completed, 2);
        assert!(!fragmentizer.is_max_message_size_exceeded());
        assert_eq!(last_message, b"A2 NOOP\r\n");
    }

    #[test]
    fn fragmentizer_handles_large_literal_without_retaining_it() {
        // A sync literal whose announced length dwarfs the limit must be consumed, not stored.
        let limit = 32u32;
        let mut fragmentizer = Fragmentizer::new(limit);
        fragmentizer.enqueue_bytes(b"A1 APPEND INBOX {100000}\r\n");

        let first = fragmentizer.progress().unwrap();
        assert!(matches!(
            first,
            FragmentInfo::Line {
                announcement: Some(LiteralAnnouncement { length: 100000, .. }),
                ..
            }
        ));

        // Stream the literal body in small reads.
        let chunk = [b'd'; 512];
        let mut sent = 0;
        let mut saw_literal_fragment = false;
        loop {
            while let Some(info) = fragmentizer.progress() {
                if let FragmentInfo::Literal { .. } = info {
                    saw_literal_fragment = true;
                }
            }
            if sent >= 100_000 {
                break;
            }
            let n = chunk.len().min(100_000 - sent);
            fragmentizer.enqueue_bytes(&chunk[..n]);
            sent += n;
        }
        assert!(saw_literal_fragment);
        assert!(fragmentizer.message_bytes().len() <= limit as usize);
        assert!(fragmentizer.is_max_message_size_exceeded());

        // The trailing line completes the APPEND; the following command is framed anew.
        fragmentizer.enqueue_bytes(b"\r\nA2 NOOP\r\n");
        let mut completed = 0;
        let mut last_message = Vec::new();
        while let Some(_) = fragmentizer.progress() {
            if fragmentizer.is_message_complete() {
                completed += 1;
                last_message = fragmentizer.message_bytes().to_vec();
            }
        }
        // One completion for the oversized APPEND, one for `A2 NOOP`.
        assert_eq!(completed, 2);
        assert!(!fragmentizer.is_max_message_size_exceeded());
        assert_eq!(last_message, b"A2 NOOP\r\n");
    }
}

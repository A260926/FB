//! Implementation of IRC codec for Tokio.
use std::io;

use bytes::BytesMut;
use tokio_util::codec::{Decoder, Encoder};

use crate::error;
use crate::line::LineCodec;
use crate::message::Message;

/// Maximum size of the IRCv3 tag section, including the leading `@` and the trailing space.
const MAX_TAG_SECTION: usize = 8191;

/// An IRC codec built around an inner codec.
pub struct IrcCodec {
    inner: LineCodec,
    state: LineState,
}

/// Tracks how much of the line at the front of the buffer has already been examined, so repeated
/// `decode` calls that make no progress do not rescan the same bytes, and so an oversized tag
/// section is rejected as soon as it exceeds [`MAX_TAG_SECTION`] bytes even if the line has not
/// ended yet.
#[derive(Copy, Clone, Eq, PartialEq)]
enum LineState {
    /// No line in progress; the next `decode` starts a fresh line.
    Idle,
    /// The line at the front of the buffer does not start with `@`, so no tag section limit
    /// applies; `scanned` bytes have been checked for a newline.
    NotTag { scanned: usize },
    /// The line starts with `@`, and its tag section has no space or newline among its first
    /// `scanned` bytes.
    AwaitTerminator { scanned: usize },
    /// The line's tag section is a valid width; `scanned` bytes have been checked for a newline.
    TagOk { scanned: usize },
    /// An oversized tag section was already reported; drop bytes until the line ends.
    SkipLine,
}

impl IrcCodec {
    /// Creates a new instance of IrcCodec wrapping a LineCodec with the specific encoding.
    pub fn new(label: &str) -> error::Result<IrcCodec> {
        LineCodec::new(label).map(|codec| IrcCodec {
            inner: codec,
            state: LineState::Idle,
        })
    }

    /// Sanitizes the input string by cutting up to (and including) the first occurence of a line
    /// terminiating phrase (`\r\n`, `\r`, or `\n`). This is used in sending messages through the
    /// codec to prevent the injection of additional commands.
    pub fn sanitize(mut data: String) -> String {
        // n.b. ordering matters here to prefer "\r\n" over "\r"
        if let Some((pos, len)) = ["\r\n", "\r", "\n"]
            .iter()
            .flat_map(|needle| data.find(needle).map(|pos| (pos, needle.len())))
            .min_by_key(|&(pos, _)| pos)
        {
            data.truncate(pos + len);
        }
        data
    }
}

impl Decoder for IrcCodec {
    type Item = Message;
    type Error = error::ProtocolError;

    fn decode(&mut self, src: &mut BytesMut) -> error::Result<Option<Message>> {
        if src.is_empty() {
            return Ok(None);
        }

        if self.state == LineState::SkipLine {
            match src.iter().position(|b| *b == b'\n') {
                Some(i) => {
                    // Drop the rest of the already-rejected line and fall through to the next.
                    src.advance(i + 1);
                    self.state = LineState::Idle;
                    if src.is_empty() {
                        return Ok(None);
                    }
                }
                None => {
                    src.advance(src.len());
                    return Ok(None);
                }
            }
        }

        if self.state == LineState::Idle {
            self.state = if src[0] == b'@' {
                // The first byte, `@`, is neither a space nor a newline.
                LineState::AwaitTerminator { scanned: 1 }
            } else {
                LineState::NotTag { scanned: 0 }
            };
        }

        let mut scanned = match self.state {
            LineState::AwaitTerminator { scanned }
            | LineState::NotTag { scanned }
            | LineState::TagOk { scanned } => scanned,
            _ => 0,
        };

        if let LineState::AwaitTerminator { .. } = self.state {
            // Only the first MAX_TAG_SECTION bytes matter: a terminator anywhere later leaves an
            // oversized tag section, which counts as exceeding the limit.
            let end = MAX_TAG_SECTION.min(src.len());
            // Resume where the previous call stopped; everything before `scanned` was already
            // checked to contain no space or newline.
            match src[scanned..end].iter().position(|b| *b == b' ' || *b == b'\n') {
                Some(i) => {
                    let terminator = scanned + i;
                    if src[terminator] == b' ' {
                        self.state = LineState::TagOk { scanned: terminator };
                        scanned = terminator;
                    } else {
                        // A newline before any space means the line has no tag section and is
                        // left to the line parser.
                        self.state = LineState::NotTag { scanned: terminator };
                        scanned = terminator;
                    }
                }
                None if end >= MAX_TAG_SECTION => {
                    // 8191 bytes have arrived without a space or newline, so the tag section
                    // cannot fit within the limit even if a terminator follows immediately.
                    return Err(self.reject_oversized_tag(src));
                }
                None => {
                    self.state = LineState::AwaitTerminator { scanned: end };
                    return Ok(None);
                }
            }
        }

        let newline = match src[scanned..].iter().position(|b| *b == b'\n') {
            Some(i) => scanned + i,
            None => {
                self.state = match self.state {
                    LineState::TagOk { .. } => LineState::TagOk { scanned: src.len() },
                    _ => LineState::NotTag { scanned: src.len() },
                };
                return Ok(None);
            }
        };
        let end = newline + 1;

        // Parse straight out of the buffer: the line is a `str` view, so no intermediate copy is
        // made, and the result is identical to parsing a complete line with `str::parse`.
        let result = match self.inner.decode_str(&src[..end]) {
            Ok(text) => text.parse::<Message>(),
            Err(e) => Err(e),
        };

        src.advance(end);
        self.state = LineState::Idle;
        result.map(Some)
    }
}

impl IrcCodec {
    /// Reports an oversized tag section, dropping the bytes of the offending line so subsequent
    /// `decode` calls can make progress again.
    fn reject_oversized_tag(&mut self, src: &mut BytesMut) -> error::ProtocolError {
        if let Some(i) = src.iter().position(|b| *b == b'\n') {
            src.advance(i + 1);
            self.state = LineState::Idle;
        } else {
            src.advance(src.len());
            self.state = LineState::SkipLine;
        }
        io::Error::new(
            io::ErrorKind::InvalidData,
            "IRCv3 tag section exceeds 8191 bytes",
        )
        .into()
    }
}

impl Encoder<Message> for IrcCodec {
    type Error = error::ProtocolError;

    fn encode(&mut self, msg: Message, dst: &mut BytesMut) -> error::Result<()> {
        self.inner.encode(IrcCodec::sanitize(msg.to_string()), dst)
    }
}

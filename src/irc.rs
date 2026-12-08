//! Implementation of IRC codec for Tokio.
use std::io;
use std::mem;

use bytes::BytesMut;
use tokio_util::codec::{Decoder, Encoder};

use crate::error;
use crate::line::LineCodec;
use crate::message::{parse_untagged, Message, Tag};

/// Maximum size of the IRCv3 tag section, including the leading `@` and the trailing space.
const MAX_TAG_SECTION: usize = 8191;

/// An IRC codec built around an inner codec.
pub struct IrcCodec {
    inner: LineCodec,
    tags: TagScan,
}

/// Incremental decoder for the tag section of the line at the front of the buffer.
///
/// Tags are decoded while the line is still arriving, so that an oversized tag section is
/// rejected without waiting for the end of the line.
#[derive(Default)]
struct TagScan {
    /// Bytes of the current line consumed so far, counting the leading `@`.
    scanned: usize,
    started: bool,
    done: bool,
    tags: Vec<Tag>,
    key: String,
    value: Option<String>,
}

impl TagScan {
    fn feed(&mut self, text: &str) {
        let mut chars = text.chars();
        while let Some(c) = chars.next() {
            match c {
                ';' => self.end_tag(),
                '=' if self.value.is_none() => self.value = Some(String::new()),
                '\\' if self.value.is_some() => {
                    let r = match chars.next() {
                        Some(':') => ';',
                        Some('s') => ' ',
                        Some('\\') => '\\',
                        Some('r') => '\r',
                        Some('n') => '\n',
                        Some(c) => c,
                        None => break,
                    };
                    self.value.as_mut().unwrap().push(r);
                }
                c => match self.value {
                    Some(ref mut v) => v.push(c),
                    None => self.key.push(c),
                },
            }
        }
    }

    fn end_tag(&mut self) {
        let key = mem::take(&mut self.key);
        let value = self.value.take();
        if !key.is_empty() || value.is_some() {
            self.tags.push(Tag(key, value));
        }
    }
}

impl IrcCodec {
    /// Creates a new instance of IrcCodec wrapping a LineCodec with the specific encoding.
    pub fn new(label: &str) -> error::Result<IrcCodec> {
        LineCodec::new(label).map(|codec| IrcCodec {
            inner: codec,
            tags: TagScan::default(),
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
        if !self.tags.started && src.first() == Some(&b'@') {
            self.tags.started = true;
            self.tags.scanned = 1;
        }
        if self.tags.started && !self.tags.done {
            let rest = &src[self.tags.scanned..];
            match rest.iter().position(|b| *b == b' ' || *b == b'\n') {
                Some(i) if rest[i] == b'\n' => {
                    // No tag terminator on this line; let the line parser deal with it.
                    self.tags = TagScan::default();
                }
                found => {
                    let end = found.unwrap_or(rest.len());
                    let text = String::from_utf8_lossy(&rest[..end]);
                    self.tags.feed(&text);
                    self.tags.scanned += end;
                    if found.is_some() {
                        self.tags.end_tag();
                        self.tags.scanned += 1;
                        self.tags.done = true;
                    }
                    if self.tags.scanned > MAX_TAG_SECTION
                        || (!self.tags.done && self.tags.scanned == MAX_TAG_SECTION)
                    {
                        self.tags = TagScan::default();
                        return Err(io::Error::new(
                            io::ErrorKind::InvalidData,
                            "IRCv3 tag section exceeds 8191 bytes",
                        )
                        .into());
                    }
                    if !self.tags.done {
                        return Ok(None);
                    }
                }
            }
        }

        let line = match self.inner.decode(src) {
            Ok(Some(line)) => line,
            Ok(None) => return Ok(None),
            Err(e) => {
                self.tags = TagScan::default();
                return Err(e);
            }
        };
        let scan = mem::take(&mut self.tags);
        if scan.done {
            parse_untagged(&line, &line[scan.scanned..], Some(scan.tags)).map(Some)
        } else {
            line.parse::<Message>().map(Some)
        }
    }
}

impl Encoder<Message> for IrcCodec {
    type Error = error::ProtocolError;

    fn encode(&mut self, msg: Message, dst: &mut BytesMut) -> error::Result<()> {
        self.inner.encode(IrcCodec::sanitize(msg.to_string()), dst)
    }
}

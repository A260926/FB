//! Prototype of the planned IrcCodec rewrite, with a mock BytesMut/Decoder, used to validate
//! semantics and allocation behaviour offline (no crates.io access).
use std::borrow::Cow;
use std::io;
use std::ops::{Index, IndexMut, Range, RangeTo};

use crate::error;
use crate::message::Message;

pub trait Decoder {
    type Item;
    type Error;
    fn decode(&mut self, src: &mut BytesMut) -> Result<Option<Self::Item>, Self::Error>;
}

#[derive(Default)]
pub struct BytesMut {
    buf: Vec<u8>,
    start: usize,
}

impl BytesMut {
    pub fn first(&self) -> Option<&u8> {
        self.buf.get(self.start)
    }
    pub fn len(&self) -> usize {
        self.buf.len() - self.start
    }
    pub fn iter(&self) -> std::slice::Iter<'_, u8> {
        self.buf[self.start..].iter()
    }
    pub fn advance(&mut self, cnt: usize) {
        assert!(cnt <= self.len());
        self.start += cnt;
        if self.start == self.buf.len() {
            self.buf.clear();
            self.start = 0;
        }
    }
    pub fn extend_from_slice(&mut self, s: &[u8]) {
        if self.start > 0 {
            self.buf.drain(..self.start);
            self.start = 0;
        }
        self.buf.extend_from_slice(s);
    }
}

impl Index<usize> for BytesMut {
    type Output = u8;
    fn index(&self, i: usize) -> &u8 {
        &self.buf[self.start + i]
    }
}
impl Index<Range<usize>> for BytesMut {
    type Output = [u8];
    fn index(&self, r: Range<usize>) -> &[u8] {
        &self.buf[self.start + r.start..self.start + r.end]
    }
}
impl Index<RangeTo<usize>> for BytesMut {
    type Output = [u8];
    fn index(&self, r: RangeTo<usize>) -> &[u8] {
        &self.buf[self.start..self.start + r.end]
    }
}

pub struct LineCodec;

impl LineCodec {
    pub fn new(_label: &str) -> error::Result<LineCodec> {
        Ok(LineCodec)
    }
    pub fn decode_line<'a>(&self, line: &'a [u8]) -> error::Result<Cow<'a, str>> {
        match std::str::from_utf8(line) {
            Ok(d) => Ok(Cow::Borrowed(d)),
            Err(e) => Err(io::Error::new(
                io::ErrorKind::InvalidInput,
                &format!("Failed to decode {} as UTF-8.", e)[..],
            )
            .into()),
        }
    }
}

const MAX_TAG_SECTION: usize = 8191;

#[derive(Clone, Copy, Eq, PartialEq)]
enum Guard {
    Idle,
    NotTag,
    AwaitTerm,
    Ok,
}

pub struct IrcCodec {
    inner: LineCodec,
    guard: Guard,
}

impl IrcCodec {
    pub fn new(label: &str) -> error::Result<IrcCodec> {
        LineCodec::new(label).map(|codec| IrcCodec {
            inner: codec,
            guard: Guard::Idle,
        })
    }
}

impl Decoder for IrcCodec {
    type Item = Message;
    type Error = error::ProtocolError;

    fn decode(&mut self, src: &mut BytesMut) -> error::Result<Option<Message>> {
        if src.len() == 0 {
            return Ok(None);
        }
        if self.guard == Guard::Idle {
            self.guard = if src.first() == Some(&b'@') {
                Guard::AwaitTerm
            } else {
                Guard::NotTag
            };
        }
        if self.guard == Guard::AwaitTerm {
            let limit = MAX_TAG_SECTION.min(src.len());
            let mut found = None;
            for i in 0..limit {
                let b = src[i];
                if b == b' ' || b == b'\n' {
                    found = Some((i, b));
                    break;
                }
            }
            match found {
                Some((_, b' ')) => self.guard = Guard::Ok,
                Some((_, b'\n')) => self.guard = Guard::NotTag,
                _ if src.len() >= MAX_TAG_SECTION => {
                    self.guard = Guard::Idle;
                    return Err(io::Error::new(
                        io::ErrorKind::InvalidData,
                        "IRCv3 tag section exceeds 8191 bytes",
                    )
                    .into());
                }
                _ => return Ok(None),
            }
        }
        let end = match src.iter().position(|b| *b == b'\n') {
            Some(i) => i + 1,
            None => return Ok(None),
        };
        let result = {
            let line = &src[..end];
            match self.inner.decode_line(line) {
                Ok(text) => text.parse::<Message>(),
                Err(e) => Err(e),
            }
        };
        src.advance(end);
        self.guard = Guard::Idle;
        result.map(Some)
    }
}

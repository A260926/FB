use std::io;

use memchr::memchr;

use crate::errors::ParseError;
use crate::parser::record::SequenceRecord;

pub(crate) const BUFSIZE: usize = 64 * 1024;

/// Remove a final '\r' from a byte slice
#[inline]
pub(crate) fn trim_cr(line: &[u8]) -> &[u8] {
    if let Some((&b'\r', remaining)) = line.split_last() {
        remaining
    } else {
        line
    }
}

/// Standard buffer policy: buffer size
/// doubles until it reaches 8 MiB. Above, it will
/// increase in steps of 8 MiB. Buffer size is not limited,
/// it could theoretically grow indefinitely.
pub(crate) fn grow_to(current_size: usize) -> usize {
    if current_size < 1 << 23 {
        current_size * 2
    } else {
        current_size + (1 << 23)
    }
}

/// Pulls whatever the underlying reader can hand over right now into the
/// free space of the buffer (a single successful `read`).
///
/// Records are handed out as soon as they are complete, so a parser reading
/// from a pipe, a socket or a slow decompressor does not have to wait until a
/// whole buffer worth of data has arrived. Returns `0` at EOF. The caller is
/// responsible for making sure that the buffer has free space (see
/// [`Buffer::is_full`]); a full buffer also reports `0` here.
pub(crate) fn fill_buf<R>(reader: &mut Buffer<R>) -> io::Result<usize>
where
    R: io::Read,
{
    loop {
        match reader.read_into_buf() {
            Ok(n) => return Ok(n),
            Err(ref e) if e.kind() == io::ErrorKind::Interrupted => {}
            Err(e) => return Err(e),
        }
    }
}

/// The parser's internal buffer, sized on demand to hold one record.
///
/// Bytes before `pos` have been consumed and are only reclaimed by
/// [`Buffer::make_room`]; `end` is one past the last byte handed over by the
/// reader. A read is only performed into the free space after `end`, and the
/// buffer is only grown or compacted once that free space is exhausted. That
/// keeps a record that arrives in many tiny pieces from reallocating and
/// re-copying its bytes once per piece.
pub(crate) struct Buffer<R> {
    buf: Vec<u8>,
    pos: usize,
    end: usize,
    reader: R,
}

impl<R> Buffer<R>
where
    R: io::Read,
{
    #[inline]
    pub(crate) fn with_capacity(capacity: usize, reader: R) -> Self {
        Self {
            buf: vec![0; capacity],
            pos: 0,
            end: 0,
            reader,
        }
    }

    /// The bytes that have not been consumed yet.
    #[inline]
    pub(crate) fn buffer(&self) -> &[u8] {
        &self.buf[self.pos..self.end]
    }

    #[inline]
    pub(crate) fn capacity(&self) -> usize {
        self.buf.len()
    }

    /// Mark `amount` bytes of the unconsumed data as consumed.
    #[inline]
    pub(crate) fn consume(&mut self, amount: usize) {
        self.pos = (self.pos + amount).min(self.end);
    }

    /// Reclaim the consumed bytes at the front of the buffer.
    pub(crate) fn make_room(&mut self) {
        if self.pos > 0 {
            let len = self.end - self.pos;
            self.buf.copy_within(self.pos..self.end, 0);
            self.pos = 0;
            self.end = len;
        }
    }

    /// Grow the buffer, keeping its contents.
    pub(crate) fn reserve(&mut self, additional: usize) {
        self.buf.resize(self.buf.len() + additional, 0);
    }

    /// Whether there is no space left for another read.
    #[inline]
    pub(crate) fn is_full(&self) -> bool {
        self.end == self.buf.len()
    }

    /// Read once from the underlying reader into the free tail of the buffer.
    #[inline]
    pub(crate) fn read_into_buf(&mut self) -> io::Result<usize> {
        if self.is_full() {
            return Ok(0);
        }
        let n = self.reader.read(&mut self.buf[self.end..])?;
        self.end += n;
        Ok(n)
    }
}

/// Holds line number and byte offset of our current state in a parser
#[derive(Debug, Clone, PartialEq, Eq, PartialOrd, Ord)]
pub struct Position {
    pub(crate) line: u64,
    pub(crate) byte: u64,
}

impl Position {
    pub fn new(line: u64, byte: u64) -> Self {
        Self { line, byte }
    }

    /// Line number (starting with 1)
    pub fn line(&self) -> u64 {
        self.line
    }

    /// Byte offset within the file
    pub fn byte(&self) -> u64 {
        self.byte
    }
}

/// FASTA or FASTQ?
#[derive(Debug, Copy, Clone, PartialEq, Eq)]
pub enum Format {
    Fasta,
    Fastq,
}

impl Format {
    pub fn start_char(&self) -> char {
        match self {
            Self::Fasta => '>',
            Self::Fastq => '@',
        }
    }
}

/// Whether it uses \r\n or only \n
#[derive(Debug, PartialEq, Eq, Hash, Copy, Clone)]
pub enum LineEnding {
    Windows,
    Unix,
}

impl LineEnding {
    pub fn to_bytes(&self) -> Vec<u8> {
        match self {
            Self::Windows => vec![b'\r', b'\n'],
            Self::Unix => vec![b'\n'],
        }
    }
}

pub fn find_line_ending(bytes: &[u8]) -> Option<LineEnding> {
    if !bytes.is_empty() {
        if let Some(idx) = memchr(b'\n', bytes) {
            if idx > 0 && bytes[idx - 1] == b'\r' {
                return Some(LineEnding::Windows);
            }

            return Some(LineEnding::Unix);
        }
    }
    None
}
/// The main trait, iterator-like, that the FASTA and FASTQ readers implement
pub trait FastxReader: Send {
    /// Gets the next record in the stream.
    /// This imitates the Iterator API but does not support any iterator functions.
    /// This returns None once we reached the EOF.
    fn next(&mut self) -> Option<Result<SequenceRecord<'_>, ParseError>>;
    /// Returns the current line/byte in the stream we are reading from
    fn position(&self) -> &Position;
    /// Returns whether the current stream uses Windows or Unix style line endings
    /// It is `None` only before calling `next`, once `next` has been called it will always
    /// return a line ending.
    fn line_ending(&self) -> Option<LineEnding>;
}

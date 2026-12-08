use std::collections::vec_deque::VecDeque;
use std::fmt;
use std::pin::Pin;
use std::task::{Context, Poll};

use bytes::{Bytes, BytesMut};
use futures_util::stream::Stream;

use crate::constants;

pub(crate) struct StreamBuffer<'r> {
    eof: bool,
    /// Stream chunks not yet consumed, kept in arrival order. The first chunk
    /// may be partially consumed, tracked by `front_off`. Field payload is
    /// handed out as views into these chunks, so the data itself is never
    /// copied while it flows through the parser.
    chunks: VecDeque<Bytes>,
    /// Unconsumed offset into `chunks.front()`.
    front_off: usize,
    /// Bytes kept back because they could still turn out to be the beginning
    /// of a boundary delimiter. They are fed back in front of any newly
    /// arriving data on the next read. Never longer than the delimiter minus
    /// one byte.
    pending: BytesMut,
    /// Reusable scratch space for non-destructive pattern scanning, so the
    /// hot field-data path does not allocate on every chunk.
    overlap: Vec<u8>,
    window: Vec<u8>,
    tail: Vec<u8>,
    pub(crate) stream: Pin<Box<dyn Stream<Item = Result<Bytes, crate::Error>> + Send + 'r>>,
    pub(crate) whole_stream_size_limit: u64,
    pub(crate) stream_size_counter: u64,
}

impl<'r> StreamBuffer<'r> {
    pub fn new<S>(stream: S, whole_stream_size_limit: u64) -> Self
    where
        S: Stream<Item = Result<Bytes, crate::Error>> + Send + 'r,
    {
        StreamBuffer {
            eof: false,
            chunks: VecDeque::new(),
            front_off: 0,
            pending: BytesMut::new(),
            overlap: Vec::new(),
            window: Vec::new(),
            tail: Vec::new(),
            stream: Box::pin(stream),
            whole_stream_size_limit,
            stream_size_counter: 0,
        }
    }

    /// Polls the underlying stream once, appending at most one chunk.
    ///
    /// Returns `true` if progress was made (a chunk was received or the
    /// stream reached its end), `false` if the stream is not ready yet, in
    /// which case the waker has been registered. Pulling a single chunk per
    /// poll keeps the amount of buffered data bounded by the chunk size even
    /// when the stream is always ready (e.g. a local file); callers loop on
    /// `true` and only suspend on `false`, so no waker can ever be missed.
    pub fn poll_stream(&mut self, cx: &mut Context<'_>) -> Result<bool, crate::Error> {
        if self.eof {
            return Ok(false);
        }

        match self.stream.as_mut().poll_next(cx) {
            Poll::Ready(Some(Ok(data))) => {
                self.stream_size_counter += data.len() as u64;

                if self.stream_size_counter > self.whole_stream_size_limit {
                    return Err(crate::Error::StreamSizeExceeded {
                        limit: self.whole_stream_size_limit,
                    });
                }

                if !data.is_empty() {
                    self.chunks.push_back(data);
                }
                Ok(true)
            }
            Poll::Ready(Some(Err(err))) => Err(err),
            Poll::Ready(None) => {
                self.eof = true;
                Ok(true)
            }
            Poll::Pending => Ok(false),
        }
    }

    pub fn is_eof(&self) -> bool {
        self.eof
    }

    /// Number of unconsumed bytes currently buffered.
    fn len(&self) -> usize {
        let chunks_len: usize = self.chunks.iter().map(Bytes::len).sum::<usize>();
        chunks_len - self.front_off + self.pending.len()
    }

    /// Feeds bytes held back for delimiter detection back to the front.
    fn fill(&mut self) {
        if !self.pending.is_empty() {
            // New chunks may have arrived behind the held-back bytes, so this
            // goes back to the front to preserve arrival order.
            let pending = std::mem::take(&mut self.pending).freeze();
            self.chunks.push_front(pending);
        }
    }

    /// Removes `size` unconsumed bytes from the front. Reads fully inside the
    /// front chunk are zero-copy `Bytes` views; a read spanning chunk
    /// boundaries (rare, and only for small protocol/overlap regions) is
    /// merged into one contiguous allocation.
    fn take(&mut self, size: usize) -> Bytes {
        debug_assert!(self.pending.is_empty());
        debug_assert!(self.len() >= size);

        if size == 0 {
            return Bytes::new();
        }

        // Fast path: the whole read is a view into the front chunk. This is
        // the common case for streamed field payload.
        let avail = self.chunks[0].len() - self.front_off;
        if size <= avail {
            let piece = self.chunks[0].slice(self.front_off..self.front_off + size);
            self.front_off += size;
            if self.front_off == self.chunks[0].len() {
                self.chunks.pop_front();
                self.front_off = 0;
            }
            return piece;
        }

        // Slow path: gather the pieces into one contiguous chunk.
        let mut out = BytesMut::with_capacity(size);
        let mut remaining = size;
        while remaining > 0 {
            let chunk_avail = self.chunks[0].len() - self.front_off;
            let n = chunk_avail.min(remaining);
            out.extend_from_slice(&self.chunks[0][self.front_off..self.front_off + n]);

            self.front_off += n;
            remaining -= n;
            if self.front_off == self.chunks[0].len() {
                self.chunks.pop_front();
                self.front_off = 0;
            }
        }

        out.freeze()
    }

    /// Advances past `n` unconsumed bytes, dropping them.
    fn advance(&mut self, mut n: usize) {
        debug_assert!(self.pending.is_empty());
        while n > 0 {
            let avail = self.chunks[0].len() - self.front_off;
            if n < avail {
                self.front_off += n;
                return;
            }

            n -= avail;
            self.chunks.pop_front();
            self.front_off = 0;
        }
    }

    /// Makes sure the first `size` unconsumed bytes live in a single
    /// contiguous chunk. Only used for small protocol reads (boundary lines,
    /// header blocks), so the amount copied here is bounded by their size.
    fn coalesce_head(&mut self, size: usize) {
        debug_assert!(self.pending.is_empty());
        if self.chunks[0].len() - self.front_off >= size {
            return;
        }

        let mut merged = BytesMut::new();
        while merged.len() < size {
            let chunk = self.chunks.pop_front().expect("enough buffered bytes");
            let start = if merged.is_empty() { self.front_off } else { 0 };
            merged.extend_from_slice(&chunk[start..]);
        }

        self.front_off = 0;
        self.chunks.push_front(merged.freeze());
    }

    pub fn read_exact(&mut self, size: usize) -> Option<Bytes> {
        if self.len() < size {
            return None;
        }
        self.fill();
        Some(self.take(size))
    }

    pub fn peek_exact(&mut self, size: usize) -> Option<&[u8]> {
        if self.len() < size {
            return None;
        }
        self.fill();
        self.coalesce_head(size);
        let chunk = self.chunks.front().expect("enough buffered bytes");
        Some(&chunk[self.front_off..self.front_off + size])
    }

    /// Reads up to and including the first occurrence of `pattern`.
    pub fn read_until(&mut self, pattern: &[u8]) -> Option<Bytes> {
        self.read_through(pattern, true)
    }

    /// Reads everything before the first occurrence of `pattern`, leaving the
    /// pattern in the buffer.
    pub fn read_to(&mut self, pattern: &[u8]) -> Option<Bytes> {
        self.read_through(pattern, false)
    }

    fn read_through(&mut self, pattern: &[u8], include: bool) -> Option<Bytes> {
        self.fill();

        // Locate the pattern without disturbing the buffer; a miss leaves all
        // chunks intact so a later poll can rescan once more data arrives.
        let pos = self.find_position(pattern)?;
        let end = pos + if include { pattern.len() } else { 0 };
        Some(self.take(end))
    }

    pub fn advance_past_transport_padding(&mut self) -> bool {
        self.fill();

        while let Some(chunk) = self.chunks.front() {
            match chunk[self.front_off..].iter().position(|b| *b != b' ' && *b != b'\t') {
                Some(pos) => {
                    self.advance(pos);
                    return true;
                }
                None => {
                    // The whole front chunk is padding; drop it and keep going.
                    self.chunks.pop_front();
                    self.front_off = 0;
                }
            }
        }

        false
    }

    pub fn read_field_data(
        &mut self,
        boundary: &str,
        field_name: Option<&str>,
    ) -> crate::Result<Option<(bool, Bytes)>> {
        trace!("finding next field: {:?}", field_name);
        self.fill();

        if self.chunks.is_empty() {
            return if self.eof {
                trace!("empty buffer && EOF");
                Err(crate::Error::IncompleteFieldData {
                    field_name: field_name.map(str::to_owned),
                })
            } else {
                Ok(None)
            };
        }

        let boundary_deriv = format!("{}{}{}", constants::CRLF, constants::BOUNDARY_EXT, boundary);
        let delim = boundary_deriv.as_bytes();

        // 1. A complete delimiter is already buffered (it may span chunks).
        if let Some(pos) = self.find_position(delim) {
            trace!("new field found at {}", pos);
            let bytes = self.take(pos);
            // The delimiter is `CRLF + BOUNDARY_EXT + boundary`; discard only
            // the leading CRLF, leaving the boundary marker for the parser's
            // boundary-validation stage.
            self.advance(constants::CRLF.len());
            return Ok(Some((true, bytes)));
        }

        // 2. No delimiter and the stream has ended: the body is truncated.
        if self.eof {
            trace!("no new field found: EOF. terminating");
            return Err(crate::Error::IncompleteFieldData {
                field_name: field_name.map(str::to_owned),
            });
        }

        // 3. Keep back the longest suffix that is still a prefix of the
        //    delimiter; everything before it is genuine field data. The hold
        //    back never exceeds `delim.len() - 1` bytes.
        let hold = self.trailing_delimiter_prefix_len(delim);
        debug_assert!(hold < delim.len());
        let emit = self.len() - hold;

        if emit == 0 {
            // Everything buffered could start the delimiter; move it to
            // `pending` so it is reconsidered together with the next chunk.
            self.hold_back(hold);
            return Ok(None);
        }

        let bytes = self.take(emit);
        self.hold_back(hold);
        Ok(Some((false, bytes)))
    }

    /// Finds the logical position of `pattern` across the buffered chunks,
    /// including matches that span chunk boundaries. Non-destructive with
    /// respect to the buffered data (only internal scratch space is reused).
    fn find_position(&mut self, pattern: &[u8]) -> Option<usize> {
        debug_assert!(self.pending.is_empty());
        let keep = pattern.len().saturating_sub(1);

        self.overlap.clear();
        let mut base = 0usize;

        for (idx, chunk) in self.chunks.iter().enumerate() {
            let start = if idx == 0 { self.front_off } else { 0 };
            let slice = &chunk[start..];

            // Cross-chunk path first: a match starting inside the overlap
            // window always precedes anything fully inside this chunk.
            if !self.overlap.is_empty() {
                self.window.clear();
                self.window.extend_from_slice(&self.overlap);
                self.window.extend_from_slice(&slice[..slice.len().min(keep)]);
                if let Some(i) = memchr::memmem::find(&self.window, pattern) {
                    return Some(base - self.overlap.len() + i);
                }
            }

            // Fast path: the pattern sits wholly inside this chunk.
            if let Some(i) = memchr::memmem::find(slice, pattern) {
                return Some(base + i);
            }

            base += slice.len();
            if slice.len() >= keep {
                self.overlap.clear();
                self.overlap.extend_from_slice(&slice[slice.len() - keep..]);
            } else {
                self.overlap.extend_from_slice(slice);
                if self.overlap.len() > keep {
                    let drain_to = self.overlap.len() - keep;
                    self.overlap.drain(..drain_to);
                }
            }
        }

        None
    }

    /// Moves the last `hold` buffered bytes into `pending`, copying at most
    /// `delim.len() - 1` bytes.
    fn hold_back(&mut self, hold: usize) {
        if hold == 0 {
            return;
        }

        debug_assert!(self.pending.is_empty());
        debug_assert_eq!(self.len(), hold);

        let mut pending = BytesMut::with_capacity(hold);
        while pending.len() < hold {
            let chunk = self.chunks.pop_front().expect("enough buffered bytes");
            let start = if pending.is_empty() { self.front_off } else { 0 };
            pending.extend_from_slice(&chunk[start..]);
            self.front_off = 0;
        }
        self.pending = pending;
    }

    /// Length of the longest buffered suffix that is also a prefix of `delim`.
    fn trailing_delimiter_prefix_len(&mut self, delim: &[u8]) -> usize {
        debug_assert!(self.pending.is_empty());
        let keep = delim.len() - 1;
        if keep == 0 || self.chunks.is_empty() {
            return 0;
        }

        // Gather at most `keep` tail bytes into reusable scratch space,
        // walking the chunks backwards.
        self.tail.clear();
        let mut need = keep.min(self.len());
        for (idx, chunk) in self.chunks.iter().enumerate().rev() {
            let start = if idx == 0 { self.front_off } else { 0 };
            let avail = chunk.len() - start;
            let take_n = avail.min(need);
            let at = chunk.len() - take_n;
            self.tail.splice(0..0, chunk[at..at + take_n].iter().copied());
            need -= take_n;
            if need == 0 {
                break;
            }
        }

        let tail = &self.tail;
        (1..=tail.len())
            .rev()
            .find(|&n| delim.starts_with(&tail[tail.len() - n..]))
            .unwrap_or(0)
    }
}

impl fmt::Debug for StreamBuffer<'_> {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("StreamBuffer").finish()
    }
}

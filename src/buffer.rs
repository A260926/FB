use std::fmt;
use std::pin::Pin;
use std::task::{Context, Poll};

use bytes::{Buf, Bytes, BytesMut};
use futures_util::stream::Stream;

use crate::{constants, Error};

pub(crate) struct StreamBuffer<'r> {
    pub(crate) eof: bool,
    /// Whether the last poll of the underlying stream reported `Pending`.
    ///
    /// A caller may only return `Poll::Pending` to its own task when this is
    /// `true`: that poll registered the task's waker with the underlying
    /// stream. Otherwise the stream still has data ready and the caller has
    /// to keep polling instead of suspending.
    pub(crate) stream_pending: bool,
    pub(crate) buf: BytesMut,
    pub(crate) stream: Pin<Box<dyn Stream<Item = Result<Bytes, Error>> + Send + 'r>>,
    pub(crate) whole_stream_size_limit: u64,
    pub(crate) stream_size_counter: u64,
}

impl<'r> StreamBuffer<'r> {
    pub fn new<S>(stream: S, whole_stream_size_limit: u64) -> Self
    where
        S: Stream<Item = Result<Bytes, Error>> + Send + 'r,
    {
        StreamBuffer {
            eof: false,
            stream_pending: false,
            buf: BytesMut::new(),
            stream: Box::pin(stream),
            whole_stream_size_limit,
            stream_size_counter: 0,
        }
    }

    /// Pull at most one non-empty item from the underlying stream into the
    /// buffer.
    ///
    /// Only one item is taken per call so that an always-ready stream (e.g. a
    /// local file read in 64 KiB chunks) cannot force the whole body into
    /// memory before the caller has consumed the previous data. Empty items
    /// are skipped transparently; they carry no information and must not make
    /// the caller suspend without having registered a waker.
    pub fn poll_stream(&mut self, cx: &mut Context<'_>) -> Result<(), Error> {
        self.stream_pending = false;

        if self.eof {
            return Ok(());
        }

        loop {
            match self.stream.as_mut().poll_next(cx) {
                Poll::Ready(Some(Ok(data))) => {
                    self.stream_size_counter += data.len() as u64;

                    if self.stream_size_counter > self.whole_stream_size_limit {
                        return Err(Error::StreamSizeExceeded {
                            limit: self.whole_stream_size_limit,
                        });
                    }

                    if data.is_empty() {
                        continue;
                    }

                    self.buf.extend_from_slice(&data);
                    return Ok(());
                }
                Poll::Ready(Some(Err(err))) => return Err(err),
                Poll::Ready(None) => {
                    self.eof = true;
                    return Ok(());
                }
                Poll::Pending => {
                    self.stream_pending = true;
                    return Ok(());
                }
            }
        }
    }

    pub fn read_exact(&mut self, size: usize) -> Option<Bytes> {
        if size <= self.buf.len() {
            Some(self.buf.split_to(size).freeze())
        } else {
            None
        }
    }

    pub fn peek_exact(&mut self, size: usize) -> Option<&[u8]> {
        self.buf.get(..size)
    }

    pub fn read_until(&mut self, pattern: &[u8]) -> Option<Bytes> {
        memchr::memmem::find(&self.buf, pattern).map(|idx| self.buf.split_to(idx + pattern.len()).freeze())
    }

    pub fn read_to(&mut self, pattern: &[u8]) -> Option<Bytes> {
        memchr::memmem::find(&self.buf, pattern).map(|idx| self.buf.split_to(idx).freeze())
    }

    pub fn advance_past_transport_padding(&mut self) -> bool {
        match self.buf.iter().position(|b| *b != b' ' && *b != b'\t') {
            Some(pos) => {
                self.buf.advance(pos);
                true
            }
            None => {
                self.buf.clear();
                false
            }
        }
    }

    /// Read the next chunk of the current field's data.
    ///
    /// `Ok(Some((true, bytes)))` means the field is complete and `bytes` is its
    /// final data; `Ok(Some((false, bytes)))` carries more field data, and
    /// `Ok(None)` means no data can be produced until the underlying stream
    /// yields more. `Err` marks a truncated stream.
    ///
    /// The buffer never retains more than the length of the longest proper
    /// prefix of the boundary delimiter, independently of how the incoming
    /// stream is segmented: any byte not part of such a possible split
    /// delimiter is handed to the caller immediately.
    pub fn read_field_data(
        &mut self,
        boundary: &str,
        field_name: Option<&str>,
    ) -> crate::Result<Option<(bool, Bytes)>> {
        trace!("finding next field: {:?}", field_name);

        if self.buf.is_empty() {
            if self.eof {
                trace!("empty buffer && EOF");
                return Err(Error::IncompleteFieldData {
                    field_name: field_name.map(str::to_owned),
                });
            }

            return Ok(None);
        }

        let boundary_deriv = format!("{}{}{}", constants::CRLF, constants::BOUNDARY_EXT, boundary);

        match memchr::memmem::find(&self.buf, boundary_deriv.as_bytes()) {
            Some(idx) => {
                trace!("new field found at {}", idx);
                let bytes = self.buf.split_to(idx).freeze();

                // discard the leading CRLF of the delimiter, the following
                // `--boundary` is consumed by the boundary-reading stage.
                self.buf.advance(constants::CRLF.len());

                Ok(Some((true, bytes)))
            }
            None if self.eof => {
                trace!("no new field found: EOF. terminating");
                Err(Error::IncompleteFieldData {
                    field_name: field_name.map(str::to_owned),
                })
            }
            None => {
                // The delimiter may start in the bytes already buffered and
                // finish in a stream item that has not arrived yet, so keep
                // back only the longest suffix of the buffer which equals a
                // proper prefix of the delimiter. Everything else is genuine
                // field data and must be emitted now. Candidates have to
                // start with the delimiter's first byte.
                let delim = boundary_deriv.as_bytes();
                let max_keep = (delim.len() - 1).min(self.buf.len());
                let window_start = self.buf.len() - max_keep;
                let mut keep = 0;
                for idx in memchr::memchr_iter(delim[0], &self.buf[window_start..]) {
                    let candidate = max_keep - idx;
                    if self.buf[window_start + idx..] == delim[..candidate] {
                        keep = candidate;
                        break;
                    }
                }

                let split_at = self.buf.len() - keep;
                if split_at == 0 {
                    Ok(None)
                } else {
                    Ok(Some((false, self.buf.split_to(split_at).freeze())))
                }
            }
        }
    }
}

impl fmt::Debug for StreamBuffer<'_> {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("StreamBuffer").finish()
    }
}

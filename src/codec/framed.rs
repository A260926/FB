use crate::codec::ZmqCodec;
use crate::codec::DecodeProgress;
use crate::SocketOptions;

use super::error::{CodecError, CodecResult};
use super::Message;

use asynchronous_codec::FramedWrite;
use bytes::BytesMut;
use futures::{ready, AsyncRead, AsyncWrite, Stream};

use std::io;
use std::pin::Pin;
use std::sync::Arc;
use std::task::{Context, Poll};

// Enables us to have multiple bounds on the dyn trait in `InnerFramed`
pub trait FrameableRead: AsyncRead + Unpin + Send + Sync {}
impl<T> FrameableRead for T where T: AsyncRead + Unpin + Send + Sync {}
pub trait FrameableWrite: AsyncWrite + Unpin + Send + Sync {}
impl<T> FrameableWrite for T where T: AsyncWrite + Unpin + Send + Sync {}

pub(crate) type ZmqFramedWrite = asynchronous_codec::FramedWrite<Box<dyn FrameableWrite>, ZmqCodec>;

/// Frames no larger than this may be pre-sized to their announced length as
/// soon as their first body bytes arrive. Larger announcements are grown only
/// as bytes physically arrive, so a peer that advertises many gigabytes and
/// then stalls cannot make us reserve that much memory.
const FRAME_PRESIZE_LIMIT: usize = 4 * 1024 * 1024;

/// ZMTP framed reader with an adaptive, bounded read chunk.
///
/// Receive storage is split in two:
///
/// * `buffer` holds the as-yet-undecoded wire bytes for the small protocol
///   steps (greeting, headers, lengths) and for frames that fit in a read
///   chunk. Every read slice is capped at the configured chunk size, so an
///   announced frame length can never inflate a read or a reservation.
/// * `frame` accumulates the body of a frame that spans multiple read chunks.
///   It is pre-sized tightly for ordinary large frames and grown only with
///   arriving bytes for absurdly large announcements. The finished frame
///   shares this allocation, so retaining a large message costs its payload
///   rather than a second copy.
pub struct ZmqFramedRead {
    inner: Box<dyn FrameableRead>,
    codec: ZmqCodec,
    // Unparsed wire bytes; never reserved ahead of a frame length.
    buffer: BytesMut,
    // Partial body of a frame that spans more than one read chunk, if any.
    frame: Option<BytesMut>,
    // Bytes after this offset are initialized read space, not decoder input.
    pending_read_start: Option<usize>,
    read_chunk_size: usize,
    // Configuration is shared; adaptation state belongs to this connection.
    options: Arc<SocketOptions>,
    short_reads: usize,
}

impl ZmqFramedRead {
    pub(crate) fn new(inner: Box<dyn FrameableRead>, options: Arc<SocketOptions>) -> Self {
        Self {
            inner,
            codec: ZmqCodec::with_options(&options),
            buffer: BytesMut::with_capacity(options.read_buffer_initial_size),
            frame: None,
            pending_read_start: None,
            read_chunk_size: options.read_buffer_initial_size,
            options,
            short_reads: 0,
        }
    }

    /// Reads one transport chunk into `buffer`.
    ///
    /// `min_read_size` is the codec's demand for the small fixed-size protocol
    /// steps (greeting, header, length), which never exceed a chunk anyway. A
    /// frame body's demand is clamped to the chunk by the caller, so the
    /// prepared slice is bounded by the configured maximum regardless of the
    /// frame length the peer announced.
    fn poll_read_into_buffer(
        &mut self,
        cx: &mut Context<'_>,
        min_read_size: usize,
    ) -> Poll<io::Result<usize>> {
        let start = self.pending_read_start.take().unwrap_or(self.buffer.len());
        let read_size = self
            .read_chunk_size
            .max(min_read_size)
            .min(self.options.read_buffer_max_size);

        // Grow by at most one read chunk. A wire frame length never reaches
        // this size, so an announced 16 GiB frame cannot inflate it.
        // Pending keeps the initialized tail; resuming the same read makes the
        // resize a no-op until the transport reports bytes or an error.
        self.buffer.resize(start + read_size, 0);

        match Pin::new(&mut self.inner).poll_read(cx, &mut self.buffer[start..]) {
            Poll::Ready(Ok(bytes_read)) => {
                self.buffer.truncate(start + bytes_read);
                if bytes_read >= read_size
                    && self.read_chunk_size < self.options.read_buffer_max_size
                {
                    self.read_chunk_size =
                        (self.read_chunk_size * 2).min(self.options.read_buffer_max_size);
                }
                if bytes_read > 0 && bytes_read < self.read_chunk_size / 2 {
                    self.short_reads += 1;
                    if self.short_reads == self.options.read_buffer_short_reads {
                        // Confirm short reads before shrinking: an isolated burst tail
                        // otherwise makes the next batch repeatedly grow and shrink.
                        // Leave room above the observation without increasing the chunk.
                        self.read_chunk_size = (bytes_read.next_power_of_two() * 2)
                            .max(self.options.read_buffer_initial_size * 2)
                            .min(self.read_chunk_size);
                        self.short_reads = 0;
                    }
                } else if bytes_read > 0 {
                    self.short_reads = 0;
                }
                Poll::Ready(Ok(bytes_read))
            }
            Poll::Ready(Err(error)) => {
                self.buffer.truncate(start);
                Poll::Ready(Err(error))
            }
            Poll::Pending => {
                self.pending_read_start = Some(start);
                Poll::Pending
            }
        }
    }

    /// Drains every complete item currently in `buffer`, streaming the buffered
    /// tail of an in-progress large frame into `frame` as needed. Returns
    /// `None` when more transport bytes are required.
    fn decode_buffered(&mut self) -> CodecResult<Option<Message>> {
        loop {
            // A frame already partially streamed must keep using the streaming
            // path until it completes; otherwise the codec would assemble a
            // frame from only the tail bytes and drop the part held in `frame`.
            if self.frame.is_some() {
                if self.buffer.is_empty() {
                    return Ok(None);
                }
                if let Some(item) = self.stream_body()? {
                    return Ok(Some(item));
                }
                continue;
            }
            match self.codec.decode_progress(&mut self.buffer)? {
                DecodeProgress::Item(item) => return Ok(Some(item)),
                DecodeProgress::NeedMore { .. } => {
                    // Only stream when body bytes are actually present. After a
                    // streamed `more` part completes, loop again so any bytes of
                    // the following frame already in `buffer` are decoded too,
                    // instead of waiting for the next transport read.
                    if self.codec.is_frame_body() && !self.buffer.is_empty() {
                        if let Some(item) = self.stream_body()? {
                            return Ok(Some(item));
                        }
                        continue;
                    }
                    return Ok(None);
                }
            }
        }
    }

    /// Streams buffered body bytes into the frame allocation and completes the
    /// frame once its whole announced body has arrived.
    fn stream_body(&mut self) -> CodecResult<Option<Message>> {
        let frame_len = self.codec.frame_len();
        let have = self.frame.as_ref().map_or(0, BytesMut::len);
        let remaining = frame_len - have;
        // The codec only reports NeedMore for a body when `buffer` cannot hold
        // the whole frame, but a final read can still contain the last body
        // bytes plus a following frame; take exactly the body portion.
        let take = self.buffer.len().min(remaining);
        let chunk = self.buffer.split_to(take);

        let mut frame = match self.frame.take() {
            Some(frame) => frame,
            None => {
                // Pre-size tightly for an ordinary large frame so the retained
                // allocation matches its payload. For an oversized announcement
                // only reserve for the bytes actually in hand; never for the
                // announced length itself.
                let capacity = if frame_len <= FRAME_PRESIZE_LIMIT {
                    frame_len
                } else {
                    chunk.len()
                };
                BytesMut::with_capacity(capacity)
            }
        };
        // `extend_from_slice` copies into the existing allocation while it has
        // room. Total body length equals the chosen capacity, so this never
        // reallocates (which could overshoot the payload) and the frozen frame
        // keeps an exact-fit allocation.
        frame.extend_from_slice(&chunk);

        if frame.len() < frame_len {
            self.frame = Some(frame);
            return Ok(None);
        }

        // The full body has arrived; hand the right-sized allocation to the
        // codec so the retained Bytes shares it instead of being copied.
        // `self.frame` is already empty because it was taken above.
        self.codec.complete_frame(frame.freeze())
    }

    /// Read demand for the next transport read. The small fixed-size protocol
    /// steps use the codec's exact demand; a frame body is always fetched one
    /// chunk at a time so a large announced length cannot enlarge the read.
    fn read_demand(&self) -> usize {
        if self.codec.is_frame_body() {
            self.read_chunk_size
        } else {
            let buffered = self.pending_read_start.unwrap_or(self.buffer.len());
            self.codec.bytes_needed(buffered)
        }
    }
}

impl Stream for ZmqFramedRead {
    type Item = CodecResult<Message>;

    fn poll_next(mut self: Pin<&mut Self>, cx: &mut Context<'_>) -> Poll<Option<Self::Item>> {
        let this = &mut *self;

        // Consume buffered data first; read from the socket only when the
        // current buffer cannot produce a full message.
        // A pending read already exhausted decoder input. Its initialized tail
        // must stay hidden until the transport reports how many bytes it read.
        if this.pending_read_start.is_none() {
            if let Some(item) = this.decode_buffered()? {
                return Poll::Ready(Some(Ok(item)));
            }
        }

        loop {
            let min_read_size = this.read_demand();
            let n = ready!(this.poll_read_into_buffer(cx, min_read_size))?;
            let ended = n == 0;

            if let Some(item) = this.decode_buffered()? {
                return Poll::Ready(Some(Ok(item)));
            }

            if ended {
                // No item and no more bytes. A clean stop leaves no buffered
                // bytes and no partial frame; a disconnect in the middle of a
                // frame always leaves one of the two, so it reports UnexpectedEof.
                if this.buffer.is_empty() && this.frame.is_none() {
                    return Poll::Ready(None);
                }
                return Poll::Ready(Some(Err(CodecError::Io(io::Error::new(
                    io::ErrorKind::UnexpectedEof,
                    "bytes remaining in stream",
                )))));
            }
        }
    }
}

/// Equivalent to [`asynchronous_codec::Framed<T, ZmqCodec>`]
pub struct FramedIo {
    pub read_half: ZmqFramedRead,
    pub write_half: ZmqFramedWrite,
}

impl FramedIo {
    pub fn new(
        read_half: Box<dyn FrameableRead>,
        write_half: Box<dyn FrameableWrite>,
        options: Arc<SocketOptions>,
    ) -> Self {
        let read_half = ZmqFramedRead::new(read_half, options);
        let write_half = FramedWrite::new(write_half, ZmqCodec::new());
        Self {
            read_half,
            write_half,
        }
    }

    pub fn into_parts(self) -> (ZmqFramedRead, ZmqFramedWrite) {
        (self.read_half, self.write_half)
    }
}

#[cfg(test)]
mod tests {
    mod pending_read;
    mod read_buffer;
    mod socket_options;

    use super::*;
    use crate::async_rt;
    use crate::codec::ZmqGreeting;

    use bytes::{Bytes, BytesMut};
    use futures::StreamExt;
    use futures::{io::Cursor, AsyncRead};
    use std::io::ErrorKind;
    use std::sync::{Arc, Mutex};

    const INITIAL_READ_CHUNK_SIZE: usize = 128;
    const MAX_READ_CHUNK_SIZE: usize = 64 * 1024;

    struct RecordingReader {
        input: Vec<u8>,
        position: usize,
        requested_sizes: Arc<Mutex<Vec<usize>>>,
    }

    impl RecordingReader {
        fn new(input: Vec<u8>, requested_sizes: Arc<Mutex<Vec<usize>>>) -> Self {
            Self {
                input,
                position: 0,
                requested_sizes,
            }
        }
    }

    impl AsyncRead for RecordingReader {
        fn poll_read(
            mut self: Pin<&mut Self>,
            _cx: &mut Context<'_>,
            buffer: &mut [u8],
        ) -> Poll<io::Result<usize>> {
            self.requested_sizes.lock().unwrap().push(buffer.len());

            let remaining = self.input.len() - self.position;
            if remaining == 0 {
                return Poll::Ready(Ok(0));
            }

            let bytes_read = remaining.min(buffer.len());
            let end = self.position + bytes_read;
            buffer[..bytes_read].copy_from_slice(&self.input[self.position..end]);
            self.position = end;

            Poll::Ready(Ok(bytes_read))
        }
    }

    fn encoded_stream(frames: &[&[u8]]) -> Vec<u8> {
        let mut bytes = BytesMut::from(ZmqGreeting::default());
        for frame in frames {
            if frame.len() > u8::MAX as usize {
                bytes.extend_from_slice(&[0b0000_0010]);
                bytes.extend_from_slice(&(frame.len() as u64).to_be_bytes());
            } else {
                bytes.extend_from_slice(&[0, frame.len() as u8]);
            }
            bytes.extend_from_slice(frame);
        }
        bytes.to_vec()
    }

    #[async_rt::test]
    async fn test_zmq_framed_read_yields_buffered_messages_before_reading_more() {
        let input = encoded_stream(&[b"first", b"second"]);
        let mut reader = ZmqFramedRead::new(
            Box::new(Cursor::new(input)),
            Arc::new(SocketOptions::default()),
        );

        assert!(matches!(
            reader.next().await,
            Some(Ok(Message::Greeting(_)))
        ));

        let first = reader
            .next()
            .await
            .expect("first message")
            .expect("decode first");
        let Message::Message(first) = first else {
            panic!("unexpected first frame type");
        };
        assert_eq!(first.get(0), Some(&Bytes::from_static(b"first")));

        let second = reader
            .next()
            .await
            .expect("second message")
            .expect("decode second");
        let Message::Message(second) = second else {
            panic!("unexpected second frame type");
        };
        assert_eq!(second.get(0), Some(&Bytes::from_static(b"second")));

        assert!(reader.next().await.is_none());
    }

    #[async_rt::test]
    async fn test_zmq_framed_read_reports_truncated_frame_at_eof() {
        let mut input = BytesMut::from(ZmqGreeting::default()).to_vec();
        input.extend_from_slice(&[0, 5, b'a']);
        let mut reader = ZmqFramedRead::new(
            Box::new(Cursor::new(input)),
            Arc::new(SocketOptions::default()),
        );

        assert!(matches!(
            reader.next().await,
            Some(Ok(Message::Greeting(_)))
        ));

        let error = reader
            .next()
            .await
            .expect("truncated frame should produce an item")
            .expect_err("truncated frame should fail");
        match error {
            CodecError::Io(error) => assert_eq!(error.kind(), ErrorKind::UnexpectedEof),
            other => panic!("unexpected error type: {other:?}"),
        }
    }

    #[async_rt::test]
    async fn test_zmq_framed_read_caps_large_frame_reads_at_a_chunk() {
        let frame = vec![b'a'; 600];
        let requested_sizes = Arc::new(Mutex::new(Vec::new()));
        let input = encoded_stream(&[&frame]);
        let mut reader = ZmqFramedRead::new(
            Box::new(RecordingReader::new(input, Arc::clone(&requested_sizes))),
            Arc::new(SocketOptions::default()),
        );

        assert!(matches!(
            reader.next().await,
            Some(Ok(Message::Greeting(_)))
        ));

        let message = reader
            .next()
            .await
            .expect("message")
            .expect("decode message");
        let Message::Message(message) = message else {
            panic!("unexpected message type");
        };
        assert_eq!(message.get(0), Some(&Bytes::copy_from_slice(&frame)));

        // Every prepared slice stays within the adaptive chunk: a frame length
        // never enlarges a read, so a hostile length cannot drive allocation.
        let sizes = requested_sizes.lock().unwrap();
        assert!(sizes.iter().all(|&size| size <= MAX_READ_CHUNK_SIZE));
        assert!(sizes.contains(&INITIAL_READ_CHUNK_SIZE));
    }

    #[async_rt::test]
    async fn huge_announced_frame_that_stalls_ends_with_unexpected_eof() {
        for announced in [16_u64 << 30, 1_u64 << 40, 1_u64 << 62] {
            let mut input = encoded_stream(&[]);
            input.push(2);
            input.extend_from_slice(&announced.to_be_bytes());
            // Only a few kilobytes of the (allegedly huge) body ever arrive.
            input.extend_from_slice(&[0x11; 4096]);

            let mut reader = ZmqFramedRead::new(
                Box::new(Cursor::new(input)),
                Arc::new(SocketOptions::default()),
            );
            assert!(matches!(
                reader.next().await,
                Some(Ok(Message::Greeting(_)))
            ));

            let error = reader
                .next()
                .await
                .expect("a stalled frame must surface an error, not hang")
                .expect_err("a truncated frame is an error");
            match error {
                CodecError::Io(error) => assert_eq!(error.kind(), ErrorKind::UnexpectedEof),
                other => panic!("unexpected error type: {other:?}"),
            }
        }
    }

    #[async_rt::test]
    async fn multi_mebibyte_frame_round_trips_and_stays_available_immediately() {
        for frame_len in [1024 * 1024, 2 * 1024 * 1024, 3 * 1024 * 1024] {
            let payload = vec![0x7a_u8; frame_len];
            let input = encoded_stream(&[&payload]);
            let mut reader = ZmqFramedRead::new(
                Box::new(Cursor::new(input)),
                Arc::new(SocketOptions::default()),
            );
            assert!(matches!(
                reader.next().await,
                Some(Ok(Message::Greeting(_)))
            ));

            let item = reader
                .next()
                .await
                .expect("frame should arrive")
                .expect("frame should decode");
            let Message::Message(message) = item else {
                panic!("unexpected message type");
            };
            assert_eq!(message.get(0).map(Bytes::len), Some(frame_len));
            assert_eq!(message.get(0).unwrap().as_ref(), payload.as_slice());

            // No extra item is required to make the frame available; the stream
            // now reports its clean end.
            assert!(reader.next().await.is_none());
        }
    }
}

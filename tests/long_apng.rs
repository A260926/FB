//! Regression tests for long APNG animations under the default memory limit.
//!
//! The `Limits::bytes` budget used to be a cumulative counter that was reduced
//! by one output-line reservation for every frame and never refilled.  A long
//! animation (thousands/tens of thousands of frames) therefore failed with
//! `LimitsExceeded` halfway through even though each individual frame was
//! small and reused the decoder's buffers.  The limit is now a per-buffer
//! ceiling, so every legal frame is decoded with the default 64 MiB limit and
//! the result is identical to decoding with an unlimited limit and to feeding
//! the bytes in tiny chunks.

use std::io::{self, Cursor, Read};

use png::{Decoder, Limits};

const FRAME_COUNT: u32 = 20_000;
const FRAME_WIDTH: usize = 4096; // 4096x1 8-bit grayscale => one 4096-byte row

/// `BufRead` that exposes at most `max_chunk` bytes per `fill_buf`.
struct ChunkedReader<R> {
    inner: R,
    max_chunk: usize,
}

impl<R> ChunkedReader<R> {
    fn new(inner: R, max_chunk: usize) -> Self {
        Self { inner, max_chunk }
    }
}

impl<R: Read> Read for ChunkedReader<R> {
    fn read(&mut self, buf: &mut [u8]) -> io::Result<usize> {
        let n = buf.len().min(self.max_chunk.max(1));
        self.inner.read(&mut buf[..n])
    }
}

impl<R: io::BufRead> io::BufRead for ChunkedReader<R> {
    fn fill_buf(&mut self) -> io::Result<&[u8]> {
        let available = self.inner.fill_buf()?;
        let n = available.len().min(self.max_chunk.max(1));
        Ok(&available[..n])
    }

    fn consume(&mut self, amt: usize) {
        self.inner.consume(amt);
    }
}

/// Decodes every frame and returns one CRC32 per frame plus the number of
/// frames.  Each fixture frame is a uniform gray row whose value is
/// `frame_index & 0xff`; this is checked as well.
fn frame_crcs(data: &[u8], limits: Limits, chunk: usize) -> Vec<u32> {
    let mut reader = Decoder::new_with_limits(ChunkedReader::new(Cursor::new(data), chunk), limits)
        .read_info()
        .expect("read_info for the long APNG");

    let total = reader
        .info()
        .animation_control
        .expect("fixture is animated")
        .num_frames;
    assert_eq!(total, FRAME_COUNT);

    let mut buf = vec![0u8; reader.output_buffer_size().expect("output size")];
    let mut crcs = Vec::with_capacity(total as usize);

    for i in 0..total {
        let info = reader
            .next_frame(&mut buf)
            .unwrap_or_else(|err| panic!("frame {i} of {total} failed: {err:?}"));

        assert_eq!(info.width as usize, FRAME_WIDTH);
        assert_eq!(info.height, 1);
        let len = info.buffer_size();
        assert_eq!(len, FRAME_WIDTH);

        let expected_value = (i & 0xff) as u8;
        assert!(
            buf[..len].iter().all(|&b| b == expected_value),
            "frame {i} has unexpected pixels"
        );

        let mut hasher = crc32fast::Hasher::new();
        hasher.update(&buf[..len]);
        crcs.push(hasher.finalize());
    }

    // The animation is fully consumed; another poll must be a parameter error.
    assert!(reader.next_frame(&mut buf).is_err());
    crcs
}

#[test]
fn long_apng_decodes_all_frames_with_default_limits() {
    let data = include_bytes!("resource_limits/long_apng_w4096_f20000.png");

    // All-at-once delivery with the shipped default (64 MiB) limit.
    let default_crcs = frame_crcs(data, Limits::default(), usize::MAX);
    assert_eq!(default_crcs.len(), FRAME_COUNT as usize);

    // Removing the limit entirely must yield exactly the same frames.
    let unlimited_crcs = frame_crcs(data, Limits { bytes: usize::MAX }, usize::MAX);
    assert_eq!(default_crcs, unlimited_crcs);

    // Small-chunk delivery under the default limit must agree as well.  The
    // byte-at-a-time reader exercises every chunk/state-machine boundary.
    for chunk in [1usize, 64] {
        let chunked_crcs = frame_crcs(data, Limits::default(), chunk);
        assert_eq!(
            chunked_crcs, default_crcs,
            "chunk size {chunk} changed the decoded frames"
        );
    }
}

#[test]
fn long_apng_many_small_frames_also_survive_default_limits() {
    // The shipped 20-frame sticker exercises the ordinary APNG path; decode
    // it the same way and compare chunked against whole input.
    let data = include_bytes!("animated/basic_f20.png");

    let whole = frame_crcs_known(data, Limits::default(), usize::MAX);
    for chunk in [1usize, 2, 16] {
        let chunked = frame_crcs_known(data, Limits::default(), chunk);
        assert_eq!(whole, chunked, "chunk size {chunk} changed basic_f20");
    }
}

/// Like [`frame_crcs`] but without the wide-frame pattern assumptions, used for
/// the existing `basic_f20.png` fixture.
fn frame_crcs_known(data: &[u8], limits: Limits, chunk: usize) -> Vec<u32> {
    let mut reader = Decoder::new_with_limits(ChunkedReader::new(Cursor::new(data), chunk), limits)
        .read_info()
        .expect("read_info for basic_f20");
    let total = reader.info().animation_control.unwrap().num_frames;
    let mut buf = vec![0u8; reader.output_buffer_size().unwrap()];
    let mut crcs = Vec::with_capacity(total as usize);
    for _ in 0..total {
        let info = reader.next_frame(&mut buf).unwrap();
        let mut hasher = crc32fast::Hasher::new();
        hasher.update(&buf[..info.buffer_size()]);
        crcs.push(hasher.finalize());
    }
    crcs
}

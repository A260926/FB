//! Regression tests for safe handling of `iCCP` chunks.
//!
//! * Bad/corrupt/inconsistent ICC profiles are discarded: `read_info` and
//!   full frame decoding still succeed and the profile is not attached.
//! * A valid multi-MiB profile is preserved byte-for-byte.
//! * Results are identical when the input is delivered one byte at a time
//!   versus all at once.

use std::io::{self, BufRead, Cursor, Read};

use png::Decoder;

/// A `BufRead` wrapper that exposes at most `max_chunk` bytes per `fill_buf`
/// call, modelling input that arrives in small pieces.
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

impl<R: BufRead> BufRead for ChunkedReader<R> {
    fn fill_buf(&mut self) -> io::Result<&[u8]> {
        let available = self.inner.fill_buf()?;
        let n = available.len().min(self.max_chunk.max(1));
        Ok(&available[..n])
    }

    fn consume(&mut self, amt: usize) {
        self.inner.consume(amt);
    }
}

/// Decodes the single frame of an ICC-bearing PNG and returns the decoded
/// pixels and the retained ICC profile (if any).
///
/// `max_chunk == 0` means the input is exposed all at once; otherwise the
/// reader is limited to `max_chunk` bytes per `fill_buf` call.
fn decode_single_frame(data: &[u8], max_chunk: usize) -> (Vec<u8>, Option<Vec<u8>>) {
    let chunk = if max_chunk == 0 {
        usize::MAX
    } else {
        max_chunk
    };
    let mut reader = Decoder::new(ChunkedReader::new(Cursor::new(data), chunk))
        .read_info()
        .expect("read_info must succeed for bad ICC profiles");

    let icc = reader
        .info()
        .icc_profile
        .clone()
        .map(|profile| profile.into_owned());

    let mut buf = vec![0u8; reader.output_buffer_size().expect("output buffer size")];
    let info = reader
        .next_frame(&mut buf)
        .expect("frame decoding must succeed despite a bad ICC profile");
    buf.truncate(info.buffer_size());
    (buf, icc)
}

const BAD_FIXTURES: &[&str] = &[
    // 30 MiB of zeroes with an ICC declared length of 0 (the support ticket).
    "iccp/bad_iccp_zero_decl.png",
    // Declared length 0xFFFFFFFF, far above the default 64 MiB limit.
    "iccp/bad_iccp_decl_huge.png",
    // Declared 1000 bytes but 4096 bytes of content.
    "iccp/bad_iccp_length_mismatch.png",
    // Declared 3000 bytes inside the trusted range but 5000 bytes of content.
    "iccp/bad_iccp_trusted_mismatch.png",
    // Garbage compressed data with a valid chunk CRC.
    "iccp/bad_iccp_corrupt_stream.png",
    // The fixture shipped with the crate: a truncated zlib ICC stream.
    "iccp/broken_iccp.png",
];

#[test]
fn bad_iccp_profiles_are_discarded_and_image_still_decodes() {
    for fixture in BAD_FIXTURES {
        let path = std::path::Path::new(env!("CARGO_MANIFEST_DIR"))
            .join("tests")
            .join(fixture);
        let data =
            std::fs::read(&path).unwrap_or_else(|_| panic!("missing fixture {}", path.display()));

        let (pixels, icc) = decode_single_frame(&data, 0);
        assert!(
            icc.is_none(),
            "{fixture}: bad ICC profile must be discarded, got {} bytes",
            icc.map(|p| p.len()).unwrap_or(0)
        );
        // The fixture images are 8x8 RGBA (or the existing broken fixture is
        // 248x248 RGBA); in every case a full frame must come back.
        assert!(!pixels.is_empty(), "{fixture}: decoded pixel buffer empty");

        // Chunked delivery must produce exactly the same result.
        for chunk in [1usize, 2, 7, 64] {
            let (chunked_pixels, chunked_icc) = decode_single_frame(&data, chunk);
            assert_eq!(
                pixels, chunked_pixels,
                "{fixture}: pixels differ at chunk={chunk}"
            );
            assert_eq!(icc, chunked_icc, "{fixture}: ICC differs at chunk={chunk}");
        }
    }
}

#[test]
fn valid_large_iccp_profile_is_preserved_byte_for_byte() {
    const PROFILE_LEN: usize = 3 * 1024 * 1024;
    let data = include_bytes!("iccp/valid_iccp_large.png");

    let (pixels, icc) = decode_single_frame(data, 0);
    let profile = icc.expect("a valid 3 MiB ICC profile must be retained");
    assert_eq!(profile.len(), PROFILE_LEN);

    // The fixture's profile is a big-endian declared length followed by
    // zero-filled bytes.
    let mut expected = vec![0u8; PROFILE_LEN];
    expected[0..4].copy_from_slice(&(PROFILE_LEN as u32).to_be_bytes());
    assert_eq!(profile, expected);
    assert_eq!(pixels.len(), 8 * 8 * 4);

    // Chunked delivery preserves the profile and pixels identically.
    let (chunked_pixels, chunked_icc) = decode_single_frame(data, 1);
    assert_eq!(chunked_pixels, pixels);
    assert_eq!(chunked_icc.as_deref(), Some(expected.as_slice()));
}

#[test]
fn ignore_iccp_chunk_still_works_for_bad_fixtures() {
    let data = include_bytes!("iccp/bad_iccp_zero_decl.png");
    let mut decoder = Decoder::new(Cursor::new(data));
    decoder.set_ignore_iccp_chunk(true);
    let mut reader = decoder.read_info().unwrap();
    assert!(reader.info().icc_profile.is_none());
    let mut buf = vec![0u8; reader.output_buffer_size().unwrap()];
    reader.next_frame(&mut buf).unwrap();
}

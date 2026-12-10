//! Regression tests for corrupted/unsafe input handling.
//!
//! These exercise the decoder through the public API only. `tests/data/*.lzx` files use the
//! same framing as `examples/lzxcat.rs`:
//!     u8 window bits, then repeat: u16le clen, u16le ulen, [u8] clen

use lzxd::{DecodeFailed, DecompressError, Lzxd, WindowSize, MAX_CHUNK_SIZE};

fn window_size(bits: u8) -> WindowSize {
    match bits {
        15 => WindowSize::KB32,
        16 => WindowSize::KB64,
        17 => WindowSize::KB128,
        18 => WindowSize::KB256,
        19 => WindowSize::KB512,
        20 => WindowSize::MB1,
        21 => WindowSize::MB2,
        22 => WindowSize::MB4,
        23 => WindowSize::MB8,
        24 => WindowSize::MB16,
        25 => WindowSize::MB32,
        _ => WindowSize::KB32,
    }
}

fn decode_file(bytes: &[u8]) -> Result<Vec<u8>, DecompressError> {
    let mut lzxd = Lzxd::new(window_size(bytes[0]));
    let mut rest = &bytes[1..];
    let mut out = Vec::new();
    while !rest.is_empty() {
        let clen = u16::from_le_bytes([rest[0], rest[1]]) as usize;
        let ulen = u16::from_le_bytes([rest[2], rest[3]]) as usize;
        rest = &rest[4..];
        let (chunk, tail) = rest.split_at(clen);
        rest = tail;
        out.extend_from_slice(lzxd.decompress_next(chunk, ulen)?);
    }
    Ok(out)
}

#[test]
fn rejects_match_before_start_of_stream() {
    let data = include_bytes!("data/match_before_start.lzx");
    let err = decode_file(data).unwrap_err();
    // The match refers to a byte that does not exist yet, so it must be an error rather
    // than silently producing zeroes.
    assert_eq!(
        err.to_string(),
        DecodeFailed::InvalidMatchOffset.to_string()
    );
}

#[test]
fn accepts_valid_match() {
    let data = include_bytes!("data/match_valid.lzx");
    let out = decode_file(data).expect("valid stream");
    assert_eq!(out.len(), 16);
    // Four literals, then a two-byte match that repeats the last two literals.
    assert_eq!(&out[..6], b"AAAAAA");
}

#[test]
fn rejects_chunk_longer_than_max() {
    let data = [0u8; 32];
    let mut lzxd = Lzxd::new(WindowSize::KB32);
    let err = lzxd.decompress_next(&data, MAX_CHUNK_SIZE + 1).unwrap_err();
    assert_eq!(err.to_string(), DecodeFailed::ChunkTooLong.to_string());
}

#[test]
fn rejects_block_size_zero() {
    // E8 bit 0, block type 011 (uncompressed), then a 24-bit size of zero.
    let data = [0x00, 0x30, 0x00, 0x00];
    let mut lzxd = Lzxd::new(WindowSize::KB32);
    let err = lzxd.decompress_next(&data, 4).unwrap_err();
    assert_eq!(
        err.to_string(),
        DecodeFailed::InvalidBlockSize(0).to_string()
    );
}

#[test]
fn rejects_invalid_block_type() {
    // E8 bit 0, block type 000 (invalid), size 0x000001.
    let data = [0x00, 0x00, 0x10, 0x00];
    let mut lzxd = Lzxd::new(WindowSize::KB32);
    let err = lzxd.decompress_next(&data, 4).unwrap_err();
    assert_eq!(err.to_string(), DecodeFailed::InvalidBlock(0).to_string());
}

#[test]
fn empty_chunk_is_eof() {
    let mut lzxd = Lzxd::new(WindowSize::KB32);
    let err = lzxd.decompress_next(&[], 1).unwrap_err();
    assert_eq!(err.to_string(), DecodeFailed::UnexpectedEof.to_string());
}

#[test]
fn highest_position_slot_does_not_panic() {
    // A 32 MiB window has 290 position slots (0..=289). A match token using slot 289 must
    // be decoded from the footer table without an out-of-bounds access; here it names an
    // impossible offset and must be rejected as such instead.
    let data = include_bytes!("data/slot289_out_of_bounds.lzx");
    let err = decode_file(data).unwrap_err();
    assert_eq!(
        err.to_string(),
        DecodeFailed::InvalidMatchOffset.to_string()
    );
}

#[test]
fn odd_trailing_byte_is_not_a_word() {
    // A single stray byte can never satisfy a 16-bit word read.
    let mut lzxd = Lzxd::new(WindowSize::KB32);
    let err = lzxd.decompress_next(&[0x00], 1).unwrap_err();
    assert_eq!(err.to_string(), DecodeFailed::UnexpectedEof.to_string());
}

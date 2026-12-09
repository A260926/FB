//! End-to-end checks against the framed sample corpus shipped under
//! `examples/samples` (same framing as `examples/lzxcat.rs`).
use lzxd::{DecompressError, Lzxd, WindowSize, MAX_CHUNK_SIZE};

fn window_size(bits: u8) -> Option<WindowSize> {
    Some(match bits {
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
        _ => return None,
    })
}

/// Decode a lzxcat-framed file (u8 window bits, then u16le clen/ulen frames).
fn decode_framed(path: &str) -> Result<Vec<u8>, DecompressError> {
    let data = std::fs::read(path).expect("sample file exists");
    let ws = window_size(data[0]).expect("valid window bits");
    let mut lzxd = Lzxd::new(ws);
    let mut rest = &data[1..];
    let mut out = Vec::new();

    while !rest.is_empty() {
        assert!(rest.len() >= 4, "truncated frame header");
        let clen = u16::from_le_bytes([rest[0], rest[1]]) as usize;
        let ulen = u16::from_le_bytes([rest[2], rest[3]]) as usize;
        rest = &rest[4..];
        assert!(rest.len() >= clen, "truncated frame body");
        let chunk = &rest[..clen];
        rest = &rest[clen..];
        out.extend_from_slice(lzxd.decompress_next(chunk, ulen)?);
    }
    Ok(out)
}

fn sample(name: &str) -> String {
    format!("{}/examples/samples/{name}", env!("CARGO_MANIFEST_DIR"))
}

#[test]
fn symbols_dump_decodes_to_expected_size_and_header() {
    let out = decode_framed(&sample("symbols-dump.lzx")).unwrap();
    assert_eq!(out.len(), 3_000_000);
    // The generated dump starts with a little-endian record table.
    assert_eq!(&out[..8], &[0x0D, 0x00, 0x00, 0x00, 0xD0, 0x10, 0x00, 0x00]);
}

#[test]
fn stream_referencing_data_before_start_is_rejected() {
    // report-1's first match is an offset-1 repeat against the zero-initialized
    // window with no output produced yet; untrusted input must be an error, not
    // a successful decode padded with zeros.
    let err = decode_framed(&sample("report-1.lzx")).expect_err("pre-start reference must fail");
    let msg = err.to_string();
    assert!(
        msg.contains("invalid match offset"),
        "unexpected error: {msg}"
    );
}

#[test]
fn truncated_uncompressed_block_is_rejected_not_panicked() {
    // report-2 ends an uncompressed block short of its declared size; the old
    // decoder hit an assertion here.
    assert!(decode_framed(&sample("report-2.lzx")).is_err());
}

#[test]
fn trivial_malformed_inputs_return_errors() {
    for ws in [WindowSize::KB32, WindowSize::KB64, WindowSize::MB32] {
        let mut lzxd = Lzxd::new(ws);
        assert!(lzxd.decompress_next(&[], 0).is_err());

        let mut lzxd = Lzxd::new(ws);
        assert!(lzxd.decompress_next(&[0x00], 32 * 1024).is_err());

        let mut lzxd = Lzxd::new(ws);
        assert!(lzxd.decompress_next(&[0u8; 64], 32 * 1024).is_err());
    }
}

#[test]
fn output_len_over_max_chunk_is_rejected() {
    let mut lzxd = Lzxd::new(WindowSize::KB32);
    assert!(lzxd
        .decompress_next(&[0u8; 16], MAX_CHUNK_SIZE + 1)
        .is_err());
}

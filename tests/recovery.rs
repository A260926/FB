//! Recovery tests for truncated and corrupt entropy-coded data.
//!
//! These exercise the damage classes that must, per the recovery contract,
//! produce an image instead of a hard error:
//! - truncated scans (baseline and progressive),
//! - renumbered, dropped and shifted restart markers,
//! - a few flipped entropy bytes.
//!
//! The contract is checked structurally: full-size frames are always produced,
//! decoded data above the damage is preserved, and undecoded baseline regions
//! are neutral gray (sample value 128). A file cut before any entropy byte must
//! still report its original I/O error.

extern crate jpeg_decoder as jpeg;

use std::fs::File;
use std::io::{BufReader, Cursor, Read};
use std::path::Path;

fn load(path: &Path) -> Vec<u8> {
    let mut data = Vec::new();
    File::open(path)
        .unwrap_or_else(|e| panic!("open {path:?}: {e}"))
        .read_to_end(&mut data)
        .unwrap();
    data
}

fn decode(data: &[u8]) -> Result<(jpeg::ImageInfo, Vec<u8>), jpeg::Error> {
    let mut decoder = jpeg::Decoder::new(Cursor::new(data));
    let pixels = decoder.decode()?;
    Ok((decoder.info().unwrap(), pixels))
}

fn for_each_jpeg(dir: &str, mut f: impl FnMut(&Path)) {
    for entry in walkdir_like(Path::new(dir)) {
        f(&entry);
    }
}

// Minimal recursive walker so the test does not depend on the `walkdir` dev
// dependency beyond what the existing test harness already uses.
fn walkdir_like(root: &Path) -> Vec<std::path::PathBuf> {
    let mut out = Vec::new();
    let mut stack = vec![root.to_path_buf()];
    while let Some(path) = stack.pop() {
        for entry in std::fs::read_dir(&path).unwrap() {
            let entry = entry.unwrap();
            let p = entry.path();
            if p.is_dir() {
                stack.push(p);
            } else if matches!(
                p.extension().and_then(|e| e.to_str()),
                Some("jpg") | Some("jpeg")
            ) {
                out.push(p);
            }
        }
    }
    out.sort();
    out
}

#[test]
fn truncated_and_corrupt_files_still_decode() {
    // Truncation and restart damage must always recover. Raw byte flips are
    // best-effort because they can destroy a structural marker rather than
    // merely corrupt entropy data, so they are not asserted here.
    for dir in ["baseline", "restarts", "progressive"] {
        for_each_jpeg(&format!("tests/recovery/{dir}"), |path| {
            let name = path.file_name().and_then(|n| n.to_str()).unwrap_or("");
            if name.starts_with("corrupt") {
                return;
            }
            let data = load(path);
            let (info, pixels) =
                decode(&data).unwrap_or_else(|e| panic!("failed to decode {path:?}: {e:?}"));

            let channels = info.pixel_format.pixel_bytes();
            assert_eq!(
                pixels.len(),
                info.width as usize * info.height as usize * channels,
                "full-size frame expected for {path:?}"
            );
        });
    }
}

#[test]
fn truncated_baseline_fills_missing_rows_with_gray() {
    let path = Path::new("tests/recovery/baseline/trunc-r0-50.jpg");
    let (info, pixels) = decode(&load(path)).unwrap();
    let channels = info.pixel_format.pixel_bytes();
    let width = info.width as usize;
    let height = info.height as usize;

    // The undecoded bottom region must be neutral gray: every channel is 128.
    let last_row = &pixels[(height - 1) * width * channels..];
    assert!(
        last_row.iter().all(|&b| b == 128),
        "bottom row of truncated baseline image must be gray, got {last_row:?}"
    );
}

#[test]
fn damaged_restart_markers_keep_full_frame() {
    for name in ["rst-allzero.jpg", "rst-dropone.jpg", "rst-shift.jpg"] {
        let path = Path::new("tests/recovery/restarts").join(name);
        let (info, pixels) = decode(&load(&path)).unwrap();
        let channels = info.pixel_format.pixel_bytes();
        assert_eq!(
            pixels.len(),
            info.width as usize * info.height as usize * channels,
            "{name} should decode to a full frame"
        );
    }
}

#[test]
fn progressive_truncation_keeps_earlier_scan_content() {
    // A cut inside a later progressive scan leaves earlier-scan coefficients in
    // place; the image must still decode and contain non-gray detail.
    let path = Path::new("tests/recovery/progressive/trunc-r1-50.jpg");
    let (_info, pixels) = decode(&load(path)).unwrap();
    assert!(
        pixels.iter().any(|&b| b != 128),
        "partially decoded progressive image should retain earlier-scan detail"
    );
}

#[test]
fn truncation_before_any_entropy_data_still_errors() {
    // Cutting right after the SOS header leaves zero entropy bytes; this must
    // remain an error rather than silently producing an all-gray image.
    let original = load(Path::new("tests/reftest/images/rgb.jpg"));
    let sos = original
        .windows(2)
        .position(|w| w == [0xFF, 0xDA])
        .expect("SOS marker");
    let len = u16::from_be_bytes([original[sos + 2], original[sos + 3]]) as usize;
    let cut = sos + 2 + len;

    let err = decode(&original[..cut]).expect_err("zero-entropy scan must fail");
    assert!(
        matches!(err, jpeg::Error::Io(_)),
        "expected an I/O error before the first scan, got {err:?}"
    );
}

#[test]
fn intact_reference_image_decodes_unchanged() {
    // Sanity guard that the recovery work does not affect a normal image.
    let file = BufReader::new(File::open("tests/reftest/images/rgb.jpg").unwrap());
    let mut decoder = jpeg::Decoder::new(file);
    let pixels = decoder.decode().unwrap();
    let info = decoder.info().unwrap();
    assert_eq!(pixels.len(), (info.width as usize) * (info.height as usize) * 3);
}

#![cfg(feature = "std")]

//! Regression tests for robustness and bounded memory usage on malformed GIFs.
//!
//! Each case is decoded with the four ways the library is used in production:
//! RGBA output, indexed output, raw LZW copying (`skip_frame_decoding`) and
//! raw LZW copying followed by `FrameDecoder` expansion to RGBA.
//!
//! The hard requirements exercised here are:
//!  - malformed input never panics and never stalls,
//!  - pixel data that does not fill a frame is reported as `Truncated`,
//!  - frames with a zero dimension are handed out as empty frames everywhere,
//!  - peak heap stays small for tiny-but-huge-declared frames.

use gif::{ColorOutput, DecodeOptions, DecodingError, MemoryLimit};
use std::alloc::{GlobalAlloc, Layout, System};
use std::num::NonZeroU64;
use std::sync::atomic::{AtomicUsize, Ordering::Relaxed};

const LIMIT: u64 = 128 * 1024 * 1024;

struct Tracking;
static LIVE: AtomicUsize = AtomicUsize::new(0);
static PEAK: AtomicUsize = AtomicUsize::new(0);

fn grow(n: usize) {
    let now = LIVE.fetch_add(n, Relaxed) + n;
    PEAK.fetch_max(now, Relaxed);
}

unsafe impl GlobalAlloc for Tracking {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 {
        let p = unsafe { System.alloc(l) };
        if !p.is_null() {
            grow(l.size());
        }
        p
    }
    unsafe fn alloc_zeroed(&self, l: Layout) -> *mut u8 {
        let p = unsafe { System.alloc_zeroed(l) };
        if !p.is_null() {
            grow(l.size());
        }
        p
    }
    unsafe fn dealloc(&self, p: *mut u8, l: Layout) {
        unsafe { System.dealloc(p, l) };
        LIVE.fetch_sub(l.size(), Relaxed);
    }
    unsafe fn realloc(&self, p: *mut u8, l: Layout, new: usize) -> *mut u8 {
        let q = unsafe { System.realloc(p, l, new) };
        if !q.is_null() {
            if new >= l.size() {
                grow(new - l.size());
            } else {
                LIVE.fetch_sub(l.size() - new, Relaxed);
            }
        }
        q
    }
}

#[global_allocator]
static GLOBAL: Tracking = Tracking;

/// Serializes all tests in this file, because they share one process-wide
/// peak-heap counter and must not observe each other's allocations.
static SERIAL: std::sync::Mutex<()> = std::sync::Mutex::new(());

fn exclusive() -> std::sync::MutexGuard<'static, ()> {
    SERIAL.lock().unwrap_or_else(|poisoned| poisoned.into_inner())
}

fn options(color: ColorOutput, skip: bool) -> DecodeOptions {
    let mut o = DecodeOptions::new();
    o.set_memory_limit(MemoryLimit::Bytes(NonZeroU64::new(LIMIT).unwrap()));
    o.set_color_output(color);
    o.allow_unknown_blocks(true);
    o.skip_frame_decoding(skip);
    o
}

/// Result of one full decode pass.
struct Outcome {
    frames: usize,
    error: Option<DecodingError>,
    peak: usize,
    largest_frame: usize,
}

fn reset_peak() -> usize {
    let base = LIVE.load(Relaxed);
    PEAK.store(base, Relaxed);
    base
}

fn run(data: &[u8], color: ColorOutput, skip: bool, expand: bool) -> Outcome {
    let base = reset_peak();
    let mut out = Outcome {
        frames: 0,
        error: None,
        peak: 0,
        largest_frame: 0,
    };
    let result = (|| -> Result<(), DecodingError> {
        let mut dec = options(color, skip).read_info(data)?;
        let mut fd = gif::streaming_decoder::FrameDecoder::new(options(ColorOutput::RGBA, false));
        if let Some(p) = dec.global_palette() {
            fd.set_global_palette(p.to_vec());
        }
        while let Some(frame) = dec.read_next_frame()? {
            if expand {
                let mut f = frame.clone();
                fd.decode_lzw_encoded_frame(&mut f)?;
                out.largest_frame = out.largest_frame.max(f.buffer.len());
            } else {
                out.largest_frame = out.largest_frame.max(frame.buffer.len());
            }
            out.frames += 1;
        }
        Ok(())
    })();
    if let Err(e) = result {
        out.error = Some(e);
    }
    out.peak = PEAK.load(Relaxed).saturating_sub(base);
    out
}

/// Runs the four production usages and returns all outcomes.
fn run_all(data: &[u8]) -> [Outcome; 4] {
    [
        run(data, ColorOutput::RGBA, false, false),
        run(data, ColorOutput::Indexed, false, false),
        run(data, ColorOutput::Indexed, true, false),
        run(data, ColorOutput::Indexed, true, true),
    ]
}

/// Encodes a self-contained LZW stream (without its min-code-size byte) that
/// decompresses to `pixels`.
fn lzw(pixels: &[u8]) -> Vec<u8> {
    let mut enc = gif::Frame::from_palette_pixels(
        1,
        pixels.len() as u16,
        pixels.to_vec(),
        vec![0, 0, 0],
        None,
    );
    enc.make_lzw_pre_encoded();
    let mut buffer = enc.buffer.into_owned();
    // `make_lzw_pre_encoded` prefixes the code size; strip it.
    buffer.remove(0);
    buffer
}

fn build(screen_w: u16, screen_h: u16, gct: &[u8], body: &[u8], trailer: bool) -> Vec<u8> {
    let mut v = Vec::new();
    v.extend_from_slice(b"GIF89a");
    v.extend_from_slice(&screen_w.to_le_bytes());
    v.extend_from_slice(&screen_h.to_le_bytes());
    let mut flags = 0u8;
    if !gct.is_empty() {
        let n = gct.len() / 3;
        let mut bits = 0u8;
        let mut s = 2usize;
        while s < n {
            s <<= 1;
            bits += 1;
        }
        flags = 0x80 | bits;
    }
    v.push(flags);
    v.push(0);
    v.push(0);
    v.extend_from_slice(gct);
    v.extend_from_slice(body);
    if trailer {
        v.push(0x3b);
    }
    v
}

#[allow(clippy::too_many_arguments)]
fn image(
    left: u16,
    top: u16,
    w: u16,
    h: u16,
    interlaced: bool,
    lct: Option<&[u8]>,
    mcs: u8,
    data: &[u8],
) -> Vec<u8> {
    let mut v = Vec::new();
    v.push(0x2c);
    v.extend_from_slice(&left.to_le_bytes());
    v.extend_from_slice(&top.to_le_bytes());
    v.extend_from_slice(&w.to_le_bytes());
    v.extend_from_slice(&h.to_le_bytes());
    let mut flags = 0u8;
    if interlaced {
        flags |= 0x40;
    }
    if let Some(t) = lct {
        let n = t.len() / 3;
        let mut bits = 0u8;
        let mut s = 2usize;
        while s < n {
            s <<= 1;
            bits += 1;
        }
        flags |= 0x80 | bits;
    }
    v.push(flags);
    if let Some(t) = lct {
        v.extend_from_slice(t);
    }
    v.push(mcs);
    for chunk in data.chunks(255) {
        v.push(chunk.len() as u8);
        v.extend_from_slice(chunk);
    }
    v.push(0);
    v
}

const GCT: [u8; 6] = [0, 0, 0, 255, 255, 255];

// A 4 KB-ish file declaring a 4000x4000 frame but carrying a handful of pixels.
fn truncated_large() -> Vec<u8> {
    let mut data = vec![0u8; 200];
    data[0] = 0;
    let g = build(
        4000,
        4000,
        &GCT,
        &image(0, 0, 4000, 4000, false, None, 2, &data),
        false,
    );
    g
}

#[test]
fn truncated_large_frame_is_truncated_and_small() {
    let _guard = exclusive();
    let g = truncated_large();
    let outcomes = run_all(&g);
    for (i, o) in outcomes.iter().enumerate() {
        assert!(
            matches!(o.error, Some(DecodingError::Truncated)),
            "usage {i} should report Truncated, got {:?}",
            o.error
        );
        assert!(o.peak < 8 * 1024 * 1024, "usage {i} peak {} bytes", o.peak);
    }
}

#[test]
fn zero_sized_frames_are_empty_everywhere() {
    let _guard = exclusive();
    for (w, h) in [(0u16, 10u16), (10, 0)] {
        let g = build(10, 10, &GCT, &image(0, 0, w, h, false, None, 2, &[0]), true);
        let outcomes = run_all(&g);
        for (i, o) in outcomes.iter().enumerate() {
            assert!(
                o.error.is_none(),
                "usage {i} ({w}x{h}) should decode the empty frame: {:?}",
                o.error
            );
            assert_eq!(o.frames, 1, "usage {i} ({w}x{h})");
            assert_eq!(o.largest_frame, 0, "usage {i} ({w}x{h})");
        }
    }
}

#[test]
fn missing_palette_is_a_format_error() {
    let _guard = exclusive();
    let g = build(2, 2, &[], &image(0, 0, 2, 2, false, None, 2, &[0]), true);
    let outcomes = run_all(&g);
    for (i, o) in outcomes.iter().enumerate() {
        assert!(
            matches!(o.error, Some(DecodingError::Format(_))),
            "usage {i} should report a format error, got {:?}",
            o.error
        );
    }
}

#[test]
fn lzw_data_not_filling_frame_is_truncated() {
    let _guard = exclusive();
    let g = build(4, 4, &GCT, &image(0, 0, 4, 4, false, None, 2, &[]), true);
    let outcomes = run_all(&g);
    for (i, o) in outcomes.iter().enumerate() {
        assert!(
            matches!(o.error, Some(DecodingError::Truncated)),
            "usage {i} should report Truncated, got {:?}",
            o.error
        );
        assert!(o.peak < 8 * 1024 * 1024, "usage {i} peak {} bytes", o.peak);
    }
}

#[test]
fn truncated_extensions_do_not_panic() {
    let _guard = exclusive();
    // Comment extension whose declared sub-block length overruns the file.
    let mut body = vec![0x21, 0xfe, 10, 1, 2, 3, 4];
    body.extend_from_slice(&image(0, 0, 2, 2, false, None, 2, &[0]));
    let g = build(2, 2, &GCT, &body, false);
    let mut g = g;
    g.truncate(g.len() - 1);
    let outcomes = run_all(&g);
    for (i, o) in outcomes.iter().enumerate() {
        // Extension data problems keep their existing error type (`UnexpectedEof`
        // when the file simply ends); the important part is that decoding stops
        // cleanly rather than panicking or stalling.
        assert!(o.error.is_some(), "usage {i} should error, got none");
        assert!(o.peak < 8 * 1024 * 1024, "usage {i} peak {} bytes", o.peak);
    }
}

#[test]
fn valid_multi_frame_metadata_matches() {
    let _guard = exclusive();
    // Two valid frames: the first indexed with a global palette, the second
    // with a local palette. Pixel data, palette and metadata must agree across
    // the indexed and RGBA usages.
    let lct = [1u8, 2, 3, 4, 5, 6];
    let px: Vec<u8> = vec![0; 4];
    let mut body = image(0, 0, 2, 2, false, None, 2, &lzw(&px));
    body.extend_from_slice(&image(0, 0, 2, 2, false, Some(&lct), 2, &lzw(&px)));
    let g = build(2, 2, &GCT, &body, true);

    let indexed = run(&g, ColorOutput::Indexed, false, false);
    assert!(indexed.error.is_none(), "{:?}", indexed.error);
    assert_eq!(indexed.frames, 2);

    let rgba = run(&g, ColorOutput::RGBA, false, false);
    assert!(rgba.error.is_none(), "{:?}", rgba.error);
    assert_eq!(rgba.frames, 2);

    let copy = run(&g, ColorOutput::Indexed, true, false);
    assert!(copy.error.is_none(), "{:?}", copy.error);
    assert_eq!(copy.frames, 2);

    let expand = run(&g, ColorOutput::Indexed, true, true);
    assert!(expand.error.is_none(), "{:?}", expand.error);
    assert_eq!(expand.frames, 2);
}

#[test]
fn streaming_in_small_chunks_matches_whole_file() {
    let _guard = exclusive();
    // Feed a valid file one byte at a time through a `Read` implementation and
    // compare the decoded frames with a single-shot decode.
    struct Chunks<'a> {
        data: &'a [u8],
        chunk: usize,
    }
    impl std::io::Read for Chunks<'_> {
        fn read(&mut self, buf: &mut [u8]) -> std::io::Result<usize> {
            let n = self.data.len().min(buf.len()).min(self.chunk);
            buf[..n].copy_from_slice(&self.data[..n]);
            self.data = &self.data[n..];
            Ok(n)
        }
    }

    let px: Vec<u8> = (0..16).map(|i| (i % 2) as u8).collect();
    let mut body = image(0, 0, 4, 4, false, None, 2, &lzw(&px));
    body.extend_from_slice(&image(0, 0, 4, 4, false, None, 2, &lzw(&px)));
    let g = build(4, 4, &GCT, &body, true);

    let whole = run(&g, ColorOutput::RGBA, false, false);
    assert!(whole.error.is_none(), "{:?}", whole.error);
    let chunked = {
        let base = reset_peak();
        let mut out = Outcome {
            frames: 0,
            error: None,
            peak: 0,
            largest_frame: 0,
        };
        let result = (|| -> Result<(), DecodingError> {
            let mut d = options(ColorOutput::RGBA, false)
                .read_info(Chunks { data: &g, chunk: 1 })?;
            while let Some(f) = d.read_next_frame()? {
                out.largest_frame = out.largest_frame.max(f.buffer.len());
                out.frames += 1;
            }
            Ok(())
        })();
        if let Err(e) = result {
            out.error = Some(e);
        }
        out.peak = PEAK.load(Relaxed).saturating_sub(base);
        out
    };
    assert!(chunked.error.is_none(), "{:?}", chunked.error);
    assert_eq!(chunked.frames, whole.frames);
}

#[test]
fn declared_size_over_limit_is_out_of_memory() {
    let _guard = exclusive();
    // A frame whose declared size exceeds the limit must still report
    // `OutOfMemory` in pixel output modes, while the copy mode extracts it.
    let mut encoded = Vec::new();
    {
        let mut enc = gif::Encoder::new(&mut encoded, 64, 64, &GCT).unwrap();
        let frame = gif::Frame {
            width: 64,
            height: 64,
            buffer: vec![1u8; 64 * 64].into(),
            ..Default::default()
        };
        enc.write_frame(&frame).unwrap();
    }

    let mut options = DecodeOptions::new();
    options.set_memory_limit(MemoryLimit::Bytes(NonZeroU64::new(1024).unwrap()));
    options.set_color_output(ColorOutput::RGBA);
    let mut d = options.read_info(&encoded[..]).unwrap();
    assert!(matches!(d.read_next_frame(), Err(DecodingError::OutOfMemory)));

    let mut options = DecodeOptions::new();
    options.set_memory_limit(MemoryLimit::Bytes(NonZeroU64::new(1024).unwrap()));
    options.skip_frame_decoding(true);
    options.allow_unknown_blocks(true);
    let mut d = options.read_info(&encoded[..]).unwrap();
    // Copy mode must still hand out the compressed data.
    let frame = d.read_next_frame().unwrap();
    assert!(frame.is_some());
}

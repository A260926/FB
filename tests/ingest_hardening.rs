//! Contract tests for the fax/scan ingestion hardening:
//!
//! * corrupted / truncated / inconsistent files are reported as
//!   [`tiff::TiffError::FormatError`], while failures of the underlying reader
//!   stay [`tiff::TiffError::IoError`] with the original error preserved;
//! * values beyond the configured [`tiff::decoder::Limits`] still report
//!   [`tiff::TiffError::LimitsExceeded`];
//! * no input triggers a panic;
//! * bytes pulled through the instrumented reader stay within 1.5x the file
//!   size and decoder peak heap stays within the agreed budgets.
//!
//! The fixtures under `tests/ingest/` reproduce the incident files:
//! `scan_01` is a valid LZW page, `scan_04` a valid three-page Deflate file,
//! the remaining files are the various corruption / mismatch cases.

use std::alloc::{GlobalAlloc, Layout, System};
use std::io::{self, Cursor, Read, Seek, SeekFrom};
use std::sync::atomic::{AtomicUsize, Ordering::Relaxed};

use tiff::decoder::{Decoder, Limits};
use tiff::{TiffError, TiffResult};

const INGEST_DIR: &str = concat!(env!("CARGO_MANIFEST_DIR"), "/tests/ingest");

// --- Peak live-heap tracking (same approach as examples/ingest_scan.rs) ---

struct Tracking;
static LIVE: AtomicUsize = AtomicUsize::new(0);
static PEAK: AtomicUsize = AtomicUsize::new(0);

fn grow(n: usize) {
    let live = LIVE.fetch_add(n, Relaxed) + n;
    PEAK.fetch_max(live, Relaxed);
}

unsafe impl GlobalAlloc for Tracking {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        let p = System.alloc(layout);
        if !p.is_null() {
            grow(layout.size());
        }
        p
    }
    unsafe fn alloc_zeroed(&self, layout: Layout) -> *mut u8 {
        let p = System.alloc_zeroed(layout);
        if !p.is_null() {
            grow(layout.size());
        }
        p
    }
    unsafe fn dealloc(&self, p: *mut u8, layout: Layout) {
        System.dealloc(p, layout);
        LIVE.fetch_sub(layout.size(), Relaxed);
    }
    unsafe fn realloc(&self, p: *mut u8, layout: Layout, new_size: usize) -> *mut u8 {
        let q = System.realloc(p, layout, new_size);
        if !q.is_null() {
            if new_size > layout.size() {
                grow(new_size - layout.size());
            } else {
                LIVE.fetch_sub(layout.size() - new_size, Relaxed);
            }
        }
        q
    }
}

#[global_allocator]
static GLOBAL: Tracking = Tracking;

/// Reader that counts the bytes actually returned by `read`.
struct Counted<R> {
    inner: R,
    pulled: u64,
}

impl<R: Read> Read for Counted<R> {
    fn read(&mut self, buf: &mut [u8]) -> io::Result<usize> {
        let n = self.inner.read(buf)?;
        self.pulled += n as u64;
        Ok(n)
    }
}

impl<R: Seek> Seek for Counted<R> {
    fn seek(&mut self, pos: SeekFrom) -> io::Result<u64> {
        self.inner.seek(pos)
    }
}

#[derive(Debug, PartialEq, Eq)]
struct PageInfo {
    width: u32,
    height: u32,
    bytes: usize,
}

struct Measure {
    outcome: Result<Vec<PageInfo>, TiffError>,
    pulled: u64,
    peak: usize,
}

fn measure_pages(data: &[u8]) -> Measure {
    let base = LIVE.load(Relaxed);
    PEAK.store(base, Relaxed);

    let mut src = Counted {
        inner: Cursor::new(data),
        pulled: 0,
    };

    let outcome = (|| -> TiffResult<Vec<PageInfo>> {
        let mut decoder = Decoder::new(&mut src)?;
        let mut pages = Vec::new();
        loop {
            let (width, height) = decoder.dimensions()?;
            let mut image = decoder.read_image()?;
            let bytes = image.as_buffer(0).as_bytes().len();
            pages.push(PageInfo {
                width,
                height,
                bytes,
            });
            drop(image);
            if !decoder.more_images() {
                break;
            }
            decoder.next_image()?;
        }
        Ok(pages)
    })();

    Measure {
        outcome,
        pulled: src.pulled,
        peak: PEAK.load(Relaxed) - base,
    }
}

/// Measure a single chunk decode (the chunk-level memory path).
fn measure_chunk_zero(data: &[u8]) -> (Result<(), TiffError>, u64, usize) {
    let base = LIVE.load(Relaxed);
    PEAK.store(base, Relaxed);

    let mut src = Counted {
        inner: Cursor::new(data),
        pulled: 0,
    };

    let outcome = (|| -> TiffResult<()> {
        let mut decoder = Decoder::new(&mut src)?;
        let mut chunk = decoder.read_chunk(0)?;
        assert!(!chunk.as_buffer(0).as_bytes().is_empty());
        Ok(())
    })();

    (outcome, src.pulled, PEAK.load(Relaxed) - base)
}

fn assert_read_budget(name: &str, file_len: usize, pulled: u64) {
    let limit = (file_len as u64) * 3 / 2;
    assert!(
        pulled <= limit,
        "{name}: pulled {pulled} bytes exceeds 1.5x file size {file_len} (limit {limit})"
    );
}

#[test]
fn ingest_fixtures_contract() {
    let read = |name: &str| std::fs::read(format!("{INGEST_DIR}/{name}")).expect("fixture present");

    // --- Valid LZW scan: one 408x304 RGB8 page, exactly 408*304*3 bytes ---
    let scan01 = read("scan_01.tif");
    let m01 = measure_pages(&scan01);
    let pages01 = m01.outcome.expect("scan_01 must decode as valid LZW");
    assert_eq!(
        pages01,
        vec![PageInfo {
            width: 408,
            height: 304,
            bytes: 408 * 304 * 3,
        }]
    );
    assert_read_budget("scan_01", scan01.len(), m01.pulled);
    assert!(
        m01.peak <= 408 * 304 * 3 + 384 * 1024,
        "scan_01 peak heap {} exceeds largest page + 384 KiB",
        m01.peak
    );

    // --- Valid three-page Deflate scan ---
    let scan04 = read("scan_04.tif");
    let m04 = measure_pages(&scan04);
    let pages04 = m04
        .outcome
        .expect("scan_04 must decode as valid multipage Deflate");
    assert_eq!(
        pages04,
        vec![
            PageInfo {
                width: 280,
                height: 240,
                bytes: 280 * 240,
            },
            PageInfo {
                width: 320,
                height: 240,
                bytes: 320 * 240,
            },
            PageInfo {
                width: 360,
                height: 240,
                bytes: 360 * 240,
            },
        ]
    );
    assert_read_budget("scan_04", scan04.len(), m04.pulled);
    assert!(
        m04.peak <= 360 * 240 + 384 * 1024,
        "scan_04 peak heap {} exceeds largest page + 384 KiB",
        m04.peak
    );

    // --- All corrupted / mismatched fixtures must be FormatError ---
    for name in [
        "scan_02.tif", // declared 720x7200/RPS576 while strip counts describe 720x600
        "scan_03.tif", // corrupt LZW code stream in several strips
        "scan_05.tif", // PackBits pages followed by a dangling IFD pointer
        "scan_06.tif", // StripOffsets count declares ~1 MiB of array past EOF
        "scan_07.tif", // inflated 3040x3040/RPS160 tags over 304-row LZW data
    ] {
        let data = read(name);
        let m = measure_pages(&data);
        assert!(
            matches!(m.outcome, Err(TiffError::FormatError(_))),
            "{name}: expected FormatError, got {:?}",
            m.outcome
        );
        assert_read_budget(name, data.len(), m.pulled);
    }

    // --- Fail-fast cases must not allocate proportional to declarations ---
    let scan02 = read("scan_02.tif");
    let m02 = measure_pages(&scan02);
    assert!(matches!(m02.outcome, Err(TiffError::FormatError(_))));
    assert!(
        m02.peak <= scan02.len(),
        "scan_02 peak {} exceeds file size {}",
        m02.peak,
        scan02.len()
    );

    let scan06 = read("scan_06.tif");
    let m06 = measure_pages(&scan06);
    assert!(matches!(m06.outcome, Err(TiffError::FormatError(_))));
    assert!(
        m06.peak <= scan06.len(),
        "scan_06 peak {} exceeds file size {}",
        m06.peak,
        scan06.len()
    );

    // scan_05 decodes two real PackBits pages before hitting the dangling IFD;
    // its peak is dominated by the largest 256x192 page.
    let scan05 = read("scan_05.tif");
    let m05 = measure_pages(&scan05);
    assert!(matches!(m05.outcome, Err(TiffError::FormatError(_))));
    assert!(
        m05.peak <= scan05.len(),
        "scan_05 peak {} exceeds file size {}",
        m05.peak,
        scan05.len()
    );

    // scan_07's dimension mismatch is caught while decoding chunk 0; the
    // chunk-level buffer (one 408x160 strip = 195840 B) must stay within
    // the file size budget.
    let scan07 = read("scan_07.tif");
    let (c07, pulled07, peak07) = measure_chunk_zero(&scan07);
    assert!(
        matches!(c07, Err(TiffError::FormatError(_))),
        "scan_07 chunk0: {c07:?}"
    );
    assert_read_budget("scan_07-chunk", scan07.len(), pulled07);
    assert!(
        peak07 <= scan07.len(),
        "scan_07 chunk peak {peak07} exceeds file size {}",
        scan07.len()
    );

    // --- A genuine reader failure must stay IoError with the original error ---
    struct FaultReader;
    impl Read for FaultReader {
        fn read(&mut self, _buf: &mut [u8]) -> io::Result<usize> {
            Err(io::Error::new(
                io::ErrorKind::TimedOut,
                "storage read timeout marker",
            ))
        }
    }
    impl Seek for FaultReader {
        fn seek(&mut self, _pos: SeekFrom) -> io::Result<u64> {
            Ok(0)
        }
    }
    match Decoder::open(FaultReader) {
        Err(TiffError::IoError(err)) => {
            assert_eq!(err.kind(), io::ErrorKind::TimedOut);
            assert_eq!(err.to_string(), "storage read timeout marker");
        }
        other => panic!("faulting reader must yield IoError, got {other:?}"),
    }

    // --- Caller-configured limits still yield LimitsExceeded ---
    let mut limits = Limits::default();
    limits.decoding_buffer_size = 2; // smaller than scan_01's 372096-byte page
    let mut decoder = Decoder::open(Cursor::new(&scan01[..]))
        .expect("header")
        .with_limits(limits);
    decoder.next_image().expect("metadata parses");
    let err = decoder
        .read_image()
        .expect_err("tiny limit must reject the page");
    assert!(matches!(err, TiffError::LimitsExceeded), "got {err:?}");

    // --- No-panic sweep: truncations and byte mutations of every fixture ---
    let mut panics = 0;
    for name in [
        "scan_01.tif",
        "scan_02.tif",
        "scan_03.tif",
        "scan_04.tif",
        "scan_05.tif",
        "scan_06.tif",
        "scan_07.tif",
    ] {
        let data = read(name);
        let mut variants: Vec<Vec<u8>> = Vec::new();
        for cut in [0usize, 2, 8, 64, 256, 4096, data.len() / 2, data.len() - 1] {
            variants.push(data[..cut].to_vec());
        }
        let mut mutated = data.clone();
        for i in (0..mutated.len()).step_by(997) {
            mutated[i] ^= 0xFF;
        }
        variants.push(mutated);

        for (idx, variant) in variants.iter().enumerate() {
            let result = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
                let _ = measure_pages(variant);
                if let Ok(mut dec) = Decoder::open(Cursor::new(variant.as_slice())) {
                    let _ = dec.next_image();
                    let _ = dec.dimensions();
                    let _ = dec.read_image();
                }
            }));
            if result.is_err() {
                eprintln!("panic in {name} variant {idx} (len {})", variant.len());
                panics += 1;
            }
        }
    }
    assert_eq!(panics, 0, "decoder panicked on mutated/truncated input");
}

//! Decodes every image of every given TIFF file the way an upload service
//! would (default limits, `read_image` per directory) and prints one line per
//! file: outcome, peak live heap during the decode and bytes pulled from the
//! underlying reader.
//!
//! cargo run --release --example ingest_scan -- tests/ingest/*.tif
use std::alloc::{GlobalAlloc, Layout, System};
use std::io::{Cursor, Read, Seek, SeekFrom};
use std::sync::atomic::{AtomicUsize, Ordering::Relaxed};

use tiff::decoder::Decoder;
use tiff::TiffError;

struct Tracking;
static LIVE: AtomicUsize = AtomicUsize::new(0);
static PEAK: AtomicUsize = AtomicUsize::new(0);

fn grow(n: usize) {
    let live = LIVE.fetch_add(n, Relaxed) + n;
    PEAK.fetch_max(live, Relaxed);
}

unsafe impl GlobalAlloc for Tracking {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 {
        let p = System.alloc(l);
        if !p.is_null() {
            grow(l.size());
        }
        p
    }
    unsafe fn alloc_zeroed(&self, l: Layout) -> *mut u8 {
        let p = System.alloc_zeroed(l);
        if !p.is_null() {
            grow(l.size());
        }
        p
    }
    unsafe fn dealloc(&self, p: *mut u8, l: Layout) {
        System.dealloc(p, l);
        LIVE.fetch_sub(l.size(), Relaxed);
    }
    unsafe fn realloc(&self, p: *mut u8, l: Layout, n: usize) -> *mut u8 {
        let q = System.realloc(p, l, n);
        if !q.is_null() {
            if n > l.size() {
                grow(n - l.size());
            } else {
                LIVE.fetch_sub(l.size() - n, Relaxed);
            }
        }
        q
    }
}

#[global_allocator]
static GLOBAL: Tracking = Tracking;

struct Counted<R> {
    inner: R,
    pulled: u64,
}

impl<R: Read> Read for Counted<R> {
    fn read(&mut self, buf: &mut [u8]) -> std::io::Result<usize> {
        let n = self.inner.read(buf)?;
        self.pulled += n as u64;
        Ok(n)
    }
}

impl<R: Seek> Seek for Counted<R> {
    fn seek(&mut self, pos: SeekFrom) -> std::io::Result<u64> {
        self.inner.seek(pos)
    }
}

fn describe(e: &TiffError) -> String {
    match e {
        TiffError::FormatError(f) => format!("FormatError({f})"),
        TiffError::UnsupportedError(u) => format!("UnsupportedError({u})"),
        TiffError::IoError(io) => format!("IoError({:?}: {io})", io.kind()),
        TiffError::LimitsExceeded => "LimitsExceeded".into(),
        other => format!("{other:?}"),
    }
}

fn main() {
    for path in std::env::args().skip(1) {
        let data = std::fs::read(&path).expect("read input");
        let base = LIVE.load(Relaxed);
        PEAK.store(base, Relaxed);
        let mut src = Counted { inner: Cursor::new(&data[..]), pulled: 0 };
        let mut images = 0;
        let outcome = (|| -> Result<(), TiffError> {
            let mut dec = Decoder::new(&mut src)?;
            loop {
                #[allow(deprecated)]
                let img = dec.read_image()?;
                drop(img);
                images += 1;
                if !dec.more_images() {
                    return Ok(());
                }
                dec.next_image()?;
            }
        })();
        let peak = PEAK.load(Relaxed) - base;
        let status = match outcome {
            Ok(()) => "ok".to_string(),
            Err(e) => describe(&e),
        };
        println!(
            "{path}: {images} image(s), {status}; file {} B, peak heap {} B ({:.2}x file), read {} B ({:.2}x file)",
            data.len(),
            peak,
            peak as f64 / data.len() as f64,
            src.pulled,
            src.pulled as f64 / data.len() as f64
        );
    }
}

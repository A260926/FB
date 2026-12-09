//! Decodes every PNG/APNG given on the command line with the default decoder
//! settings and prints one line per file: outcome, number of frames decoded,
//! size of the embedded ICC profile (if kept) and the peak heap usage observed
//! while decoding that file.
//!
//!     cargo run --release -- samples/*.png

use std::alloc::{GlobalAlloc, Layout, System};
use std::fs::File;
use std::io::BufReader;
use std::sync::atomic::{AtomicUsize, Ordering::Relaxed};

struct Tracking;
static LIVE: AtomicUsize = AtomicUsize::new(0);
static PEAK: AtomicUsize = AtomicUsize::new(0);

fn grow(n: usize) {
    let now = LIVE.fetch_add(n, Relaxed) + n;
    PEAK.fetch_max(now, Relaxed);
}

unsafe impl GlobalAlloc for Tracking {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 {
        let p = System.alloc(l);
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
            LIVE.fetch_sub(l.size(), Relaxed);
            grow(n);
        }
        q
    }
}

#[global_allocator]
static GLOBAL: Tracking = Tracking;

fn decode(path: &str) -> Result<(usize, Option<usize>), (usize, png::DecodingError)> {
    let file = File::open(path).map_err(|e| (0, e.into()))?;
    let mut reader = png::Decoder::new(BufReader::new(file))
        .read_info()
        .map_err(|e| (0, e))?;
    let icc = reader.info().icc_profile.as_ref().map(|p| p.len());
    let mut buf = vec![0; reader.output_buffer_size().unwrap_or(0)];
    let mut frames = 0;
    loop {
        match reader.next_frame(&mut buf) {
            Ok(_) => frames += 1,
            Err(png::DecodingError::Parameter(_)) => break,
            Err(e) => return Err((frames, e)),
        }
    }
    reader.finish().map_err(|e| (frames, e))?;
    Ok((frames, icc))
}

fn main() {
    for path in std::env::args().skip(1) {
        let base = LIVE.load(Relaxed);
        PEAK.store(base, Relaxed);
        let outcome = decode(&path);
        let peak_kib = (PEAK.load(Relaxed) - base) / 1024;
        match outcome {
            Ok((frames, icc)) => println!(
                "{path}: ok, {frames} frame(s), icc={}, peak heap {peak_kib} KiB",
                icc.map_or("none".to_string(), |n| format!("{n} bytes"))
            ),
            Err((frames, e)) => println!(
                "{path}: error after {frames} frame(s): {e}, peak heap {peak_kib} KiB"
            ),
        }
    }
}

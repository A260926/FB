//! Decodes GIF files the way our upload service does and reports how much heap
//! each decode needed.
//!
//! For every file it runs four passes: RGBA output, indexed output, raw LZW copy
//! (`skip_frame_decoding`) and raw LZW copy followed by `FrameDecoder` expansion
//! to RGBA. Each pass uses a 128 MiB memory limit.
//!
//! Output columns: file, pass, result, frames, peak heap during the pass,
//! largest frame buffer handed back.
use std::alloc::{GlobalAlloc, Layout, System};
use std::num::NonZeroU64;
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

const LIMIT: u64 = 128 * 1024 * 1024;

fn options(color: gif::ColorOutput, skip: bool) -> gif::DecodeOptions {
    let mut o = gif::DecodeOptions::new();
    o.set_memory_limit(gif::MemoryLimit::Bytes(NonZeroU64::new(LIMIT).unwrap()));
    o.set_color_output(color);
    o.allow_unknown_blocks(true);
    o.skip_frame_decoding(skip);
    o
}

fn run(data: &[u8], pass: &str, largest: &mut usize) -> Result<usize, (usize, gif::DecodingError)> {
    let (color, skip, expand) = match pass {
        "rgba" => (gif::ColorOutput::RGBA, false, false),
        "indexed" => (gif::ColorOutput::Indexed, false, false),
        "lzw-copy" => (gif::ColorOutput::Indexed, true, false),
        _ => (gif::ColorOutput::Indexed, true, true),
    };
    let mut dec = options(color, skip).read_info(data).map_err(|e| (0, e))?;
    let mut fd = gif::streaming_decoder::FrameDecoder::new(options(gif::ColorOutput::RGBA, false));
    if let Some(p) = dec.global_palette() {
        fd.set_global_palette(p.to_vec());
    }
    let mut frames = 0;
    while let Some(frame) = dec.read_next_frame().map_err(|e| (frames, e))? {
        if expand {
            let mut f = frame.clone();
            fd.decode_lzw_encoded_frame(&mut f).map_err(|e| (frames, e))?;
            *largest = (*largest).max(f.buffer.len());
        } else {
            *largest = (*largest).max(frame.buffer.len());
        }
        frames += 1;
    }
    Ok(frames)
}

fn mib(n: usize) -> f64 {
    n as f64 / (1024.0 * 1024.0)
}

fn main() {
    let files: Vec<String> = std::env::args().skip(1).collect();
    if files.is_empty() {
        eprintln!("usage: gif-heap <file.gif>...");
        std::process::exit(2);
    }
    for path in &files {
        let data = std::fs::read(path).expect("read input");
        for pass in ["rgba", "indexed", "lzw-copy", "lzw-expand"] {
            let base = LIVE.load(Relaxed);
            PEAK.store(base, Relaxed);
            let mut largest = 0;
            let (result, frames) = match run(&data, pass, &mut largest) {
                Ok(n) => ("ok".to_string(), n),
                Err((n, e)) => (format!("error: {e}"), n),
            };
            let peak = PEAK.load(Relaxed) - base;
            println!(
                "{path}\t{pass}\t{result}\tframes={frames}\tpeak_heap={:.2}MiB\tlargest_frame={:.2}MiB\tfile={}B",
                mib(peak),
                mib(largest),
                data.len()
            );
        }
    }
}

//! Decode one or more .zst files with the streaming decoder and report, per file,
//! whether decoding succeeded, how many bytes came out and how much heap the
//! decoder asked for while doing it.
//!
//! cargo run --release --example decode_report -- <file.zst>...

use std::alloc::{GlobalAlloc, Layout, System};
use std::io::Read;
use std::sync::atomic::{AtomicUsize, Ordering::Relaxed};

/// Refuse to go beyond this much live heap so a hostile frame cannot take the machine down.
const LIVE_CAP: usize = 1 << 30;

struct Counting;
static REQUESTED: AtomicUsize = AtomicUsize::new(0);
static LIVE: AtomicUsize = AtomicUsize::new(0);
static PEAK: AtomicUsize = AtomicUsize::new(0);

unsafe impl GlobalAlloc for Counting {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 {
        if LIVE.load(Relaxed) + l.size() > LIVE_CAP {
            return std::ptr::null_mut();
        }
        REQUESTED.fetch_add(l.size(), Relaxed);
        let now = LIVE.fetch_add(l.size(), Relaxed) + l.size();
        PEAK.fetch_max(now, Relaxed);
        System.alloc(l)
    }
    unsafe fn dealloc(&self, p: *mut u8, l: Layout) {
        LIVE.fetch_sub(l.size(), Relaxed);
        System.dealloc(p, l)
    }
    unsafe fn realloc(&self, p: *mut u8, l: Layout, new_size: usize) -> *mut u8 {
        if new_size > l.size() && LIVE.load(Relaxed) + (new_size - l.size()) > LIVE_CAP {
            return std::ptr::null_mut();
        }
        REQUESTED.fetch_add(new_size, Relaxed);
        LIVE.fetch_sub(l.size(), Relaxed);
        let now = LIVE.fetch_add(new_size, Relaxed) + new_size;
        PEAK.fetch_max(now, Relaxed);
        System.realloc(p, l, new_size)
    }
}

#[global_allocator]
static GLOBAL: Counting = Counting;

fn main() {
    let mut chunk = vec![0u8; 1 << 16];
    for path in std::env::args().skip(1) {
        let data = std::fs::read(&path).expect("read input");
        let r0 = REQUESTED.load(Relaxed);
        let l0 = LIVE.load(Relaxed);
        PEAK.store(l0, Relaxed);
        let mut produced = 0usize;
        let status = match ruzstd::decoding::StreamingDecoder::new(&data[..]) {
            Err(e) => format!("error: {}", e),
            Ok(mut dec) => loop {
                match dec.read(&mut chunk) {
                    Ok(0) => break "ok".to_string(),
                    Ok(n) => produced += n,
                    Err(e) => break format!("error: {}", e),
                }
            },
        };
        println!(
            "{}\tin={}B\tout={}B\theap_requested={}B\tpeak_live={}B\t{}",
            path,
            data.len(),
            produced,
            REQUESTED.load(Relaxed) - r0,
            PEAK.load(Relaxed) - l0,
            status.chars().take(120).collect::<String>()
        );
    }
}

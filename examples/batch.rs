//! Language-tags a file of messages, one message per line, the way the
//! ingestion worker does it, and prints a short summary at the end.
//!
//!     cargo run --release --example batch -- samples/chat-lines.txt

use std::alloc::{GlobalAlloc, Layout, System};
use std::collections::BTreeMap;
use std::fs::File;
use std::io::{BufRead, BufReader};
use std::sync::atomic::{AtomicU64, Ordering::Relaxed};
use std::time::Instant;

struct CountingAlloc;
static ALLOCATIONS: AtomicU64 = AtomicU64::new(0);

unsafe impl GlobalAlloc for CountingAlloc {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        ALLOCATIONS.fetch_add(1, Relaxed);
        unsafe { System.alloc(layout) }
    }
    unsafe fn alloc_zeroed(&self, layout: Layout) -> *mut u8 {
        ALLOCATIONS.fetch_add(1, Relaxed);
        unsafe { System.alloc_zeroed(layout) }
    }
    unsafe fn realloc(&self, ptr: *mut u8, layout: Layout, new_size: usize) -> *mut u8 {
        ALLOCATIONS.fetch_add(1, Relaxed);
        unsafe { System.realloc(ptr, layout, new_size) }
    }
    unsafe fn dealloc(&self, ptr: *mut u8, layout: Layout) {
        unsafe { System.dealloc(ptr, layout) }
    }
}

#[global_allocator]
static GLOBAL: CountingAlloc = CountingAlloc;

fn tag_stream(path: &str, mut on_tag: impl FnMut(Option<whatlang::Info>)) -> usize {
    let file = File::open(path).expect("cannot open input file");
    let mut reader = BufReader::new(file);
    let mut line = String::new();
    let mut n = 0;
    loop {
        line.clear();
        if reader.read_line(&mut line).expect("read error") == 0 {
            break;
        }
        let msg = line.trim_end_matches(['\n', '\r']);
        if msg.trim().is_empty() {
            continue;
        }
        on_tag(whatlang::detect(msg));
        n += 1;
    }
    n
}

fn main() {
    let path = std::env::args()
        .nth(1)
        .unwrap_or_else(|| "samples/chat-lines.txt".to_string());

    // first pass only warms things up
    tag_stream(&path, |tag| {
        std::hint::black_box(tag);
    });

    let mut per_lang: BTreeMap<&'static str, usize> = BTreeMap::new();
    let mut unknown = 0usize;

    let before = ALLOCATIONS.load(Relaxed);
    let started = Instant::now();
    let messages = tag_stream(&path, |tag| match tag {
        Some(info) => *per_lang.entry(info.lang().code()).or_insert(0) += 1,
        None => unknown += 1,
    });
    let elapsed = started.elapsed();
    let allocations = ALLOCATIONS.load(Relaxed) - before;

    println!("{}: {} messages", path, messages);
    for (code, n) in &per_lang {
        println!("  {code} {n}");
    }
    println!("  unknown {unknown}");
    println!(
        "heap allocations: {} ({:.1} per message)",
        allocations,
        allocations as f64 / messages as f64
    );
    println!(
        "time: {:.1} us per message",
        elapsed.as_secs_f64() * 1e6 / messages as f64
    );
}

use jieba_rs::Jieba;
use std::alloc::{GlobalAlloc, Layout, System};
use std::sync::atomic::{AtomicU64, Ordering::Relaxed};
use std::time::Instant;

struct CountingAlloc;
static ALLOCS: AtomicU64 = AtomicU64::new(0);

unsafe impl GlobalAlloc for CountingAlloc {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        ALLOCS.fetch_add(1, Relaxed);
        unsafe { System.alloc(layout) }
    }
    unsafe fn dealloc(&self, ptr: *mut u8, layout: Layout) {
        unsafe { System.dealloc(ptr, layout) }
    }
    unsafe fn realloc(&self, ptr: *mut u8, layout: Layout, new_size: usize) -> *mut u8 {
        ALLOCS.fetch_add(1, Relaxed);
        unsafe { System.realloc(ptr, layout, new_size) }
    }
}

#[global_allocator]
static GLOBAL: CountingAlloc = CountingAlloc;

static NEWS_TXT: &str = include_str!("../news.txt");

fn main() {
    let jieba = Jieba::new();
    let lines: Vec<&str> = NEWS_TXT.lines().filter(|l| !l.trim().is_empty()).collect();
    for line in &lines {
        let _ = jieba.tag(line, true);
    }

    let before = ALLOCS.load(Relaxed);
    for line in &lines {
        let _ = jieba.tag(line, true);
    }
    let allocs = ALLOCS.load(Relaxed) - before;

    let rounds = 200;
    let now = Instant::now();
    for _ in 0..rounds {
        for line in &lines {
            let _ = jieba.tag(line, true);
        }
    }
    let calls = (rounds * lines.len()) as f64;
    println!(
        "tag(hmm=true): {} lines, {:.2} us/call, {:.1} allocations/call",
        lines.len(),
        now.elapsed().as_secs_f64() * 1e6 / calls,
        allocs as f64 / lines.len() as f64
    );
}

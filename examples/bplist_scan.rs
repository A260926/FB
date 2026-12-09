//! Decodes every plist file in a directory and reports outcome, peak heap and time.
//!
//! Usage: cargo run --release --example bplist_scan -- <dir|file> [heap_limit_mib]
//!
//! Each file of a directory is decoded in a child process so that one aborting input does not
//! hide the results for the others.
use std::alloc::{GlobalAlloc, Layout, System};
use std::io::Cursor;
use std::sync::atomic::{AtomicU64, Ordering::Relaxed};
use std::time::Instant;

use plist::Value;

struct Tracking;

static LIVE: AtomicU64 = AtomicU64::new(0);
static PEAK: AtomicU64 = AtomicU64::new(0);
static LIMIT: AtomicU64 = AtomicU64::new(u64::MAX);

fn note(size: u64) {
    let live = LIVE.fetch_add(size, Relaxed) + size;
    PEAK.fetch_max(live, Relaxed);
    if live > LIMIT.load(Relaxed) {
        LIMIT.store(u64::MAX, Relaxed);
        eprintln!("heap limit exceeded while decoding; aborting");
        std::process::abort();
    }
}

unsafe impl GlobalAlloc for Tracking {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 {
        note(l.size() as u64);
        unsafe { System.alloc(l) }
    }
    unsafe fn dealloc(&self, p: *mut u8, l: Layout) {
        LIVE.fetch_sub(l.size() as u64, Relaxed);
        unsafe { System.dealloc(p, l) }
    }
    unsafe fn realloc(&self, p: *mut u8, l: Layout, n: usize) -> *mut u8 {
        if n > l.size() {
            note((n - l.size()) as u64);
        } else {
            LIVE.fetch_sub((l.size() - n) as u64, Relaxed);
        }
        unsafe { System.realloc(p, l, n) }
    }
}

#[global_allocator]
static GLOBAL: Tracking = Tracking;

fn count(v: &Value) -> u64 {
    match v {
        Value::Array(a) => 1 + a.iter().map(count).sum::<u64>(),
        Value::Dictionary(d) => 1 + d.values().map(count).sum::<u64>(),
        _ => 1,
    }
}

fn main() {
    let mut args = std::env::args().skip(1);
    let target = args.next().expect("usage: bplist_scan <dir|file> [heap_limit_mib]");
    let limit_mib: u64 = args.next().and_then(|s| s.parse().ok()).unwrap_or(1024);
    let target = std::path::PathBuf::from(target);
    if target.is_file() {
        decode_one(&target, limit_mib);
        return;
    }
    let mut paths: Vec<_> = std::fs::read_dir(&target)
        .expect("read dir")
        .map(|e| e.unwrap().path())
        .filter(|p| p.is_file())
        .collect();
    paths.sort();
    let exe = std::env::current_exe().expect("current exe");
    let mut failures = 0;
    for path in paths {
        let out = std::process::Command::new(&exe)
            .arg(&path)
            .arg(limit_mib.to_string())
            .output()
            .expect("spawn child");
        print!("{}", String::from_utf8_lossy(&out.stdout));
        if !out.status.success() {
            failures += 1;
            let msg = String::from_utf8_lossy(&out.stderr);
            println!("{}  [child {}]", msg.lines().last().unwrap_or(""), out.status);
        }
    }
    if failures > 0 {
        println!("{failures} file(s) terminated abnormally");
        std::process::exit(1);
    }
}

fn decode_one(path: &std::path::Path, limit_mib: u64) {
    use std::io::Write;
    let bytes = std::fs::read(path).expect("read file");
    let name = path.file_name().unwrap().to_string_lossy().into_owned();
    print!("{name:<28} {:>8} B  ", bytes.len());
    std::io::stdout().flush().ok();
    let base = LIVE.load(Relaxed);
    PEAK.store(base, Relaxed);
    LIMIT.store(base + limit_mib * 1024 * 1024, Relaxed);
    let start = Instant::now();
    let result = Value::from_reader(Cursor::new(&bytes[..]));
    let elapsed = start.elapsed();
    LIMIT.store(u64::MAX, Relaxed);
    let peak = (PEAK.load(Relaxed) - base) as f64 / 1048576.0;
    match result {
        Ok(v) => println!("ok   nodes={:<10} peak={peak:8.2} MiB  {:?}", count(&v), elapsed),
        Err(e) => println!("err  {e}  peak={peak:.2} MiB  {:?}", elapsed),
    }
    std::io::stdout().flush().ok();
}

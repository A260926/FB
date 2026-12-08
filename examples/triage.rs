//! Replays a directory of binaries through `goblin::Object::parse`, one child
//! process per file, and reports how each one ended and how much heap the
//! parse needed while it was running.
//!
//!     cargo run --example triage -- samples
//!
//! Columns: outcome, peak live heap during the parse, peak divided by
//! max(file size, 64 KiB), file name.

use std::alloc::{GlobalAlloc, Layout, System};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::atomic::{AtomicUsize, Ordering::Relaxed};
use std::time::{Duration, Instant};

const HEAP_CAP: usize = 1 << 30;

struct Counting;
static LIVE: AtomicUsize = AtomicUsize::new(0);
static PEAK: AtomicUsize = AtomicUsize::new(0);

unsafe impl GlobalAlloc for Counting {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 {
        if LIVE.load(Relaxed).saturating_add(l.size()) > HEAP_CAP {
            PEAK.fetch_max(LIVE.load(Relaxed).saturating_add(l.size()), Relaxed);
            return std::ptr::null_mut();
        }
        let p = unsafe { System.alloc(l) };
        if !p.is_null() {
            let now = LIVE.fetch_add(l.size(), Relaxed) + l.size();
            PEAK.fetch_max(now, Relaxed);
        }
        p
    }
    unsafe fn dealloc(&self, p: *mut u8, l: Layout) {
        unsafe { System.dealloc(p, l) };
        LIVE.fetch_sub(l.size(), Relaxed);
    }
    unsafe fn realloc(&self, p: *mut u8, l: Layout, n: usize) -> *mut u8 {
        if n > l.size() && LIVE.load(Relaxed).saturating_add(n) > HEAP_CAP {
            PEAK.fetch_max(LIVE.load(Relaxed).saturating_add(n), Relaxed);
            return std::ptr::null_mut();
        }
        let q = unsafe { System.realloc(p, l, n) };
        if !q.is_null() {
            // old and new block coexist while the copy happens
            let now = LIVE.load(Relaxed) + n;
            PEAK.fetch_max(now, Relaxed);
            if n >= l.size() {
                LIVE.fetch_add(n - l.size(), Relaxed);
            } else {
                LIVE.fetch_sub(l.size() - n, Relaxed);
            }
        }
        q
    }
}

#[global_allocator]
static GLOBAL: Counting = Counting;

fn child(path: &Path) {
    let bytes = std::fs::read(path).expect("read sample");
    let base = LIVE.load(Relaxed);
    PEAK.store(base, Relaxed);
    let outcome = match goblin::Object::parse(&bytes) {
        Ok(obj) => {
            let kind = match obj {
                goblin::Object::Elf(_) => "ok:elf",
                goblin::Object::Mach(_) => "ok:mach",
                goblin::Object::PE(_) => "ok:pe",
                goblin::Object::COFF(_) => "ok:coff",
                goblin::Object::TE(_) => "ok:te",
                goblin::Object::Archive(_) => "ok:archive",
                _ => "ok:other",
            };
            drop(obj);
            kind.to_string()
        }
        Err(e) => format!("err:{}", error_kind(&e)),
    };
    let peak = PEAK.load(Relaxed).saturating_sub(base);
    println!("RESULT {} {}", outcome, peak);
}

fn error_kind(e: &goblin::error::Error) -> &'static str {
    use goblin::error::Error::*;
    match e {
        Malformed(_) => "malformed",
        BadMagic(_) => "bad-magic",
        Scroll(_) => "scroll",
        IO(_) => "io",
        BufferTooShort(..) => "too-short",
        _ => "other",
    }
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    if args.len() == 3 && args[1] == "--one" {
        child(Path::new(&args[2]));
        return;
    }
    let dir = PathBuf::from(args.get(1).map(String::as_str).unwrap_or("samples"));
    let mut files: Vec<PathBuf> = std::fs::read_dir(&dir)
        .expect("sample dir")
        .filter_map(|e| e.ok().map(|e| e.path()))
        .filter(|p| p.is_file())
        .collect();
    files.sort();
    let exe = std::env::current_exe().unwrap();
    let (mut crashed, mut worst) = (0usize, 0f64);
    for f in &files {
        let len = std::fs::metadata(f).map(|m| m.len() as usize).unwrap_or(0);
        let mut c = Command::new(&exe)
            .arg("--one")
            .arg(f)
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()
            .unwrap();
        let start = Instant::now();
        let status = loop {
            if let Some(s) = c.try_wait().unwrap() {
                break Some(s);
            }
            if start.elapsed() > Duration::from_secs(10) {
                let _ = c.kill();
                let _ = c.wait();
                break None;
            }
            std::thread::sleep(Duration::from_millis(2));
        };
        let out = c.wait_with_output().unwrap();
        let stdout = String::from_utf8_lossy(&out.stdout);
        let stderr = String::from_utf8_lossy(&out.stderr);
        let name = f.file_name().unwrap().to_string_lossy();
        let line = stdout.lines().find(|l| l.starts_with("RESULT "));
        match (status, line) {
            (Some(s), Some(l)) if s.success() => {
                let mut it = l.split_whitespace().skip(1);
                let outcome = it.next().unwrap_or("?");
                let peak: usize = it.next().and_then(|v| v.parse().ok()).unwrap_or(0);
                let ratio = peak as f64 / len.max(64 * 1024) as f64;
                worst = worst.max(ratio);
                println!("{:<16} {:>12} {:>8.2}  {}", outcome, peak, ratio, name);
            }
            (None, _) => {
                crashed += 1;
                println!("{:<16} {:>12} {:>8}  {}", "TIMEOUT", "-", "-", name);
            }
            _ => {
                crashed += 1;
                let why = stderr
                    .lines()
                    .find(|l| l.contains("panicked") || l.contains("memory allocation"))
                    .map(|l| l.to_string())
                    .or_else(|| stderr.lines().nth(1).map(|l| l.to_string()))
                    .unwrap_or_else(|| "killed".to_string());
                println!("{:<16} {:>12} {:>8}  {}  <- {}", "CRASH", "-", "-", name, why.trim());
            }
        }
    }
    println!("files={} crashed={} worst-heap-ratio={:.2}", files.len(), crashed, worst);
}

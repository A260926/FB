//! Mirror index workload: sort and filter a mixed list of package versions.
//!
//! Mimics what our package mirror does on every index rebuild: a few hundred
//! thousand version strings from Debian, PyPI, npm and Maven feeds are parsed
//! and kept resident, releases are ranked inside each package, and range
//! filters and "newest release" lookups compare raw strings.
//!
//! Run with `cargo run --release --example mirror_bench [count]`.

use std::alloc::{GlobalAlloc, Layout, System};
use std::sync::atomic::{AtomicUsize, Ordering};
use std::time::Instant;

use version_compare::{compare, compare_to, Cmp, Version};

struct Counting;

static ALLOCS: AtomicUsize = AtomicUsize::new(0);
static LIVE: AtomicUsize = AtomicUsize::new(0);
static PEAK: AtomicUsize = AtomicUsize::new(0);

unsafe impl GlobalAlloc for Counting {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        ALLOCS.fetch_add(1, Ordering::Relaxed);
        let live = LIVE.fetch_add(layout.size(), Ordering::Relaxed) + layout.size();
        PEAK.fetch_max(live, Ordering::Relaxed);
        System.alloc(layout)
    }
    unsafe fn dealloc(&self, ptr: *mut u8, layout: Layout) {
        LIVE.fetch_sub(layout.size(), Ordering::Relaxed);
        System.dealloc(ptr, layout)
    }
    unsafe fn realloc(&self, ptr: *mut u8, layout: Layout, new_size: usize) -> *mut u8 {
        ALLOCS.fetch_add(1, Ordering::Relaxed);
        let live = if new_size >= layout.size() {
            LIVE.fetch_add(new_size - layout.size(), Ordering::Relaxed) + new_size - layout.size()
        } else {
            LIVE.fetch_sub(layout.size() - new_size, Ordering::Relaxed) - (layout.size() - new_size)
        };
        PEAK.fetch_max(live, Ordering::Relaxed);
        System.realloc(ptr, layout, new_size)
    }
}

#[global_allocator]
static GLOBAL: Counting = Counting;

struct Lcg(u64);

impl Lcg {
    fn next(&mut self) -> u64 {
        self.0 = self
            .0
            .wrapping_mul(6364136223846793005)
            .wrapping_add(1442695040888963407);
        self.0 >> 33
    }
    fn below(&mut self, n: u64) -> u64 {
        self.next() % n
    }
    fn pick<'a>(&mut self, items: &[&'a str]) -> &'a str {
        items[self.below(items.len() as u64) as usize]
    }
}

fn feed_version(rng: &mut Lcg) -> String {
    if rng.below(300) == 0 {
        // Nightly CI uploads carry their whole build description as metadata.
        let mut v = format!("{}.{}.{}+nightly", rng.below(5), rng.below(20), rng.below(10));
        for _ in 0..(100 + rng.below(200)) {
            match rng.below(3) {
                0 => v.push_str(&format!(".b{}", rng.below(10000))),
                1 => v.push_str(&format!(".{}", rng.below(100000))),
                _ => v.push_str(rng.pick(&[".Linux", ".x86", ".arm64", ".GCC", ".Release"])),
            }
        }
        return v;
    }
    match rng.below(4) {
        0 => {
            // Debian / Ubuntu
            let suffix = rng.pick(&["", ".dfsg", "+ds1", "~rc1", "+really2.0", "+git20230101"]);
            format!(
                "{}:{}.{}.{}{}-{}ubuntu{}.{}",
                rng.below(3),
                rng.below(6),
                rng.below(40),
                rng.below(20),
                suffix,
                rng.below(5) + 1,
                rng.below(12),
                rng.below(4)
            )
        }
        1 => {
            // PyPI
            let tag = rng.pick(&["", "rc1", "RC2", "b3", "a1", ".post1", ".dev20240101", "Beta2"]);
            format!("{}.{}.{}{}", rng.below(30), rng.below(30), rng.below(15), tag)
        }
        2 => {
            // npm
            let pre = rng.pick(&["", "-beta.11", "-Alpha.3", "-rc.1", "-next.4", "-canary.7"]);
            let build = rng.pick(&["", "+exp.sha.5114f85", "+Build.42"]);
            format!("{}.{}.{}{}{}", rng.below(20), rng.below(30), rng.below(30), pre, build)
        }
        _ => {
            // Maven
            let q = rng.pick(&["-SNAPSHOT", ".RELEASE", "-M5", ".Final", "-jre", "-Android", ""]);
            format!("{}.{}.{}{}", rng.below(8), rng.below(20), rng.below(10), q)
        }
    }
}

fn main() {
    let count: usize = std::env::args()
        .nth(1)
        .and_then(|s| s.parse().ok())
        .unwrap_or(200_000);
    let mut rng = Lcg(0x5eed_1234);
    let feed: Vec<String> = (0..count).map(|_| feed_version(&mut rng)).collect();

    // 1. Range filters on raw strings.
    let base = LIVE.load(Ordering::Relaxed);
    PEAK.store(base, Ordering::Relaxed);
    let bounds = ["1.2.0", "4.0.0-rc.1", "2:1.0.0-1ubuntu0.1", "3.0.0.RELEASE"];
    let a0 = ALLOCS.load(Ordering::Relaxed);
    let t = Instant::now();
    let mut kept = 0usize;
    let mut calls = 0usize;
    for v in &feed {
        for b in &bounds {
            calls += 1;
            if compare_to(v, b, Cmp::Ge) == Ok(true) {
                kept += 1;
            }
        }
    }
    let filter_time = t.elapsed();
    let filter_allocs = ALLOCS.load(Ordering::Relaxed) - a0;

    // 2. Newest release per package, straight from the raw feed strings.
    //    Each package owns a run of 16 consecutive feed entries.
    let a0 = ALLOCS.load(Ordering::Relaxed);
    let t = Instant::now();
    let mut raw_cmps = 0usize;
    let mut newest: Vec<&str> = Vec::with_capacity(feed.len() / 16 + 1);
    for pkg in feed.chunks(16) {
        let mut best = pkg[0].as_str();
        for v in &pkg[1..] {
            raw_cmps += 1;
            if compare(v, best) == Ok(Cmp::Gt) {
                best = v;
            }
        }
        newest.push(best);
    }
    let raw_time = t.elapsed();
    let raw_allocs = ALLOCS.load(Ordering::Relaxed) - a0 - 1;
    let raw_peak = PEAK.load(Ordering::Relaxed) - base - newest.capacity() * std::mem::size_of::<&str>();

    // 3. Resident index of parsed versions; rank every release inside its package.
    let live0 = LIVE.load(Ordering::Relaxed);
    let mut index: Vec<Version> = Vec::with_capacity(feed.len());
    for v in &feed {
        index.push(Version::from(v).expect("feed versions are valid"));
    }
    let index_bytes = LIVE.load(Ordering::Relaxed) - live0;
    let mut rank = vec![0u8; index.len()];
    let a0 = ALLOCS.load(Ordering::Relaxed);
    let t = Instant::now();
    let mut sort_cmps = 0usize;
    for (p, pkg) in index.chunks(16).enumerate() {
        for (i, a) in pkg.iter().enumerate() {
            for b in pkg {
                sort_cmps += 1;
                if a.compare(b) == Cmp::Gt {
                    rank[p * 16 + i] += 1;
                }
            }
        }
    }
    let sort_time = t.elapsed();
    let sort_allocs = ALLOCS.load(Ordering::Relaxed) - a0;
    let top = rank.iter().filter(|&&r| r == 15).count();

    println!("versions               {}", feed.len());
    println!(
        "range filter           {:>8.1} ms  {:>6.2} allocs/compare  kept {}",
        filter_time.as_secs_f64() * 1e3,
        filter_allocs as f64 / calls as f64,
        kept
    );
    println!(
        "newest per package     {:>8.1} ms  {:>6.2} allocs/compare  ({} compares)",
        raw_time.as_secs_f64() * 1e3,
        raw_allocs as f64 / raw_cmps as f64,
        raw_cmps
    );
    println!(
        "rank parsed index      {:>8.1} ms  {:>6.2} allocs/compare  ({} compares)",
        sort_time.as_secs_f64() * 1e3,
        sort_allocs as f64 / sort_cmps as f64,
        sort_cmps
    );
    println!(
        "resident index         {:>8.1} MiB ({:.1} bytes/version)",
        index_bytes as f64 / 1048576.0,
        index_bytes as f64 / feed.len() as f64
    );
    println!("peak heap while comparing raw strings: {} bytes", raw_peak);
    println!("packages {}  newest[0] {}  strict maxima {}", newest.len(), newest[0], top);
}

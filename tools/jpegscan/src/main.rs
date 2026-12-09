//! Decode every JPEG given on the command line and print one line per file:
//! result, image size and how much heap the decode requested.
use std::alloc::{GlobalAlloc, Layout, System};
use std::sync::atomic::{AtomicUsize, Ordering::Relaxed};

struct Tally;
static REQUESTED: AtomicUsize = AtomicUsize::new(0);

unsafe impl GlobalAlloc for Tally {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 {
        REQUESTED.fetch_add(l.size(), Relaxed);
        System.alloc(l)
    }
    unsafe fn alloc_zeroed(&self, l: Layout) -> *mut u8 {
        REQUESTED.fetch_add(l.size(), Relaxed);
        System.alloc_zeroed(l)
    }
    unsafe fn dealloc(&self, p: *mut u8, l: Layout) {
        System.dealloc(p, l)
    }
    unsafe fn realloc(&self, p: *mut u8, l: Layout, n: usize) -> *mut u8 {
        if n > l.size() {
            REQUESTED.fetch_add(n - l.size(), Relaxed);
        }
        System.realloc(p, l, n)
    }
}

#[global_allocator]
static TALLY: Tally = Tally;

fn main() {
    let files: Vec<String> = std::env::args().skip(1).collect();
    if files.is_empty() {
        eprintln!("usage: jpegscan <file.jpg>...");
        std::process::exit(2);
    }
    for path in files {
        let data = match std::fs::read(&path) {
            Ok(d) => d,
            Err(e) => {
                println!("{}: cannot read: {}", path, e);
                continue;
            }
        };
        REQUESTED.store(0, Relaxed);
        let mut decoder = jpeg_decoder::Decoder::new(&data[..]);
        let result = decoder.decode();
        let heap = REQUESTED.load(Relaxed);
        match result {
            Ok(pixels) => {
                let info = decoder.info().unwrap();
                println!(
                    "{}: ok {}x{} {:?}, heap requested {} bytes ({:.1} per output byte)",
                    path,
                    info.width,
                    info.height,
                    info.pixel_format,
                    heap,
                    heap as f64 / pixels.len().max(1) as f64
                );
            }
            Err(e) => println!("{}: error: {}", path, e),
        }
    }
}

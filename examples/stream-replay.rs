// Replay a delimited file through a reader that hands out the bytes in small
// pieces, the way a socket or pipe does, and compare what comes out with a
// single in-memory read of the same file.
//
// Usage: stream-replay <file> [piece-size] [ascii]
use std::{
    alloc::{GlobalAlloc, Layout, System},
    env, fs, io,
    process,
    sync::atomic::{AtomicU64, Ordering},
};

struct Counting;
static ALLOCS: AtomicU64 = AtomicU64::new(0);

unsafe impl GlobalAlloc for Counting {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 {
        ALLOCS.fetch_add(1, Ordering::Relaxed);
        System.alloc(l)
    }
    unsafe fn dealloc(&self, p: *mut u8, l: Layout) {
        System.dealloc(p, l)
    }
    unsafe fn realloc(&self, p: *mut u8, l: Layout, n: usize) -> *mut u8 {
        ALLOCS.fetch_add(1, Ordering::Relaxed);
        System.realloc(p, l, n)
    }
}

#[global_allocator]
static GLOBAL: Counting = Counting;

struct Pieces<'a> {
    data: &'a [u8],
    piece: usize,
}

impl<'a> io::Read for Pieces<'a> {
    fn read(&mut self, buf: &mut [u8]) -> io::Result<usize> {
        let n = self.piece.min(buf.len()).min(self.data.len());
        buf[..n].copy_from_slice(&self.data[..n]);
        self.data = &self.data[n..];
        Ok(n)
    }
}

fn rows<R: io::Read>(rdr: R, ascii: bool) -> (Vec<(u64, u64, u64, Vec<Vec<u8>>)>, u64) {
    let mut b = csv::ReaderBuilder::new();
    b.has_headers(false).flexible(true);
    if ascii {
        b.ascii();
    }
    let mut r = b.from_reader(rdr);
    let mut rec = csv::ByteRecord::new();
    let mut out = vec![];
    let mut allocs = 0;
    loop {
        let start = r.position().clone();
        let a = ALLOCS.load(Ordering::Relaxed);
        let more = r.read_byte_record(&mut rec).expect("read");
        allocs += ALLOCS.load(Ordering::Relaxed) - a;
        if !more {
            break;
        }
        out.push((
            start.byte(),
            start.line(),
            start.record(),
            rec.iter().map(|f| f.to_vec()).collect(),
        ));
    }
    (out, allocs)
}

fn show(r: Option<&(u64, u64, u64, Vec<Vec<u8>>)>) -> String {
    match r {
        None => "<missing>".to_string(),
        Some((byte, line, rec, fields)) => format!(
            "byte={} line={} record={} fields={:?}",
            byte,
            line,
            rec,
            fields
                .iter()
                .map(|f| String::from_utf8_lossy(f).into_owned())
                .collect::<Vec<_>>()
        ),
    }
}

fn main() {
    let args: Vec<String> = env::args().collect();
    if args.len() < 2 {
        eprintln!("usage: stream-replay <file> [piece-size] [ascii]");
        process::exit(2);
    }
    let data = fs::read(&args[1]).expect("read file");
    let piece: usize = args.get(2).map(|s| s.parse().unwrap()).unwrap_or(7);
    let ascii = args.get(3).map(|s| s == "ascii").unwrap_or(false);

    let (whole, a_whole) = rows(&data[..], ascii);
    let (split, a_split) = rows(Pieces { data: &data, piece }, ascii);
    let mut diffs = 0;
    for i in 0..whole.len().max(split.len()) {
        let (w, s) = (whole.get(i), split.get(i));
        if w != s {
            diffs += 1;
            if diffs <= 5 {
                println!("record #{}:\n  whole: {}\n  split: {}", i, show(w), show(s));
            }
        }
    }
    let kib = data.len() as f64 / 1024.0;
    println!(
        "bytes={} records(whole)={} records(split)={} mismatched={}",
        data.len(),
        whole.len(),
        split.len(),
        diffs
    );
    println!(
        "parser allocations: whole={} ({:.3}/KiB) split={} ({:.3}/KiB)",
        a_whole,
        a_whole as f64 / kib,
        a_split,
        a_split as f64 / kib
    );
}

//! Replays a captured IRC session through `IrcCodec`, once as a single buffer and once in
//! small pseudo-random reads, and compares every decoded message with `str::parse::<Message>()`
//! of the same line.
//!
//! cargo run --release --example replay [-- <capture> [max-read]]
use std::alloc::{GlobalAlloc, Layout, System};
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering::Relaxed};

use bytes::BytesMut;
use irc_proto::{IrcCodec, Message};
use tokio_util::codec::Decoder;

struct Counting;
static ON: AtomicBool = AtomicBool::new(false);
static ALLOCS: AtomicU64 = AtomicU64::new(0);
static BYTES: AtomicU64 = AtomicU64::new(0);
unsafe impl GlobalAlloc for Counting {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 {
        if ON.load(Relaxed) {
            ALLOCS.fetch_add(1, Relaxed);
            BYTES.fetch_add(l.size() as u64, Relaxed);
        }
        System.alloc(l)
    }
    unsafe fn realloc(&self, p: *mut u8, l: Layout, n: usize) -> *mut u8 {
        if ON.load(Relaxed) {
            ALLOCS.fetch_add(1, Relaxed);
            BYTES.fetch_add(n as u64, Relaxed);
        }
        System.realloc(p, l, n)
    }
    unsafe fn dealloc(&self, p: *mut u8, l: Layout) {
        System.dealloc(p, l)
    }
}
#[global_allocator]
static GLOBAL: Counting = Counting;

fn decode_all(data: &[u8], max_read: usize) -> Vec<Result<Message, String>> {
    let mut codec = IrcCodec::new("utf-8").unwrap();
    let mut buf = BytesMut::new();
    let mut out = Vec::new();
    let mut state: u64 = 0x2545_f491_4f6c_dd1d;
    let mut pos = 0;
    while pos < data.len() {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        let n = (1 + (state as usize) % max_read).min(data.len() - pos);
        buf.extend_from_slice(&data[pos..pos + n]);
        pos += n;
        loop {
            ON.store(true, Relaxed);
            let r = codec.decode(&mut buf);
            ON.store(false, Relaxed);
            match r {
                Ok(Some(m)) => out.push(Ok(m)),
                Ok(None) => break,
                Err(e) => out.push(Err(e.to_string())),
            }
        }
    }
    out
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let path = args.get(1).map(String::as_str).unwrap_or("examples/capture.irc");
    let max_read: usize = args.get(2).map_or(32, |s| s.parse().unwrap());
    let data = std::fs::read(path).expect("read capture");

    let expected: Vec<Result<Message, String>> = data
        .split_inclusive(|b| *b == b'\n')
        .map(|l| match std::str::from_utf8(l) {
            Ok(s) => s.parse::<Message>().map_err(|e| e.to_string()),
            Err(e) => Err(e.to_string()),
        })
        .collect();

    println!("{}: {} bytes, {} lines", path, data.len(), expected.len());
    for (label, max) in [("one buffer", usize::MAX / 2), ("reads of 1..=N bytes", max_read)] {
        ALLOCS.store(0, Relaxed);
        BYTES.store(0, Relaxed);
        let got = decode_all(&data, max);
        let allocs = ALLOCS.load(Relaxed);
        let bytes = BYTES.load(Relaxed);
        let differ: Vec<usize> = (0..expected.len().max(got.len()))
            .filter(|&i| match (got.get(i), expected.get(i)) {
                (Some(Ok(a)), Some(Ok(b))) => a != b,
                (Some(Err(_)), Some(Err(_))) => false,
                _ => true,
            })
            .collect();
        println!(
            "{:<22} messages={:<5} differ={:<5} allocs/KiB={:.1} heap-bytes/input-byte={:.2}{}",
            label,
            got.len(),
            differ.len(),
            allocs as f64 / (data.len() as f64 / 1024.0),
            bytes as f64 / data.len() as f64,
            differ
                .first()
                .map_or(String::new(), |i| format!("  first difference at line {}", i + 1))
        );
    }
}

//! Offline type-check harness: compiles the real crate sources against stub dependencies and
//! runs semantic/allocation checks against a real `BytesMut`-like buffer.

use std::alloc::{GlobalAlloc, Layout, System};
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering::Relaxed};

use bytes::BytesMut;
use libstub::irc::IrcCodec;
use libstub::message::Message;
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

struct Rng(u64);
impl Rng {
    fn next(&mut self) -> u64 {
        let mut s = self.0;
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        self.0 = s;
        s
    }
    fn below(&mut self, n: usize) -> usize {
        (self.next() as usize) % n
    }
}

fn decode_all(data: &[u8], max_read: usize, seed: u64) -> (Vec<Result<Message, String>>, u64, u64) {
    let mut codec = IrcCodec::new("utf-8").unwrap();
    let mut buf = BytesMut::new();
    let mut out = Vec::new();
    let mut rng = Rng(seed);
    let mut pos = 0;
    let mut allocs = 0u64;
    let mut bytes = 0u64;
    while pos < data.len() {
        let n = (1 + rng.below(max_read)).min(data.len() - pos);
        buf.extend_from_slice(&data[pos..pos + n]);
        pos += n;
        loop {
            ALLOCS.store(0, Relaxed);
            BYTES.store(0, Relaxed);
            ON.store(true, Relaxed);
            let r = codec.decode(&mut buf);
            ON.store(false, Relaxed);
            allocs += ALLOCS.load(Relaxed);
            bytes += BYTES.load(Relaxed);
            match r {
                Ok(Some(m)) => out.push(Ok(m)),
                Ok(None) => break,
                Err(e) => out.push(Err(e.to_string())),
            }
        }
    }
    (out, allocs, bytes)
}

fn compare(label: &str, data: &[u8], max_read: usize, seed: u64) {
    let expected: Vec<Result<Message, String>> = data
        .split_inclusive(|b| *b == b'\n')
        .map(|l| match std::str::from_utf8(l) {
            Ok(s) => s.parse::<Message>().map_err(|e| e.to_string()),
            Err(e) => Err(e.to_string()),
        })
        .collect();
    let (got, allocs, bytes) = decode_all(data, max_read, seed);
    let differ = (0..expected.len().max(got.len()))
        .filter(|&i| match (got.get(i), expected.get(i)) {
            (Some(Ok(a)), Some(Ok(b))) => a != b,
            (Some(Err(_)), Some(Err(_))) => false,
            _ => true,
        })
        .count();
    println!(
        "{:<16} lines={:<6} got={:<6} differ={:<4} allocs={:<7} bytes={:<8} ratio={:.3}",
        label,
        expected.len(),
        got.len(),
        differ,
        allocs,
        bytes,
        bytes as f64 / data.len() as f64
    );
    if differ > 0 {
        for i in 0..expected.len().max(got.len()) {
            let bad = match (got.get(i), expected.get(i)) {
                (Some(Ok(a)), Some(Ok(b))) => a != b,
                (Some(Err(_)), Some(Err(_))) => false,
                _ => true,
            };
            if bad {
                println!("  first difference at line {}: got={:?} expected={:?}", i + 1, got.get(i), expected.get(i));
                break;
            }
        }
    }
}

fn guard_cases() {
    fn feed(data: &[u8], chunk: usize) -> (Vec<Result<Message, String>>, Vec<String>) {
        let mut codec = IrcCodec::new("utf-8").unwrap();
        let mut buf = BytesMut::new();
        let mut msgs = Vec::new();
        let mut errs = Vec::new();
        let mut pos = 0;
        while pos < data.len() {
            let n = chunk.min(data.len() - pos);
            buf.extend_from_slice(&data[pos..pos + n]);
            pos += n;
            loop {
                match codec.decode(&mut buf) {
                    Ok(Some(m)) => msgs.push(Ok(m)),
                    Ok(None) => break,
                    Err(e) => {
                        errs.push(format!("{}", e));
                        msgs.push(Err(format!("{}", e)));
                    }
                }
            }
        }
        (msgs, errs)
    }
    // Builds a tag section of exactly `len` bytes that ends in a space, followed by a message.
    let tag_with_space = |len: usize| {
        let mut s = String::from("@");
        s.push_str(&"x".repeat(len - 2));
        s.push(' ');
        s
    };
    for chunk in [1usize, 7, 8191, 8192, 20000] {
        for (n, expect_err) in [(8190usize, false), (8191usize, false), (8192usize, true)] {
            eprintln!("BEGIN chunk={} n={}", chunk, n);
            // n = length of the tag section including '@' and the trailing space
            let mut line = tag_with_space(n);
            line.push_str("PRIVMSG #c :hi\r\n");
            let (msgs, errs) = feed(line.as_bytes(), chunk);
            let ok = msgs.iter().filter(|m| m.is_ok()).count();
            let got_err = msgs.iter().any(|m| m.is_err()) || !errs.is_empty();
            println!("tag_len={} chunk={} ok={} saw_err={} (expect ok={} err={})", n, chunk, ok, got_err, !expect_err, expect_err);
        }
    }
    // the key requirement: 8191 bytes arrive with no space/newline => that decode call errors
    for chunk in [1usize, 100, 8191] {
        let mut buf = BytesMut::new();
        let mut codec = IrcCodec::new("utf-8").unwrap();
        let mut pos = 0;
        let data = tag_with_space(8192).into_bytes(); // 8192 bytes, terminator past the limit
        let mut errored_at = None;
        while pos < data.len() {
            let n = chunk.min(data.len() - pos);
            buf.extend_from_slice(&data[pos..pos + n]);
            pos += n;
            match codec.decode(&mut buf) {
                Ok(Some(_)) => println!("unexpected message chunk={}", chunk),
                Ok(None) => {}
                Err(e) => { errored_at = Some(pos); let _ = e; break; }
            }
        }
        println!("no-terminator tag_len=8192 chunk={} error after {} bytes (expect <= 8191)", chunk, errored_at.unwrap_or(0));
    }
    // exactly 8191 bytes with no terminator must error, 8190 must not yet
    for n in [8190usize, 8191] {
        let mut buf = BytesMut::new();
        let mut codec = IrcCodec::new("utf-8").unwrap();
        let data = format!("@{}", "x".repeat(n - 1));
        buf.extend_from_slice(data.as_bytes());
        match codec.decode(&mut buf) {
            Ok(None) => println!("len={} -> Ok(None) (still buffering)", n),
            Err(_) => println!("len={} -> Err (rejected)", n),
            Ok(Some(_)) => println!("len={} -> message?", n),
        }
    }
}

fn main() {
    guard_cases();
    for path in ["bench-tmp/ck/capture.irc", "bench-tmp/ck/corpus.irc"] {
        let data = std::fs::read(path).unwrap();
        println!("=== {} ({} bytes) ===", path, data.len());
        compare("1 buffer", &data, usize::MAX / 2, 0x2545_f491_4f6c_dd1d);
        compare("1..=1", &data, 1, 0x2545_f491_4f6c_dd1d);
        compare("1..=2", &data, 2, 0x9e3779b97f4a7c15);
        compare("1..=8", &data, 8, 0x2545_f491_4f6c_dd1d);
        compare("1..=32", &data, 32, 0x2545_f491_4f6c_dd1d);
        compare("1..=64", &data, 64, 0xdeadbeefcafef00d);
        compare("1..=1500", &data, 1500, 0x2545_f491_4f6c_dd1d);
    }
}

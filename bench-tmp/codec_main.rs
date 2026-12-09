mod chan; mod command; mod error; mod message; mod mode; mod prefix; mod response;
mod fast;
mod codec_fast;
use codec_fast::{BytesMut, Decoder, IrcCodec};
use message::Message;
use std::alloc::{GlobalAlloc, Layout, System};
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering::Relaxed};
struct C;
static ON: AtomicBool = AtomicBool::new(false);
static B: AtomicU64 = AtomicU64::new(0);
static A: AtomicU64 = AtomicU64::new(0);
unsafe impl GlobalAlloc for C {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 { if ON.load(Relaxed) { A.fetch_add(1,Relaxed); B.fetch_add(l.size() as u64,Relaxed);} System.alloc(l) }
    unsafe fn dealloc(&self,p:*mut u8,l:Layout){System.dealloc(p,l)}
    unsafe fn realloc(&self,p:*mut u8,l:Layout,n:usize)->*mut u8{ if ON.load(Relaxed){A.fetch_add(1,Relaxed);B.fetch_add(n as u64,Relaxed);} System.realloc(p,l,n)}
}
#[global_allocator] static G: C = C;

struct Rng(u64);
impl Rng {
    fn next(&mut self) -> u64 {
        let mut s = self.0;
        s ^= s << 13; s ^= s >> 7; s ^= s << 17; self.0 = s; s
    }
    fn below(&mut self, n: usize) -> usize { (self.next() as usize) % n }
}

fn decode_all(codec: &mut IrcCodec, data: &[u8], max_read: usize, seed: u64, trace: bool) -> (Vec<Result<Message, String>>, u64, u64) {
    let mut buf = BytesMut::default();
    let mut out = Vec::new();
    let mut rng = Rng(seed);
    let mut pos = 0;
    let mut alloc_bytes = 0; let mut allocs = 0;
    while pos < data.len() {
        let n = (1 + rng.below(max_read)).min(data.len() - pos);
        buf.extend_from_slice(&data[pos..pos+n]);
        let mut calls = 0;
        loop {
            calls += 1;
            A.store(0,Relaxed); B.store(0,Relaxed);
            ON.store(true,Relaxed);
            let r = codec.decode(&mut buf);
            ON.store(false,Relaxed);
            allocs += A.load(Relaxed); alloc_bytes += B.load(Relaxed);
            match r {
                Ok(Some(m)) => out.push(Ok(m)),
                Ok(None) => break,
                Err(e) => out.push(Err(e.to_string())),
            }
        }
        if trace && calls > 1 { println!("  step {} n={} calls={}", pos, n, calls); }
        pos += n;
    }
    (out, allocs, alloc_bytes)
}

fn main(){
    let path = std::env::args().nth(1).unwrap();
    let data = std::fs::read(path).unwrap();
    // parse expected via new from_str
    let expected: Vec<Result<Message, String>> = data.split_inclusive(|b| *b == b'\n')
        .map(|l| match std::str::from_utf8(l) {
            Ok(s) => s.parse::<message::Message>().map_err(|e| e.to_string()),
            Err(e) => Err(e.to_string()),
        }).collect();
    for (label, max) in [("1 buffer", usize::MAX/2), ("1..=1", 1), ("1..=2",2), ("1..=4",4), ("1..=8",8), ("1..=16",16), ("1..=32",32), ("1..=64",64), ("1..=1500",1500)] {
        let mut codec = IrcCodec::new("utf-8").unwrap();
        let (got, allocs, bytes) = decode_all(&mut codec, &data, max, 0x2545_f491_4f6c_dd1d, label == "1 buffer");
        if label == "1 buffer" {
            // measure exactly what the replay harness would: each decode call's allocations
            let mut c2 = IrcCodec::new("utf-8").unwrap();
            let mut b2 = BytesMut::default();
            b2.extend_from_slice(&data);
            let mut n=0;
            loop {
                A.store(0,Relaxed); B.store(0,Relaxed); ON.store(true,Relaxed);
                let r = c2.decode(&mut b2);
                ON.store(false,Relaxed);
                n+=1;
                if let Ok(None) = r { break; }
            }
            println!("single-pass decode calls: n={} allocs={} bytes={}", n, A.load(Relaxed), B.load(Relaxed));
        }
        let differ = (0..expected.len().max(got.len())).filter(|&i| match (got.get(i), expected.get(i)) {
            (Some(Ok(a)), Some(Ok(b))) => a != b,
            (Some(Err(_)), Some(Err(_))) => false,
            _ => true,
        }).count();
        println!("{label:<12} msgs={:<5} differ={:<4} allocs={:<6} bytes={:<7} ratio={:.3}", got.len(), differ, allocs, bytes, bytes as f64/data.len() as f64);
        if differ > 0 {
            for i in 0..expected.len().max(got.len()) {
                let bad = match (got.get(i), expected.get(i)) { (Some(Ok(a)), Some(Ok(b))) => a != b, (Some(Err(_)), Some(Err(_))) => false, _ => true };
                if bad { println!("  line {}: got={:?} expected={:?}", i+1, got.get(i), expected.get(i)); break; }
            }
        }
    }
    // per-line alloc measurement in decode (current from_str, no line copy in codec)
    let mut bytes=0u64; let mut allocs=0u64;
    for l in data.split_inclusive(|b| *b == b'\n') {
        if let Ok(s) = std::str::from_utf8(l) {
            A.store(0,Relaxed); B.store(0,Relaxed); ON.store(true,Relaxed);
            let _ = s.parse::<message::Message>();
            ON.store(false,Relaxed);
            bytes += B.load(Relaxed); allocs += A.load(Relaxed);
        }
    }
    println!("decoded-parse only: allocs={allocs} bytes={bytes} ratio={:.3}", bytes as f64/data.len() as f64);
}

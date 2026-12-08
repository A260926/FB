//! Replay an SSE capture through `EventStream` and report what it costs.
//!
//! ```text
//! cargo run --release --example replay -- backlog [MiB]          # whole capture already received
//! cargo run --release --example replay -- network [KiB]          # one long data line, small packets
//! cargo run --release --example replay -- file <path> [max-chunk] # your own capture
//! ```
//!
//! `backlog` builds a synthetic LLM chat stream (default 1 MiB) and hands it to the
//! parser in 1..=4096 byte pieces that are all ready at once, the way a slow consumer
//! sees a socket that has been filling up. `network` builds one event whose data line is
//! long (default 256 KiB, e.g. a base64 tool result) and delivers it in 1..=64 byte
//! packets with a `Pending` between packets. Every mode also parses the same bytes as a
//! single chunk and checks that the event sequence is the same.

use eventsource_stream::{Event, EventStream};
use futures_core::Stream;
use std::alloc::{GlobalAlloc, Layout, System};
use std::pin::Pin;
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::Arc;
use std::task::{Context, Poll, Wake, Waker};
use std::time::Instant;

struct Counting;
static LIVE: AtomicUsize = AtomicUsize::new(0);
static PEAK: AtomicUsize = AtomicUsize::new(0);

unsafe impl GlobalAlloc for Counting {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 {
        let p = System.alloc(l);
        if !p.is_null() {
            let now = LIVE.fetch_add(l.size(), Ordering::Relaxed) + l.size();
            PEAK.fetch_max(now, Ordering::Relaxed);
        }
        p
    }
    unsafe fn dealloc(&self, p: *mut u8, l: Layout) {
        System.dealloc(p, l);
        LIVE.fetch_sub(l.size(), Ordering::Relaxed);
    }
    unsafe fn realloc(&self, p: *mut u8, l: Layout, n: usize) -> *mut u8 {
        let q = System.realloc(p, l, n);
        if !q.is_null() {
            if n >= l.size() {
                let now = LIVE.fetch_add(n - l.size(), Ordering::Relaxed) + (n - l.size());
                PEAK.fetch_max(now, Ordering::Relaxed);
            } else {
                LIVE.fetch_sub(l.size() - n, Ordering::Relaxed);
            }
        }
        q
    }
}

#[global_allocator]
static GLOBAL: Counting = Counting;

struct Rng(u64);
impl Rng {
    fn next(&mut self) -> u64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        self.0
    }
    fn range(&mut self, lo: usize, hi: usize) -> usize {
        lo + (self.next() % (hi - lo + 1) as u64) as usize
    }
}

/// Byte source: pre-cut pieces, optionally returning `Pending` before each one.
struct Source {
    chunks: std::vec::IntoIter<Vec<u8>>,
    network: bool,
    parked: bool,
}

impl Stream for Source {
    type Item = Result<Vec<u8>, ()>;
    fn poll_next(mut self: Pin<&mut Self>, cx: &mut Context<'_>) -> Poll<Option<Self::Item>> {
        if self.network && !self.parked {
            self.parked = true;
            cx.waker().wake_by_ref();
            return Poll::Pending;
        }
        self.parked = false;
        Poll::Ready(self.chunks.next().map(Ok))
    }
}

struct Noop;
impl Wake for Noop {
    fn wake(self: Arc<Self>) {}
}

fn fold(acc: &mut (usize, u64), item: String) {
    acc.0 += 1;
    for b in item.bytes().chain(std::iter::once(0xff)) {
        acc.1 = (acc.1 ^ b as u64).wrapping_mul(0x100000001b3);
    }
}

/// Returns (event count, digest of the whole event sequence).
fn run(chunks: Vec<Vec<u8>>, network: bool) -> (usize, u64) {
    let waker = Waker::from(Arc::new(Noop));
    let mut cx = Context::from_waker(&waker);
    let mut stream = EventStream::new(Source { chunks: chunks.into_iter(), network, parked: false });
    let mut out = (0, 0xcbf29ce484222325);
    loop {
        match Pin::new(&mut stream).poll_next(&mut cx) {
            Poll::Ready(Some(Ok(Event { event, data, id, retry }))) => {
                fold(&mut out, format!("{}|{}|{}|{:?}", event, data, id, retry))
            }
            Poll::Ready(Some(Err(e))) => fold(&mut out, format!("error: {:?}", e)),
            Poll::Ready(None) => return out,
            Poll::Pending => {}
        }
    }
}

fn cut(data: &[u8], max: usize, rng: &mut Rng) -> Vec<Vec<u8>> {
    let mut out = Vec::new();
    let mut i = 0;
    while i < data.len() {
        let n = rng.range(1, max).min(data.len() - i);
        out.push(data[i..i + n].to_vec());
        i += n;
    }
    out
}

fn chat_stream(bytes: usize, rng: &mut Rng) -> Vec<u8> {
    const WORDS: &[&str] = &["the", "parser", "流式", "tool", "result", "🙂", "data", "chunk", "回答", "ok"];
    let mut s = String::from("retry: 3000\n\n");
    let mut n = 0u64;
    while s.len() < bytes {
        n += 1;
        let mut text = String::new();
        for _ in 0..rng.range(1, 12) {
            text.push_str(WORDS[rng.range(0, WORDS.len() - 1)]);
            text.push(' ');
        }
        s.push_str(&format!(
            "event: content_block_delta\nid: {}\ndata: {{\"type\":\"content_block_delta\",\"index\":0,\"delta\":{{\"type\":\"text_delta\",\"text\":\"{}\"}}}}\n\n",
            n, text
        ));
        if n % 50 == 0 {
            s.push_str(": ping\n\n");
        }
    }
    s.into_bytes()
}

fn long_line(bytes: usize, rng: &mut Rng) -> Vec<u8> {
    const B64: &[u8] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut s = b"event: tool_result\ndata: ".to_vec();
    for _ in 0..bytes {
        s.push(B64[rng.range(0, 63)]);
    }
    s.extend_from_slice(b"\n\ndata: done\n\n");
    s
}

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let mode = args.get(0).map(String::as_str).unwrap_or("backlog");
    let mut rng = Rng(0x5eed_2026_1208);
    let (data, max, network) = match mode {
        "backlog" => {
            let mib: f64 = args.get(1).and_then(|a| a.parse().ok()).unwrap_or(1.0);
            (chat_stream((mib * 1048576.0) as usize, &mut rng), 4096, false)
        }
        "network" => {
            let kib: usize = args.get(1).and_then(|a| a.parse().ok()).unwrap_or(256);
            (long_line(kib * 1024, &mut rng), 64, true)
        }
        "file" => {
            let path = args.get(1).expect("file <path> [max-chunk]");
            let max = args.get(2).and_then(|a| a.parse().ok()).unwrap_or(4096);
            (std::fs::read(path).expect("read capture"), max, false)
        }
        other => panic!("unknown mode {}", other),
    };
    let whole = run(vec![data.clone()], false);
    let chunks = cut(&data, max, &mut rng);
    let pieces = chunks.len();
    let base = LIVE.load(Ordering::Relaxed);
    PEAK.store(base, Ordering::Relaxed);
    let start = Instant::now();
    let split = run(chunks, network);
    let elapsed = start.elapsed();
    let peak = PEAK.load(Ordering::Relaxed).saturating_sub(base);
    println!("mode: {mode}  input: {} bytes in {pieces} pieces (1..={max})", data.len());
    println!("events: {}  elapsed: {:.3} s  peak heap above input: {:.2} MiB", split.0, elapsed.as_secs_f64(), peak as f64 / 1048576.0);
    println!("same as single-chunk parse: {}", if split == whole { "yes" } else { "NO" });
}

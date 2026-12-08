//! Replays recorded receive patterns through the ZMTP framed reader and reports
//! how much heap the receive path keeps alive.
//!
//! ```sh
//! cargo run --release --features bench-internals --example recv_replay
//! ```
#![allow(unsafe_code)]

use std::alloc::{GlobalAlloc, Layout, System};
use std::io;
use std::pin::Pin;
use std::sync::atomic::{AtomicUsize, Ordering::Relaxed};
use std::sync::Arc;
use std::task::{Context, Poll};

use bytes::Bytes;
use futures::{AsyncRead, Stream};
use zeromq::__bench::{zmq_framed_read, Message};

struct CountingAlloc;
static LIVE: AtomicUsize = AtomicUsize::new(0);
static PEAK: AtomicUsize = AtomicUsize::new(0);

fn track_grow(n: usize) {
    let now = LIVE.fetch_add(n, Relaxed) + n;
    PEAK.fetch_max(now, Relaxed);
}

unsafe impl GlobalAlloc for CountingAlloc {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        let p = System.alloc(layout);
        if !p.is_null() {
            track_grow(layout.size());
        }
        p
    }
    unsafe fn dealloc(&self, p: *mut u8, layout: Layout) {
        System.dealloc(p, layout);
        LIVE.fetch_sub(layout.size(), Relaxed);
    }
    unsafe fn realloc(&self, p: *mut u8, layout: Layout, new_size: usize) -> *mut u8 {
        let q = System.realloc(p, layout, new_size);
        if !q.is_null() {
            if new_size >= layout.size() {
                track_grow(new_size - layout.size());
            } else {
                LIVE.fetch_sub(layout.size() - new_size, Relaxed);
            }
        }
        q
    }
}

#[global_allocator]
static GLOBAL: CountingAlloc = CountingAlloc;

/// Hands out recorded bytes, never crossing the next recorded read boundary.
struct Recorded {
    wire: Arc<Vec<u8>>,
    pos: usize,
    reads: Vec<usize>,
    next: usize,
}

impl AsyncRead for Recorded {
    fn poll_read(
        mut self: Pin<&mut Self>,
        _cx: &mut Context<'_>,
        buf: &mut [u8],
    ) -> Poll<io::Result<usize>> {
        let this = &mut *self;
        while this.next < this.reads.len() && this.reads[this.next] <= this.pos {
            this.next += 1;
        }
        let end = this.reads.get(this.next).copied().unwrap_or(this.wire.len());
        let n = buf.len().min(end - this.pos);
        buf[..n].copy_from_slice(&this.wire[this.pos..this.pos + n]);
        this.pos += n;
        Poll::Ready(Ok(n))
    }
}

fn greeting() -> Vec<u8> {
    let mut g = vec![0u8; 64];
    g[0] = 0xff;
    g[9] = 0x7f;
    g[10] = 3;
    g[11] = 0;
    g[12..16].copy_from_slice(b"NULL");
    g
}

fn frame(w: &mut Vec<u8>, flags: u8, body: &[u8]) {
    if body.len() > 255 {
        w.push(flags | 2);
        w.extend_from_slice(&(body.len() as u64).to_be_bytes());
    } else {
        w.push(flags);
        w.push(body.len() as u8);
    }
    w.extend_from_slice(body);
}

fn ready(w: &mut Vec<u8>, socket: &str, identity: &[u8]) {
    let mut body = vec![5];
    body.extend_from_slice(b"READY");
    for (k, v) in [("Socket-Type", socket.as_bytes()), ("Identity", identity)] {
        if v.is_empty() {
            continue;
        }
        body.push(k.len() as u8);
        body.extend_from_slice(k.as_bytes());
        body.extend_from_slice(&(v.len() as u32).to_be_bytes());
        body.extend_from_slice(v);
    }
    frame(w, 4, &body);
}

fn poll_all<F: FnMut(Message)>(reader: Recorded, mut on: F) -> Option<String> {
    let mut framed = zmq_framed_read(reader);
    let waker = futures::task::noop_waker();
    let mut cx = Context::from_waker(&waker);
    loop {
        match Pin::new(&mut framed).poll_next(&mut cx) {
            Poll::Ready(Some(Ok(m))) => on(m),
            Poll::Ready(Some(Err(e))) => return Some(e.to_string()),
            Poll::Ready(None) => return None,
            Poll::Pending => return Some("pending".into()),
        }
    }
}

fn mib(n: usize) -> f64 {
    n as f64 / (1024.0 * 1024.0)
}

fn main() {
    // 1. A ROUTER-style peer table: 200 peers, each sends its greeting in the
    //    usual signature / major / remainder steps, then READY, then one request.
    let peers = 200;
    let mut identities: Vec<Bytes> = Vec::with_capacity(peers);
    let before = LIVE.load(Relaxed);
    for i in 0..peers {
        let mut w = greeting();
        let id = format!("worker-{:04}", i);
        ready(&mut w, "DEALER", id.as_bytes());
        let ready_end = w.len();
        frame(&mut w, 0, b"hello");
        let reads = vec![10, 11, 64, ready_end];
        poll_all(Recorded { wire: Arc::new(w), pos: 0, reads, next: 0 }, |m| {
            if let Message::Command(c) = m {
                if let Some(id) = c.properties.get("Identity") {
                    identities.push(id.clone());
                }
            }
        });
    }
    let kept = LIVE.load(Relaxed) - before;
    let id_bytes: usize = identities.iter().map(Bytes::len).sum();
    println!(
        "[peers] {} identities ({} bytes) keep {} bytes alive, {:.0} bytes per peer",
        identities.len(),
        id_bytes,
        kept,
        kept as f64 / peers as f64
    );
    drop(identities);

    // 2. A consumer that keeps every message: one burst, then messages that
    //    trickle in one per read.
    let mut w = greeting();
    ready(&mut w, "PUSH", b"");
    let mut reads = vec![10, 11, 64, w.len()];
    let body = vec![0x5a; 300];
    for i in 0..2048 {
        frame(&mut w, 0, &body);
        if i >= 512 {
            reads.push(w.len());
        }
    }
    let wire = Arc::new(w);
    let mut kept_msgs = Vec::with_capacity(2048);
    let before = LIVE.load(Relaxed);
    poll_all(Recorded { wire: Arc::clone(&wire), pos: 0, reads, next: 0 }, |m| {
        if let Message::Message(m) = m {
            kept_msgs.push(m);
        }
    });
    let kept = LIVE.load(Relaxed) - before;
    let payload = kept_msgs.len() * body.len();
    println!(
        "[consumer] kept {} messages ({:.2} MiB payload), heap kept alive {:.2} MiB ({:.1}x)",
        kept_msgs.len(),
        mib(payload),
        mib(kept),
        kept as f64 / payload as f64
    );
    drop(kept_msgs);

    // 3. Peers whose next frame header announces an enormous length, send a few
    //    kilobytes, then disconnect. The reader must end in an error while the
    //    heap peak stays tiny instead of booking the announced length.
    for (label, announced) in [
        ("16 GiB", 16_u64 << 30),
        ("1 TiB", 1_u64 << 40),
        ("2^62", 1_u64 << 62),
    ] {
        let mut w = greeting();
        ready(&mut w, "PUSH", b"");
        w.push(2);
        w.extend_from_slice(&announced.to_be_bytes());
        w.extend_from_slice(&[0x11; 4096]);
        let base = LIVE.load(Relaxed);
        PEAK.store(base, Relaxed);
        let wire = Arc::new(w);
        let outcome = poll_all(
            Recorded { wire: Arc::clone(&wire), pos: 0, reads: vec![10, 11, 64], next: 0 },
            |_| {},
        );
        let peak = PEAK.load(Relaxed) - base;
        println!(
            "[stalled peer] header announces {label}, 4 KiB received, heap peak {:.2} MiB, outcome: {}",
            mib(peak),
            outcome.unwrap_or_else(|| "closed".into())
        );
        assert!(peak < 1024 * 1024, "stalled frame booked more than 1 MiB");
        assert!(outcome.is_some(), "a truncated frame must report an error");
    }

    // 4. Large frames (1-3 MiB) that the caller keeps. The retained heap should
    //    track the payload closely: the streamed frame shares its own exact-fit
    //    allocation instead of pinning a much larger scratch buffer.
    let mut w = greeting();
    ready(&mut w, "PUSH", b"");
    let sizes = [1024 * 1024, 2 * 1024 * 1024, 3 * 1024 * 1024];
    let mut payload = 0usize;
    for size in sizes {
        let body = vec![0x33_u8; size];
        payload += body.len();
        frame(&mut w, 0, &body);
    }
    let base = LIVE.load(Relaxed);
    PEAK.store(base, Relaxed);
    let wire = Arc::new(w);
    let mut kept_large = Vec::new();
    poll_all(
        Recorded { wire: Arc::clone(&wire), pos: 0, reads: vec![10, 11, 64], next: 0 },
        |m| {
            if let Message::Message(m) = m {
                kept_large.push(m);
            }
        },
    );
    let kept = LIVE.load(Relaxed) - base;
    let peak = PEAK.load(Relaxed) - base;
    println!(
        "[large frames] {:.2} MiB payload retained, heap kept {:.2} MiB ({:.1}x), peak overhead {:.1}%",
        mib(payload),
        mib(kept),
        kept as f64 / payload as f64,
        (peak as f64 / payload as f64 - 1.0) * 100.0
    );
    drop(kept_large);
}

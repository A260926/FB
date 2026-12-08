//! Replays generated `multipart/form-data` uploads through the parser.
//!
//! cargo run --release --example replay -- split [forms]
//!     Every form is parsed once from a single chunk, then replayed through a
//!     network-style stream (random segment sizes up to 512 bytes, the stream is not ready
//!     between segments) and the fields are compared.
//!
//! cargo run --release --example replay -- big [MiB]
//!     One large file field read with `Field::chunk()` from a local-file-style
//!     stream (64 KiB reads, always ready); prints the peak heap in use.

use std::alloc::{GlobalAlloc, Layout, System};
use std::pin::Pin;
use std::sync::atomic::{AtomicUsize, Ordering};
use std::task::{Context, Poll};

use bytes::Bytes;
use futures_util::stream::Stream;
use multer::Multipart;

struct Counting;

static CURRENT: AtomicUsize = AtomicUsize::new(0);
static PEAK: AtomicUsize = AtomicUsize::new(0);

unsafe impl GlobalAlloc for Counting {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        let p = System.alloc(layout);
        if !p.is_null() {
            let now = CURRENT.fetch_add(layout.size(), Ordering::Relaxed) + layout.size();
            PEAK.fetch_max(now, Ordering::Relaxed);
        }
        p
    }

    unsafe fn dealloc(&self, ptr: *mut u8, layout: Layout) {
        System.dealloc(ptr, layout);
        CURRENT.fetch_sub(layout.size(), Ordering::Relaxed);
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

    fn below(&mut self, n: u64) -> u64 {
        self.next() % n
    }
}

#[derive(Debug, PartialEq)]
struct Part {
    name: Option<String>,
    file_name: Option<String>,
    data: Vec<u8>,
}

fn boundary(rng: &mut Rng) -> String {
    const ALNUM: &[u8] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
    let mut b = String::from(if rng.below(2) == 0 {
        "----WebKitFormBoundary"
    } else {
        "------------------------"
    });
    for _ in 0..16 {
        b.push(ALNUM[rng.below(ALNUM.len() as u64) as usize] as char);
    }
    b
}

fn text_value(rng: &mut Rng) -> Vec<u8> {
    let words = ["order", "note", "ship to", "Zone 4", "fragile", "#1182", "ok", "–"];
    let mut v = Vec::new();
    for _ in 0..(1 + rng.below(12)) {
        for _ in 0..(1 + rng.below(8)) {
            v.extend_from_slice(words[rng.below(words.len() as u64) as usize].as_bytes());
            v.push(b' ');
        }
        v.extend_from_slice(b"\r\n");
    }
    if rng.below(3) == 0 {
        v.truncate(v.len() - 2);
    }
    v
}

fn file_value(rng: &mut Rng) -> Vec<u8> {
    let len = 200 + rng.below(6000) as usize;
    (0..len).map(|_| rng.next() as u8).collect()
}

fn build_form(seed: u64) -> (String, Vec<u8>, Vec<Part>) {
    let mut rng = Rng(seed.wrapping_mul(0x9E37_79B9_7F4A_7C15) | 1);
    let b = boundary(&mut rng);
    let mut body = Vec::new();
    let mut parts = Vec::new();
    for i in 0..(2 + rng.below(3)) {
        let name = format!("f{}", i);
        let (file_name, data) = if rng.below(2) == 0 {
            (None, text_value(&mut rng))
        } else {
            (Some(format!("scan_{}.bin", i)), file_value(&mut rng))
        };
        body.extend_from_slice(format!("--{}\r\n", b).as_bytes());
        match &file_name {
            Some(f) => body.extend_from_slice(
                format!(
                    "Content-Disposition: form-data; name=\"{}\"; filename=\"{}\"\r\nContent-Type: application/octet-stream\r\n\r\n",
                    name, f
                )
                .as_bytes(),
            ),
            None => body.extend_from_slice(format!("Content-Disposition: form-data; name=\"{}\"\r\n\r\n", name).as_bytes()),
        }
        body.extend_from_slice(&data);
        body.extend_from_slice(b"\r\n");
        parts.push(Part {
            name: Some(name),
            file_name,
            data,
        });
    }
    body.extend_from_slice(format!("--{}--\r\n", b).as_bytes());
    (b, body, parts)
}

/// Segments with the stream returning `Pending` before each one, like a socket.
struct Network {
    segs: Vec<Bytes>,
    next: usize,
    ready: bool,
}

impl Stream for Network {
    type Item = Result<Bytes, std::io::Error>;

    fn poll_next(mut self: Pin<&mut Self>, cx: &mut Context<'_>) -> Poll<Option<Self::Item>> {
        if self.next == self.segs.len() {
            return Poll::Ready(None);
        }
        if !self.ready {
            self.ready = true;
            cx.waker().wake_by_ref();
            return Poll::Pending;
        }
        self.ready = false;
        let s = self.segs[self.next].clone();
        self.next += 1;
        Poll::Ready(Some(Ok(s)))
    }
}

async fn collect<S>(stream: S, boundary: &str) -> multer::Result<Vec<Part>>
where
    S: Stream<Item = Result<Bytes, std::io::Error>> + Send + 'static,
{
    let mut m = Multipart::new(stream, boundary);
    let mut out = Vec::new();
    while let Some(mut field) = m.next_field().await? {
        let mut p = Part {
            name: field.name().map(str::to_owned),
            file_name: field.file_name().map(str::to_owned),
            data: Vec::new(),
        };
        while let Some(c) = field.chunk().await? {
            p.data.extend_from_slice(&c);
        }
        out.push(p);
    }
    Ok(out)
}

async fn split(forms: u64) {
    let mut replays = 0;
    let mut differ = 0;
    let mut errors = 0;
    let mut forms_hit = 0;
    for seed in 1..=forms {
        let (b, body, _) = build_form(seed);
        let whole = collect(futures_util::stream::iter(vec![Ok(Bytes::from(body.clone()))]), &b)
            .await
            .expect("single-chunk parse");
        let mut rng = Rng(seed * 7919 + 1);
        let mut hit = false;
        for _ in 0..10 {
            let mut segs = Vec::new();
            let mut pos = 0;
            while pos < body.len() {
                let n = (1 + rng.below(512) as usize).min(body.len() - pos);
                segs.push(Bytes::copy_from_slice(&body[pos..pos + n]));
                pos += n;
            }
            replays += 1;
            match collect(Network { segs, next: 0, ready: false }, &b).await {
                Ok(parts) if parts == whole => {}
                Ok(_) => {
                    differ += 1;
                    hit = true;
                }
                Err(_) => {
                    errors += 1;
                    hit = true;
                }
            }
        }
        if hit {
            forms_hit += 1;
        }
    }
    println!("mode: split");
    println!("forms: {}, network replays: {}", forms, replays);
    println!(
        "replays differing from single-chunk parse: {} (fields differ {}, parse error {}), forms affected: {}",
        differ + errors,
        differ,
        errors,
        forms_hit
    );
}

async fn big(mib: usize) {
    const READ: usize = 64 * 1024;
    let b = "------------------------d74496d66958873e";
    let head = format!(
        "--{}\r\nContent-Disposition: form-data; name=\"archive\"; filename=\"dump.tar\"\r\nContent-Type: application/x-tar\r\n\r\n",
        b
    );
    let tail = format!("\r\n--{}--\r\n", b);
    let total = mib * 1024 * 1024;
    let mut rng = Rng(42);
    let mut sent = 0usize;
    let mut stage = 0;
    let stream = futures_util::stream::poll_fn(move |_| {
        let item = match stage {
            0 => {
                stage = 1;
                Some(Bytes::from(head.clone()))
            }
            1 => {
                let n = READ.min(total - sent);
                let v: Vec<u8> = (0..n).map(|_| rng.next() as u8 | 1).collect();
                sent += n;
                if sent == total {
                    stage = 2;
                }
                Some(Bytes::from(v))
            }
            2 => {
                stage = 3;
                Some(Bytes::from(tail.clone()))
            }
            _ => None,
        };
        Poll::Ready(item.map(Ok::<_, std::io::Error>))
    });

    let base = CURRENT.load(Ordering::Relaxed);
    PEAK.store(base, Ordering::Relaxed);
    let start = std::time::Instant::now();
    let mut m = Multipart::new(stream, b);
    let mut got = 0usize;
    while let Some(mut field) = m.next_field().await.expect("next_field") {
        while let Some(c) = field.chunk().await.expect("chunk") {
            got += c.len();
        }
    }
    let peak = PEAK.load(Ordering::Relaxed) - base;
    println!("mode: big");
    println!("file field: {} MiB, bytes read: {}", mib, got);
    println!(
        "peak heap above baseline: {:.2} MiB, elapsed: {} ms",
        peak as f64 / 1048576.0,
        start.elapsed().as_millis()
    );
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let rt = tokio::runtime::Builder::new_current_thread().build().unwrap();
    match args.get(1).map(String::as_str) {
        Some("split") => rt.block_on(split(args.get(2).and_then(|s| s.parse().ok()).unwrap_or(40))),
        Some("big") => rt.block_on(big(args.get(2).and_then(|s| s.parse().ok()).unwrap_or(32))),
        _ => {
            eprintln!("usage: replay split [forms] | replay big [MiB]");
            std::process::exit(2);
        }
    }
}

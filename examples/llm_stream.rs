//! Replays a recorded-style LLM gateway stream through `WebSocket::read`.
//!
//! Every answer is one fragmented text message whose continuation frames carry
//! a single token each (a few bytes, cut at byte level, so a multi-byte
//! character can be spread over several frames). Some frames are larger
//! (code-block flushes), there is an occasional binary attachment, and the
//! peer pings in the middle of answers.
//!
//! Usage:
//!   cargo run --release --example llm_stream -- <client|server> <max_read> [seed]
//!
//! `client`: we are the client and read unmasked frames sent by the gateway.
//! `server`: we are the server and read masked frames sent by a client.
//! `max_read`: every `read()` on the socket returns 1..=max_read bytes
//!             (0 = the whole recording in one read).

use std::{
    alloc::{GlobalAlloc, Layout, System},
    io::{self, Read, Write},
    sync::atomic::{AtomicUsize, Ordering},
};

use tungstenite::{protocol::Role, Message, WebSocket};

struct Counting;

static CUR: AtomicUsize = AtomicUsize::new(0);
static PEAK: AtomicUsize = AtomicUsize::new(0);

fn bump(add: usize) {
    let now = CUR.fetch_add(add, Ordering::Relaxed) + add;
    PEAK.fetch_max(now, Ordering::Relaxed);
}

unsafe impl GlobalAlloc for Counting {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 {
        let p = System.alloc(l);
        if !p.is_null() {
            bump(l.size());
        }
        p
    }
    unsafe fn dealloc(&self, p: *mut u8, l: Layout) {
        System.dealloc(p, l);
        CUR.fetch_sub(l.size(), Ordering::Relaxed);
    }
    unsafe fn realloc(&self, p: *mut u8, l: Layout, new: usize) -> *mut u8 {
        let q = System.realloc(p, l, new);
        if !q.is_null() {
            if new >= l.size() {
                bump(new - l.size());
            } else {
                CUR.fetch_sub(l.size() - new, Ordering::Relaxed);
            }
        }
        q
    }
}

#[global_allocator]
static A: Counting = Counting;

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

const WORDS: &[&str] = &[
    "the ",
    "model ",
    "returns ",
    "tool_call ",
    "{\"city\": ",
    "\"上海\"",
    "，",
    "温度",
    "是 ",
    "23℃ ",
    "🌤️ ",
    "明天",
    "有雨 ",
    "☔ ",
    "代码如下：\n",
    "fn main() ",
    "{ }\n",
    "😀",
    "🚀 ",
    "naïve ",
    "café ",
    "𝔘𝔫𝔦𝔠𝔬𝔡𝔢 ",
    "日本語の",
    "テキスト ",
    "한국어 ",
    "ok. ",
];

const CODE_WORDS: &[&str] = &[
    "    ",
    "let ",
    "x",
    " = ",
    "vec![",
    "1, 2, 3",
    "];\n",
    "// 计算",
    "总和",
    "并返回\n",
    "for ",
    "item ",
    "in ",
    "items ",
    "{\n",
    "}\n",
    "println!(\"结果：{}\", ",
    "sum);\n",
    "fn ",
    "处理(",
    "输入: &str",
    ") -> ",
    "Option<u32> ",
    "/* 注释 */ ",
    "é",
    "ß ",
];

fn answer(rng: &mut Rng, target: usize) -> String {
    words(rng, target, WORDS)
}

fn words(rng: &mut Rng, target: usize, vocab: &[&str]) -> String {
    let mut s = String::new();
    while s.len() < target {
        s.push_str(vocab[rng.range(0, vocab.len() - 1)]);
    }
    s
}

fn frame(out: &mut Vec<u8>, fin: bool, opcode: u8, payload: &[u8], masked: bool, rng: &mut Rng) {
    out.push(if fin { 0x80 } else { 0 } | opcode);
    let m = if masked { 0x80 } else { 0 };
    let n = payload.len();
    if n < 126 {
        out.push(m | n as u8);
    } else if n <= 0xFFFF {
        out.push(m | 126);
        out.extend_from_slice(&(n as u16).to_be_bytes());
    } else {
        out.push(m | 127);
        out.extend_from_slice(&(n as u64).to_be_bytes());
    }
    if masked {
        let key = (rng.next() as u32).to_be_bytes();
        out.extend_from_slice(&key);
        out.extend(payload.iter().enumerate().map(|(i, b)| b ^ key[i & 3]));
    } else {
        out.extend_from_slice(payload);
    }
}

/// Fragment boundaries: usually a token of 1-4 characters, now and then a
/// byte-level token that cuts a multi-byte character, and rarely a large flush.
fn cuts(text: &str, rng: &mut Rng) -> Vec<usize> {
    let mut out = Vec::new();
    let mut chars = text.char_indices().peekable();
    let mut in_token = 0;
    let mut token_len = rng.range(1, 4);
    let mut flush = 0usize;
    while let Some((pos, ch)) = chars.next() {
        let w = ch.len_utf8();
        if flush == 0 && rng.range(0, 300) == 0 {
            flush = rng.range(126, 3000);
        }
        if flush > 0 {
            flush = flush.saturating_sub(w);
            if flush == 0 {
                out.push(pos + w);
                in_token = 0;
            }
            continue;
        }
        if w > 1 && rng.range(0, 40) == 0 {
            let a = rng.range(1, w - 1);
            out.push(pos + a);
            if w == 4 && a < 3 && rng.range(0, 30) == 0 {
                out.push(pos + rng.range(a + 1, 3));
            }
        }
        in_token += 1;
        if in_token >= token_len {
            out.push(pos + w);
            in_token = 0;
            token_len = rng.range(1, 4);
        }
    }
    if out.last() != Some(&text.len()) {
        out.push(text.len());
    }
    out
}

fn push_answer(out: &mut Vec<u8>, exp: &mut Vec<Message>, text: &str, masked: bool, rng: &mut Rng) {
    let b = text.as_bytes();
    let mut i = 0;
    let mut first = true;
    let mut since_ping = 0;
    for j in cuts(text, rng) {
        let fin = j == b.len();
        frame(out, fin, if first { 0x1 } else { 0x0 }, &b[i..j], masked, rng);
        first = false;
        i = j;
        since_ping += 1;
        if !fin && since_ping > 400 && rng.range(0, 200) == 0 {
            let p = vec![b'p'; rng.range(0, 16)];
            frame(out, true, 0x9, &p, masked, rng);
            exp.push(Message::Ping(p.into()));
            since_ping = 0;
        }
    }
    exp.push(Message::text(text));
}

struct Feed {
    data: Vec<u8>,
    pos: usize,
    max_read: usize,
    rng: Rng,
}

impl Read for Feed {
    fn read(&mut self, buf: &mut [u8]) -> io::Result<usize> {
        let left = self.data.len() - self.pos;
        let mut n = if self.max_read == 0 { left } else { self.rng.range(1, self.max_read) };
        n = n.min(left).min(buf.len());
        buf[..n].copy_from_slice(&self.data[self.pos..self.pos + n]);
        self.pos += n;
        Ok(n)
    }
}

impl Write for Feed {
    fn write(&mut self, buf: &[u8]) -> io::Result<usize> {
        Ok(buf.len())
    }
    fn flush(&mut self) -> io::Result<()> {
        Ok(())
    }
}

fn replay(
    wire: Vec<u8>,
    expected: &[Message],
    role: Role,
    max_read: usize,
    seed: u64,
) -> (usize, Option<String>, usize) {
    let feed = Feed { data: wire, pos: 0, max_read, rng: Rng(seed.wrapping_mul(31) | 1) };
    let base = CUR.load(Ordering::Relaxed);
    PEAK.store(base, Ordering::Relaxed);
    let mut ws = WebSocket::from_raw_socket(feed, role, None);
    let mut got = 0;
    let mut problem = None;
    for (idx, want) in expected.iter().enumerate() {
        match ws.read() {
            Ok(msg) if &msg == want => got += 1,
            Ok(msg) => {
                problem = Some(format!(
                    "message #{idx}: got {} of {} bytes, expected {} of {} bytes",
                    kind(&msg),
                    msg.len(),
                    kind(want),
                    want.len()
                ));
                break;
            }
            Err(e) => {
                problem = Some(format!("message #{idx}: error: {e}"));
                break;
            }
        }
    }
    let peak = PEAK.load(Ordering::Relaxed) - base;
    (got, problem, peak)
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let role = args.get(1).map(String::as_str).unwrap_or("client");
    let max_read: usize = args.get(2).and_then(|s| s.parse().ok()).unwrap_or(0);
    let seed: u64 = args.get(3).and_then(|s| s.parse().ok()).unwrap_or(7);
    let (our_role, masked) = match role {
        "client" => (Role::Client, false),
        "server" => (Role::Server, true),
        _ => panic!("role must be client or server"),
    };
    println!("role: {role}  max_read: {max_read}  seed: {seed}");

    // Phase 1: a conversation of short answers, an attachment and pings.
    let mut rng = Rng(0x9E37_79B9_7F4A_7C15 ^ seed);
    let mut wire = Vec::new();
    let mut expected = Vec::new();
    for k in 0..40 {
        let target = rng.range(200, 6000);
        let text = answer(&mut rng, target);
        push_answer(&mut wire, &mut expected, &text, masked, &mut rng);
        if k % 13 == 5 {
            let att: Vec<u8> = (0..rng.range(100, 70_000)).map(|_| rng.next() as u8).collect();
            frame(&mut wire, true, 0x2, &att, masked, &mut rng);
            expected.push(Message::Binary(att.into()));
        }
    }
    let (got, problem, _) = replay(wire, &expected, our_role, max_read, seed);
    println!("[conversation] messages identical to what was sent: {got}/{}", expected.len());
    if let Some(p) = problem {
        println!("[conversation] first problem: {p}");
    }

    // Phase 2: one long code-generation answer.
    let big = words(&mut rng, 1 << 20, CODE_WORDS);
    let big_len = big.len();
    let mut wire = Vec::new();
    let mut expected = Vec::new();
    push_answer(&mut wire, &mut expected, &big, masked, &mut rng);
    drop(big);
    let frames = wire.len();
    let (got, problem, peak) = replay(wire, &expected, our_role, max_read, seed);
    println!(
        "[long answer] {big_len} bytes, {frames} bytes on the wire, identical: {}",
        if got == expected.len() { "yes" } else { "no" }
    );
    if let Some(p) = problem {
        println!("[long answer] first problem: {p}");
    }
    println!(
        "[long answer] peak heap while reading: {peak} bytes ({:.2}x the answer)",
        peak as f64 / big_len as f64
    );
}

fn kind(m: &Message) -> &'static str {
    match m {
        Message::Text(_) => "text",
        Message::Binary(_) => "binary",
        Message::Ping(_) => "ping",
        Message::Pong(_) => "pong",
        Message::Close(_) => "close",
        Message::Frame(_) => "frame",
    }
}

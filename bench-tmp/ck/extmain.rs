//! Extended differential and budget tests for the offline IrcCodec harness.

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
    fn pick<'a>(&mut self, items: &[&'a str]) -> &'a str {
        items[self.below(items.len())]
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

fn expected_of(data: &[u8]) -> Vec<Result<Message, String>> {
    data.split_inclusive(|b| *b == b'\n')
        .map(|l| match std::str::from_utf8(l) {
            Ok(s) => s.parse::<Message>().map_err(|e| e.to_string()),
            Err(e) => Err(e.to_string()),
        })
        .collect()
}

fn check(label: &str, data: &[u8], max_read: usize, seed: u64) -> bool {
    let expected = expected_of(data);
    let (got, allocs, bytes) = decode_all(data, max_read, seed);
    let mut differ = 0;
    for i in 0..expected.len().max(got.len()) {
        let ok = match (got.get(i), expected.get(i)) {
            (Some(Ok(a)), Some(Ok(b))) => a == b,
            (Some(Err(_)), Some(Err(_))) => true,
            _ => false,
        };
        if !ok {
            differ += 1;
            if differ == 1 {
                println!("  {}: first diff line {}: got={:?} expected={:?}", label, i + 1, got.get(i), expected.get(i));
            }
        }
    }
    let ratio = bytes as f64 / data.len() as f64;
    println!(
        "  {:<24} bytes={:<7} lines={:<6} differ={} ratio={:.3} allocs={}",
        label,
        data.len(),
        expected.len(),
        differ,
        ratio,
        allocs
    );
    differ == 0
}

fn gen_capture_like(rng: &mut Rng, lines: usize) -> Vec<u8> {
    let words = ["ok", "ship it", "lgtm", "rollback?", "CI 挂了", "日志在这", "αβγ", "👍", "deploying", "v1.4.2", "nope"];
    let tag_keys = ["msgid", "time", "account", "batch", "+draft/react", "+draft/reply", "+typing", "+draft/channel-context", "label", "k"];
    let cmds = ["PRIVMSG", "NOTICE", "JOIN", "PART", "TAGMSG", "353", "001", "CAP", "BATCH", "PING", "QUIT", "MODE", "AUTHENTICATE", "UNKNOWN", "CHGHOST", "USERHOST"];
    let mut out = Vec::new();
    for _ in 0..lines {
        let mut line = String::new();
        let ntags = rng.below(9);
        if ntags > 0 || rng.below(4) == 0 {
            line.push('@');
            for i in 0..ntags {
                if i > 0 {
                    line.push(';');
                }
                let key = rng.pick(&tag_keys);
                line.push_str(key);
                if rng.below(4) != 0 {
                    line.push('=');
                    let n = rng.below(5);
                    for j in 0..n {
                        if j > 0 {
                            match rng.below(3) {
                                0 => line.push('\\'),
                                1 => line.push('\\'),
                                _ => line.push_str("\\s"),
                            }
                        }
                        line.push_str(rng.pick(&words));
                    }
                }
            }
            line.push(' ');
        }
        if rng.below(3) == 0 {
            line.push(':');
            line.push_str(rng.pick(&["bob!u@h.example.net", "irc.libera.chat", "eve!~eve@user/eve", "a!b@c"]));
            line.push(' ');
        }
        let cmd = rng.pick(&cmds);
        line.push_str(cmd);
        let nargs = rng.below(4);
        for _ in 0..nargs {
            line.push(' ');
            line.push_str(rng.pick(&["#中文", "#build-logs", "#x", "me", "=", "+o", "302", "multi"]));
        }
        if rng.below(3) != 0 {
            line.push_str(" :");
            line.push_str(rng.pick(&words));
            if rng.below(4) == 0 {
                line.push(' ');
                line.push_str(rng.pick(&words));
            }
        }
        line.push_str(if rng.below(4) == 0 { "\r\n" } else { "\n" });
        out.extend_from_slice(line.as_bytes());
        if rng.below(50) == 0 {
            // occasional malformed UTF-8 inside a tag value
            out.extend_from_slice(b"@x=\xff\xfe PRIVMSG #x :bad\r\n");
        }
    }
    out
}

fn main() {
    let mut all_ok = true;
    let mut rng = Rng(0x1234_5678_9abc_def0);
    let mut worst = 0.0f64;
    for case in 0..30 {
        let data = gen_capture_like(&mut rng, 500);
        let mut case_ok = true;
        for (max, seed) in [(1usize, 0x2545_f491_4f6c_dd1d), (64, 0x9e37_79b9_7f4a_7c15), (1500, 0xdead_beef_cafe_f00d)] {
            let ok = check(&format!("case{} max={}", case, max), &data, max, seed);
            case_ok &= ok;
            let (_, _, bytes) = decode_all(&data, max, seed);
            worst = worst.max(bytes as f64 / data.len() as f64);
        }
        all_ok &= case_ok;
        if !case_ok {
            std::fs::write(format!("failed_case_{}.irc", case), &data).unwrap();
        }
    }
    println!("all differential cases ok: {}   worst ratio: {:.3}", all_ok, worst);
}

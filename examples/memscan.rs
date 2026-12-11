//! A small scanning tool built on `memchr::memmem`.
//!
//! Usage:
//!
//!     memscan --demo
//!     memscan [--per-record] [--hex] FILE NEEDLE...
//!
//! `--demo` builds a few synthetic data sets in memory (prose and service
//! logs, JSON event records, a genome-like sequence with telomeres and
//! microsatellites, and satellite repeat arrays) and reports the scanning
//! throughput for each of them.
//!
//! With a FILE, every NEEDLE is searched for in the whole file with
//! `Finder::find_iter`, or, with `--per-record`, in every newline separated
//! record of the file with `memmem::find`. With `--hex`, needles are given
//! as hex strings.

use std::time::{Duration, Instant};

use memchr::memmem;

struct Rng(u64);

impl Rng {
    fn next(&mut self) -> u64 {
        let mut x = self.0;
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
        self.0 = x;
        x
    }

    fn below(&mut self, n: usize) -> usize {
        (self.next() % n as u64) as usize
    }

    fn range(&mut self, lo: usize, hi: usize) -> usize {
        lo + self.below(hi - lo + 1)
    }

    fn pick<'a, T>(&mut self, xs: &'a [T]) -> &'a T {
        &xs[self.below(xs.len())]
    }
}

const WORDS: &[&str] = &[
    "the", "of", "and", "to", "in", "is", "that", "for", "it", "as", "was",
    "with", "be", "by", "on", "not", "this", "are", "or", "from", "at",
    "which", "but", "have", "an", "they", "you", "were", "there", "would",
    "their", "been", "has", "when", "will", "more", "if", "out", "so",
    "said", "what", "up", "about", "into", "than", "them", "can", "only",
    "other", "new", "some", "could", "time", "these", "may", "then", "first",
    "any", "now", "such", "like", "over", "even", "most", "made", "after",
    "also", "many", "before", "must", "through", "back", "years", "where",
    "much", "way", "well", "down", "should", "because", "each", "just",
    "those", "people", "how", "little", "state", "good", "very", "make",
    "world", "still", "own", "see", "work", "long", "get", "here", "between",
    "both", "life", "being", "under", "never", "day", "same", "another",
    "know", "while", "last", "might", "great", "old", "year", "off", "come",
    "since", "against", "go", "came", "right", "used", "take", "three",
    "request", "upstream", "connection", "timeout", "worker", "cache",
    "replica", "shard", "retry", "queue", "handler", "session", "payload",
];

fn prose(rng: &mut Rng, size: usize) -> Vec<u8> {
    let mut out = Vec::with_capacity(size + 256);
    while out.len() < size {
        if rng.below(100) < 8 {
            out.extend_from_slice(
                format!(
                    "2026-12-{:02} {:02}:{:02}:{:02}.{:03} INFO worker-{} ",
                    rng.range(1, 28),
                    rng.range(0, 23),
                    rng.range(0, 59),
                    rng.range(0, 59),
                    rng.range(0, 999),
                    rng.range(1, 64)
                )
                .as_bytes(),
            );
        }
        let n = rng.range(5, 14);
        for i in 0..n {
            if i > 0 {
                out.push(b' ');
            }
            out.extend_from_slice(rng.pick(WORDS).as_bytes());
        }
        out.extend_from_slice(if rng.below(10) < 3 { b".\n" } else { b" " });
    }
    out.truncate(size);
    out
}

fn records(rng: &mut Rng, size: usize) -> Vec<u8> {
    let levels = ["INFO", "INFO", "WARN", "ERROR", "DEBUG"];
    let mut out = Vec::with_capacity(size + 8192);
    while out.len() < size {
        let mut msg = String::new();
        let words = rng.range(30, 600);
        for i in 0..words {
            if i > 0 {
                msg.push(' ');
            }
            msg.push_str(rng.pick(WORDS));
        }
        out.extend_from_slice(
            format!(
                "{{\"ts\": \"2026-12-{:02}T{:02}:{:02}:{:02}.{:03}Z\", \
                 \"level\": \"{}\", \"req\": \"{:08x}\", \"msg\": \"{}\"}}\n",
                rng.range(1, 28),
                rng.range(0, 23),
                rng.range(0, 59),
                rng.range(0, 59),
                rng.range(0, 999),
                rng.pick(&levels),
                rng.next() as u32,
                msg
            )
            .as_bytes(),
        );
    }
    out
}

fn bases(rng: &mut Rng, out: &mut Vec<u8>, n: usize) {
    // Roughly 41% GC.
    for _ in 0..n {
        let r = rng.below(100);
        out.push(if r < 29 {
            b'A'
        } else if r < 58 {
            b'T'
        } else if r < 79 {
            b'G'
        } else {
            b'C'
        });
    }
}

fn repeat(out: &mut Vec<u8>, unit: &[u8], len: usize) {
    for i in 0..len {
        out.push(unit[i % unit.len()]);
    }
}

fn genome(rng: &mut Rng, contigs: usize, contig_len: usize) -> Vec<u8> {
    let micro: &[&[u8]] = &[b"GT", b"CA", b"TG", b"GATA", b"AAT", b"GGT"];
    let mut out = Vec::with_capacity(contigs * (contig_len + 1));
    for _ in 0..contigs {
        let start = out.len();
        let n = rng.range(3000, 12000);
        repeat(&mut out, b"TTAGGG", n);
        while out.len() - start < contig_len {
            let n = rng.range(20_000, 80_000);
            bases(rng, &mut out, n);
            let unit = *rng.pick(micro);
            let n = unit.len() * rng.range(15, 120);
            repeat(&mut out, unit, n);
        }
        out.truncate(start + contig_len);
        out.push(b'\n');
    }
    out
}

fn satellites(rng: &mut Rng, size: usize) -> Vec<u8> {
    let units: &[&[u8]] = &[b"GT", b"TG", b"TTAGGG", b"CA"];
    let mut out = Vec::with_capacity(size + 1);
    while out.len() < size {
        let unit = *rng.pick(units);
        let n = rng.range(100_000, 400_000);
        repeat(&mut out, unit, n);
    }
    out.truncate(size);
    out
}

fn dna(rng: &mut Rng, n: usize) -> Vec<u8> {
    let mut v = vec![];
    bases(rng, &mut v, n);
    v
}

fn probes(rng: &mut Rng) -> Vec<Vec<u8>> {
    let mut v = vec![];
    let mut p = vec![];
    repeat(&mut p, b"TTAGGG", 30);
    p.extend(dna(rng, 18));
    v.push(p);
    let mut p = vec![];
    repeat(&mut p, b"GT", 28);
    p.extend(dna(rng, 20));
    v.push(p);
    let mut p = dna(rng, 22);
    repeat(&mut p, b"TG", 26);
    v.push(p);
    let mut p = vec![];
    repeat(&mut p, b"CA", 24);
    p.extend(dna(rng, 24));
    v.push(p);
    v.push(dna(rng, 45));
    v.push(dna(rng, 52));
    v
}

fn scan_iter(hay: &[u8], needles: &[Vec<u8>]) -> (usize, Duration) {
    let start = Instant::now();
    let mut n = 0;
    for needle in needles {
        let finder = memmem::Finder::new(needle);
        n += finder.find_iter(hay).count();
    }
    (n, start.elapsed())
}

fn scan_records(hay: &[u8], needles: &[Vec<u8>]) -> (usize, Duration) {
    let start = Instant::now();
    let mut n = 0;
    for needle in needles {
        for rec in hay.split(|&b| b == b'\n') {
            if memmem::find(rec, needle).is_some() {
                n += 1;
            }
        }
    }
    (n, start.elapsed())
}

fn report(name: &str, hay: &[u8], needles: usize, r: (usize, Duration)) {
    let (n, d) = r;
    let total = (hay.len() * needles) as f64;
    println!(
        "{:<22} {:>8.1} MiB {:>4} needles {:>9} matches {:>10.2} ms {:>10.1} MiB/s",
        name,
        hay.len() as f64 / (1 << 20) as f64,
        needles,
        n,
        d.as_secs_f64() * 1e3,
        total / d.as_secs_f64() / (1 << 20) as f64
    );
}

fn best<F: FnMut() -> (usize, Duration)>(mut f: F) -> (usize, Duration) {
    let mut r = f();
    for _ in 0..2 {
        let x = f();
        if x.1 < r.1 {
            r = x;
        }
    }
    r
}

fn demo() {
    let mut rng = Rng(0x9E37_79B9_7F4A_7C15);
    let text = prose(&mut rng, 16 << 20);
    let text_needles: Vec<Vec<u8>> = vec![
        b"upstream".to_vec(),
        b"retry the handler".to_vec(),
        b"worker-17 ".to_vec(),
        b"connection timeout while the replica was still".to_vec(),
        b"session payload never came back from the shard queue".to_vec(),
        "\u{8fde}\u{63a5}\u{8d85}\u{65f6}".as_bytes().to_vec(),
    ];
    report("text find_iter", &text, text_needles.len(), best(|| scan_iter(&text, &text_needles)));

    let recs = records(&mut rng, 8 << 20);
    let rec_needles: Vec<Vec<u8>> = vec![
        b"\"level\": \"ERROR\"".to_vec(),
        b"connection timeout".to_vec(),
        b"retry".to_vec(),
        b"upstream session payload never came back".to_vec(),
        b"2026-12-11T10".to_vec(),
    ];
    report("records per-record", &recs, rec_needles.len(), best(|| scan_records(&recs, &rec_needles)));

    let g = genome(&mut rng, 8, 2 << 20);
    let ps = probes(&mut rng);
    report("genome probes", &g, ps.len(), best(|| scan_iter(&g, &ps)));

    let sat = satellites(&mut rng, 4 << 20);
    report("satellite arrays", &sat, ps.len(), best(|| scan_iter(&sat, &ps)));
}

fn unhex(s: &str) -> Vec<u8> {
    (0..s.len())
        .step_by(2)
        .map(|i| u8::from_str_radix(&s[i..i + 2], 16).expect("bad hex"))
        .collect()
}

fn main() {
    let mut per_record = false;
    let mut hex = false;
    let mut rest = vec![];
    for arg in std::env::args().skip(1) {
        match arg.as_str() {
            "--demo" => return demo(),
            "--per-record" => per_record = true,
            "--hex" => hex = true,
            _ => rest.push(arg),
        }
    }
    if rest.len() < 2 {
        eprintln!("usage: memscan --demo | memscan [--per-record] [--hex] FILE NEEDLE...");
        std::process::exit(2);
    }
    let hay = std::fs::read(&rest[0]).expect("read haystack");
    for arg in &rest[1..] {
        let needle = if hex { unhex(arg) } else { arg.as_bytes().to_vec() };
        let needles = vec![needle];
        let r = if per_record {
            scan_records(&hay, &needles)
        } else {
            scan_iter(&hay, &needles)
        };
        report(&String::from_utf8_lossy(arg.as_bytes()).chars().take(22).collect::<String>(), &hay, 1, r);
    }
}

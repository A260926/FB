//! Corpus ingest check: audits whether incoming documents are already in
//! NFC/NFKC, then normalizes the multilingual log stream for indexing.
//! Prints throughput per document family.
//!
//!     cargo run --release --example ingest_audit

extern crate unicode_normalization;

use std::time::Instant;
use unicode_normalization::{is_nfc, is_nfkc, UnicodeNormalization};

struct Rng(u64);
impl Rng {
    fn next(&mut self) -> u64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        self.0
    }
    fn below(&mut self, n: usize) -> usize {
        (self.next() % n as u64) as usize
    }
}

fn syllables(rng: &mut Rng, size: usize, consonants: (u32, u32), signs: &[u32]) -> String {
    let mut s = String::new();
    while s.len() < size {
        for _ in 0..(2 + rng.below(4)) {
            let c = consonants.0 + rng.below((consonants.1 - consonants.0) as usize) as u32;
            if let Some(ch) = std::char::from_u32(c) {
                s.push(ch);
            }
            if rng.below(3) > 0 {
                s.push(std::char::from_u32(signs[rng.below(signs.len())]).unwrap());
            }
        }
        s.push(if rng.below(15) == 0 { '\n' } else { ' ' });
    }
    s.nfc().collect()
}

fn words(rng: &mut Rng, size: usize, vocab: &[&str]) -> String {
    let mut s = String::new();
    while s.len() < size {
        s.push_str(vocab[rng.below(vocab.len())]);
        s.push(if rng.below(12) == 0 { '\n' } else { ' ' });
    }
    s
}

fn main() {
    let mut rng = Rng(0x1234_5678_9abc_def1);
    let size = 1 << 20;
    let families: Vec<(&str, String)> = vec![
        ("hindi news", syllables(&mut rng, size, (0x0915, 0x0939), &[0x093E, 0x093F, 0x0940, 0x0941, 0x0947, 0x094B, 0x094D])),
        ("tamil news", syllables(&mut rng, size, (0x0B95, 0x0BB9), &[0x0BBE, 0x0BBF, 0x0BC0, 0x0BC1, 0x0BC6, 0x0BCD])),
        ("bengali forum", syllables(&mut rng, size, (0x0995, 0x09B9), &[0x09BE, 0x09BF, 0x09C0, 0x09C1, 0x09CD])),
        ("english + phonetics", words(&mut rng, size, &["the", "vowel", "length", "x\u{304}", "is", "stressed", "\u{25B}\u{301}", "and", "measured"])),
        ("app logs", words(&mut rng, size, &["GET", "/api/v2/users", "status=200", "user=ok", "café", "東京", "서울", "Привет", "处理完成", "ﬁle"])),
    ];

    println!("{:<22} {:>12} {:>12}", "family", "audit MB/s", "nfc MB/s");
    for (name, doc) in &families {
        let mb = doc.len() as f64 / 1e6;
        let t = Instant::now();
        let mut flags = 0;
        for _ in 0..3 {
            flags += is_nfc(doc) as u32 + is_nfkc(doc) as u32;
        }
        let audit = 3.0 * mb / t.elapsed().as_secs_f64();
        let t = Instant::now();
        let mut out = 0usize;
        for _ in 0..3 {
            let s: String = doc.nfc().collect();
            out += s.len();
        }
        let norm = 3.0 * mb / t.elapsed().as_secs_f64();
        println!("{:<22} {:>12.1} {:>12.1}   (nfc/nfkc flags {}, {} bytes out)", name, audit, norm, flags, out);
    }
}

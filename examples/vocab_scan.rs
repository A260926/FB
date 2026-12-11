// Scan a block of text for every occurrence of every entry in a
// tokenizer-style vocabulary and report what the automaton costs.
//
//     cargo run --release --example vocab_scan
//
// The vocabulary mixes ordinary word pieces with the runs of indentation and
// separator characters that tokenizer vocabularies usually carry.

use std::time::Instant;

use aho_corasick::AhoCorasick;

struct Lcg(u64);

impl Lcg {
    fn next(&mut self) -> u64 {
        self.0 = self.0.wrapping_mul(6364136223846793005).wrapping_add(1442695040888963407);
        self.0 >> 33
    }
    fn below(&mut self, n: usize) -> usize {
        (self.next() % n as u64) as usize
    }
}

const PIECES: &[&str] = &[
    "th", "e", "an", "re", "on", "at", "en", "nd", "ti", "es", "or", "te",
    "of", "ed", "is", "it", "al", "ar", "st", "to", "nt", "ng", "se", "ha",
];
const FILLERS: &[u8] = b" \t-=#/";

fn main() {
    let mut rng = Lcg(42);
    let mut vocab: Vec<Vec<u8>> = Vec::new();
    while vocab.len() < 2000 {
        let n = 1 + rng.below(4);
        let w: String = (0..n).map(|_| PIECES[rng.below(PIECES.len())]).collect();
        vocab.push(w.into_bytes());
    }
    vocab.sort();
    vocab.dedup();
    for &c in FILLERS {
        for n in 1..=200 {
            vocab.push(vec![c; n]);
        }
    }

    let mut text = Vec::new();
    while text.len() < 100_000 {
        if rng.below(10) < 8 {
            text.extend_from_slice(&vocab[rng.below(vocab.len())]);
            text.push(b' ');
        } else {
            let c = FILLERS[rng.below(FILLERS.len())];
            text.extend(std::iter::repeat(c).take(2 + rng.below(150)));
            text.push(b'\n');
        }
    }

    let total_bytes: usize = vocab.iter().map(|p| p.len()).sum();
    let start = Instant::now();
    let ac = AhoCorasick::new(&vocab).unwrap();
    let built = start.elapsed();

    let start = Instant::now();
    let mut count = 0usize;
    for _ in ac.find_overlapping_iter(&text) {
        count += 1;
    }
    let searched = start.elapsed();

    println!("vocabulary entries : {}", vocab.len());
    println!("vocabulary bytes   : {}", total_bytes);
    println!("automaton kind     : {:?}", ac.kind());
    println!("automaton memory   : {} bytes", ac.memory_usage());
    println!("build time         : {:?}", built);
    println!("text bytes         : {}", text.len());
    println!("overlapping matches: {}", count);
    println!("search time        : {:?}", searched);
}

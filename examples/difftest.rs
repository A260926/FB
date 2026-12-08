extern crate xml;
use std::fs;
use xml::{Event, Parser, ParserError};

fn feed(input: &[u8], chunks: &[usize]) -> Vec<Result<Event, ParserError>> {
    let mut p = Parser::new();
    let mut pos = 0;
    for &n in chunks {
        let end = (pos + n).min(input.len());
        p.feed_bytes(&input[pos..end]);
        pos = end;
    }
    p.collect()
}

fn main() {
    let path = std::env::args().nth(1).unwrap();
    let input = fs::read(&path).unwrap();
    let whole = feed(&input, &[input.len()]);
    let mut failures = 0;
    // exhaustive chunk sizes 1..=64 and a set of larger ones
    let mut sizes: Vec<usize> = (1..=64).collect();
    sizes.extend([100, 257, 512, 1000, 4096, 8192, 65536]);
    for &n in &sizes {
        let chunks: Vec<usize> = std::iter::repeat(n).take(input.len() / n + 2).collect();
        let ev = feed(&input, &chunks);
        if ev != whole {
            eprintln!("MISMATCH chunk={} ({} vs {} events)", n, whole.len(), ev.len());
            print_diff(&whole, &ev);
            failures += 1;
        }
    }
    // xorshift random splits with several seeds
    for seed in 1u64..=8 {
        let mut rng = seed;
        let mut chunks = Vec::new();
        let mut total = 0;
        while total < input.len() {
            rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
            let n = 1 + (rng % 64) as usize;
            chunks.push(n); total += n;
        }
        let ev = feed(&input, &chunks);
        if ev != whole {
            eprintln!("MISMATCH random seed={}", seed);
            print_diff(&whole, &ev);
            failures += 1;
        }
    }
    // feed_str equivalence
    if let Ok(s) = std::str::from_utf8(&input) {
        let mut p = Parser::new();
        p.feed_str(s);
        let via_str: Vec<_> = p.collect();
        if via_str != whole { eprintln!("MISMATCH feed_str"); failures += 1; }
    }
    if failures == 0 {
        println!("{}: OK ({} events)", path, whole.len());
    } else {
        eprintln!("{}: {} FAILURES", path, failures);
        std::process::exit(1);
    }
}

fn print_diff(a: &[Result<Event, ParserError>], b: &[Result<Event, ParserError>]) {
    for (i, (x, y)) in a.iter().zip(b.iter()).enumerate() {
        if x != y {
            eprintln!("  first diff at {}:\n    whole: {:?}\n    split: {:?}", i, x, y);
            return;
        }
    }
    if a.len() != b.len() {
        eprintln!("  length differs: {} vs {}, first extra: {:?}",
            a.len(), b.len(), a.get(b.len().min(a.len()).max(0)));
    }
}

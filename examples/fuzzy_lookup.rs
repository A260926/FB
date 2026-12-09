//! Fuzzy dictionary lookup with a Levenshtein automaton.
//!
//! Usage: fuzzy_lookup <dictionary> <distance> <query>...
//!
//! The dictionary is a newline separated list of terms. Each query is run
//! against an in-memory set built from it and every matching term is printed.

use std::time::Instant;

use fst::automaton::Levenshtein;
use fst::{IntoStreamer, Set, Streamer};

fn main() {
    let args: Vec<String> = std::env::args().collect();
    if args.len() < 4 {
        eprintln!("usage: {} <dictionary> <distance> <query>...", args[0]);
        std::process::exit(2);
    }
    let raw = std::fs::read(&args[1]).expect("read dictionary");
    let mut terms: Vec<&[u8]> =
        raw.split(|&b| b == b'\n').filter(|t| !t.is_empty()).collect();
    terms.sort();
    terms.dedup();
    let set = Set::from_iter(terms).expect("build set");
    let distance: u32 = args[2].parse().expect("distance");

    for query in &args[3..] {
        let start = Instant::now();
        let aut = match Levenshtein::new(query, distance) {
            Ok(aut) => aut,
            Err(err) => {
                println!("{:?} (d={}): error: {}", query, distance, err);
                continue;
            }
        };
        let built = start.elapsed();
        let mut stream = set.search(&aut).into_stream();
        let mut found = vec![];
        while let Some(term) = stream.next() {
            found.push(String::from_utf8_lossy(term).into_owned());
        }
        println!(
            "{:?} (d={}): {} matches, automaton {:?}, total {:?}",
            query,
            distance,
            found.len(),
            built,
            start.elapsed()
        );
        for term in found {
            println!("  {}", term);
        }
    }
}

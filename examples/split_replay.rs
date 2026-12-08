//! Replays an XML document through `EventReader` the way it arrives from a
//! socket: every `read()` returns an arbitrary number of bytes.
//!
//! cargo run --release --example split_replay -- [file.xml] [cuttings] [max-read]
use std::io::{self, Read};
use std::time::Instant;
use xml::reader::{EventReader, XmlEvent};

/// A `Read` that hands out at most `max` bytes per call, with sizes drawn
/// from a small deterministic PRNG (like packets of a network stream).
struct Trickle<'a> {
    data: &'a [u8],
    state: u64,
    max: usize,
}

impl Read for Trickle<'_> {
    fn read(&mut self, out: &mut [u8]) -> io::Result<usize> {
        if self.data.is_empty() || out.is_empty() {
            return Ok(0);
        }
        self.state ^= self.state << 13;
        self.state ^= self.state >> 7;
        self.state ^= self.state << 17;
        let n = 1 + (self.state % self.max as u64) as usize;
        let n = n.min(out.len()).min(self.data.len());
        out[..n].copy_from_slice(&self.data[..n]);
        self.data = &self.data[n..];
        Ok(n)
    }
}

fn events<R: Read>(src: R) -> Vec<String> {
    let mut out = Vec::new();
    for e in EventReader::new(src) {
        match e {
            Ok(XmlEvent::Whitespace(_)) => {}
            Ok(e) => out.push(format!("{e:?}")),
            Err(e) => {
                out.push(format!("error: {e}"));
                break;
            }
        }
    }
    out
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let path = args.get(1).map(String::as_str).unwrap_or("examples/testdata/feed.xml");
    let cuttings: u64 = args.get(2).and_then(|s| s.parse().ok()).unwrap_or(20);
    let max: usize = args.get(3).and_then(|s| s.parse().ok()).unwrap_or(1500);
    let data = std::fs::read(path).expect("read input");

    let whole = events(data.as_slice());
    println!("input: {} bytes, {} events when parsed from one slice", data.len(), whole.len());

    let mut differ = 0;
    let mut first_diff = None;
    for seed in 1..=cuttings {
        let got = events(Trickle { data: &data, state: seed * 0x9E37_79B9_7F4A_7C15, max });
        if got != whole {
            differ += 1;
            if first_diff.is_none() {
                let i = got.iter().zip(&whole).position(|(a, b)| a != b).unwrap_or(got.len().min(whole.len()));
                first_diff = Some((seed, i, whole.get(i).cloned(), got.get(i).cloned()));
            }
        }
    }
    println!("random cuttings (1..{max} bytes per read): {differ}/{cuttings} produced different events");
    if let Some((seed, i, want, got)) = first_diff {
        println!("  first: cutting #{seed}, event {i}\n    want: {want:?}\n    got:  {got:?}");
    }

    let rounds = 5;
    let start = Instant::now();
    let mut failed = false;
    for r in 0..rounds {
        let ev = events(Trickle { data: &data, state: 0xDEAD_BEEF + r, max });
        failed |= ev.last().is_some_and(|e| e.starts_with("error"));
        std::hint::black_box(ev.len());
    }
    let secs = start.elapsed().as_secs_f64();
    if failed {
        println!("throughput: n/a, parsing stopped with an error");
    } else {
        println!("throughput: {:.1} MB/s ({} bytes x {rounds} rounds in {:.3}s)", (data.len() * rounds as usize) as f64 / secs / 1e6, data.len(), secs);
    }
}

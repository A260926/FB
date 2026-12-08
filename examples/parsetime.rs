//! Temporary benchmark harness (parse only, no formatting).
use std::io::{self, Read};
use std::time::Instant;
use xml::reader::{EventReader, XmlEvent};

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

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let path = args.get(1).map(String::as_str).unwrap_or("examples/testdata/feed.xml");
    let max: usize = args.get(2).and_then(|s| s.parse().ok()).unwrap_or(1 << 20);
    let rounds: usize = args.get(3).and_then(|s| s.parse().ok()).unwrap_or(5);
    let data = std::fs::read(path).expect("read input");

    // warmup
    for r in 0..2 {
        let mut n = 0usize;
        for e in EventReader::new(Trickle { data: &data, state: 0xDEAD_BEEF + r, max }) {
            n += 1;
            std::hint::black_box(&e);
        }
        std::hint::black_box(n);
    }
    let mut best = f64::MAX;
    for r in 0..rounds {
        let start = Instant::now();
        let mut n = 0usize;
        for e in EventReader::new(Trickle { data: &data, state: 0x1234_5678 + r as u64, max }) {
            n += 1;
            if let Ok(XmlEvent::Characters(_)) = e {
                std::hint::black_box(&e);
            } else {
                std::hint::black_box(&e);
            }
        }
        std::hint::black_box(n);
        best = best.min(start.elapsed().as_secs_f64());
    }
    println!("{:>8} MB/s best (max={max}, {rounds} rounds)", data.len() as f64 / best / 1e6);
}

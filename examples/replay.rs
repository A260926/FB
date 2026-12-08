//! Replays a raw MIDI capture (`examples/capture.bin`, as read from a serial/USB MIDI port)
//! through `MidiStream`, once in a single call and once in the small reads a driver delivers.
//!
//! Usage: cargo run --release --example replay [capture] [max read size]

use midly::{live::LiveEvent, stream::MidiStream};
use std::time::Instant;

fn events(bytes: &[u8], sizes: &mut dyn FnMut() -> usize) -> Vec<String> {
    let mut out = Vec::new();
    let mut stream = MidiStream::new();
    let mut rest = bytes;
    while !rest.is_empty() {
        let n = sizes().min(rest.len());
        stream.feed(&rest[..n], |ev: LiveEvent| out.push(format!("{:?}", ev)));
        rest = &rest[n..];
    }
    stream.flush(|ev: LiveEvent| out.push(format!("{:?}", ev)));
    out
}

fn throughput(bytes: &[u8], sizes: &mut dyn FnMut() -> usize) -> f64 {
    let start = Instant::now();
    let mut count = 0usize;
    let mut stream = MidiStream::new();
    let mut rest = bytes;
    while !rest.is_empty() {
        let n = sizes().min(rest.len());
        stream.feed(&rest[..n], |_ev: LiveEvent| count += 1);
        rest = &rest[n..];
    }
    stream.flush(|_ev: LiveEvent| count += 1);
    bytes.len() as f64 / start.elapsed().as_secs_f64() / 1e6
}

fn reads(max: usize) -> impl FnMut() -> usize {
    let mut x: u32 = 0x2545_F491;
    move || {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        1 + (x as usize % max)
    }
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let path = args.get(1).map(String::as_str).unwrap_or("examples/capture.bin");
    let max: usize = args.get(2).map(|s| s.parse().unwrap()).unwrap_or(64);
    let bytes = std::fs::read(path).expect("cannot read capture");
    println!("capture: {} bytes", bytes.len());

    let whole = events(&bytes, &mut || usize::MAX);
    let split = events(&bytes, &mut reads(max));
    let first = whole.iter().zip(&split).position(|(a, b)| a != b);
    println!("one call             events={}", whole.len());
    print!("reads of 1..={:<6}  events={}", max, split.len());
    match first {
        Some(i) => println!("   first difference at event #{}: {} / {}", i, whole[i], split[i]),
        None if whole.len() != split.len() => println!("   lengths differ"),
        None => println!("   identical"),
    }

    let big = throughput(&bytes, &mut || 64 * 1024);
    let small = throughput(&bytes, &mut reads(max));
    println!("64 KiB reads         {:8.1} MB/s", big);
    println!("reads of 1..={:<6}  {:8.1} MB/s", max, small);
}

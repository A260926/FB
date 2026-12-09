//! Parse FASTA/FASTQ data the way it arrives from a pipe or a socket: in many
//! small pieces. The same bytes are parsed once from a single in-memory buffer
//! and once through a reader that only hands out a few hundred bytes per
//! `read` call, and both results are printed side by side.
//!
//! Usage: cargo run --release --example stream_reads [FILE...]
//! Without a file, a small synthetic long-read FASTQ and a multi-line FASTA
//! are generated in memory.
use needletail::parse_fastx_reader;
use std::io::{self, Read};
use std::time::Instant;

struct Pieces<'a> {
    data: &'a [u8],
    state: u64,
}

impl Read for Pieces<'_> {
    fn read(&mut self, out: &mut [u8]) -> io::Result<usize> {
        if self.data.is_empty() || out.is_empty() {
            return Ok(0);
        }
        self.state ^= self.state << 13;
        self.state ^= self.state >> 7;
        self.state ^= self.state << 17;
        let n = ((self.state % 1024) as usize + 1).min(out.len()).min(self.data.len());
        out[..n].copy_from_slice(&self.data[..n]);
        self.data = &self.data[n..];
        Ok(n)
    }
}

fn summarize<R: Read + Send>(r: R) -> (usize, usize, f64) {
    let t = Instant::now();
    let (mut n, mut bases) = (0, 0);
    let mut reader = parse_fastx_reader(r).expect("valid input");
    while let Some(rec) = reader.next() {
        let rec = rec.expect("valid record");
        n += 1;
        bases += rec.num_bases();
    }
    (n, bases, t.elapsed().as_secs_f64() * 1000.0)
}

fn synthetic() -> Vec<(String, Vec<u8>)> {
    let mut x: u32 = 7;
    let mut base = || {
        x = x.wrapping_mul(1_103_515_245).wrapping_add(12345);
        b"ACGT"[(x >> 16) as usize % 4]
    };
    let mut fq = Vec::new();
    for (i, len) in [150usize, 1_200_000, 300, 300, 800_000, 150].iter().enumerate() {
        let s: Vec<u8> = (0..*len).map(|_| base()).collect();
        fq.extend_from_slice(format!("@read{i}\n").as_bytes());
        fq.extend_from_slice(&s);
        fq.extend_from_slice(b"\n+\n");
        fq.extend(std::iter::repeat(b'I').take(*len));
        fq.push(b'\n');
    }
    let mut fa = Vec::new();
    for (i, len) in [500usize, 1_500_000, 2_000].iter().enumerate() {
        fa.extend_from_slice(format!(">contig{i}\n").as_bytes());
        let s: Vec<u8> = (0..*len).map(|_| base()).collect();
        for line in s.chunks(60) {
            fa.extend_from_slice(line);
            fa.push(b'\n');
        }
    }
    vec![("synthetic.fastq".into(), fq), ("synthetic.fasta".into(), fa)]
}

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let inputs = if args.is_empty() {
        synthetic()
    } else {
        args.iter().map(|p| (p.clone(), std::fs::read(p).expect("readable file"))).collect()
    };
    for (name, data) in inputs {
        let (n1, b1, t1) = summarize(&data[..]);
        let (n2, b2, t2) = summarize(Pieces { data: &data, state: 0x2545F4914F6CDD1D });
        println!("{name}: {} bytes", data.len());
        println!("  one buffer   : {n1} records, {b1} bases, {t1:.1} ms");
        println!("  small pieces : {n2} records, {b2} bases, {t2:.1} ms");
    }
}

use std::io::{self, Read};
use std::time::Instant;
use xml::reader::EventReader;
struct T<'a> {
    data: &'a [u8],
    state: u64,
    max: usize,
}
impl Read for T<'_> {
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
    let path = std::env::args().nth(1).unwrap();
    let max: usize = std::env::args().nth(2).and_then(|s| s.parse().ok()).unwrap_or(1 << 20);
    let data = std::fs::read(path).unwrap();
    let mut times: Vec<u128> = Vec::new();
    let start = Instant::now();
    let mut n = 0usize;
    for e in EventReader::new(T { data: &data, state: 0x1234, max }) {
        n += 1;
        std::hint::black_box(&e);
    }
    let total = start.elapsed();
    let _ = n;
    let mut last = 0u128;
    let _ = &mut last;
    let _ = &mut times;
    println!("total {:?} for {} bytes", total, data.len());
}

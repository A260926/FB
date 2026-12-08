use std::io::{self, Read};
use xml::common::Position;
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
    let data = std::fs::read("examples/testdata/feed.xml").unwrap();
    let max: usize = std::env::args().nth(1).unwrap().parse().unwrap();
    let mut r = EventReader::new(T { data: &data, state: 0x9E37_79B9_7F4A_7C15, max });
    let mut n = 0;
    let mut last = String::new();
    loop {
        let p = r.position();
        match r.next() {
            Ok(e) => {
                n += 1;
                let s = format!("{e:?}");
                let s: String = s.chars().take(100).collect();
                if n > 19860 {
                    println!("{n} @{p}: {s}");
                }
                last = s;
                if matches!(e, xml::reader::XmlEvent::EndDocument) {
                    break;
                }
            }
            Err(e) => {
                println!("ERR after {n} events @{p}: {e}");
                println!("prev: {last}");
                break;
            }
        }
    }
}

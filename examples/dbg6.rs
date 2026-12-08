use std::io::{self, Read};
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
    loop {
        match r.next() {
            Ok(e) => {
                n += 1;
                if let xml::reader::XmlEvent::Characters(c) = &e {
                    if c.len() > 400 {
                        let tail: String = c.chars().rev().take(40).collect::<String>().chars().rev().collect();
                        eprintln!("event {n}: len {} tail {:?}", c.len(), tail);
                    }
                }
            }
            Err(e) => {
                eprintln!("error after {n} events: {e}");
                break;
            }
        }
    }
}

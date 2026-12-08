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
    let target: usize = std::env::args().nth(2).unwrap().parse().unwrap();
    let mut r = EventReader::new(T { data: &data, state: 0x9E37_79B9_7F4A_7C15, max });
    let mut chars: Vec<(usize, String)> = Vec::new();
    for n in 0..target {
        match r.next() {
            Ok(e) => {
                if let xml::reader::XmlEvent::Characters(c) = &e {
                    chars.push((n + 1, c.clone()));
                }
            }
            Err(e) => {
                eprintln!("error after {n} events: {e}");
                break;
            }
        }
    }
    for (n, c) in chars.iter().rev().take(5).rev() {
        let tail: String = c.chars().rev().take(40).collect::<String>().chars().rev().collect();
        eprintln!("event {n}: len {} tail {:?}", c.len(), tail);
    }
    let mut r2 = EventReader::new(T { data: &data, state: 0x9E37_79B9_7F4A_7C15, max });
    let mut total_i = 0;
    for n in 0..target {
        if let Ok(e) = r2.next() {
            total_i += 1;
            if total_i > target - 70 {
                let pos = xml::common::Position::position(&r2);
                let s = format!(":{e:?}");
                let s: String = s.chars().take(90).collect();
                eprintln!("{total_i} @{pos}: {s}");
            }
            if matches!(e, xml::reader::XmlEvent::EndDocument) { break; }
        } else { break; }
    }
    eprintln!("items {}", chars.len());
}

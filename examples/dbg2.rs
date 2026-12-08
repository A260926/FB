use std::io::{self, Read};
use xml::common::Position;
use xml::reader::{EventReader, XmlEvent};

struct Trickle<'a> { data: &'a [u8], state: u64, max: usize }
impl Read for Trickle<'_> {
    fn read(&mut self, out: &mut [u8]) -> io::Result<usize> {
        if self.data.is_empty() || out.is_empty() { return Ok(0); }
        self.state ^= self.state << 13; self.state ^= self.state >> 7; self.state ^= self.state << 17;
        let n = 1 + (self.state % self.max as u64) as usize;
        let n = n.min(out.len()).min(self.data.len());
        out[..n].copy_from_slice(&self.data[..n]);
        self.data = &self.data[n..];
        Ok(n)
    }
}
fn main() {
    let data = std::fs::read("examples/testdata/feed.xml").unwrap();
    for (label, max) in [("whole", 1usize<<20), ("trickle", 1usize)] {
        let mut r = EventReader::new(Trickle { data: &data, state: 0x9E37_79B9_7F4A_7C15, max });
        println!("--- {label}");
        for i in 0..4600 {
            let p = r.position();
            match r.next() {
                Ok(e) => if (4530..4550).contains(&i) { println!("{i} @{p}: {e:?}") },
                Err(e) => { println!("{i} @{p}: ERR {e}"); break; }
            }
        }
    }
}

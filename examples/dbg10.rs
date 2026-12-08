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
    let path = std::env::args().nth(1).unwrap();
    let max: usize = std::env::args().nth(2).unwrap().parse().unwrap();
    let data = std::fs::read(path).unwrap();
    let mut r = EventReader::new(T { data: &data, state: 0x1234_5678_9abc_def1, max });
    let mut i = 0;
    loop {
        match r.next() {
            Ok(xml::reader::XmlEvent::EndDocument) => {
                eprintln!("{i} EndDocument @{}", r.position());
                break;
            }
            Ok(e) => {
                eprintln!("{i} @{}: {e:?}", r.position());
                i += 1;
            }
            Err(e) => {
                eprintln!("{i} ERR @{}: {e}", r.position());
                break;
            }
        }
    }
}

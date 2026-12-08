use std::io::{self, Read};
use xml::common::Position;
use xml::reader::{EventReader, XmlEvent};
struct T<'a> { data: &'a [u8], state: u64, max: usize }
impl Read for T<'_> {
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
fn collect<R: Read>(mut r: EventReader<R>) -> Vec<String> {
    let mut v = Vec::new();
    loop { let p = r.position(); match r.next() {
        Ok(XmlEvent::EndDocument) => { v.push(format!("EndDocument @{p}")); break; }
        Ok(e) => v.push(format!("{e:?} @{p}")),
        Err(e) => { v.push(format!("error {e} @{p}")); break; } } }
    v
}
fn main() {
    let data = std::fs::read("examples/testdata/feed.xml").unwrap();
    let whole = collect(EventReader::new(data.as_slice()));
    let got = collect(EventReader::new(T { data: &data, state: 0x9E37_79B9_7F4A_7C15, max: 1 }));
    println!("lens {} {}", whole.len(), got.len());
    let i = got.iter().zip(&whole).position(|(a,b)| a!=b).unwrap_or(0);
    println!("first diff at {i}");
    for k in i.saturating_sub(4)..(i+6).min(whole.len().max(got.len())) {
        println!("W {k}: {:?}", whole.get(k));
        println!("G {k}: {:?}", got.get(k));
    }
}

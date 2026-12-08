use std::io::{self, Read};
use xml::common::Position;
use xml::reader::{EventReader, ParserConfig};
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
fn collect<R: Read>(mut r: EventReader<R>) -> Vec<String> {
    let mut v = Vec::new();
    loop {
        match r.next() {
            Ok(xml::reader::XmlEvent::EndDocument) => {
                v.push(format!("EndDocument @{}", r.position()));
                break;
            }
            Ok(e) => v.push(format!("{e:?} @{}", r.position())),
            Err(e) => {
                v.push(format!("error: {e} @{}", r.position()));
                break;
            }
        }
    }
    v
}
fn main() {
    let path = std::env::args().nth(1).unwrap();
    let max: usize = std::env::args().nth(2).unwrap().parse().unwrap();
    let cfgname = std::env::args().nth(3).unwrap_or_else(|| "default".into());
    let cfg = match cfgname.as_str() {
        "full" => ParserConfig::new().ignore_comments(false).coalesce_characters(false),
        "short" => ParserConfig::new().trim_whitespace(true).whitespace_to_characters(true).cdata_to_characters(true),
        "ws" => ParserConfig::new().whitespace_to_characters(true),
        "entities" => ParserConfig::new().add_entity("nbsp", " ").add_entity("copy", "©"),
        _ => ParserConfig::new(),
    };
    let data = std::fs::read(path).unwrap();
    let whole = collect(EventReader::new_with_config(data.as_slice(), cfg.clone()));
    let got = collect(EventReader::new_with_config(T { data: &data, state: 0x9E37_79B9_7F4A_7C15, max }, cfg));
    if whole == got {
        println!("EQUAL {} events (max={max} {cfgname})", whole.len());
        return;
    }
    let i = whole.iter().zip(&got).position(|(a, b)| a != b).unwrap_or(whole.len().min(got.len()));
    println!("DIFF at {i} lens {} {} (max={max} {cfgname})", whole.len(), got.len());
    for k in i.saturating_sub(1)..(i + 2).min(whole.len().max(got.len())) {
        println!("W {k}: {:?}", whole.get(k));
        println!("G {k}: {:?}", got.get(k));
    }
}

use std::io::{self, Read};
use xml::common::Position;
use xml::reader::{EventReader, ParserConfig, XmlEvent};

struct Trickle<'a> {
    data: &'a [u8],
    state: u64,
    max: usize,
}
impl Read for Trickle<'_> {
    fn read(&mut self, out: &mut [u8]) -> io::Result<usize> {
        if self.data.is_empty() || out.is_empty() {
            return Ok(0);
        }
        self.state ^= self.state << 13;
        self.state ^= self.state >> 7;
        self.state ^= self.state << 17;
        let k = (1 + (self.state % self.max as u64) as usize)
            .min(out.len()).min(self.data.len());
        out[..k].copy_from_slice(&self.data[..k]);
        self.data = &self.data[k..];
        Ok(k)
    }
}

fn run<R: Read>(mut r: EventReader<R>, add_after_doctype: Option<Vec<(String, String)>>) -> Vec<String> {
    let mut v = Vec::new();
    let mut added = false;
    loop {
        match r.next() {
            Ok(XmlEvent::EndDocument) => {
                v.push(format!("EndDocument @{}", r.position()));
                break;
            }
            Ok(XmlEvent::Doctype { .. }) if add_after_doctype.is_some() && !added => {
                r.add_entities(add_after_doctype.clone().unwrap()).unwrap();
                added = true;
                v.push(format!("DoctypeEvent @{}", r.position()));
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
    let mut diffs = 0;
    let src = br#"<?xml version="1.0"?><!DOCTYPE d [<!ENTITY int "inner&amp;">]><d>&int;|&ext;|&#233;</d>"#;
    let ents = vec![("ext".to_string(), "external&#233;".to_string())];
    let whole = run(EventReader::new(src.as_slice()), Some(ents.clone()));
    for max in [1usize, 2, 3, 7, 64, 1500, src.len()] {
        let got = run(
            EventReader::new_with_config(Trickle { data: src, state: 0x1234_5678 ^ max as u64, max }, ParserConfig::new()),
            Some(ents.clone()),
        );
        if got != whole {
            diffs += 1;
            eprintln!("DIFF add_entities max={max}");
            for (a, b) in whole.iter().zip(&got) {
                if a != b {
                    eprintln!("  W {a:?}\n  G {b:?}");
                }
            }
        }
    }
    println!("{} add_entities: {} diffs, {} events", if diffs == 0 { "ok" } else { "FAIL" }, diffs, whole.len());
    if diffs > 0 { std::process::exit(1); }
}

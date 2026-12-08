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
        let n = 1 + (self.state % self.max as u64) as usize;
        n.min(out.len()).min(self.data.len()).max(1).min(self.data.len());
        let k = n.min(out.len()).min(self.data.len());
        out[..k].copy_from_slice(&self.data[..k]);
        self.data = &self.data[k..];
        Ok(k)
    }
}

fn collect<R: Read>(mut r: EventReader<R>) -> Vec<String> {
    let mut v = Vec::new();
    loop {
        match r.next() {
            Ok(XmlEvent::EndDocument) => {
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
    let mut diffs = 0;

    // Large CJK/emoji document (several hundred KB)
    let mut big = String::from("<r>");
    let chunk = "中日韩文字と表情😀🚀∑€ Привет 한국어 і 解析 数据 流式 😀😀 文字😀";
    while big.len() < 400_000 {
        big.push_str("<e a=\"x\">");
        big.push_str(chunk);
        big.push_str(" &amp; &#x1F600; ");
        big.push_str(chunk);
        big.push_str("</e>");
    }
    big.push_str("</r>");
    let docs = vec![("big-cjk", big.into_bytes())];
    for (name, data) in &docs {
        for (cn, cfg) in [
            ("default", ParserConfig::new()),
            ("full", ParserConfig::new().ignore_comments(false).coalesce_characters(false)),
            ("short", ParserConfig::new().trim_whitespace(true).whitespace_to_characters(true).cdata_to_characters(true)),
        ] {
            let whole = collect(EventReader::new_with_config(data.as_slice(), cfg.clone()));
            for max in [1usize, 2, 3, 7, 64, 1500, 65536, 300_000, data.len()] {
                for seed in 1..=2u64 {
                    let got = collect(EventReader::new_with_config(
                        Trickle { data, state: seed.wrapping_mul(0x9E37_79B9_7F4A_7C15) | 1, max },
                        cfg.clone(),
                    ));
                    if got != whole {
                        diffs += 1;
                        let i = whole.iter().zip(&got).position(|(a, b)| a != b).unwrap_or(usize::MAX);
                        eprintln!("DIFF {name}/{cn} max={max} seed={seed} at {i}");
                        eprintln!("  W {:?}", whole.get(i));
                        eprintln!("  G {:?}", got.get(i));
                    }
                }
            }
            println!("done {name}/{cn}: {} events", whole.len());
        }
    }

    // Streaming with add_entities after doctype
    let src = "<?xml version=\"1.0\"?><!DOCTYPE d [<!ENTITY int \"inner&amp;\">]><d>&int;&ext;</d>";
    let whole = {
        let mut r = EventReader::new(src.as_bytes());
        let mut v = Vec::new();
        loop {
            match r.next() {
                Ok(XmlEvent::Doctype { .. }) => {
                    r.add_entities([("ext", "external&#233;")]).unwrap();
                }
                _ => {}
            }
            break_ev(&mut r, &mut v);
            if v.last().map_or(false, |s: &String| s.starts_with("EndDocument") || s.starts_with("error")) {
                break;
            }
        }
        v
    };
    let got = {
        let mut r = EventReader::new_with_config(
            Trickle { data: src.as_bytes(), state: 0x1234, max: 3 },
            ParserConfig::new(),
        );
        let mut v = Vec::new();
        loop {
            match r.next() {
                Ok(XmlEvent::Doctype { .. }) => {
                    r.add_entities([("ext", "external&#233;")]).unwrap();
                    let p = r.position();
                    let _ = p;
                }
                Ok(XmlEvent::EndDocument) => { v.push(format!("EndDocument @{}", r.position())); break; }
                Ok(e) => {
                    // position is the last event's, which is the doctype here; just record event
                    v.push(format!("{e:?}"));
                }
                Err(e) => { v.push(format!("error: {e}")); break; }
            }
        }
        v
    };
    let whole_ev: Vec<String> = whole.iter().map(|s| s.rsplit_once(" @").map(|(a, _)| a.to_string()).unwrap_or_else(|| s.clone())).collect();
    if got != whole_ev {
        diffs += 1;
        eprintln!("DIFF streaming add_entities");
        for (a, b) in whole_ev.iter().zip(&got) {
            if a != b { eprintln!("  W {a:?}\n  G {b:?}"); }
        }
    } else {
        println!("ok streaming add_entities");
    }

    println!("diffs: {diffs}");
    if diffs > 0 { std::process::exit(1); }
}

fn break_ev<R: Read>(r: &mut EventReader<R>, v: &mut Vec<String>) {
    match r.next() {
        Ok(XmlEvent::EndDocument) => v.push(format!("EndDocument @{}", r.position())),
        Ok(e) => v.push(format!("{e:?} @{}", r.position())),
        Err(e) => v.push(format!("error: {e} @{}", r.position())),
    }
}

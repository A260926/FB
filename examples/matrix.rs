use std::io::{self, Read};
use xml::common::Position;
use xml::reader::{EventReader, ParserConfig};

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
        let n = n.min(out.len()).min(self.data.len());
        out[..n].copy_from_slice(&self.data[..n]);
        self.data = &self.data[n..];
        Ok(n)
    }
}

fn collect(data: &[u8], max: usize, seed: u64, cfg: &ParserConfig) -> Vec<String> {
    let src = Trickle { data, state: seed, max };
    let mut r = EventReader::new_with_config(src, cfg.clone());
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

fn check(name: &str, data: &[u8], cfg: &ParserConfig, diffs: &mut usize) {
    let whole = collect(data, usize::MAX, 1, cfg);
    let mut maxes = vec![1usize, 2, 3, 5, 7, 13, 64, 255, 256, 257, 1500, 65536, 300_000, data.len().max(1)];
    for max in maxes.drain(..) {
        for seed in 1..=3u64 {
            let got = collect(data, max, seed.wrapping_mul(0x9E37_79B9_7F4A_7C15) | 1, cfg);
            if got != whole {
                *diffs += 1;
                let i = whole.iter().zip(&got).position(|(a, b)| a != b)
                    .unwrap_or(whole.len().min(got.len()));
                eprintln!("DIFF {name} max={max} seed={seed} at {i} (lens {} {})", whole.len(), got.len());
                for k in i.saturating_sub(1)..(i + 2).min(whole.len().max(got.len())) {
                    eprintln!("  W {k}: {:?}", whole.get(k));
                    eprintln!("  G {k}: {:?}", got.get(k));
                }
                return;
            }
        }
    }
    println!("ok {name}");
}

fn main() {
    let mut diffs = 0;

    let docs: Vec<(&str, Vec<u8>)> = vec![
        ("plain", b"<a>hello world</a>".to_vec()),
        ("refs", b"<a>x&amp;y&#233;z&#x1F600;&lt;&gt;&quot;&apos;</a>".to_vec()),
        ("ref-at-start", b"<a>&amp;x</a>".to_vec()),
        ("ref-at-end", b"<a>x&amp;</a>".to_vec()),
        ("ref-only", b"<a>&amp;</a>".to_vec()),
        ("ref-space-only", b"<a>&#x20;</a>".to_vec()),
        ("cdata", b"<a><![CDATA[x ] ]]>y]]>z</a>".to_vec()),
        ("comment", b"<a>x<!-- c -->y</a>".to_vec()),
        ("crlf", b"<a>\r\nx\r\ny\r\n<b/>\r\n</a>".to_vec()),
        ("cr-only", b"<a>\rx\ry\r</a>".to_vec()),
        ("bom", b"\xEF\xBB\xBF<a>x\xC3\xA9</a>".to_vec()),
        ("multi-cjk", "<a>中文日本語한국어😀🚀∑€é</a>".as_bytes().to_vec()),
        ("dtd-entities", br#"<!DOCTYPE a [
            <!ENTITY foo "x&amp;y">
            <!ENTITY bar "&#233;z">
            <!ENTITY nest "&foo;+&bar;">
        ]><a>&foo;|&bar;|&nest;</a>"#.to_vec()),
        ("dtd-attlist", br#"<!DOCTYPE a [<!ATTLIST a p CDATA "dflt">]><a>x</a>"#.to_vec()),
        ("decl", br#"<?xml version="1.0" encoding="UTF-8"?><a>x</a>"#.to_vec()),
        ("decl-11", br#"<?xml version="1.1"?><a>x</a>"#.to_vec()),
        ("latin1", {
            let mut v = br#"<?xml version="1.0" encoding="ISO-8859-1"?><a>"#.to_vec();
            v.push(0xE9); // é in Latin1
            v.extend_from_slice(b" &amp; x</a>");
            v
        }),
        ("malformed-ref", b"<a>x&bogus;y</a>".to_vec()),
        ("malformed-unclosed", b"<a>x".to_vec()),
        ("malformed-tag", b"<a><b></a>".to_vec()),
        ("malformed-cdata", b"<a><![CDATA[x".to_vec()),
        ("malformed-num", b"<a>&#xZZ;</a>".to_vec()),
        ("malformed-lt", b"<a>x<y</a>".to_vec()),
        ("malformed-amp", b"<a>&</a>".to_vec()),
        ("trailing-ws", b"<a>x   \n   </a>   ".to_vec()),
        ("nested", b"<a><b><c>x</c></b>y</a>".to_vec()),
    ];

    // Configs
    let configs: Vec<(&str, ParserConfig)> = vec![
        ("default", ParserConfig::new()),
        ("full", ParserConfig::new().ignore_comments(false).coalesce_characters(false)),
        ("short", ParserConfig::new().trim_whitespace(true).whitespace_to_characters(true).cdata_to_characters(true)),
        ("ws", ParserConfig::new().whitespace_to_characters(true)),
        ("trim", ParserConfig::new().trim_whitespace(true)),
        ("nocoal", ParserConfig::new().coalesce_characters(false)),
        ("rootws", ParserConfig::new().ignore_root_level_whitespace(false)),
        ("replace", ParserConfig::new().replace_unknown_entity_references(true)),
        ("entities", ParserConfig::new().add_entity("nbsp", " ").add_entity("copy", "©").add_entity("em", "<x/>")),
        ("single-root", ParserConfig::new().allow_multiple_root_elements(false)),
    ];

    for (dn, d) in &docs {
        for (cn, cfg) in &configs {
            check(&format!("{dn}/{cn}"), d, cfg, &mut diffs);
        }
    }

    println!("diffs: {diffs}");
    if diffs > 0 {
        std::process::exit(1);
    }
}

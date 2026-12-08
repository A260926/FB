//! Development harness: compare whole-slice parsing with chunked parsing,
//! including event positions and error text/position, across configs.
//!
//! cargo run --release --example compare -- [files...]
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
        let n = n.min(out.len()).min(self.data.len());
        out[..n].copy_from_slice(&self.data[..n]);
        self.data = &self.data[n..];
        Ok(n)
    }
}

fn record<R: Read>(reader: &mut EventReader<R>, out: &mut Vec<String>) {
    loop {
        let pos = reader.position();
        match reader.next() {
            Ok(XmlEvent::EndDocument) => {
                out.push(format!("EndDocument @{pos}"));
                break;
            }
            Ok(e) => out.push(format!("{e:?} @{pos}")),
            Err(e) => {
                out.push(format!("error: {e} @{pos}"));
                break;
            }
        }
    }
}

fn make_configs() -> Vec<(&'static str, ParserConfig)> {
    vec![
        ("default", ParserConfig::new()),
        ("full", ParserConfig::new()
            .ignore_comments(false)
            .whitespace_to_characters(false)
            .cdata_to_characters(false)
            .trim_whitespace(false)
            .coalesce_characters(false)),
        ("short", ParserConfig::new()
            .ignore_comments(true)
            .whitespace_to_characters(true)
            .cdata_to_characters(true)
            .trim_whitespace(true)
            .coalesce_characters(true)),
        ("ws-chars", ParserConfig::new().whitespace_to_characters(true)),
        ("trim", ParserConfig::new().trim_whitespace(true)),
        ("no-coalesce", ParserConfig::new().coalesce_characters(false)),
        ("comments", ParserConfig::new().ignore_comments(false)),
        ("root-ws", ParserConfig::new().ignore_root_level_whitespace(false)),
        ("replace-unknown", ParserConfig::new().replace_unknown_entity_references(true)),
        ("entities", ParserConfig::new()
            .add_entity("nbsp", " ")
            .add_entity("copy", "©")
            .add_entity("x", "<inner/>")),
        ("entities-short", ParserConfig::new()
            .trim_whitespace(true)
            .add_entity("nbsp", " ")),
        ("multi-root", ParserConfig::new().allow_multiple_root_elements(false)),
        ("ignore-eof", ParserConfig::new().ignore_end_of_stream(true)),
        ("fmt", ParserConfig::new()),
    ]
}

fn main() {
    let files: Vec<String> = {
        let a: Vec<String> = std::env::args().skip(1).collect();
        if a.is_empty() {
            vec!["examples/testdata/feed.xml".into()]
        } else {
            a
        }
    };
    let mut total_diffs = 0usize;
    for file in &files {
        let data = std::fs::read(file).expect("read file");
        for (cfg_name, cfg) in make_configs() {
            // whole-slice baseline
            let mut whole = Vec::new();
            {
                let mut r = EventReader::new_with_config(data.as_slice(), cfg.clone());
                record(&mut r, &mut whole);
            }
            let mut cuts = vec![1usize, 2, 3, 5, 7, 13, 64, 100, 1500, 4096, 65536, 300_000, 1 << 20];
            cuts.push(data.len().max(1));
            for max in cuts {
                for seed in 1..=4u64 {
                    let mut got = Vec::new();
                    {
                        let mut r = EventReader::new_with_config(
                            Trickle { data: &data, state: seed.wrapping_mul(0x9E37_79B9_7F4A_7C15) ^ (max as u64), max },
                            cfg.clone(),
                        );
                        record(&mut r, &mut got);
                    }
                    if got != whole {
                        total_diffs += 1;
                        let i = got.iter().zip(&whole).position(|(a, b)| a != b)
                            .unwrap_or(got.len().min(whole.len()));
                        eprintln!("DIFF {file} [{cfg_name}] max={max} seed={seed} at {i}");
                        eprintln!("  want: {:?}", whole.get(i));
                        eprintln!("  got:  {:?}", got.get(i));
                        if got.len() != whole.len() {
                            eprintln!("  len {} vs {}", whole.len(), got.len());
                            eprintln!("  tail want: {:?}", &whole[i.saturating_sub(2)..(i+3).min(whole.len())]);
                            eprintln!("  tail got : {:?}", &got[i.saturating_sub(2)..(i+3).min(got.len())]);
                        }
                        if total_diffs > 40 {
                            eprintln!("too many diffs, stopping");
                            std::process::exit(1);
                        }
                    }
                }
            }
        }
        eprintln!("done {file}: diffs so far {total_diffs}");
    }
    if total_diffs == 0 {
        println!("all equal");
    } else {
        eprintln!("{total_diffs} differences");
        std::process::exit(1);
    }
}

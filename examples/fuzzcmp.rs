//! Fuzz-ish differential test: generate small documents, compare whole vs chunked.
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

fn collect(data: &[u8], max: usize, cfg: &ParserConfig) -> Vec<String> {
    let src = T { data, state: 0x1234_5678_9abc_def1 ^ max as u64, max };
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

struct Rng(u64);
impl Rng {
    fn next(&mut self) -> u64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        self.0
    }
    fn pick<'a, T>(&mut self, xs: &'a [T]) -> &'a T {
        &xs[(self.next() as usize) % xs.len()]
    }
}

fn gen(rng: &mut Rng, depth: usize, out: &mut Vec<u8>) {
    let atoms: &[&str] = &[
        "a", "B", "x", " ", "\n", "\t", "é", "🚀", "中文", "ß", "Ж", "∑", "→",
        "&amp;", "&lt;", "&#xE9;", "&#128640;", "&#169;", "&apos;", "&quot;",
        "&nbsp;", "&copy;", "&inner;", "&", ";", "]]>", "]]", "?", "!", "-", "/", "=",
        "'", "\"", "<", ">", "&amp", "&#x1F600;", "&#x",
    ];
    let n = 1 + (rng.next() as usize % 6);
    for _ in 0..n {
        match rng.next() % 10 {
            0 if depth < 3 => {
                out.extend_from_slice(b"<e>");
                gen(rng, depth + 1, out);
                out.extend_from_slice(b"</e>");
            }
            1 if depth < 3 => {
                out.extend_from_slice(b"<e a=\"");
                out.extend_from_slice(rng.pick(atoms).as_bytes());
                out.extend_from_slice(b"\"/>");
            }
            2 if depth < 3 => {
                out.extend_from_slice(b"<!--");
                out.extend_from_slice(rng.pick(atoms).as_bytes());
                out.extend_from_slice(b"-->");
            }
            3 if depth < 3 => {
                out.extend_from_slice(b"<![CDATA[");
                out.extend_from_slice(rng.pick(atoms).as_bytes());
                out.extend_from_slice(b"]]>");
            }
            4 if depth < 3 => {
                out.extend_from_slice(b"<?pi ");
                out.extend_from_slice(rng.pick(atoms).as_bytes());
                out.extend_from_slice(b"?>");
            }
            _ => out.extend_from_slice(rng.pick(atoms).as_bytes()),
        }
    }
}

fn main() {
    let seed: u64 = std::env::args().nth(1).and_then(|s| s.parse().ok()).unwrap_or(1);
    let count: usize = std::env::args().nth(2).and_then(|s| s.parse().ok()).unwrap_or(1000);
    let mut rng = Rng(seed.wrapping_mul(0x9E37_79B9_7F4A_7C15) | 1);
    let mut diffs = 0;
    for iter in 0..count {
        let mut doc = Vec::new();
        gen(&mut rng, 0, &mut doc);
        let mut wrapped = b"<root>".to_vec();
        wrapped.extend_from_slice(&doc);
        wrapped.extend_from_slice(b"</root>");
        let docs: Vec<Vec<u8>> = vec![wrapped, doc];
        for d in &docs {
            let whole = collect(d, 1 << 20, &ParserConfig::new());
            for max in [1usize, 2, 3, 5, 8, 17, 100] {
                let got = collect(d, max, &ParserConfig::new());
                if got != whole {
                    diffs += 1;
                    let i = whole.iter().zip(&got).position(|(a, b)| a != b).unwrap_or(whole.len().min(got.len()));
                    eprintln!("DIFF iter={iter} seed={seed} max={max}\n doc={:?}", String::from_utf8_lossy(d));
                    for k in i.saturating_sub(1)..(i + 3).min(whole.len().max(got.len())) {
                        eprintln!("  W {k}: {:?}", whole.get(k));
                        eprintln!("  G {k}: {:?}", got.get(k));
                    }
                    if diffs > 10 {
                        return;
                    }
                }
            }
        }
    }
    println!("done, {diffs} diffs");
}

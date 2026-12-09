//! Parse uploaded device profile bundles the way the ingest service does.
//!
//! ```text
//! ProfileBundle ::= SEQUENCE {
//!     version      INTEGER,
//!     root         ProfileNode,
//!     attachments  SEQUENCE OF ANY            -- kept as raw TLV bytes
//! }
//! ProfileNode ::= SET {
//!     name      [0] IMPLICIT OCTET STRING,
//!     children  [1] IMPLICIT SEQUENCE OF ProfileNode OPTIONAL,
//!     value     [2] IMPLICIT OCTET STRING OPTIONAL,
//!     ext       [3] ANY OPTIONAL              -- kept as raw (tag, contents)
//! }
//! ```
//!
//! Device uploads are BER; files whose name ends in `.der` are signed
//! snapshots and go through the DER reader.
//!
//! Usage: `cargo run --release --example berscan -- FILE...`

use std::sync::mpsc;
use std::time::{Duration, Instant};

use yasna::models::TaggedDerValue;
use yasna::{ASN1Result, BERMode, BERReader, Tag};

#[allow(dead_code)]
struct ProfileNode {
    name: Vec<u8>,
    children: Vec<ProfileNode>,
    value: Option<Vec<u8>>,
    ext: Option<TaggedDerValue>,
}

#[allow(dead_code)]
struct ProfileBundle {
    version: i64,
    root: ProfileNode,
    attachments: Vec<Vec<u8>>,
}

fn read_node(reader: BERReader) -> ASN1Result<ProfileNode> {
    reader.read_set(|set| {
        let name = set
            .next(&[Tag::context(0)])?
            .read_tagged_implicit(Tag::context(0), |r| r.read_bytes())?;
        let children = set
            .read_optional(&[Tag::context(1)], |r| {
                r.read_tagged_implicit(Tag::context(1), |r| r.collect_sequence_of(read_node))
            })?
            .unwrap_or_default();
        let value = set.read_optional(&[Tag::context(2)], |r| {
            r.read_tagged_implicit(Tag::context(2), |r| r.read_bytes())
        })?;
        let ext = set.read_optional(&[Tag::context(3)], |r| r.read_tagged_der())?;
        Ok(ProfileNode { name, children, value, ext })
    })
}

fn read_bundle(data: &[u8], mode: BERMode) -> ASN1Result<ProfileBundle> {
    yasna::parse_ber_general(data, mode, |reader| {
        reader.read_sequence(|seq| {
            let version = seq.next().read_i64()?;
            let root = read_node(seq.next())?;
            let attachments = seq.next().collect_sequence_of(|r| r.read_der())?;
            Ok(ProfileBundle { version, root, attachments })
        })
    })
}

fn stats(node: &ProfileNode, depth: usize, acc: &mut (usize, usize)) {
    acc.0 += 1;
    acc.1 = acc.1.max(depth);
    for child in &node.children {
        stats(child, depth + 1, acc);
    }
}

fn main() {
    let files: Vec<String> = std::env::args().skip(1).collect();
    if files.is_empty() {
        eprintln!("usage: berscan FILE...");
        std::process::exit(2);
    }
    let mut stuck = 0;
    for path in files {
        let data = match std::fs::read(&path) {
            Ok(d) => d,
            Err(e) => {
                println!("{:<28} cannot read: {}", path, e);
                continue;
            }
        };
        let mode = if path.ends_with(".der") { BERMode::Der } else { BERMode::Ber };
        let (tx, rx) = mpsc::channel();
        let started = Instant::now();
        let bytes = data.len();
        std::thread::Builder::new()
            .name("ingest-worker".into())
            .spawn(move || {
                let summary = match read_bundle(&data, mode) {
                    Ok(bundle) => {
                        let mut acc = (0, 0);
                        stats(&bundle.root, 1, &mut acc);
                        format!(
                            "ok   v{} nodes={} depth={} attachments={}",
                            bundle.version, acc.0, acc.1, bundle.attachments.len()
                        )
                    }
                    Err(e) => format!("rejected ({:?})", e.kind()),
                };
                let _ = tx.send(summary);
            })
            .expect("spawn worker");
        match rx.recv_timeout(Duration::from_secs(5)) {
            Ok(summary) => println!(
                "{:<28} {:>9} B  {:>8.1} ms  {}",
                path,
                bytes,
                started.elapsed().as_secs_f64() * 1e3,
                summary
            ),
            Err(_) => {
                println!("{:<28} {:>9} B  worker still busy after 5 s, skipped", path, bytes);
                stuck += 1;
            }
        }
    }
    if stuck > 0 {
        std::process::exit(1);
    }
}

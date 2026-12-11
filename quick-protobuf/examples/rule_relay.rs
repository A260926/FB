//! Rule bundle relay.
//!
//! Tenants push compiled rule bundles (`rules.RuleSet`, see
//! `rules_pb/rules.proto`) as a stream of varint-length-prefixed frames.
//! The relay decodes every frame, then re-encodes the whole batch for the
//! downstream evaluators.  For bundles produced by our own rule compiler the
//! re-encoded stream is byte-for-byte the same as the input.
//!
//! Usage: rule_relay <capture.bin>...
//!
//! For each capture prints one line:
//!   <file>  <bytes> bytes  frames=<n>  nodes=<n>  depth=<n>  roundtrip=<identical|DIFFERENT>  decode=<ms>  encode=<ms>
//! or, if a frame cannot be decoded:
//!   <file>  <bytes> bytes  rejected at frame <k>: <error>

extern crate quick_protobuf;

mod rules_pb;

use std::time::Instant;

use quick_protobuf::{BytesReader, Writer};
use rules_pb::rules::{Expr, RuleSet};

fn walk(e: &Expr, depth: usize, nodes: &mut usize, max_depth: &mut usize) {
    *nodes += 1;
    if depth > *max_depth {
        *max_depth = depth;
    }
    for a in &e.args {
        walk(a, depth + 1, nodes, max_depth);
    }
    if let Some(g) = &e.guard {
        walk(g, depth + 1, nodes, max_depth);
    }
}

fn relay(path: &str) -> Result<(), Box<dyn std::error::Error>> {
    let bytes = std::fs::read(path)?;

    let t0 = Instant::now();
    let mut reader = BytesReader::from_bytes(&bytes);
    let mut frames: Vec<RuleSet> = Vec::new();
    while !reader.is_eof() {
        match reader.read_message::<RuleSet>(&bytes) {
            Ok(f) => frames.push(f),
            Err(e) => {
                println!(
                    "{}  {} bytes  rejected at frame {}: {:?}",
                    path,
                    bytes.len(),
                    frames.len(),
                    e
                );
                return Ok(());
            }
        }
    }
    let decode = t0.elapsed();

    let t1 = Instant::now();
    let mut out = Vec::new();
    {
        let mut w = Writer::new(&mut out);
        for f in &frames {
            w.write_message(f)?;
        }
    }
    let encode = t1.elapsed();

    let (mut nodes, mut depth) = (0usize, 0usize);
    for f in &frames {
        for r in &f.rules {
            walk(r, 1, &mut nodes, &mut depth);
        }
    }
    println!(
        "{}  {} bytes  frames={}  nodes={}  depth={}  roundtrip={}  decode={:.1}ms  encode={:.1}ms",
        path,
        bytes.len(),
        frames.len(),
        nodes,
        depth,
        if out == bytes { "identical" } else { "DIFFERENT" },
        decode.as_secs_f64() * 1e3,
        encode.as_secs_f64() * 1e3
    );
    Ok(())
}

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    if args.is_empty() {
        eprintln!("usage: rule_relay <capture.bin>...");
        std::process::exit(2);
    }
    for p in &args {
        if let Err(e) = relay(p) {
            eprintln!("{}: {}", p, e);
            std::process::exit(1);
        }
    }
}

// RustyXML
// Copyright 2013-2016 RustyXML developers
//
// Licensed under the Apache License, Version 2.0 <LICENSE-APACHE or
// http://www.apache.org/licenses/LICENSE-2.0> or the MIT license
// <LICENSE-MIT or http://opensource.org/licenses/MIT>, at your
// option. This file may not be copied, modified, or distributed
// except according to those terms.

//! Feeds a file to the parser the way a socket reader would, and prints
//! one line per event.
//!
//! Usage: stream <file> [--whole | --chunk N | --random SEED] [--quiet]
//!
//! `--random SEED` cuts the input into pieces of 1..=64 bytes.
//! Throughput is reported on stderr.

extern crate xml;

use std::fs;
use std::io::{self, BufWriter, Write};
use std::time::Instant;
use xml::{Event, Parser};

enum Split {
    Whole,
    Fixed(usize),
    Random(u64),
}

fn dump<W: Write>(out: &mut W, ev: &Result<Event, xml::ParserError>) -> io::Result<()> {
    match ev {
        Ok(Event::ElementStart(tag)) => {
            let mut attrs: Vec<_> = tag.attributes.iter().collect();
            attrs.sort();
            write!(out, "start {:?} {:?} {:?}", tag.prefix, tag.name, tag.ns)?;
            for ((name, ns), value) in attrs {
                write!(out, " {:?}/{:?}={:?}", ns, name, value)?;
            }
            writeln!(out)
        }
        Ok(Event::ElementEnd(tag)) => {
            writeln!(out, "end {:?} {:?} {:?}", tag.prefix, tag.name, tag.ns)
        }
        Ok(Event::Characters(s)) => writeln!(out, "text {:?}", s),
        Ok(Event::CDATA(s)) => writeln!(out, "cdata {:?}", s),
        Ok(Event::Comment(s)) => writeln!(out, "comment {:?}", s),
        Ok(Event::PI(s)) => writeln!(out, "pi {:?}", s),
        Err(e) => writeln!(out, "error {}:{} {:?}", e.line, e.col, e.kind),
    }
}

fn main() {
    let mut args = std::env::args().skip(1);
    let mut path = None;
    let mut split = Split::Fixed(4096);
    let mut quiet = false;
    while let Some(arg) = args.next() {
        match arg.as_str() {
            "--whole" => split = Split::Whole,
            "--chunk" => {
                let n: usize = args.next().and_then(|v| v.parse().ok()).unwrap_or(4096);
                split = Split::Fixed(n.max(1));
            }
            "--random" => {
                let s: u64 = args.next().and_then(|v| v.parse().ok()).unwrap_or(1);
                split = Split::Random(s.max(1));
            }
            "--quiet" => quiet = true,
            _ => path = Some(arg),
        }
    }
    let path = match path {
        Some(p) => p,
        None => {
            eprintln!("usage: stream <file> [--whole | --chunk N | --random SEED] [--quiet]");
            std::process::exit(2);
        }
    };
    let input = fs::read(&path).unwrap_or_else(|e| {
        eprintln!("cannot read {}: {}", path, e);
        std::process::exit(1);
    });

    let stdout = io::stdout();
    let mut out = BufWriter::new(stdout.lock());
    let mut p = Parser::new();
    let mut events = 0usize;
    let mut rng = match split {
        Split::Random(s) => s,
        _ => 0,
    };
    let start = Instant::now();
    let mut pos = 0;
    while pos < input.len() {
        let n = match split {
            Split::Whole => input.len(),
            Split::Fixed(n) => n,
            Split::Random(_) => {
                rng ^= rng << 13;
                rng ^= rng >> 7;
                rng ^= rng << 17;
                1 + (rng % 64) as usize
            }
        };
        let end = (pos + n).min(input.len());
        p.feed_bytes(&input[pos..end]);
        pos = end;
        for ev in &mut p {
            events += 1;
            if !quiet {
                dump(&mut out, &ev).unwrap();
            }
        }
    }
    out.flush().unwrap();
    let secs = start.elapsed().as_secs_f64();
    eprintln!(
        "{} bytes, {} events, {:.3} s, {:.2} MB/s",
        input.len(),
        events,
        secs,
        input.len() as f64 / 1e6 / secs.max(1e-9)
    );
}

//! Decompress a simple framed LZX file and write the result to stdout.
//!
//! Input layout (the same framing CAB uses for its CFDATA records, minus the checksum):
//!
//! ```text
//! u8      window bits (15 = 32 KiB ... 25 = 32 MiB)
//! repeat until EOF:
//!   u16le compressed length of this frame
//!   u16le uncompressed length of this frame (at most 32768)
//!   [u8]  compressed frame bytes
//! ```
//!
//! Usage: `cargo run --release --example lzxcat -- <file> [> out.bin]`
use std::io::Write;
use std::time::Instant;

use lzxd::{Lzxd, WindowSize};

fn window_size(bits: u8) -> Option<WindowSize> {
    use WindowSize::*;
    Some(match bits {
        15 => KB32,
        16 => KB64,
        17 => KB128,
        18 => KB256,
        19 => KB512,
        20 => MB1,
        21 => MB2,
        22 => MB4,
        23 => MB8,
        24 => MB16,
        25 => MB32,
        _ => return None,
    })
}

fn main() {
    let path = std::env::args().nth(1).expect("usage: lzxcat <file>");
    let data = std::fs::read(&path).expect("read input");
    if data.is_empty() {
        eprintln!("{}: empty file", path);
        std::process::exit(2);
    }
    let ws = match window_size(data[0]) {
        Some(ws) => ws,
        None => {
            eprintln!("{}: bad window bits {}", path, data[0]);
            std::process::exit(2);
        }
    };

    let mut lzxd = Lzxd::new(ws);
    let mut rest = &data[1..];

    // Pre-size the output buffer from the frame headers so collecting the
    // decompressed frames does not repeatedly grow and copy the vector.
    let mut total_output = 0usize;
    {
        let mut scan = data[1..].as_ref();
        while scan.len() >= 4 {
            let clen = u16::from_le_bytes([scan[0], scan[1]]) as usize;
            let ulen = u16::from_le_bytes([scan[2], scan[3]]) as usize;
            total_output = total_output.saturating_add(ulen);
            scan = &scan[4..];
            if scan.len() < clen {
                break;
            }
            scan = &scan[clen..];
        }
    }

    let mut out = Vec::with_capacity(total_output);
    let mut frames = 0usize;
    let start = Instant::now();
    while !rest.is_empty() {
        if rest.len() < 4 {
            eprintln!("{}: truncated frame header", path);
            std::process::exit(2);
        }
        let clen = u16::from_le_bytes([rest[0], rest[1]]) as usize;
        let ulen = u16::from_le_bytes([rest[2], rest[3]]) as usize;
        rest = &rest[4..];
        if rest.len() < clen {
            eprintln!("{}: truncated frame body", path);
            std::process::exit(2);
        }
        let (chunk, tail) = rest.split_at(clen);
        rest = tail;
        match lzxd.decompress_next(chunk, ulen) {
            Ok(bytes) => out.extend_from_slice(bytes),
            Err(e) => {
                eprintln!("{}: frame {}: {}", path, frames, e);
                std::process::exit(1);
            }
        }
        frames += 1;
    }
    let elapsed = start.elapsed();
    eprintln!(
        "{}: {} frames, {} bytes in {:.1} ms",
        path,
        frames,
        out.len(),
        elapsed.as_secs_f64() * 1000.0
    );
    let _ = std::io::stdout().write_all(&out);
}

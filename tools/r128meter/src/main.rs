//! Long-session loudness logger.
//!
//! Reads interleaved little-endian f32 PCM and logs momentary, short-term,
//! integrated loudness and loudness range every 100 ms of audio, the way the
//! on-air logger does, followed by a final summary.
//!
//! Usage: r128meter <rate> <channels> <input.f32|->

use ebur128::{EbuR128, Mode};
use std::io::{self, BufWriter, Read, Write};

fn fmt(v: f64) -> String {
    if v.is_finite() {
        format!("{:.4}", v)
    } else if v.is_nan() {
        "nan".to_string()
    } else if v < 0.0 {
        "-inf".to_string()
    } else {
        "inf".to_string()
    }
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    if args.len() != 4 {
        eprintln!("usage: {} <rate> <channels> <input.f32|->", args[0]);
        std::process::exit(2);
    }
    let rate: u32 = args[1].parse().expect("rate");
    let channels: u32 = args[2].parse().expect("channels");
    let mut input: Box<dyn Read> = if args[3] == "-" {
        Box::new(io::stdin())
    } else {
        Box::new(std::fs::File::open(&args[3]).expect("open input"))
    };

    // Long sessions run for hours: the library keeps the exact 400ms/3s block
    // energy histories (a few f64 values per second of audio) and answers the
    // per-refresh I/LRA queries from incremental/cached aggregates, so the
    // 100ms logging cadence stays cheap without the 0.1 LU histogram
    // quantization.
    let mut meter = EbuR128::new(channels, rate, Mode::I | Mode::LRA)
        .expect("create meter");

    let step_frames = (rate as usize + 5) / 10;
    let step_bytes = step_frames * channels as usize * 4;
    let mut raw = vec![0u8; step_bytes];
    let mut samples: Vec<f32> = Vec::with_capacity(step_frames * channels as usize);

    let stdout = io::stdout();
    let mut out = BufWriter::new(stdout.lock());
    let mut frames_total: u64 = 0;

    loop {
        let mut filled = 0;
        while filled < step_bytes {
            let n = input.read(&mut raw[filled..]).expect("read input");
            if n == 0 {
                break;
            }
            filled += n;
        }
        let usable = filled - filled % (channels as usize * 4);
        if usable == 0 {
            break;
        }
        samples.clear();
        samples.extend(
            raw[..usable]
                .chunks_exact(4)
                .map(|b| f32::from_le_bytes([b[0], b[1], b[2], b[3]])),
        );
        meter.add_frames_f32(&samples).expect("add frames");
        frames_total += (usable / (channels as usize * 4)) as u64;

        let m = meter.loudness_momentary().unwrap_or(f64::NEG_INFINITY);
        let s = meter.loudness_shortterm().unwrap_or(f64::NEG_INFINITY);
        let i = meter.loudness_global().unwrap_or(f64::NEG_INFINITY);
        let lra = meter.loudness_range().unwrap_or(0.0);
        writeln!(
            out,
            "t={:.1} M={} S={} I={} LRA={}",
            frames_total as f64 / rate as f64,
            fmt(m),
            fmt(s),
            fmt(i),
            fmt(lra)
        )
        .unwrap();

        if usable < step_bytes {
            break;
        }
    }

    let i = meter.loudness_global().unwrap_or(f64::NEG_INFINITY);
    let lra = meter.loudness_range().unwrap_or(0.0);
    writeln!(out, "final I={} LRA={}", fmt(i), fmt(lra)).unwrap();
}

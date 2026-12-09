//! Writes a deterministic test program as interleaved f32 PCM.
//!
//! The content is defined in continuous time (filters and envelopes are
//! derived from the sample rate), so the same program can be rendered at
//! different sample rates.
//!
//! Usage: mkprogram <rate> <channels> <seconds> <gain_db> <out.f32|->

use std::f64::consts::PI;
use std::io::{self, BufWriter, Write};

struct Lcg(u64);
impl Lcg {
    fn next(&mut self) -> f64 {
        self.0 = self
            .0
            .wrapping_mul(6364136223846793005)
            .wrapping_add(1442695040888963407);
        ((self.0 >> 11) as f64) / ((1u64 << 53) as f64)
    }
}

fn main() {
    let a: Vec<String> = std::env::args().collect();
    if a.len() != 6 {
        eprintln!("usage: {} <rate> <channels> <seconds> <gain_db> <out.f32|->", a[0]);
        std::process::exit(2);
    }
    let rate: f64 = a[1].parse().unwrap();
    let ch: usize = a[2].parse().unwrap();
    let secs: f64 = a[3].parse().unwrap();
    let gain = 10f64.powf(a[4].parse::<f64>().unwrap() / 20.0);
    let mut w: Box<dyn Write> = if a[5] == "-" {
        Box::new(BufWriter::new(io::stdout()))
    } else {
        Box::new(BufWriter::new(std::fs::File::create(&a[5]).unwrap()))
    };
    let n = (rate * secs) as usize;
    let mut rng = Lcg(0x5eed);
    // one new syllable target every 125 ms of program time
    let syllable = (rate * 0.125).round() as usize;
    let env_a = 1.0 - (-1.0 / (0.03 * rate)).exp();
    let noise_a = 1.0 - (-2.0 * PI * 1500.0 / rate).exp();
    let mut env = 0.0f64;
    let mut target = 0.3f64;
    let mut lp = 0.0f64;
    for i in 0..n {
        if i % syllable.max(1) == 0 {
            let r = rng.next();
            target = if r < 0.15 { 0.02 } else { 0.1 + 0.9 * rng.next() };
        }
        env += (target - env) * env_a;
        let t = i as f64 / rate;
        let voice = (2.0 * PI * 180.0 * t).sin()
            + 0.5 * (2.0 * PI * 720.0 * t).sin()
            + 0.25 * (2.0 * PI * 2400.0 * t).sin();
        let bed = 0.35 * (2.0 * PI * 45.0 * t).sin() + 0.2 * (2.0 * PI * 90.0 * t).sin();
        lp += (rng.next() - 0.5 - lp) * noise_a;
        let s = gain * (env * (0.2 * voice + 1.2 * lp) + 0.25 * bed);
        for c in 0..ch {
            let s = if c % 2 == 1 { s * 0.8 } else { s };
            w.write_all(&(s as f32).to_le_bytes()).unwrap();
        }
    }
}

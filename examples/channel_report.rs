//! Summary report for a synthetic vibration channel recorded as `f32`.
//!
//! The channel is stationary, so the figures for longer recordings should
//! only differ by sampling noise.  A copy of the very same samples widened to
//! `f64` is reported next to each `f32` figure as a cross-check.
//!
//! Run with `cargo run --release --example channel_report`.

use ndarray::{stack, Array1, Array2, Axis};
use ndarray_stats::{CorrelationExt, SummaryStatisticsExt};

/// Small deterministic generator (splitmix64 + Box-Muller) so the report is
/// reproducible without extra dependencies.
struct Gen(u64);

impl Gen {
    fn next_u64(&mut self) -> u64 {
        self.0 = self.0.wrapping_add(0x9E37_79B9_7F4A_7C15);
        let mut z = self.0;
        z = (z ^ (z >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
        z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
        z ^ (z >> 31)
    }
    fn uniform(&mut self) -> f64 {
        ((self.next_u64() >> 11) as f64 + 0.5) / (1u64 << 53) as f64
    }
    fn normal(&mut self) -> f64 {
        let u = self.uniform();
        let v = self.uniform();
        (-2.0 * u.ln()).sqrt() * (2.0 * std::f64::consts::PI * v).cos()
    }
}

fn channel(n: usize, seed: u64) -> (Array1<f32>, Array1<f32>, Array1<f32>) {
    let mut g = Gen(seed);
    let mut a = Vec::with_capacity(n);
    let mut b = Vec::with_capacity(n);
    let mut w = Vec::with_capacity(n);
    for i in 0..n {
        let z = g.normal();
        let e = g.normal();
        // skewed amplitude around a working point
        a.push((4.0 + 0.8 * (z + 0.25 * z * z)) as f32);
        // second sensor on the same mount
        b.push((2.5 + 0.6 * (0.9 * z + 0.43 * e)) as f32);
        // quality weight; samples flagged by the gate get weight 0
        let q = (0.5 * g.normal()).exp();
        w.push(if i % 97 == 0 { 0.0 } else { q as f32 });
    }
    (Array1::from(a), Array1::from(b), Array1::from(w))
}

fn main() {
    println!(
        "{:>9} | {:>12} {:>12} | {:>10} {:>10} | {:>10} {:>10} | {:>11} {:>11} | {:>10}",
        "samples", "std f32", "std f64", "skew f32", "skew f64", "kurt f32", "kurt f64",
        "wstd f32", "wstd f64", "corr[0,0]"
    );
    for &n in &[250_000usize, 1_000_000, 4_000_000, 16_000_000] {
        let (a, b, w) = channel(n, 7);
        let a64 = a.mapv(f64::from);
        let w64 = w.mapv(f64::from);

        let cm = a.central_moments(2).unwrap();
        let cm64 = a64.central_moments(2).unwrap();
        let pair: Array2<f32> = stack(Axis(0), &[a.view(), b.view()]).unwrap();
        let corr = pair.pearson_correlation().unwrap();

        println!(
            "{:>9} | {:>12.6} {:>12.6} | {:>10.6} {:>10.6} | {:>10.6} {:>10.6} | {:>11.6} {:>11.6} | {:>10.6}",
            n,
            cm[2].sqrt(),
            cm64[2].sqrt(),
            a.skewness().unwrap(),
            a64.skewness().unwrap(),
            a.kurtosis().unwrap(),
            a64.kurtosis().unwrap(),
            a.weighted_std(&w, 0.0).unwrap(),
            a64.weighted_std(&w64, 0.0).unwrap(),
            corr[[0, 0]],
        );
    }
}

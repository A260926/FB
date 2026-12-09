use adwin_kernel::AdaptiveWindowing;
use std::time::Instant;

struct Lcg(u64);

impl Lcg {
    fn uniform(&mut self) -> f64 {
        self.0 = self
            .0
            .wrapping_mul(6364136223846793005)
            .wrapping_add(1442695040888963407);
        ((self.0 >> 11) as f64) / ((1u64 << 53) as f64)
    }

    fn normal(&mut self) -> f64 {
        let a = self.uniform().max(1e-300);
        let b = self.uniform();
        (-2.0 * a.ln()).sqrt() * (2.0 * std::f64::consts::PI * b).cos()
    }
}

fn detector() -> AdaptiveWindowing {
    AdaptiveWindowing::new(0.002, 32, 5, 5, 10)
}

fn latency_ms(n: usize, jump_at: usize, seed: u64) -> Vec<f64> {
    let mut rng = Lcg(seed);
    (0..n)
        .map(|i| {
            let base = if i >= jump_at { 124.0 } else { 120.0 };
            base + 8.0 * rng.normal()
        })
        .collect()
}

fn alarms(stream: &[f64], factor: f64) -> Vec<usize> {
    let mut d = detector();
    let mut out = Vec::new();
    for (i, &x) in stream.iter().enumerate() {
        if d.update(x * factor) {
            out.push(i);
        }
    }
    out
}

fn main() {
    let stream = latency_ms(6000, 3000, 7);
    println!("latency stream: 6000 points, mean 120 -> 124 at index 3000");
    for (unit, factor) in [("ms", 1.0), ("s", 1e-3), ("us", 1e3)] {
        println!("  fed in {:>2}: alarms at {:?}", unit, alarms(&stream, factor));
    }

    println!("stationary 0/1 error stream, timing per 50k points:");
    let mut rng = Lcg(11);
    let mut d = detector();
    let mut t = Instant::now();
    for i in 1..=300_000usize {
        let x = if rng.uniform() < 0.1 { 1.0 } else { 0.0 };
        d.update(x);
        if i % 50_000 == 0 {
            println!(
                "  {:>7} points  width {:>7}  last block {:>8.1} ms",
                i,
                d.width(),
                t.elapsed().as_secs_f64() * 1e3
            );
            t = Instant::now();
        }
    }
}

//! Regression tests for the numerically stable summary-statistics and
//! correlation kernels.
//!
//! The generator below is the same deterministic splitmix64 + Box-Muller
//! channel used by `examples/channel_report.rs` (seed `7`), which reproduces
//! the report quoted in the task description. The reference values were
//! cross-checked against an independent `math.fsum` oracle over the exact
//! stored samples.

use approx::assert_abs_diff_eq;
use ndarray::{array, stack, Array1, Array2, Axis};
use ndarray_stats::{CorrelationExt, SummaryStatisticsExt};

/// Small deterministic generator (splitmix64 + Box-Muller).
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

/// The two-sensor vibration channel with a quality weight that is zero every
/// 97 samples (including the very first sample).
fn channel(n: usize, seed: u64) -> (Array1<f32>, Array1<f32>, Array1<f32>) {
    let mut g = Gen(seed);
    let mut a = Vec::with_capacity(n);
    let mut b = Vec::with_capacity(n);
    let mut w = Vec::with_capacity(n);
    for i in 0..n {
        let z = g.normal();
        let e = g.normal();
        a.push((4.0 + 0.8 * (z + 0.25 * z * z)) as f32);
        b.push((2.5 + 0.6 * (0.9 * z + 0.43 * e)) as f32);
        let q = (0.5 * g.normal()).exp();
        w.push(if i % 97 == 0 { 0.0 } else { q as f32 });
    }
    (Array1::from(a), Array1::from(b), Array1::from(w))
}

#[test]
fn channel_report_f32_matches_widened_f64_and_reference() {
    let (a, b, w) = channel(250_000, 7);
    let a64 = a.mapv(f64::from);
    let w64 = w.mapv(f64::from);

    let std32: f32 = a.central_moments(2).unwrap()[2].sqrt();
    let std64: f64 = a64.central_moments(2).unwrap()[2].sqrt();
    assert_abs_diff_eq!(std32 as f64, 0.848_195_471_369_006_2, epsilon = 1e-6);
    assert_abs_diff_eq!(std64, 0.848_195_471_369_006_2, epsilon = 1e-12);

    let skew32: f32 = a.skewness().unwrap();
    let skew64: f64 = a64.skewness().unwrap();
    assert_abs_diff_eq!(skew32 as f64, 1.361_115_568_400_883, epsilon = 2e-6);
    assert_abs_diff_eq!(skew64, 1.361_115_568_400_883, epsilon = 1e-10);

    let kurt32: f32 = a.kurtosis().unwrap();
    let kurt64: f64 = a64.kurtosis().unwrap();
    assert_abs_diff_eq!(kurt32 as f64, 5.521_592_182_434_889_5, epsilon = 2e-6);
    assert_abs_diff_eq!(kurt64, 5.521_592_182_434_889_5, epsilon = 1e-10);

    // The first weight is zero: the old West recurrence produced NaN here.
    let wstd32: f32 = a.weighted_std(&w, 0.0).unwrap();
    let wstd64: f64 = a64.weighted_std(&w64, 0.0).unwrap();
    assert!(wstd32.is_finite());
    assert!(wstd64.is_finite());
    assert_abs_diff_eq!(wstd32 as f64, 0.849_757_753_230_477_9, epsilon = 1e-5);
    assert_abs_diff_eq!(wstd64, 0.849_757_753_230_477_9, epsilon = 1e-10);

    let pair: Array2<f32> = stack(Axis(0), &[a.view(), b.view()]).unwrap();
    let corr = pair.pearson_correlation().unwrap();
    let d00: f32 = corr[[0, 0]];
    let d11: f32 = corr[[1, 1]];
    let r01: f32 = corr[[0, 1]];
    assert_eq!(d00, 1.0);
    assert_eq!(d11, 1.0);
    assert_abs_diff_eq!(r01 as f64, 0.850_782_573, epsilon = 1e-5);
    for &v in corr.iter() {
        assert!(v.is_nan() || v.abs() <= 1.0);
    }
}

#[test]
fn weighted_stats_survive_zero_weights_and_extreme_scales() {
    let n = 4096usize;
    let a: Array1<f32> = (0..n)
        .map(|i| 0.5 + 0.1 * (i as f32 * 0.013).sin())
        .collect();
    let gate: Array1<f32> = (0..n)
        .map(|i| {
            if i % 3 == 0 {
                0.0
            } else {
                0.25 + 0.75 * (((i * 7) % 13) as f32 / 13.0)
            }
        })
        .collect();

    for scale in [1e-30_f32, 1.0, 1e30_f32] {
        let w = gate.mapv(|x| x * scale);
        let mean = a.weighted_mean(&w).unwrap();
        let var = a.weighted_var(&w, 0.0).unwrap();
        let std = a.weighted_std(&w, 0.0).unwrap();
        assert!(
            mean.is_finite() && var.is_finite() && std.is_finite(),
            "non-finite weighted statistic at scale {scale}: {mean} {var} {std}"
        );
    }

    // Explicit leading zero weight.
    let mut w0 = gate.clone();
    w0[0] = 0.0;
    assert!(a.weighted_var(&w0, 0.0).unwrap().is_finite());
    assert!(a.weighted_std(&w0, 0.0).unwrap().is_finite());
    assert!(a.weighted_mean(&w0).unwrap().is_finite());

    // f32 accumulation (promoted internally) agrees with the f64 widened
    // input within the required relative tolerance.
    let w = gate.mapv(|x| x * 1e6);
    let a64 = a.mapv(f64::from);
    let w64 = w.mapv(f64::from);
    let var32 = a.weighted_var(&w, 0.0).unwrap() as f64;
    let var64 = a64.weighted_var(&w64, 0.0).unwrap();
    assert_abs_diff_eq!(var32, var64, epsilon = 1e-5 * var64.abs().max(1e-30));
}

#[test]
fn large_mean_f64_moments_are_shift_invariant() {
    let n = 200_000usize;
    // Timestamp-like channel: mean is ~1e12 while the dispersion is ~1e6.
    let x: Array1<f64> = (0..n)
        .map(|i| {
            1e12
                + 1e6
                    * ((i as f64 * 0.013).sin() + 0.5 * (i as f64 * 0.007).sin())
        })
        .collect();
    let shifted = x.mapv(|v| v + 1e15);

    for order in [2u16, 3, 4] {
        let m1 = x.central_moments(order).unwrap();
        let m2 = shifted.central_moments(order).unwrap();
        for k in 2..=order as usize {
            let scale = m1[k].abs().max(1.0);
            assert!(
                (m1[k] - m2[k]).abs() / scale < 1e-10,
                "order {order} moment {k} changed under shift: {} vs {}",
                m1[k],
                m2[k]
            );
        }
    }

    let skew1 = x.skewness().unwrap();
    let skew2 = shifted.skewness().unwrap();
    assert!((skew1 - skew2).abs() / skew1.abs().max(1.0) < 1e-10);

    let kurt1 = x.kurtosis().unwrap();
    let kurt2 = shifted.kurtosis().unwrap();
    assert!((kurt1 - kurt2).abs() / kurt1.abs() < 1e-10);
}

#[test]
fn correlation_constant_rows_are_nan_and_linear_rows_are_one() {
    let linear: Array2<f32> = array![
        [1.0_f32, 2.0, 3.0, 4.0],
        [5.0, 6.0, 7.0, 8.0]
    ];
    let r = linear.pearson_correlation().unwrap();
    let d00: f32 = r[[0, 0]];
    let d11: f32 = r[[1, 1]];
    let r01: f32 = r[[0, 1]];
    assert_eq!(d00, 1.0);
    assert_eq!(d11, 1.0);
    assert_abs_diff_eq!(r01 as f64, 1.0_f64, epsilon = 1e-6);

    let constant = Array2::from_elem((2, 4), 3.0_f32);
    let rc = constant.pearson_correlation().unwrap();
    assert!(rc.iter().all(|v| v.is_nan()));
}

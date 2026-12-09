// ADaptive WINdowing (ADWIN) drift detector.
//
// The implementation follows Bifet & Gavaldà (2007) "Learning from time-changing
// data with adaptive windowing" and Babcock et al. (2003) for the streaming
// variance update. The algorithm maintains an exponentially-bucketed window: each
// bucket-list slot `i` holds up to `max_buckets+1` summary entries, each summary
// representing 2^i data points. New points enter slot 0; when a slot overflows
// its first two entries are merged into the next slot. Compression runs on every
// insertion (as in the reference kernel), so every slot stays bounded and neither
// runtime nor memory grows with the stream length.
//
// On every update (modulated by `clock`), all possible cut points of the window
// are checked: if `|mean(W0) - mean(W1)| > epsilon_cut` the oldest bucket is
// dropped and the algorithm reports drift.
//
// Two correctness fixes over a naive port:
//
// 1. Scale invariance. Every term of the cut epsilon must be homogeneous in
//    the data units. The textbook Bernstein term is written with a known
//    value range (the reference kernel hard-codes it to one), which silently
//    assumes values of order one and makes the decision depend on the
//    measurement unit. Here the range is estimated from the window's own
//    standard deviation, so both epsilon terms scale exactly like the data
//    and the decision is invariant under an exact rescaling of the stream.
// 2. Internal power-of-two rescaling. Values are internally multiplied by a
//    power-of-two factor so their magnitude stays in a fixed O(1) band. Every
//    rescaling multiplication (and its square, used for variances) is exact in
//    f64, which keeps the detector's decisions bit-for-bit identical under any
//    exact rescaling of the input and prevents variance underflow on very small
//    magnitudes and overflow on very large ones. Public totals/variances are
//    converted back to the input scale on access.

/// Inclusive lower bound of the internal magnitude band.
const SCALE_TARGET_MIN: f64 = 1.0;
/// Exclusive upper bound of the internal magnitude band (a power of two).
///
/// The band spans exactly one octave. Any nonzero value is mapped into it with
/// a single power-of-two factor, so two input streams differing only by an
/// exact power-of-two multiplier produce bit-identical internal states from
/// their first nonzero value onward.
const SCALE_TARGET_MAX: f64 = 2.0;

/// Multiplier turning the window standard deviation into the value-range
/// estimate used by the Bernstein term of the cut epsilon. The textbook
/// formula takes the range as a known constant (implicitly `1`); deriving it
/// from the observed standard deviation keeps the term homogeneous in the
/// data units while still bounding the concentration of a cut statistic.
const RANGE_SIGMA_MULT: f64 = 3.0;

/// Smallest power of two `>= x` (`x` must be finite and strictly positive).
fn pow2_ge(x: f64) -> f64 {
    let bits = x.to_bits();
    let exponent = ((bits >> 52) & 0x7ff) as i32 - 1023;
    let mantissa = bits & 0x000f_ffff_ffff_ffff;
    if mantissa == 0 {
        2f64.powi(exponent)
    } else {
        2f64.powi(exponent + 1)
    }
}

/// Largest power of two `<= x` (`x` must be finite and strictly positive).
fn pow2_le(x: f64) -> f64 {
    let bits = x.to_bits();
    let exponent = ((bits >> 52) & 0x7ff) as i32 - 1023;
    2f64.powi(exponent)
}

#[derive(Clone, Debug)]
struct Bucket {
    max_size: usize,
    count: usize,
    // Allocated once with `max_size + 1` slots and never resized: a slot is
    // compressed as soon as it holds `max_size + 1` entries, so active entries
    // always fit.
    totals: Vec<f64>,
    variances: Vec<f64>,
}

impl Bucket {
    fn new(max_size: usize) -> Self {
        let cap = max_size + 1;
        Self {
            max_size,
            count: 0,
            totals: vec![0.0; cap],
            variances: vec![0.0; cap],
        }
    }

    #[inline]
    fn is_full(&self) -> bool {
        self.count == self.max_size + 1
    }

    #[inline]
    fn insert_data(&mut self, value: f64, variance: f64) {
        let i = self.count;
        self.totals[i] = value;
        self.variances[i] = variance;
        self.count += 1;
    }

    /// Drops the two oldest entries (shifted to the front) and returns their
    /// summaries. The backing allocation is untouched.
    #[inline]
    fn merge_first_two(&mut self) -> (f64, f64, f64, f64) {
        let t0 = self.totals[0];
        let t1 = self.totals[1];
        let v0 = self.variances[0];
        let v1 = self.variances[1];
        let c = self.count;
        self.totals.copy_within(2..c, 0);
        self.variances.copy_within(2..c, 0);
        self.count = c - 2;
        (t0, t1, v0, v1)
    }

    #[inline]
    fn remove_first(&mut self) {
        let c = self.count;
        self.totals.copy_within(1..c, 0);
        self.variances.copy_within(1..c, 0);
        self.count -= 1;
    }

    #[inline]
    fn total_at(&self, index: usize) -> f64 {
        self.totals[index]
    }

    #[inline]
    fn variance_at(&self, index: usize) -> f64 {
        self.variances[index]
    }
}

#[derive(Clone, Debug)]
pub struct AdaptiveWindowing {
    delta: f64,
    clock: i32,
    max_buckets: usize,
    // Stored as f64 (rather than the i32 the Python API exposes) because
    // `detect_change`'s hot loop compares them against `width`/`n0`/`n1`,
    // which are all f64. Casting on each comparison would just add noise.
    min_window_length: f64,
    grace_period: f64,

    // Power-of-two factor mapping input units to internal units. Always 1.0
    // until the first value outside the magnitude band is seen.
    scale: f64,

    total: f64,
    variance: f64,
    width: f64,
    total_width: f64,

    n_buckets: i32,
    max_n_buckets: i32,
    tick: i32,
    n_detections: i32,

    bucket_list: Vec<Bucket>,
}

impl AdaptiveWindowing {
    pub fn new(
        delta: f64,
        clock: i32,
        max_buckets: usize,
        min_window_length: i32,
        grace_period: i32,
    ) -> Self {
        Self {
            delta,
            clock,
            max_buckets,
            min_window_length: min_window_length as f64,
            grace_period: grace_period as f64,

            scale: 1.0,

            total: 0.0,
            variance: 0.0,
            width: 0.0,
            total_width: 0.0,

            n_buckets: 0,
            max_n_buckets: 0,
            tick: 0,
            n_detections: 0,

            bucket_list: vec![Bucket::new(max_buckets)],
        }
    }

    pub fn update(&mut self, value: f64) -> bool {
        self.insert_element(value);
        self.detect_change()
    }

    pub fn n_detections(&self) -> i32 {
        self.n_detections
    }
    pub fn width(&self) -> f64 {
        self.width
    }
    pub fn total(&self) -> f64 {
        // Division by a power of two is exact, so this reconstructs the
        // input-scale sum without additional rounding.
        self.total / self.scale
    }
    pub fn variance(&self) -> f64 {
        self.variance / (self.scale * self.scale)
    }
    pub fn variance_in_window(&self) -> f64 {
        self.variance / self.width / (self.scale * self.scale)
    }

    /// If the value's magnitude (in the current internal scale) leaves the
    /// O(1) band, multiplies all stored summaries by a power of two so that it
    /// re-enters the band. Power-of-two products are exact in f64, including
    /// the squared factor used for variances.
    fn maintain_scale(&mut self, value: f64) {
        let magnitude = value.abs();
        if !magnitude.is_finite() || magnitude == 0.0 {
            return;
        }
        let scaled_magnitude = magnitude * self.scale;
        if !scaled_magnitude.is_finite() || scaled_magnitude == 0.0 {
            return;
        }

        let factor = if scaled_magnitude < SCALE_TARGET_MIN {
            pow2_ge(SCALE_TARGET_MIN / scaled_magnitude)
        } else if scaled_magnitude > SCALE_TARGET_MAX {
            pow2_le(SCALE_TARGET_MAX / scaled_magnitude)
        } else {
            1.0
        };
        if factor == 1.0 || !factor.is_finite() || factor <= 0.0 {
            return;
        }
        // Refuse a rescaling that would push the accumulated scale itself out
        // of the finite f64 range; keeping the current scale degrades gracefully.
        if !(self.scale * factor).is_finite() {
            return;
        }

        let factor_sq = factor * factor;
        for bucket in self.bucket_list.iter_mut() {
            for t in bucket.totals[..bucket.count].iter_mut() {
                *t *= factor;
            }
            for v in bucket.variances[..bucket.count].iter_mut() {
                *v *= factor_sq;
            }
        }
        self.total *= factor;
        self.variance *= factor_sq;
        self.scale *= factor;
    }

    fn insert_element(&mut self, value: f64) {
        self.maintain_scale(value);
        let value = value * self.scale;

        // The first bucket always exists; insertion can never panic.
        self.bucket_list[0].insert_data(value, 0.0);
        self.n_buckets += 1;
        if self.n_buckets > self.max_n_buckets {
            self.max_n_buckets = self.n_buckets;
        }

        // Welford-style streaming variance update. Order of operations is fixed
        // so f64 rounding is deterministic across runs.
        self.width += 1.0;
        let mut incremental_variance = 0.0;
        if self.width > 1.0 {
            let delta_v = value - self.total / (self.width - 1.0);
            incremental_variance = (self.width - 1.0) * delta_v * delta_v / self.width;
        }
        self.variance += incremental_variance;
        self.total += value;

        // Compress on every insertion so slot 0 (and every other slot) stays
        // bounded; this is what keeps per-update cost constant in stream length.
        self.compress_buckets();
    }

    fn delete_element(&mut self) -> f64 {
        let last = self.bucket_list.len() - 1;
        let n = (1u64 << last) as f64;
        let (u, v) = {
            let bucket = &self.bucket_list[last];
            (bucket.total_at(0), bucket.variance_at(0))
        };
        let mu = u / n;

        self.width -= n;
        self.total -= u;
        let mu_window = self.total / self.width;
        let inc = v + n * self.width * (mu - mu_window) * (mu - mu_window) / (n + self.width);
        self.variance -= inc;

        self.bucket_list[last].remove_first();
        self.n_buckets -= 1;

        // Pop the empty trailing bucket so subsequent iterations don't see it.
        if self.bucket_list[last].count == 0 {
            self.bucket_list.pop();
        }

        n
    }

    fn compress_buckets(&mut self) {
        let mut idx = 0usize;
        loop {
            if !self.bucket_list[idx].is_full() {
                break;
            }

            let n1 = (1u64 << idx) as f64;
            let (t0, t1, v0, v1) = self.bucket_list[idx].merge_first_two();
            let mu1 = t0 / n1;
            let mu2 = t1 / n1;
            let total12 = t0 + t1;
            let temp = n1 * 0.5 * (mu1 - mu2) * (mu1 - mu2);
            let v12 = v0 + v1 + temp;

            // Allocate a new next bucket if needed, then insert the merged entry.
            if idx + 1 >= self.bucket_list.len() {
                self.bucket_list.push(Bucket::new(self.max_buckets));
            }
            self.bucket_list[idx + 1].insert_data(total12, v12);
            self.n_buckets += 1;

            // The next bucket is not yet full, so we're done.
            if !self.bucket_list[idx + 1].is_full() {
                break;
            }

            idx += 1;
        }
    }

    fn detect_change(&mut self) -> bool {
        let mut change_detected = false;
        self.tick += 1;

        if (self.tick % self.clock == 0) && (self.width > self.grace_period) {
            let mut reduce_width = true;
            while reduce_width {
                reduce_width = false;
                let mut exit_flag = false;
                let mut n0 = 0.0_f64;
                let mut n1 = self.width;
                let mut u0 = 0.0_f64;
                let mut u1 = self.total;

                let deque_len = self.bucket_list.len();

                'outer: for idx in (0..deque_len).rev() {
                    if exit_flag {
                        break;
                    }
                    let bucket_size = (1u64 << idx) as f64;
                    let bucket_current_idx = self.bucket_list[idx].count;
                    for k in 0..bucket_current_idx {
                        n0 += bucket_size;
                        n1 -= bucket_size;
                        let total_at = self.bucket_list[idx].total_at(k);
                        u0 += total_at;
                        u1 -= total_at;

                        if idx == 0 && k == bucket_current_idx - 1 {
                            exit_flag = true;
                            break;
                        }

                        let delta_mean = (u0 / n0) - (u1 / n1);
                        if n1 >= self.min_window_length
                            && n0 >= self.min_window_length
                            && self.evaluate_cut(n0, n1, delta_mean, self.delta)
                        {
                            reduce_width = true;
                            change_detected = true;
                            if self.width > 0.0 {
                                self.delete_element();
                                break 'outer;
                            }
                        }
                    }
                }
            }
        }

        self.total_width += self.width;
        if change_detected {
            self.n_detections += 1;
        }
        change_detected
    }

    fn evaluate_cut(&self, n0: f64, n1: f64, delta_mean: f64, delta: f64) -> bool {
        let delta_prime = (2.0 * self.width.ln() / delta).ln();
        let m_recip = 1.0 / (n0 - self.min_window_length + 1.0)
            + 1.0 / (n1 - self.min_window_length + 1.0);
        // Every term in epsilon must scale like the data so the decision is
        // invariant under an exact rescaling of the stream. The textbook
        // formula writes the Bernstein term with a fixed value range
        // (implicitly one); here the range is estimated from the window's
        // standard deviation instead, which is unit-consistent and recovers
        // after an outlier has aged out of the window.
        let variance_in_window = (self.variance / self.width).max(0.0);
        let value_range = RANGE_SIGMA_MULT * variance_in_window.sqrt();
        let epsilon = (2.0 * m_recip * variance_in_window * delta_prime).sqrt()
            + (2.0 / 3.0) * value_range * delta_prime * m_recip;
        delta_mean.abs() > epsilon
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn default_aw() -> AdaptiveWindowing {
        AdaptiveWindowing::new(0.002, 32, 5, 5, 10)
    }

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
        fn bernoulli(&mut self, p: f64) -> f64 {
            if self.uniform() < p {
                1.0
            } else {
                0.0
            }
        }
    }

    fn alarm_positions(stream: &[f64], factor: f64) -> (Vec<usize>, Vec<f64>) {
        let mut aw = default_aw();
        let mut alarms = Vec::new();
        let mut widths = Vec::with_capacity(stream.len());
        for (i, &x) in stream.iter().enumerate() {
            if aw.update(x * factor) {
                alarms.push(i);
            }
            widths.push(aw.width());
        }
        (alarms, widths)
    }

    #[test]
    fn first_update_no_drift() {
        let mut aw = default_aw();
        assert!(!aw.update(1.0));
        assert_eq!(aw.width(), 1.0);
        assert_eq!(aw.total(), 1.0);
        assert_eq!(aw.variance(), 0.0);
    }

    #[test]
    fn width_grows_with_constant_stream() {
        let mut aw = default_aw();
        for i in 1..=100 {
            aw.update(1.0);
            assert_eq!(aw.width(), i as f64);
        }
    }

    #[test]
    fn estimation_after_short_sequence() {
        let mut aw = default_aw();
        for v in [1.0, 2.0, 3.0, 4.0, 5.0] {
            aw.update(v);
        }
        assert_eq!(aw.total(), 15.0);
        assert_eq!(aw.width(), 5.0);
        // Sum of squared deviations from mean 3.0
        let expected = (1.0_f64 - 3.0).powi(2)
            + (2.0_f64 - 3.0).powi(2)
            + (3.0_f64 - 3.0).powi(2)
            + (4.0_f64 - 3.0).powi(2)
            + (5.0_f64 - 3.0).powi(2);
        assert!((aw.variance() - expected).abs() < 1e-9);
    }

    #[test]
    fn no_drift_in_constant_stream() {
        let mut aw = default_aw();
        for _ in 0..5_000 {
            assert!(!aw.update(1.0));
        }
        assert_eq!(aw.n_detections(), 0);
    }

    #[test]
    fn detects_large_shift() {
        let mut aw = AdaptiveWindowing::new(0.01, 32, 5, 5, 10);
        for _ in 0..200 {
            aw.update(0.0);
        }
        let mut detected = false;
        for _ in 0..200 {
            if aw.update(100.0) {
                detected = true;
                break;
            }
        }
        assert!(detected, "large shift must be detected");
    }

    #[test]
    fn decisions_are_identical_under_power_of_two_rescaling() {
        let mut rng = Lcg(7);
        let stream: Vec<f64> = (0..6000)
            .map(|i| {
                let base = if i >= 3000 { 124.0 } else { 120.0 };
                base + 8.0 * rng.normal()
            })
            .collect();
        let reference = alarm_positions(&stream, 1.0);
        for k in (-200..=200).step_by(25) {
            let scaled = alarm_positions(&stream, 2f64.powi(k));
            assert_eq!(scaled.0, reference.0, "alarms differ at scale 2^{}", k);
            assert_eq!(scaled.1, reference.1, "widths differ at scale 2^{}", k);
        }
    }

    #[test]
    fn tiny_magnitude_half_sigma_jump_detected_within_600_points() {
        for seed in 1..=10u64 {
            let mut rng = Lcg(seed);
            let stream: Vec<f64> = (0..6000)
                .map(|i| {
                    let base = if i >= 3000 { 1.24e-100 } else { 1.20e-100 };
                    base + 8e-102 * rng.normal()
                })
                .collect();
            let (alarms, _) = alarm_positions(&stream, 1.0);
            assert!(
                alarms.iter().all(|&i| i >= 3000),
                "seed {}: alarm before the change point: {:?}",
                seed,
                alarms
            );
            let first = alarms.first().copied().expect("tiny jump never detected");
            assert!(first - 3000 <= 600, "seed {}: detection too late ({})", seed, first - 3000);
        }
    }

    #[test]
    fn half_sigma_jump_detected_at_every_scale_without_prior_alarm() {
        for seed in 1..=10u64 {
            for k in [-60, 0, 60] {
                let mut rng = Lcg(seed);
                let mut aw = default_aw();
                let mut first: Option<usize> = None;
                for i in 0..6000usize {
                    let base = if i >= 3000 { 124.0 } else { 120.0 };
                    if aw.update((base + 8.0 * rng.normal()) * 2f64.powi(k)) {
                        assert!(i >= 3000, "alarm before change at scale 2^{}", k);
                        if first.is_none() {
                            first = Some(i);
                        }
                    }
                }
                let delay = first.expect("jump never detected") - 3000;
                assert!(delay <= 600, "seed {} scale 2^{}: delay {}", seed, k, delay);
            }
        }
    }

    #[test]
    fn small_jump_after_an_adapted_glitch_is_still_detected() {
        for seed in 1..=10u64 {
            let mut rng = Lcg(seed + 100);
            let mut aw = default_aw();
            let mut first_after_change: Option<usize> = None;
            for i in 0..6000usize {
                let base = if i >= 3000 { 124.0 } else { 120.0 };
                let mut v = base + 8.0 * rng.normal();
                if i == 1500 {
                    v += 400.0;
                }
                if aw.update(v) && first_after_change.is_none() && i >= 3000 {
                    first_after_change = Some(i);
                }
            }
            let delay = first_after_change.expect("post-glitch jump never detected") - 3000;
            assert!(delay <= 600, "seed {}: post-glitch delay {}", seed, delay);
        }
    }

    #[test]
    fn stationary_streams_have_at_most_one_false_alarm_per_three_million_points() {
        let seg = 500_000usize;
        let mut rng = Lcg(2024);
        let streams: [Vec<f64>; 6] = [
            (0..seg).map(|_| 100.0 + 5.0 * rng.normal()).collect(),
            (0..seg).map(|_| (rng.uniform() * 11.0).floor()).collect(),
            (0..seg).map(|_| rng.uniform()).collect(),
            vec![7.0f64; seg],
            (0..seg).map(|_| rng.bernoulli(0.5)).collect(),
            (0..seg).map(|_| rng.bernoulli(0.05)).collect(),
        ];
        let total: i32 = streams
            .iter()
            .map(|s| {
                let mut aw = default_aw();
                s.iter().map(|&x| aw.update(x) as i32).sum::<i32>()
            })
            .sum();
        assert!(total <= 1, "{} false alarms over 3M stationary points", total);
    }

    #[test]
    fn bucket_storage_stays_bounded_on_a_million_point_stream() {
        let mut rng = Lcg(11);
        let mut aw = default_aw();
        for _ in 0..1_000_000 {
            aw.update(rng.bernoulli(0.1));
        }
        // Each slot holds at most max_buckets + 1 entries; the number of slots
        // is logarithmic in the stream length (2^20 > 1e6), plus one spare.
        assert!(aw.bucket_list.len() <= 21);
        for bucket in &aw.bucket_list {
            assert!(bucket.count <= aw.max_buckets + 1);
        }
        assert!(aw.width() <= 1_000_000.0);
    }

    #[test]
    fn window_total_always_equals_exact_sum_of_retained_integers() {
        let mut rng = Lcg(4242);
        let mut aw = default_aw();
        let mut ring = std::collections::VecDeque::new();
        let mut exact_sum: i64 = 0;
        // Periodic large mean shifts force repeated bucket deletions, so the
        // invariant is checked while the window is shrinking as well as growing.
        for i in 0..200_000usize {
            let v = (rng.uniform() * 1000.0).floor() as i64 + (i / 2000) as i64 * 100_000;
            aw.update(v as f64);
            ring.push_back(v);
            exact_sum += v;
            let width = aw.width() as usize;
            while ring.len() > width {
                exact_sum -= ring.pop_front().unwrap();
            }
            assert_eq!(aw.total(), exact_sum as f64, "mismatch at index {}", i);
        }
    }
}

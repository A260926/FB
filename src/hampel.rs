/*
 * // Copyright (c) Radzivon Bartoshyk 3/2026. All rights reserved.
 * //
 * // Redistribution and use in source and binary forms, with or without modification,
 * // are permitted provided that the following conditions are met:
 * //
 * // 1.  Redistributions of source code must retain the above copyright notice, this
 * // list of conditions and the following disclaimer.
 * //
 * // 2.  Redistributions in binary form must reproduce the above copyright notice,
 * // this list of conditions and the following disclaimer in the documentation
 * // and/or other materials provided with the distribution.
 * //
 * // 3.  Neither the name of the copyright holder nor the names of its
 * // contributors may be used to endorse or promote products derived from
 * // this software without specific prior written permission.
 * //
 * // THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * // AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * // IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * // DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
 * // FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * // DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 * // SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 * // CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * // OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * // OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
use num_traits::AsPrimitive;
use num_traits::float::FloatCore;

/// Hampel filter for outlier detection in a sliding window.
/// Replaces outliers with the window median based on MAD (Median Absolute Deviation).
///
/// `WINDOW_SIZE` should be odd — even sizes have no true median (lower median is used).
/// Typical values: 3, 5, 7.
pub struct HampelFilter<T: FloatCore, const WINDOW_SIZE: usize> {
    /// Circular buffer holding the last WINDOW_SIZE samples in arrival order
    window: [T; WINDOW_SIZE],
    /// The first `filled` entries hold the same samples as `window`, in ascending order.
    /// Maintained incrementally, so the median is a lookup and the MAD a short merge.
    /// Windows up to `SMALL_WINDOW` use it only while warming up.
    sorted: [T; WINDOW_SIZE],
    /// Index of the oldest sample (next write position)
    oldest: usize,
    /// Precomputed: 1.4826 * n_sigma (1.4826 links MAD to std deviation for Gaussian data)
    coef: T,
    /// Number of samples seen so far, saturating at WINDOW_SIZE
    filled: usize,
}

#[inline(always)]
fn min<T: PartialOrd>(a: T, b: T) -> T {
    if b < a { b } else { a }
}

#[inline(always)]
fn max<T: PartialOrd>(a: T, b: T) -> T {
    if a < b { b } else { a }
}

impl<T: FloatCore + Default + 'static, const WINDOW_SIZE: usize> HampelFilter<T, WINDOW_SIZE>
where
    f64: AsPrimitive<T>,
{
    pub fn new(n_sigma: T) -> Self {
        assert!(WINDOW_SIZE >= 3, "WINDOW_SIZE must be at least 3");

        Self {
            window: [T::default(); WINDOW_SIZE],
            sorted: [T::default(); WINDOW_SIZE],
            oldest: 0,
            coef: 1.4826f64.as_() * n_sigma,
            filled: 0,
        }
    }

    #[inline]
    pub fn update(&mut self, x: T) -> T {
        let (median, mad) = if self.filled < WINDOW_SIZE {
            self.warm_up(x)
        } else if WINDOW_SIZE <= SMALL_WINDOW {
            self.push_ring(x);
            self.small_median_mad()
        } else {
            self.push_full(x)
        };

        if (x - median).abs() <= self.coef * mad {
            x
        } else {
            median
        }
    }

    /// Writes `x` into the ring buffer and returns the sample it replaced.
    #[inline(always)]
    fn push_ring(&mut self, x: T) -> T {
        // SAFETY: oldest is always in [0, WINDOW_SIZE) by construction
        let slot = unsafe { self.window.get_unchecked_mut(self.oldest) };
        let old = *slot;
        *slot = x;
        self.oldest += 1;
        if self.oldest == WINDOW_SIZE {
            self.oldest = 0;
        }
        old
    }

    /// Full window of 3, 4 or 5 samples: sort a copy of the ring buffer with a sorting
    /// network and read the (lower) median and MAD straight off it. Returns (median, MAD).
    #[inline(always)]
    fn small_median_mad(&self) -> (T, T) {
        let w = self.window;
        match WINDOW_SIZE {
            3 => {
                let (s0, s1, s2) = sort3(w[0], w[1], w[2]);
                // Deviations {0, s1 - s0, s2 - s1}: their median is the smaller nonzero one.
                (s1, min(s1 - s0, s2 - s1))
            }
            4 => {
                let (s0, s1, s2, _) = sort4(w[0], w[1], w[2], w[3]);
                // Deviations {0, s1 - s0, s2 - s1, s3 - s1}; s3 - s1 >= s2 - s1,
                // so the 2nd smallest is the smaller of the middle two.
                (s1, min(s1 - s0, s2 - s1))
            }
            5 => {
                let (s0, s1, s2, s3, s4) = sort5(w[0], w[1], w[2], w[3], w[4]);
                // Deviations: 0, then two ascending pairs (s2 - s1, s2 - s0) and
                // (s3 - s2, s4 - s2). The 3rd smallest overall is the 2nd smallest of the
                // two pairs merged.
                let (a0, a1) = (s2 - s1, s2 - s0);
                let (b0, b1) = (s3 - s2, s4 - s2);
                (s2, min(max(a0, b0), min(a1, b1)))
            }
            _ => unreachable!(),
        }
    }

    /// The first WINDOW_SIZE samples: plain insertion into the sorted prefix.
    /// Kept out of line so the steady-state `update` stays small enough to inline.
    #[cold]
    #[inline(never)]
    fn warm_up(&mut self, x: T) -> (T, T) {
        self.push_ring(x);
        let n = self.filled;
        let q = self.sorted[..n].iter().filter(|&&e| e < x).count();
        self.sorted.copy_within(q..n, q + 1);
        self.sorted[q] = x;
        self.filled += 1;
        self.median_mad(n + 1)
    }

    /// Full window larger than SMALL_WINDOW: updates `sorted` and returns (median, MAD).
    #[inline(always)]
    fn push_full(&mut self, x: T) -> (T, T) {
        let old = self.push_ring(x);

        // p: position of `old` (first element not less than it);
        // q: insertion position of `x` before `old` is removed.
        let mut p = 0usize;
        let mut q = 0usize;
        for &e in self.sorted.iter() {
            p += (e < old) as usize;
            q += (e < x) as usize;
        }

        // `sorted` is a permutation of `window`, so `old` is present and p < WINDOW_SIZE.
        // Only a NaN breaks the ordering this relies on; then the lookup can miss,
        // and the sorted copy is rebuilt from the ring buffer instead.
        if self.sorted.get(p).is_some_and(|&e| e == old) {
            // Insertion position of `x` once `old` is gone
            let r = q - (old < x) as usize;
            let s = self.sorted;
            for i in 0..WINDOW_SIZE {
                let below = s[i.saturating_sub(1)];
                let here = s[i];
                let above = s[if i + 1 < WINDOW_SIZE {
                    i + 1
                } else {
                    WINDOW_SIZE - 1
                }];
                // With `old` removed, element i comes from `here` or `above`,
                // element i - 1 from `below` or `here`.
                let without_i = if i < p { here } else { above };
                let without_prev = if i <= p { below } else { here };
                self.sorted[i] = if i < r {
                    without_i
                } else if i == r {
                    x
                } else {
                    without_prev
                };
            }
        } else {
            self.rebuild_sorted();
        }

        self.median_mad(WINDOW_SIZE)
    }

    #[cold]
    #[inline(never)]
    fn rebuild_sorted(&mut self) {
        self.sorted = self.window;
        for i in 1..WINDOW_SIZE {
            let v = self.sorted[i];
            let mut j = i;
            while j > 0 && v < self.sorted[j - 1] {
                self.sorted[j] = self.sorted[j - 1];
                j -= 1;
            }
            self.sorted[j] = v;
        }
    }

    /// Lower median and MAD of the first `n` (>= 1) entries of `sorted`.
    #[inline(always)]
    fn median_mad(&self, n: usize) -> (T, T) {
        let s = &self.sorted[..n];
        let mid = (n - 1) / 2;
        let median = s[mid];
        // Deviations below the median, s[mid], s[mid-1], ..., s[0], are ascending,
        // and so are those above it, s[mid+1], ..., s[n-1]. Merge the two runs
        // up to the mid-th smallest deviation. The left run holds mid + 1 values,
        // so it never runs out within mid + 1 steps; the right run can.
        let mut left = mid + 1; // left candidate is s[left - 1]
        let mut right = mid + 1; // right candidate is s[right]
        let mut mad = T::zero();
        for _ in 0..=mid {
            let dl = median - s[left - 1];
            let dr = if right < n {
                s[right] - median
            } else {
                T::infinity()
            };
            let take_left = dl <= dr;
            mad = if take_left { dl } else { dr };
            left -= take_left as usize;
            right += (!take_left) as usize;
        }
        (median, mad)
    }
}

/// Windows up to this size use a sorting network on the full window instead of the
/// incrementally sorted copy.
const SMALL_WINDOW: usize = 5;

/// Compare-exchange: returns (min, max).
#[inline(always)]
fn cas<T: PartialOrd + Copy>(a: T, b: T) -> (T, T) {
    (min(a, b), max(a, b))
}

#[inline(always)]
fn sort3<T: PartialOrd + Copy>(a: T, b: T, c: T) -> (T, T, T) {
    let (a, b) = cas(a, b);
    let (b, c) = cas(b, c);
    let (a, b) = cas(a, b);
    (a, b, c)
}

#[inline(always)]
fn sort4<T: PartialOrd + Copy>(a: T, b: T, c: T, d: T) -> (T, T, T, T) {
    let (a, b) = cas(a, b);
    let (c, d) = cas(c, d);
    let (a, c) = cas(a, c);
    let (b, d) = cas(b, d);
    let (b, c) = cas(b, c);
    (a, b, c, d)
}

#[inline(always)]
fn sort5<T: PartialOrd + Copy>(a: T, b: T, c: T, d: T, e: T) -> (T, T, T, T, T) {
    let (a, b) = cas(a, b);
    let (d, e) = cas(d, e);
    let (c, e) = cas(c, e);
    let (c, d) = cas(c, d);
    let (b, e) = cas(b, e);
    let (a, d) = cas(a, d);
    let (a, c) = cas(a, c);
    let (b, d) = cas(b, d);
    let (b, c) = cas(b, c);
    (a, b, c, d, e)
}

#[cfg(test)]
mod tests {
    use super::*;

    /// 0-1 principle: a comparator network sorts every input iff it sorts every 0/1 input.
    #[test]
    fn test_sorting_networks() {
        let bit = |m: u32, i: u32| ((m >> i) & 1) as f32;
        for m in 0..8 {
            let (a, b, c) = sort3(bit(m, 0), bit(m, 1), bit(m, 2));
            assert!(a <= b && b <= c, "sort3 failed for {m:03b}");
        }
        for m in 0..16 {
            let (a, b, c, d) = sort4(bit(m, 0), bit(m, 1), bit(m, 2), bit(m, 3));
            assert!(a <= b && b <= c && c <= d, "sort4 failed for {m:04b}");
        }
        for m in 0..32 {
            let (a, b, c, d, e) = sort5(bit(m, 0), bit(m, 1), bit(m, 2), bit(m, 3), bit(m, 4));
            assert!(
                a <= b && b <= c && c <= d && d <= e,
                "sort5 failed for {m:05b}"
            );
        }
    }

    /// Straightforward Hampel filter: sort the window, take the lower median,
    /// sort the absolute deviations, take their lower median.
    fn reference<const W: usize>(input: &[f64], n_sigma: f64) -> Vec<f64> {
        let coef = 1.4826 * n_sigma;
        (0..input.len())
            .map(|i| {
                let x = input[i];
                let mut w: Vec<f64> = input[i.saturating_sub(W - 1)..=i].to_vec();
                w.sort_by(|a, b| a.partial_cmp(b).unwrap());
                let mid = (w.len() - 1) / 2;
                let median = w[mid];
                let mut dev: Vec<f64> = w.iter().map(|v| (v - median).abs()).collect();
                dev.sort_by(|a, b| a.partial_cmp(b).unwrap());
                let mad = dev[mid];
                if (x - median).abs() <= coef * mad {
                    x
                } else {
                    median
                }
            })
            .collect()
    }

    /// Noisy sine with spikes; `quantize` forces many duplicate values.
    fn test_signal(n: usize, mut seed: u64, quantize: bool) -> Vec<f64> {
        let mut rnd = || {
            seed ^= seed << 13;
            seed ^= seed >> 7;
            seed ^= seed << 17;
            (seed >> 11) as f64 / (1u64 << 53) as f64
        };
        (0..n)
            .map(|i| {
                let mut v = (i as f64 * 0.05).sin() + (rnd() - 0.5) * 0.2;
                if rnd() < 0.05 {
                    v += (rnd() - 0.5) * 50.0;
                }
                if quantize { (v * 4.0).round() / 4.0 } else { v }
            })
            .collect()
    }

    fn check_against_reference<const W: usize>() {
        for seed in 1..20u64 {
            for quantize in [false, true] {
                let input = test_signal(500, seed * 7919, quantize);
                let expected = reference::<W>(&input, 3.0);
                let mut filter = HampelFilter::<f64, W>::new(3.0);
                for (i, (&x, &e)) in input.iter().zip(expected.iter()).enumerate() {
                    let got = filter.update(x);
                    assert_eq!(got, e, "W={W} seed={seed} quantize={quantize} i={i}");
                }
            }
        }
    }

    #[test]
    fn test_matches_reference() {
        check_against_reference::<3>();
        check_against_reference::<4>();
        check_against_reference::<5>();
        check_against_reference::<6>();
        check_against_reference::<7>();
        check_against_reference::<8>();
        check_against_reference::<9>();
        check_against_reference::<15>();
        check_against_reference::<32>();
    }

    #[test]
    fn test_recovers_after_nan() {
        let mut input = test_signal(200, 42, false);
        input[50] = f64::NAN;
        input[51] = f64::NAN;
        input[120] = f64::NAN;
        let mut filter = HampelFilter::<f64, 7>::new(3.0);
        let mut clean = HampelFilter::<f64, 7>::new(3.0);
        let output: Vec<f64> = input.iter().map(|&x| filter.update(x)).collect();
        // Once a NaN has left the window, the filter must agree with one fed clean data.
        let restart = 120 + 7;
        let expected: Vec<f64> = input[restart - 6..]
            .iter()
            .map(|&x| clean.update(x))
            .collect();
        assert_eq!(&output[restart..], &expected[6..]);
    }
}

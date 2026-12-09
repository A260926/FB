//! Numerically stable, allocation-free engine for hypergeometric point
//! masses, tail probabilities and Fisher's exact test.
//!
//! The previous implementation summed `ln_pmf(...).exp()` over every table
//! from an edge of the support. On large populations that (a) underflowed to
//! zero or lost all relative accuracy in deep tails, (b) could produce
//! "probabilities" outside `[0, 1]` (even negative values) through
//! cancellation, and (c) cost O(support width) work per call.
//!
//! The engine instead walks the hypergeometric recurrence ratios
//!
//! ```text
//! P(k-1)/P(k) = k/(K-k+1) * (F-n+k)/(n-k+1)
//! P(k+1)/P(k) = (K-k)/(k+1) * (n-k)/(F-n+k+1),   F = N-K
//! ```
//!
//! with compensated summation. Two code paths are selected from the support
//! width:
//!
//! * narrow support: every mass is expressed relative to the mode and
//!   divided by one shared normalization sum, so all tails share the same
//!   unit and `cdf(x) + sf(x) == 1` to roundoff;
//! * wide support: each tail is anchored at its own `ln_pmf` and corrected
//!   by a short flank walk that never crosses the mode, and the two tails
//!   are renormalized as a pair. This avoids the O(support width)
//!   normalization walk on tables with millions of cells.
//!
//! Everything operates on stack-local scalars; no call allocates.

use crate::function::factorial::ln_binomial;
#[cfg(not(feature = "std"))]
use num_traits::Float as _;

/// Flank walks stop once the next relative weight drops below this: the
/// discarded geometric remainder is then far below the required accuracy.
const WALK_EPS: f64 = 1e-20;

/// Relative accuracy target for truncated flank walks: the dropped geometric
/// remainder is provably below this fraction of the accumulated sum.
const TAIL_TOL: f64 = 1e-12;

/// Whether every weight still to be added can be ignored. Walking away from
/// the mode, the ratio applied next, `r_next`, is the largest of all
/// remaining ratios (they decrease monotonically), so the un-summed tail is
/// bounded by the geometric series `w * r_next / (1 - r_next)`.
#[inline]
fn remainder_negligible(w: f64, r_next: f64, sum: f64) -> bool {
    if !(r_next > 0.0) || r_next >= 1.0 {
        return false;
    }
    let one_minus_r = 1.0 - r_next;
    if one_minus_r <= 0.0 {
        return false;
    }
    w * r_next / one_minus_r <= TAIL_TOL * sum
}

/// Supports no wider than this use the accurate mode-normalized path.
const NARROW_WIDTH: u64 = 2_000;

/// Kahan compensated summation: keeps the lost low-order bits in `comp` so
/// that summing tens of thousands of decreasing weights accumulates only a
/// few ulps of error instead of O(steps * eps).
#[derive(Copy, Clone)]
struct Kahan {
    sum: f64,
    comp: f64,
}

impl Kahan {
    fn new(first: f64) -> Self {
        Self {
            sum: first,
            comp: 0.0,
        }
    }

    #[inline]
    fn add(&mut self, value: f64) {
        let y = value - self.comp;
        let t = self.sum + y;
        self.comp = (t - self.sum) - y;
        self.sum = t;
    }
}

#[derive(Copy, Clone)]
pub(crate) struct HypergeomEngine {
    population: u64,
    successes: u64,
    draws: u64,
    lo: u64,
    hi: u64,
    mode: u64,
    /// `ln C(population, draws)`: the shared denominator of every `ln_pmf`.
    log_denom: f64,
    /// `population - successes - draws`; may be negative when the support
    /// lower bound is positive, so it is kept in f64. The quantities that
    /// actually enter the recurrence ratios (`gap + k`) are non-negative for
    /// every in-support `k`.
    gap: f64,
    /// Narrow path only: ln of the mode-relative full-support weight sum.
    log_norm: f64,
    narrow: bool,
}

impl HypergeomEngine {
    pub(crate) fn new(population: u64, successes: u64, draws: u64) -> Self {
        let lo = draws.saturating_add(successes).saturating_sub(population);
        let hi = successes.min(draws);
        let log_denom = ln_binomial(population, draws);
        let mode = ((draws + 1) * (successes + 1) / (population + 2)).clamp(lo, hi);
        let narrow = lo < hi && hi - lo <= NARROW_WIDTH;
        let mut engine = Self {
            population,
            successes,
            draws,
            lo,
            hi,
            mode,
            log_denom,
            gap: population as f64 - successes as f64 - draws as f64,
            log_norm: 0.0,
            narrow,
        };
        if narrow {
            let mut sum = Kahan::new(1.0);
            let mut w = 1.0f64;
            let mut k = mode;
            while k > lo {
                let r = engine.down_ratio(k);
                if remainder_negligible(w, r, sum.sum) || w * r < WALK_EPS {
                    break;
                }
                w *= r;
                sum.add(w);
                k -= 1;
            }
            let mut w = 1.0f64;
            let mut k = mode;
            while k < hi {
                let r = engine.up_ratio(k);
                if remainder_negligible(w, r, sum.sum) || w * r < WALK_EPS {
                    break;
                }
                w *= r;
                sum.add(w);
                k += 1;
            }
            engine.log_norm = sum.sum.ln();
        }
        engine
    }

    /// `P(k-1) / P(k)` as a single division; the integer products in the
    /// numerator and denominator stay exact in f64.
    #[inline]
    fn down_ratio(&self, k: u64) -> f64 {
        let numerator = (k as f64) * (self.gap + k as f64);
        let denominator =
            (self.successes - k + 1) as f64 * (self.draws - k + 1) as f64;
        numerator / denominator
    }

    /// `P(k+1) / P(k)` as a single division.
    #[inline]
    fn up_ratio(&self, k: u64) -> f64 {
        let numerator = (self.successes - k) as f64 * (self.draws - k) as f64;
        let denominator = (k + 1) as f64 * (self.gap + (k + 1) as f64);
        numerator / denominator
    }

    /// Log probability mass at `x`, evaluated directly from log binomial
    /// coefficients. Used to anchor the wide-support tails and the
    /// two-sided cutoff comparisons.
    fn ln_pmf(&self, x: u64) -> f64 {
        if x < self.lo || x > self.hi {
            return f64::NEG_INFINITY;
        }
        ln_binomial(self.successes, x)
            + ln_binomial(self.population - self.successes, self.draws - x)
            - self.log_denom
    }

    /// Narrow path: mode-relative weight `pmf(x) / pmf(mode)`.
    fn relative_weight(&self, x: u64) -> f64 {
        if x == self.mode {
            return 1.0;
        }
        let mut w = 1.0f64;
        if x < self.mode {
            let mut k = self.mode;
            while k > x {
                w *= self.down_ratio(k);
                if w == 0.0 {
                    break;
                }
                k -= 1;
            }
        } else {
            let mut k = self.mode;
            while k < x {
                w *= self.up_ratio(k);
                if w == 0.0 {
                    break;
                }
                k += 1;
            }
        }
        w
    }

    /// Narrow-path `P(X <= x)` in mode-relative units.
    fn left_tail_narrow(&self, x: u64) -> f64 {
        let anchor = x.min(self.mode);
        let anchor_weight = self.relative_weight(anchor);
        let mut sum = Kahan::new(1.0);
        let mut w = 1.0f64;
        let mut k = anchor;
        while k > self.lo {
            let r = self.down_ratio(k);
            if remainder_negligible(w, r, sum.sum) || w * r < WALK_EPS {
                break;
            }
            w *= r;
            sum.add(w);
            k -= 1;
        }
        let mut w = 1.0f64;
        let mut k = anchor;
        while k < x {
            let r = self.up_ratio(k);
            if remainder_negligible(w, r, sum.sum) || w * r < WALK_EPS {
                break;
            }
            w *= r;
            sum.add(w);
            k += 1;
        }
        (anchor_weight.ln() + sum.sum.ln() - self.log_norm)
            .exp()
            .clamp(0.0, 1.0)
    }

    fn right_tail_narrow(&self, t: u64) -> f64 {
        let anchor = t.max(self.mode);
        let anchor_weight = self.relative_weight(anchor);
        let mut sum = Kahan::new(1.0);
        let mut w = 1.0f64;
        let mut k = anchor;
        while k > t {
            let r = self.down_ratio(k);
            if remainder_negligible(w, r, sum.sum) || w * r < WALK_EPS {
                break;
            }
            w *= r;
            sum.add(w);
            k -= 1;
        }
        let mut w = 1.0f64;
        let mut k = anchor;
        while k < self.hi {
            let r = self.up_ratio(k);
            if remainder_negligible(w, r, sum.sum) || w * r < WALK_EPS {
                break;
            }
            w *= r;
            sum.add(w);
            k += 1;
        }
        (anchor_weight.ln() + sum.sum.ln() - self.log_norm)
            .exp()
            .clamp(0.0, 1.0)
    }

    /// Wide-path `P(X <= x)`: a flank walk anchored directly at `x` that
    /// never crosses the mode, so every relative weight stays at most 1.
    fn left_tail_wide(&self, x: u64) -> f64 {
        if x <= self.mode {
            let mut sum = Kahan::new(1.0);
            let mut w = 1.0f64;
            let mut k = x;
            while k > self.lo {
                let r = self.down_ratio(k);
                if remainder_negligible(w, r, sum.sum) || w * r < WALK_EPS {
                    break;
                }
                w *= r;
                sum.add(w);
                k -= 1;
            }
            (self.ln_pmf(x) + sum.sum.ln()).exp().clamp(0.0, 1.0)
        } else {
            let mut sum = Kahan::new(1.0);
            let mut w = 1.0f64;
            let mut k = self.mode;
            while k > self.lo {
                let r = self.down_ratio(k);
                if remainder_negligible(w, r, sum.sum) || w * r < WALK_EPS {
                    break;
                }
                w *= r;
                sum.add(w);
                k -= 1;
            }
            let mut w = 1.0f64;
            let mut k = self.mode;
            while k < x {
                let r = self.up_ratio(k);
                if remainder_negligible(w, r, sum.sum) || w * r < WALK_EPS {
                    break;
                }
                w *= r;
                sum.add(w);
                k += 1;
            }
            (self.ln_pmf(self.mode) + sum.sum.ln())
                .exp()
                .clamp(0.0, 1.0)
        }
    }

    fn right_tail_wide(&self, t: u64) -> f64 {
        if t >= self.mode {
            let mut sum = Kahan::new(1.0);
            let mut w = 1.0f64;
            let mut k = t;
            while k < self.hi {
                let r = self.up_ratio(k);
                if remainder_negligible(w, r, sum.sum) || w * r < WALK_EPS {
                    break;
                }
                w *= r;
                sum.add(w);
                k += 1;
            }
            (self.ln_pmf(t) + sum.sum.ln()).exp().clamp(0.0, 1.0)
        } else {
            let mut sum = Kahan::new(1.0);
            let mut w = 1.0f64;
            let mut k = self.mode;
            while k < self.hi {
                let r = self.up_ratio(k);
                if remainder_negligible(w, r, sum.sum) || w * r < WALK_EPS {
                    break;
                }
                w *= r;
                sum.add(w);
                k += 1;
            }
            let mut w = 1.0f64;
            let mut k = self.mode;
            while k > t {
                let r = self.down_ratio(k);
                if remainder_negligible(w, r, sum.sum) || w * r < WALK_EPS {
                    break;
                }
                w *= r;
                sum.add(w);
                k -= 1;
            }
            (self.ln_pmf(self.mode) + sum.sum.ln())
                .exp()
                .clamp(0.0, 1.0)
        }
    }

    fn left_tail(&self, x: u64) -> f64 {
        if x < self.lo {
            return 0.0;
        }
        if x >= self.hi {
            return 1.0;
        }
        if self.lo == self.hi {
            return 1.0;
        }
        if self.narrow {
            self.left_tail_narrow(x)
        } else {
            self.left_tail_wide(x)
        }
    }

    fn right_tail(&self, t: u64) -> f64 {
        if t <= self.lo {
            return 1.0;
        }
        if t > self.hi {
            return 0.0;
        }
        if self.lo == self.hi {
            return 1.0;
        }
        if self.narrow {
            self.right_tail_narrow(t)
        } else {
            self.right_tail_wide(t)
        }
    }

    /// Wide-path pair renormalized so that `cdf(x) + sf(x) == 1` to
    /// roundoff. The two tails are anchored independently, so their absolute
    /// log-gamma errors do not cancel; dividing both by their sum removes
    /// the common bias while changing either value only at the ~1e-9 level,
    /// far inside the required accuracy.
    fn tail_pair_wide(&self, x: u64) -> (f64, f64) {
        let left = self.left_tail_wide(x);
        let right = self.right_tail_wide(x + 1);
        let total = left + right;
        if total > 0.0 && (total - 1.0).abs() > 1e-12 {
            let scale = 1.0 / total;
            (
                (left * scale).clamp(0.0, 1.0),
                (right * scale).clamp(0.0, 1.0),
            )
        } else {
            (left, right)
        }
    }

    pub(crate) fn cdf(&self, x: u64) -> f64 {
        if x < self.lo {
            0.0
        } else if x >= self.hi {
            1.0
        } else if self.narrow {
            self.left_tail_narrow(x)
        } else {
            self.tail_pair_wide(x).0
        }
    }

    pub(crate) fn sf(&self, x: u64) -> f64 {
        if x < self.lo {
            1.0
        } else if x >= self.hi {
            0.0
        } else if self.narrow {
            self.right_tail_narrow(x + 1)
        } else {
            self.tail_pair_wide(x).1
        }
    }

    /// Two-sided Fisher p-value: the sum of every `pmf(j)` with
    /// `pmf(j) <= pmf(x0)`.
    pub(crate) fn two_sided_p_value(&self, x0: u64) -> f64 {
        if self.lo == self.hi {
            return 1.0;
        }

        // The floor mode is always a maximizer; either neighbor can tie it
        // when the connecting ratio is exactly 1. Integer-count ties
        // evaluate to 1 up to roundoff, while a genuinely smaller neighbor
        // differs by O(1/N), far beyond this tolerance.
        const RATIO_TOL: f64 = 1e-12;
        let at_maximum = if x0 == self.mode {
            true
        } else if self.mode < self.hi && x0 == self.mode + 1 {
            (self.up_ratio(self.mode) - 1.0).abs() <= RATIO_TOL
        } else if self.mode > self.lo && x0 == self.mode - 1 {
            // `mode > lo >= 0` guarantees `mode >= 1`, so the subtraction
            // below cannot underflow.
            (self.up_ratio(self.mode - 1) - 1.0).abs() <= RATIO_TOL
        } else {
            false
        };
        if at_maximum {
            return 1.0;
        }

        // Exact rational ties are equal as rationals but only equal up to
        // roundoff when evaluated through `ln_pmf`; log-gamma roundoff at
        // population ~1e6 is ~1e-9, whereas a genuinely different neighbor
        // differs by O(1/N) ~ 1e-3 in log space.
        const LOG_TOL: f64 = 1e-7;
        let log_p0 = self.ln_pmf(x0);

        if x0 < self.mode {
            let own = self.left_tail(x0);
            // Smallest j in [mode+1, hi] with ln_pmf(j) <= ln_pmf(x0).
            let mut a = self.mode + 1;
            let mut b = self.hi;
            let mut cutoff: Option<u64> = None;
            while a <= b {
                let mid = a + (b - a) / 2;
                if self.ln_pmf(mid) <= log_p0 + LOG_TOL {
                    cutoff = Some(mid);
                    b = mid - 1;
                } else {
                    a = mid + 1;
                }
            }
            let opposite = match cutoff {
                Some(j) => self.right_tail(j),
                None => 0.0,
            };
            (own + opposite).clamp(0.0, 1.0)
        } else {
            let own = self.right_tail(x0);
            // Largest j in [lo, mode] with ln_pmf(j) <= ln_pmf(x0).
            let mut a = self.lo;
            let mut b = self.mode;
            let mut cutoff: Option<u64> = None;
            while a <= b {
                let mid = a + (b - a) / 2;
                if self.ln_pmf(mid) <= log_p0 + LOG_TOL {
                    cutoff = Some(mid);
                    a = mid + 1;
                } else if mid == self.lo {
                    break;
                } else {
                    b = mid - 1;
                }
            }
            let opposite = match cutoff {
                Some(j) => self.left_tail(j),
                None => 0.0,
            };
            (own + opposite).clamp(0.0, 1.0)
        }
    }
}
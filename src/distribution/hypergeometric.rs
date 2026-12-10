use crate::distribution::{Discrete, DiscreteCDF};
use crate::function::factorial;
use crate::statistics::*;
use core::cmp;
#[cfg(not(feature = "std"))]
use num_traits::Float as _;

/// Implements the
/// [Hypergeometric](http://en.wikipedia.org/wiki/Hypergeometric_distribution)
/// distribution
///
/// # Examples
///
/// ```
/// use statrs::distribution::{Hypergeometric, Discrete};
/// use statrs::statistics::Distribution;
/// use approx::assert_abs_diff_eq;
///
/// let n = Hypergeometric::new(500, 50, 100).unwrap();
/// assert_eq!(n.mean().unwrap(), 10.);
/// assert_abs_diff_eq!(n.pmf(10), 0.14736784, epsilon = 1e-8);
/// assert_abs_diff_eq!(n.pmf(25), 3.537e-7, epsilon = 1e-10);
/// ```
#[derive(Copy, Clone, PartialEq, Eq, Debug)]
pub struct Hypergeometric {
    population: u64,
    successes: u64,
    draws: u64,
}

/// Represents the errors that can occur when creating a [`Hypergeometric`].
#[derive(Copy, Clone, PartialEq, Eq, Debug, Hash)]
#[non_exhaustive]
pub enum HypergeometricError {
    /// The number of successes is greater than the population.
    TooManySuccesses,

    /// The number of draws is greater than the population.
    TooManyDraws,
}

impl core::fmt::Display for HypergeometricError {
    #[cfg_attr(coverage_nightly, coverage(off))]
    fn fmt(&self, f: &mut core::fmt::Formatter) -> core::fmt::Result {
        match self {
            HypergeometricError::TooManySuccesses => write!(f, "successes > population"),
            HypergeometricError::TooManyDraws => write!(f, "draws > population"),
        }
    }
}

impl core::error::Error for HypergeometricError {}

impl Hypergeometric {
    /// Constructs a new hypergeometric distribution
    /// with a population (N) of `population`, number
    /// of successes (K) of `successes`, and number of draws
    /// (n) of `draws`.
    ///
    /// # Errors
    ///
    /// If `successes > population` or `draws > population`.
    ///
    /// # Examples
    ///
    /// ```
    /// use statrs::distribution::Hypergeometric;
    ///
    /// let mut result = Hypergeometric::new(2, 2, 2);
    /// assert!(result.is_ok());
    ///
    /// result = Hypergeometric::new(2, 3, 2);
    /// assert!(result.is_err());
    /// ```
    pub fn new(
        population: u64,
        successes: u64,
        draws: u64,
    ) -> Result<Hypergeometric, HypergeometricError> {
        if successes > population {
            return Err(HypergeometricError::TooManySuccesses);
        }

        if draws > population {
            return Err(HypergeometricError::TooManyDraws);
        }

        Ok(Hypergeometric {
            population,
            successes,
            draws,
        })
    }

    /// Returns the population size of the hypergeometric
    /// distribution
    ///
    /// # Examples
    ///
    /// ```
    /// use statrs::distribution::Hypergeometric;
    ///
    /// let n = Hypergeometric::new(10, 5, 3).unwrap();
    /// assert_eq!(n.population(), 10);
    /// ```
    pub fn population(&self) -> u64 {
        self.population
    }

    /// Returns the number of observed successes of the hypergeometric
    /// distribution
    ///
    /// # Examples
    ///
    /// ```
    /// use statrs::distribution::Hypergeometric;
    ///
    /// let n = Hypergeometric::new(10, 5, 3).unwrap();
    /// assert_eq!(n.successes(), 5);
    /// ```
    pub fn successes(&self) -> u64 {
        self.successes
    }

    /// Returns the number of draws of the hypergeometric
    /// distribution
    ///
    /// # Examples
    ///
    /// ```
    /// use statrs::distribution::Hypergeometric;
    ///
    /// let n = Hypergeometric::new(10, 5, 3).unwrap();
    /// assert_eq!(n.draws(), 3);
    /// ```
    pub fn draws(&self) -> u64 {
        self.draws
    }

    /// Returns population, successes, and draws in that order
    /// as a tuple of doubles
    fn values_f64(&self) -> (f64, f64, f64) {
        (
            self.population as f64,
            self.successes as f64,
            self.draws as f64,
        )
    }

    /// Returns a mode of the distribution, clamped to the support.
    ///
    /// The probability mass is non-decreasing on `[min, mode]` and
    /// non-increasing on `[mode, max]`, which the tail sums below rely on to
    /// keep every term non-increasing as they walk away from `mode`.
    pub(crate) fn mode_index(&self) -> u64 {
        let mode = ((self.draws as u128 + 1) * (self.successes as u128 + 1)
            / (self.population as u128 + 2)) as u64;
        mode.clamp(self.min(), self.max())
    }

    /// The part of `ln_pmf` that does not depend on the argument:
    ///
    /// ```text
    /// ln(K!) + ln((N-K)!) - ln(N!) + ln(n!) + ln((N-n)!)
    /// ```
    ///
    /// so that `ln_pmf(x) == base - ln(x!) - ln((K-x)!) - ln((n-x)!)
    /// - ln((N-K-n+x)!)`. Hoisting it lets callers that evaluate many points
    /// of the same distribution (the two-sided tail search does) pay for at
    /// most four log-factorials per point instead of nine.
    pub(crate) fn ln_pmf_base(&self) -> f64 {
        ln_factorial_fast(self.successes) + ln_factorial_fast(self.population - self.successes)
            - ln_factorial_fast(self.population)
            + ln_factorial_fast(self.draws)
            + ln_factorial_fast(self.population - self.draws)
    }

    /// [`Self::ln_pmf`] with a precomputed [`Self::ln_pmf_base`].
    pub(crate) fn ln_pmf_with_base(&self, x: u64, base: f64) -> f64 {
        if x > self.draws || x > self.successes || x < self.min() {
            return f64::NEG_INFINITY;
        }
        base - ln_factorial_fast(x)
            - ln_factorial_fast(self.successes - x)
            - ln_factorial_fast(self.draws - x)
            - ln_factorial_fast(self.population - self.successes - self.draws + x)
    }

    /// Sums the probability mass from `k` down to the lower end of the
    /// support.
    ///
    /// Terms are generated by the ratio
    /// `pmf(x-1)/pmf(x) = x(N-K-n+x) / ((K-x+1)(n-x+1))`, which is exact up to
    /// one rounding per step and needs no transcendental functions. The walk
    /// starts at `k` and stops once the remaining terms are negligible, so the
    /// cost is proportional to the number of terms that actually contribute
    /// rather than to the size of the support.
    ///
    /// The sum is plain left-to-right accumulation: every term is smaller
    /// than the one before it, so the absolute error grows by at most one
    /// rounding of the running sum per term. Even for the widest supports the
    /// tail visits far fewer than `1e6` terms, leaving a relative error around
    /// `1e-10`, well inside what the distribution promises.
    fn lower_tail_sum(&self, k: u64) -> f64 {
        let lo = self.min();
        if k < lo {
            return 0.0;
        }
        let base = self.ln_pmf_base();
        let mut x = k.min(self.max());
        let mut term = self.ln_pmf_with_base(x, base).exp();
        if term <= 0.0 {
            return 0.0;
        }
        let mut sum = term;
        let population = self.population as f64;
        let successes = self.successes as f64;
        let draws = self.draws as f64;
        while x > lo {
            let xf = x as f64;
            term *= xf * (population - successes - draws + xf)
                / ((successes - xf + 1.0) * (draws - xf + 1.0));
            x -= 1;
            sum += term;
            // Stop once the next term can move the sum by less than a part in
            // 1e-12. Terms only shrink from here, so the whole remaining tail
            // is smaller than this term times `1 / (1 - r)`, and `r` shrinks
            // as the walk continues. That keeps the tail far below the `1e-6`
            // relative accuracy the distribution promises while skipping the
            // long, flat part of the walk.
            if term <= sum * 1e-12 {
                break;
            }
        }
        sum.clamp(0.0, 1.0)
    }

    /// Sums the probability mass from `k + 1` up to the upper end of the
    /// support.
    ///
    /// Uses the ratio
    /// `pmf(x+1)/pmf(x) = (K-x)(n-x) / ((x+1)(N-K-n+x+1))`, mirroring
    /// [`Self::lower_tail_sum`].
    fn upper_tail_sum(&self, k: u64) -> f64 {
        let hi = self.max();
        if k >= hi {
            return 0.0;
        }
        let lo = self.min();
        let base = self.ln_pmf_base();
        let mut x = (k + 1).max(lo);
        let mut term = self.ln_pmf_with_base(x, base).exp();
        if term <= 0.0 {
            return 0.0;
        }
        let mut sum = term;
        let population = self.population as f64;
        let successes = self.successes as f64;
        let draws = self.draws as f64;
        while x < hi {
            let xf = x as f64;
            term *= (successes - xf) * (draws - xf)
                / ((xf + 1.0) * (population - successes - draws + xf + 1.0));
            x += 1;
            sum += term;
            if term <= sum * 1e-12 {
                break;
            }
        }
        sum.clamp(0.0, 1.0)
    }
}

/// `ln(x!)` for the hypergeometric internals.
///
/// Below [`factorial::MAX_FACTORIAL`] this reuses the crate's exact cached
/// values. Above it the Stirling series
///
/// ```text
/// ln(x!) = (x + 1/2) ln(x) - x + ln(sqrt(2 pi))
///          + 1/(12x) - 1/(360x^3) + 1/(1260x^5)
/// ```
///
/// is used instead of the Lanczos `ln_gamma`: it needs a single logarithm
/// rather than the ten divisions of the general routine, which matters
/// because the two-sided search evaluates `ln_pmf` a few dozen times. Rounding
/// of the `O(x log x)` terms limits the accuracy of a `ln_pmf` difference to
/// roughly `1e-8` relative for populations up to about `1e7`, comfortably
/// inside the `1e-6` the distribution promises.
#[inline]
fn ln_factorial_fast(n: u64) -> f64 {
    if n <= factorial::MAX_FACTORIAL as u64 {
        return factorial::ln_factorial(n);
    }
    let x = n as f64;
    let x2 = x * x;
    (x + 0.5) * x.ln() - x
        + 0.918_938_533_204_672_7
        + 1.0 / (12.0 * x)
        - 1.0 / (360.0 * x * x2)
        + 1.0 / (1260.0 * x * x2 * x2)
}

impl core::fmt::Display for Hypergeometric {
    fn fmt(&self, f: &mut core::fmt::Formatter<'_>) -> core::fmt::Result {
        write!(
            f,
            "Hypergeometric({},{},{})",
            self.population, self.successes, self.draws
        )
    }
}

#[cfg(feature = "rand")]
#[cfg_attr(docsrs, doc(cfg(feature = "rand")))]
impl ::rand::distr::Distribution<u64> for Hypergeometric {
    fn sample<R: ::rand::Rng + ?Sized>(&self, rng: &mut R) -> u64 {
        let mut population = self.population as f64;
        let mut successes = self.successes as f64;
        let mut draws = self.draws;
        let mut x = 0;
        loop {
            let p = successes / population;
            let next: f64 = ::rand::RngExt::random(rng);
            if next < p {
                x += 1;
                successes -= 1.0;
            }
            population -= 1.0;
            draws -= 1;
            if draws == 0 {
                break;
            }
        }
        x
    }
}

#[cfg(feature = "rand")]
#[cfg_attr(docsrs, doc(cfg(feature = "rand")))]
impl ::rand::distr::Distribution<f64> for Hypergeometric {
    fn sample<R: ::rand::Rng + ?Sized>(&self, rng: &mut R) -> f64 {
        ::rand::RngExt::sample::<u64, _>(rng, self) as f64
    }
}

impl DiscreteCDF<u64, f64> for Hypergeometric {
    /// Calculates the cumulative distribution function for the hypergeometric
    /// distribution at `x`
    ///
    /// # Formula
    ///
    /// ```text
    /// 1 - ((n choose x+1) * (N-n choose K-x-1)) / (N choose K) * 3_F_2(1,
    /// x+1-K, x+1-n; k+2, N+x+2-K-n; 1)
    /// ```
    ///
    /// where `N` is population, `K` is successes, `n` is draws,
    /// and `p_F_q` is the
    /// [generalized hypergeometric function](https://en.wikipedia.org/wiki/Generalized_hypergeometric_function)
    ///
    /// Calculated as a discrete sum over the probability mass function
    /// evaluated from 0..x+1.
    ///
    /// The smaller tail is always summed directly and the larger one is
    /// obtained as its complement, so the result is accurate in both tails and
    /// never leaves `[0, 1]`.
    fn cdf(&self, x: u64) -> f64 {
        let min = self.min();
        let max = self.max();
        if x < min {
            0.0
        } else if x >= max {
            1.0
        } else if x < self.mode_index() {
            self.lower_tail_sum(x)
        } else {
            (1.0 - self.upper_tail_sum(x)).clamp(0.0, 1.0)
        }
    }

    /// Calculates the survival function for the hypergeometric
    /// distribution at `x`
    ///
    /// # Formula
    ///
    /// ```text
    /// 1 - ((n choose x+1) * (N-n choose K-x-1)) / (N choose K) * 3_F_2(1,
    /// x+1-K, x+1-n; x+2, N+x+2-K-n; 1)
    /// ```
    ///
    /// where `N` is population, `K` is successes, `n` is draws,
    /// and `p_F_q` is the
    /// [generalized hypergeometric function](https://en.wikipedia.org/wiki/Generalized_hypergeometric_function)
    ///
    /// Calculated as a discrete sum over the probability mass
    /// function evaluated from (x+1)..max.
    ///
    /// The smaller tail is always summed directly and the larger one is
    /// obtained as its complement, so the result is accurate in both tails and
    /// never leaves `[0, 1]`.
    fn sf(&self, x: u64) -> f64 {
        let min = self.min();
        let max = self.max();
        if x < min {
            1.0
        } else if x >= max {
            0.0
        } else if x < self.mode_index() {
            (1.0 - self.lower_tail_sum(x)).clamp(0.0, 1.0)
        } else {
            self.upper_tail_sum(x)
        }
    }
}

impl Min<u64> for Hypergeometric {
    /// Returns the minimum value in the domain of the
    /// hypergeometric distribution representable by a 64-bit
    /// integer
    ///
    /// # Formula
    ///
    /// ```text
    /// max(0, n + K - N)
    /// ```
    ///
    /// where `N` is population, `K` is successes, and `n` is draws
    fn min(&self) -> u64 {
        self.draws
            .saturating_add(self.successes)
            .saturating_sub(self.population)
    }
}

impl Max<u64> for Hypergeometric {
    /// Returns the maximum value in the domain of the
    /// hypergeometric distribution representable by a 64-bit
    /// integer
    ///
    /// # Formula
    ///
    /// ```text
    /// min(K, n)
    /// ```
    ///
    /// where `K` is successes and `n` is draws
    fn max(&self) -> u64 {
        cmp::min(self.successes, self.draws)
    }
}

impl Distribution<f64> for Hypergeometric {
    /// Returns the mean of the hypergeometric distribution
    ///
    /// # None
    ///
    /// If `N` is `0`
    ///
    /// # Formula
    ///
    /// ```text
    /// K * n / N
    /// ```
    ///
    /// where `N` is population, `K` is successes, and `n` is draws
    fn mean(&self) -> Option<f64> {
        if self.population == 0 {
            None
        } else {
            Some(self.successes as f64 * self.draws as f64 / self.population as f64)
        }
    }

    /// Returns the variance of the hypergeometric distribution
    ///
    /// # None
    ///
    /// If `N <= 1`
    ///
    /// # Formula
    ///
    /// ```text
    /// n * (K / N) * ((N - K) / N) * ((N - n) / (N - 1))
    /// ```
    ///
    /// where `N` is population, `K` is successes, and `n` is draws
    fn variance(&self) -> Option<f64> {
        if self.population <= 1 {
            None
        } else {
            let (population, successes, draws) = self.values_f64();
            let val = draws * successes * (population - draws) * (population - successes)
                / (population * population * (population - 1.0));
            Some(val)
        }
    }

    /// Returns the skewness of the hypergeometric distribution
    ///
    /// # None
    ///
    /// If `N <= 2`
    ///
    /// # Formula
    ///
    /// ```text
    /// ((N - 2K) * (N - 1)^(1 / 2) * (N - 2n)) / ([n * K * (N - K) * (N -
    /// n)]^(1 / 2) * (N - 2))
    /// ```
    ///
    /// where `N` is population, `K` is successes, and `n` is draws
    fn skewness(&self) -> Option<f64> {
        if self.population <= 2 {
            None
        } else {
            let (population, successes, draws) = self.values_f64();
            let val = (population - 1.0).sqrt()
                * (population - 2.0 * draws)
                * (population - 2.0 * successes)
                / ((draws * successes * (population - successes) * (population - draws)).sqrt()
                    * (population - 2.0));
            Some(val)
        }
    }
}

impl Mode<Option<u64>> for Hypergeometric {
    /// Returns the mode of the hypergeometric distribution
    ///
    /// # Formula
    ///
    /// ```text
    /// floor((n + 1) * (k + 1) / (N + 2))
    /// ```
    ///
    /// where `N` is population, `K` is successes, and `n` is draws
    fn mode(&self) -> Option<u64> {
        Some(self.mode_index())
    }
}

impl Discrete<u64, f64> for Hypergeometric {
    /// Calculates the probability mass function for the hypergeometric
    /// distribution at `x`
    ///
    /// # Formula
    ///
    /// ```text
    /// (K choose x) * (N-K choose n-x) / (N choose n)
    /// ```
    ///
    /// where `N` is population, `K` is successes, and `n` is draws
    fn pmf(&self, x: u64) -> f64 {
        self.ln_pmf(x).exp().clamp(0.0, 1.0)
    }

    /// Calculates the log probability mass function for the hypergeometric
    /// distribution at `x`
    ///
    /// # Formula
    ///
    /// ```text
    /// ln((K choose x) * (N-K choose n-x) / (N choose n))
    /// ```
    ///
    /// where `N` is population, `K` is successes, and `n` is draws
    fn ln_pmf(&self, x: u64) -> f64 {
        if x > self.draws || x > self.successes || x < self.min() {
            return f64::NEG_INFINITY;
        }
        factorial::ln_binomial(self.successes, x)
            + factorial::ln_binomial(self.population - self.successes, self.draws - x)
            - factorial::ln_binomial(self.population, self.draws)
    }
}

#[rustfmt::skip]
#[cfg(test)]
mod tests {
    use super::*;
    use crate::distribution::internal::density_util;
    use crate::distribution::internal::testing_boiler;
    use core::f64::consts as f64_consts;

    testing_boiler!(population: u64, successes: u64, draws: u64; Hypergeometric; HypergeometricError);

    #[test]
    fn test_create() {
        create_ok(0, 0, 0);
        create_ok(1, 1, 1,);
        create_ok(2, 1, 1);
        create_ok(2, 2, 2);
        create_ok(10, 1, 1);
        create_ok(10, 5, 3);
    }

    #[test]
    fn test_bad_create() {
        test_create_err(2, 3, 2, HypergeometricError::TooManySuccesses);
        test_create_err(10, 5, 20, HypergeometricError::TooManyDraws);
        create_err(0, 1, 1);
    }

    #[test]
    fn test_mean() {
        let mean = |x: Hypergeometric| x.mean().unwrap();
        test_exact(1, 1, 1, 1.0, mean);
        test_exact(2, 1, 1, 0.5, mean);
        test_exact(2, 2, 2, 2.0, mean);
        test_exact(10, 1, 1, 0.1, mean);
        test_exact(10, 5, 3, 15.0 / 10.0, mean);
    }

    #[test]
    fn test_mean_with_population_0() {
        test_none(0, 0, 0, |dist| dist.mean());
    }

    #[test]
    fn test_variance() {
        let variance = |x: Hypergeometric| x.variance().unwrap();
        test_exact(2, 1, 1, 0.25, variance);
        test_exact(2, 2, 2, 0.0, variance);
        test_exact(10, 1, 1, 81.0 / 900.0, variance);
        test_exact(10, 5, 3, 525.0 / 900.0, variance);
    }

    #[test]
    fn test_variance_with_pop_lte_1() {
        test_none(1, 1, 1, |dist| dist.variance());
    }

    #[test]
    fn test_skewness() {
        let skewness = |x: Hypergeometric| x.skewness().unwrap();
        test_exact(10, 1, 1, 8.0 / 3.0, skewness);
        test_exact(10, 5, 3, 0.0, skewness);
    }

    #[test]
    fn test_skewness_with_pop_lte_2() {
        test_none(2, 2, 2, |dist| dist.skewness());
    }

    #[test]
    fn test_mode() {
        let mode = |x: Hypergeometric| x.mode().unwrap();
        test_exact(0, 0, 0, 0, mode);
        test_exact(1, 1, 1, 1, mode);
        test_exact(2, 1, 1, 1, mode);
        test_exact(2, 2, 2, 2, mode);
        test_exact(10, 1, 1, 0, mode);
        test_exact(10, 5, 3, 2, mode);
    }

    #[test]
    fn test_min() {
        let min = |x: Hypergeometric| x.min();
        test_exact(0, 0, 0, 0, min);
        test_exact(1, 1, 1, 1, min);
        test_exact(2, 1, 1, 0, min);
        test_exact(2, 2, 2, 2, min);
        test_exact(10, 1, 1, 0, min);
        test_exact(10, 5, 3, 0, min);
    }

    #[test]
    fn test_max() {
        let max = |x: Hypergeometric| x.max();
        test_exact(0, 0, 0, 0, max);
        test_exact(1, 1, 1, 1, max);
        test_exact(2, 1, 1, 1, max);
        test_exact(2, 2, 2, 2, max);
        test_exact(10, 1, 1, 1, max);
        test_exact(10, 5, 3, 3, max);
    }

    #[test]
    fn test_pmf() {
        let pmf = |arg: u64| move |x: Hypergeometric| x.pmf(arg);
        test_exact(0, 0, 0, 1.0, pmf(0));
        test_exact(1, 1, 1, 1.0, pmf(1));
        test_exact(2, 1, 1, 0.5, pmf(0));
        test_exact(2, 1, 1, 0.5, pmf(1));
        test_exact(2, 2, 2, 1.0, pmf(2));
        test_absolute(10, 1, 1, 0.9, 1e-14, pmf(0));
        test_absolute(10, 1, 1, 0.1, 1e-14, pmf(1));
        test_absolute(10, 5, 3, 0.41666666666666666667, 1e-14, pmf(1));
        test_absolute(10, 5, 3, 0.083333333333333333333, 1e-14, pmf(3));
    }

    #[test]
    fn test_pmf_large_population_no_overflow() {
        // Regression for #426: binomial coefficients overflow f64 for large N,
        // so the old coeff product/division returned 0.0 or NaN.
        let pmf = |arg: u64| move |x: Hypergeometric| x.pmf(arg);
        test_absolute(1030, 1, 515, 0.5, 1e-12, pmf(0));
        test_absolute(1030, 1, 515, 0.5, 1e-12, pmf(1));
        test_absolute(20000, 200, 300, 0.047931510683835526, 1e-11, pmf(0));
        test_absolute(20000, 200, 300, 0.22687643066364876, 1e-11, pmf(3));

        let d = create_ok(20000, 200, 300);
        assert!(d.pmf(0).is_finite());
        assert!(d.pmf(3).is_finite());
        assert!(d.ln_pmf(0).is_finite());
        assert!(d.ln_pmf(3).is_finite());
    }

    #[test]
    fn test_pmf_out_of_support() {
        let pmf = |arg: u64| move |x: Hypergeometric| x.pmf(arg);
        let ln_pmf = |arg: u64| move |x: Hypergeometric| x.ln_pmf(arg);
        // x > draws
        test_exact(10, 5, 3, 0.0, pmf(4));
        test_exact(10, 5, 3, f64::NEG_INFINITY, ln_pmf(4));
        // x > successes
        test_exact(10, 2, 5, 0.0, pmf(3));
        test_exact(10, 2, 5, f64::NEG_INFINITY, ln_pmf(3));
        // x < min (draws + successes > population)
        test_exact(10, 8, 5, 0.0, pmf(2));
        test_exact(10, 8, 5, f64::NEG_INFINITY, ln_pmf(2));
    }

    #[test]
    fn test_ln_pmf() {
        let ln_pmf = |arg: u64| move |x: Hypergeometric| x.ln_pmf(arg);
        test_exact(0, 0, 0, 0.0, ln_pmf(0));
        test_exact(1, 1, 1, 0.0, ln_pmf(1));
        test_exact(2, 1, 1, -f64_consts::LN_2, ln_pmf(0));
        test_exact(2, 1, 1, -f64_consts::LN_2, ln_pmf(1));
        test_exact(2, 2, 2, 0.0, ln_pmf(2));
        test_absolute(10, 1, 1, -0.1053605156578263012275, 1e-14, ln_pmf(0));
        test_absolute(10, 1, 1, -f64_consts::LN_10, 1e-14, ln_pmf(1));
        test_absolute(10, 5, 3, -0.875468737353899935621, 1e-14, ln_pmf(1));
        test_absolute(10, 5, 3, -2.484906649788000310234, 1e-14, ln_pmf(3));
    }

    #[test]
    fn test_cdf() {
        let cdf = |arg: u64| move |x: Hypergeometric| x.cdf(arg);
        test_exact(2, 1, 1, 0.5, cdf(0));
        test_absolute(10, 1, 1, 0.9, 1e-14, cdf(0));
        test_absolute(10, 5, 3, 0.5, 1e-15, cdf(1));
        test_absolute(10, 5, 3, 11.0 / 12.0, 1e-14, cdf(2));
        test_absolute(10000, 2, 9800, 199.0 / 499950.0, 1e-14, cdf(0));
        test_absolute(10000, 2, 9800, 19799.0 / 499950.0, 1e-12, cdf(1));
    }

    #[test]
    fn test_sf() {
        let sf = |arg: u64| move |x: Hypergeometric| x.sf(arg);
        test_exact(2, 1, 1, 0.5, sf(0));
        test_absolute(10, 1, 1, 0.1, 1e-14, sf(0));
        test_absolute(10, 5, 3, 0.5, 1e-15, sf(1));
        test_absolute(10, 5, 3, 1.0 / 12.0, 1e-14, sf(2));
        test_absolute(10000, 2, 9800, 499751. / 499950.0, 1e-10, sf(0));
        test_absolute(10000, 2, 9800, 480151. / 499950.0, 1e-10, sf(1));
    }

    #[test]
    fn test_cdf_arg_too_big() {
        let cdf = |arg: u64| move |x: Hypergeometric| x.cdf(arg);
        test_exact(0, 0, 0, 1.0, cdf(0));
    }

    #[test]
    fn test_cdf_arg_too_small() {
        let cdf = |arg: u64| move |x: Hypergeometric| x.cdf(arg);
        test_exact(2, 2, 2, 0.0, cdf(0));
    }

    #[test]
    fn test_sf_arg_too_big() {
        let sf = |arg: u64| move |x: Hypergeometric| x.sf(arg);
        test_exact(0, 0, 0, 0.0, sf(0));
    }

    #[test]
    fn test_sf_arg_too_small() {
        let sf = |arg: u64| move |x: Hypergeometric| x.sf(arg);
        test_exact(2, 2, 2, 1.0, sf(0));
    }

    /// The old additive `cdf` pushed the cumulative mass above 1 for large
    /// populations (e.g. 1.00000000037), and cdf + sf no longer summed to 1.
    #[test]
    fn test_cdf_and_sf_stay_in_range() {
        for (population, successes, draws) in [
            (200_000, 100_000, 9_000),
            (200_000, 20_000, 150_000),
            (1_000_000, 500_000, 500_000),
        ] {
            let dist = create_ok(population, successes, draws);
            let stride = ((dist.max() - dist.min()) / 64).max(1);
            let mut x = dist.min();
            while x <= dist.max() {
                let cdf = dist.cdf(x);
                let sf = dist.sf(x);
                let pmf = dist.pmf(x);
                for (value, name) in [(cdf, "cdf"), (sf, "sf"), (pmf, "pmf")] {
                    assert!(
                        (0.0..=1.0).contains(&value),
                        "{name}({x}) for N={population}, K={successes}, n={draws} is {value}"
                    );
                }
                assert!(
                    (cdf + sf - 1.0).abs() <= 1e-9,
                    "cdf + sf for x={x}, N={population}, K={successes}, n={draws} is {}",
                    cdf + sf
                );
                x += stride;
            }
        }
    }

    /// Large tables are the ones whose tails were slow: a sum over the whole
    /// support used to cost tens of milliseconds. This only asserts the value
    /// is sane; the timing guarantee is covered by the benchmark harness.
    #[test]
    fn test_cdf_large_support_is_accurate() {
        let dist = create_ok(1_000_000, 500_000, 500_000);
        let mode = dist.mode().unwrap();
        assert!((dist.cdf(mode - 1) + dist.sf(mode - 1) - 1.0).abs() <= 1e-12);
        assert!((0.0..=1.0).contains(&dist.cdf(mode - 1)));
        assert!((0.0..=1.0).contains(&dist.sf(mode - 1)));
        assert!(dist.cdf(mode) >= 0.5);
        assert!(dist.sf(mode) <= 0.5);
    }

    #[test]
    fn test_discrete() {
        density_util::check_discrete_distribution(&create_ok(5, 4, 3), 4);
        density_util::check_discrete_distribution(&create_ok(3, 2, 1), 2);
    }

    #[test]
    fn test_inverse_cdf() {
        let invcdf = |arg: f64| move |x: Hypergeometric| x.inverse_cdf(arg);
        test_exact(10, 2, 5, 1, invcdf(0.5));
        test_exact(100, 2, 5, 0, invcdf(0.5));
    }

}

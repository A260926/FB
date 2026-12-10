use super::Alternative;
use crate::distribution::{Discrete, DiscreteCDF, Hypergeometric, HypergeometricError};
use crate::statistics::{Max, Min};
#[cfg(not(feature = "std"))]
use num_traits::Float as _;

/// Relative slack between the observed pmf and the pmf of a table that is
/// still considered "at least as extreme" in the two-sided test, matching
/// scipy's `fisher_exact`. It absorbs rounding so tables mathematically tied
/// with the observed one are not dropped by a last-bit difference.
///
/// Stored as `ln(1 + 1e-7)` because the comparison happens in log space and
/// `f64::ln_1p` is unavailable in `no_std` builds.
const LN_ONE_PLUS_PMF_TOLERANCE: f64 = 9.999999500000033e-8;

/// Anything below this probability is indistinguishable from zero at `f64`
/// resolution: the task only requires a return value of at most `1e-290`
/// there, so the (possibly very long) tail sums can be skipped.
///
/// This is a lower bound on `ln(1e-290)` (`≈ -667.77`), rounded down so the
/// shortcut only triggers when the total mass provably cannot reach
/// `1e-290`.
const LN_UNDERFLOW_P_VALUE: f64 = -668.0;

/// Computes the two-sided Fisher exact p-value from a hypergeometric
/// distribution whose support contains `observed`.
///
/// Following Fisher's definition (and scipy's implementation), the two-sided
/// p-value is the total probability mass of every table that is no more
/// likely than the observed one. Those tables form the two tails outside an
/// interval `[a_low, b_high]` around the mode, so the result is
///
/// ```text
/// P(X < a_low) + P(X > b_high)
/// ```
///
/// The observed table itself sits just outside that interval: its pmf is the
/// threshold, so on the side facing the observed value the interval starts or
/// ends one step away from it. That means only the boundary on the *opposite*
/// side of the mode has to be searched for; the near tail is simply
/// `P(X <= observed)` or `P(X >= observed)`.
///
/// Each piece is a direct sum of the smaller tail, never a subtraction of two
/// nearly equal numbers, which keeps the relative error low for strong effects
/// and keeps the result in `[0, 1]`.
fn two_sided_p_value(dist: &Hypergeometric, observed: u64) -> f64 {
    let min = dist.min();
    let max = dist.max();
    let mode = dist.mode_index();

    // Evaluate the log-pmf of many candidate indices against one threshold;
    // hoisting the index-independent part keeps each evaluation to four
    // log-factorials instead of nine.
    let base = dist.ln_pmf_base();
    let ln_observed = dist.ln_pmf_with_base(observed, base);
    let ln_threshold = ln_observed + LN_ONE_PLUS_PMF_TOLERANCE;

    // The observed table is at the mode: every table is at least as likely,
    // so the whole distribution contributes.
    if dist.ln_pmf_with_base(mode, base) <= ln_threshold {
        return 1.0;
    }

    // The whole support below the threshold cannot reach `UNDERFLOW_P_VALUE`,
    // so no matter how large the tail sum is the result would still be far
    // below the accuracy the function promises; skip the walk.
    if ln_observed + ((max - min + 1) as f64).ln() < LN_UNDERFLOW_P_VALUE {
        return 0.0;
    }

    let p_value = if observed <= mode {
        // Near boundary: `observed` is on the excluded side, so the lower
        // tail contributes `P(X <= observed)`. Unless the distribution is so
        // flat that even `observed + 1` is still below the threshold (only
        // possible when the standard deviation approaches `1e7` steps), the
        // excluded region starts exactly at `observed + 1`.
        let lower = if dist.ln_pmf_with_base(observed + 1, base) > ln_threshold {
            dist.cdf(observed)
        } else {
            let a_low = search_lower_boundary(dist, base, min, mode, ln_threshold);
            dist.cdf(a_low - 1)
        };
        // Far boundary: the last index in the upper half that is still above
        // the threshold; everything above it is included.
        let b_high = if dist.ln_pmf_with_base(max, base) > ln_threshold {
            max
        } else {
            search_upper_boundary(dist, base, mode, max, ln_threshold)
        };
        lower + dist.sf(b_high)
    } else {
        // Mirror image: the upper near boundary sits at `observed - 1` unless
        // the distribution is exceptionally flat.
        let upper = if dist.ln_pmf_with_base(observed - 1, base) > ln_threshold {
            dist.sf(observed - 1)
        } else {
            let b_high = search_upper_boundary(dist, base, mode, max, ln_threshold);
            dist.sf(b_high)
        };
        // Far boundary: the first index in the lower half that is still above
        // the threshold.
        let a_low = if dist.ln_pmf_with_base(min, base) > ln_threshold {
            min
        } else {
            search_lower_boundary(dist, base, min, mode, ln_threshold)
        };
        let lower = if a_low > min {
            dist.cdf(a_low - 1)
        } else {
            0.0
        };
        lower + upper
    };
    p_value.clamp(0.0, 1.0)
}

/// First index in `[min, mode]` whose pmf is still above `ln_threshold`.
fn search_lower_boundary(
    dist: &Hypergeometric,
    base: f64,
    min: u64,
    mode: u64,
    ln_threshold: f64,
) -> u64 {
    let (mut lo, mut hi) = (min, mode);
    while hi - lo > 1 {
        let mid = lo + (hi - lo) / 2;
        if dist.ln_pmf_with_base(mid, base) > ln_threshold {
            hi = mid;
        } else {
            lo = mid;
        }
    }
    hi
}

/// Last index in `[mode, max]` whose pmf is still above `ln_threshold`.
fn search_upper_boundary(
    dist: &Hypergeometric,
    base: f64,
    mode: u64,
    max: u64,
    ln_threshold: f64,
) -> u64 {
    let (mut lo, mut hi) = (mode, max);
    while hi - lo > 1 {
        let mid = lo + (hi - lo) / 2;
        if dist.ln_pmf_with_base(mid, base) > ln_threshold {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    lo
}

#[derive(Copy, Clone, PartialEq, Eq, Debug, Hash)]
#[non_exhaustive]
pub enum FishersExactTestError {
    /// The table does not describe a valid [`Hypergeometric`] distribution.
    /// Make sure that the contingency table stores the data in row-major order.
    TableInvalidForHypergeometric(HypergeometricError),
}

impl core::fmt::Display for FishersExactTestError {
    #[cfg_attr(coverage_nightly, coverage(off))]
    fn fmt(&self, f: &mut core::fmt::Formatter) -> core::fmt::Result {
        match self {
            FishersExactTestError::TableInvalidForHypergeometric(hg_err) => {
                writeln!(
                    f,
                    "Cannot create a Hypergeometric distribution from the data in the contingency table."
                )?;
                writeln!(f, "Is it in row-major order?")?;
                write!(f, "Inner error: '{hg_err}'")
            }
        }
    }
}

impl core::error::Error for FishersExactTestError {}

impl From<HypergeometricError> for FishersExactTestError {
    fn from(value: HypergeometricError) -> Self {
        Self::TableInvalidForHypergeometric(value)
    }
}

/// Perform a Fisher exact test on a 2x2 contingency table.
/// Based on scipy's fisher test: <https://docs.scipy.org/doc/scipy/reference/generated/scipy.stats.fisher_exact.html#scipy-stats-fisher-exact>
/// Expects a table in row-major order
/// Returns the [odds ratio](https://en.wikipedia.org/wiki/Odds_ratio) and p_value
/// # Examples
///
/// ```
/// use statrs::stats_tests::fishers_exact_with_odds_ratio;
/// use statrs::stats_tests::Alternative;
/// let table = [3, 5, 4, 50];
/// let (odds_ratio, p_value) = fishers_exact_with_odds_ratio(&table, Alternative::Less).unwrap();
/// ```
pub fn fishers_exact_with_odds_ratio(
    table: &[u64; 4],
    alternative: Alternative,
) -> Result<(f64, f64), FishersExactTestError> {
    // If both values in a row or column are zero, p-value is 1 and odds ratio is NaN.
    match table {
        [0, _, 0, _] | [_, 0, _, 0] => return Ok((f64::NAN, 1.0)), // both 0 in a row
        [0, 0, _, _] | [_, _, 0, 0] => return Ok((f64::NAN, 1.0)), // both 0 in a column
        _ => (),                                                   // continue
    }

    let odds_ratio = {
        if table[1] > 0 && table[2] > 0 {
            (table[0] * table[3]) as f64 / (table[1] * table[2]) as f64
        } else {
            f64::INFINITY
        }
    };

    let p_value = fishers_exact(table, alternative)?;
    Ok((odds_ratio, p_value))
}

/// Perform a Fisher exact test on a 2x2 contingency table.
/// Based on scipy's fisher test: <https://docs.scipy.org/doc/scipy/reference/generated/scipy.stats.fisher_exact.html#scipy-stats-fisher-exact>
/// Expects a table in row-major order
/// Returns only the p_value
/// # Examples
///
/// ```
/// use statrs::stats_tests::fishers_exact;
/// use statrs::stats_tests::Alternative;
/// let table = [3, 5, 4, 50];
/// let p_value = fishers_exact(&table, Alternative::Less).unwrap();
/// ```
pub fn fishers_exact(
    table: &[u64; 4],
    alternative: Alternative,
) -> Result<f64, FishersExactTestError> {
    // If both values in a row or column are zero, the p-value is 1 and the odds ratio is NaN.
    match table {
        [0, _, 0, _] | [_, 0, _, 0] => return Ok(1.0), // both 0 in a row
        [0, 0, _, _] | [_, _, 0, 0] => return Ok(1.0), // both 0 in a column
        _ => (),                                       // continue
    }

    let n1 = table[0] + table[1];
    let n2 = table[2] + table[3];
    let n = table[0] + table[2];

    let p_value = {
        let population = n1 + n2;
        let successes = n1;

        match alternative {
            Alternative::Less => {
                let draws = n;
                let dist = Hypergeometric::new(population, successes, draws)?;
                dist.cdf(table[0])
            }
            Alternative::Greater => {
                let draws = table[1] + table[3];
                let dist = Hypergeometric::new(population, successes, draws)?;
                dist.cdf(table[1])
            }
            Alternative::TwoSided => {
                let draws = n;
                let dist = Hypergeometric::new(population, successes, draws)?;
                two_sided_p_value(&dist, table[0])
            }
        }
    };

    Ok(p_value.clamp(0.0, 1.0))
}

#[rustfmt::skip]
#[cfg(test)]
mod tests {
    use super::*;
    use crate::prec;

    /// Test fishers_exact by comparing against values from scipy.
    #[test]
    fn test_fishers_exact() {
        let cases = [
            (
                [3, 5, 4, 50],
                0.9963034765672599,
                0.03970749246529277,
                0.03970749246529276,
            ),
            (
                [61, 118, 2, 1],
                0.27535061623455315,
                0.9598172545684959,
                0.27535061623455315,
            ),
            (
                [172, 46, 90, 127],
                1.0,
                6.662405187351769e-16,
                9.041009036528785e-16,
            ),
            (
                [127, 38, 112, 43],
                0.8637599357870167,
                0.20040942958644145,
                0.3687862842650179,
            ),
            (
                [186, 177, 111, 154],
                0.9918518696328176,
                0.012550663906725129,
                0.023439141644624434,
            ),
            (
                [137, 49, 135, 183],
                0.999999999998533,
                5.6517533666400615e-12,
                8.870999836202932e-12,
            ),
            (
                [37, 115, 37, 152],
                0.8834621182590621,
                0.17638403366123565,
                0.29400927608021704,
            ),
            (
                [124, 117, 119, 175],
                0.9956704915461392,
                0.007134712391455461,
                0.011588218284387445,
            ),
            (
                [70, 114, 41, 118],
                0.9945558498544903,
                0.010384865876586255,
                0.020438291037108678,
            ),
            (
                [173, 21, 89, 7],
                0.2303739114068352,
                0.8808002774812677,
                0.4027047267306024,
            ),
            (
                [18, 147, 123, 58],
                4.077820702304103e-29,
                0.9999999999999817,
                0.0,
            ),
            (
                [116, 20, 92, 186],
                0.9999999999998267,
                6.598118571034892e-25,
                8.164831402188242e-25,
            ),
            (
                [9, 22, 44, 38],
                0.01584272038710196,
                0.9951463496539362,
                0.021581786662999272,
            ),
            (
                [9, 101, 135, 7],
                3.3336213533847776e-50,
                1.0,
                3.3336213533847776e-50,
            ),
            (
                [153, 27, 191, 144],
                0.9999999999950817,
                2.473736787266208e-11,
                3.185816623300107e-11,
            ),
            (
                [111, 195, 189, 69],
                6.665245982898848e-19,
                0.9999999999994574,
                1.0735744915712542e-18,
            ),
            (
                [125, 21, 31, 131],
                0.99999999999974,
                9.720661317939016e-34,
                1.0352129312860277e-33,
            ),
            (
                [201, 192, 69, 179],
                0.9999999988714893,
                3.1477232259550017e-09,
                4.761075937088169e-09,
            ),
            (
                [124, 138, 159, 160],
                0.30153826772785475,
                0.7538974235759873,
                0.5601766196310243,
            ),
        ];

        for (table, less_expected, greater_expected, two_sided_expected) in cases.iter() {
            for (alternative, expected) in [
                Alternative::Less,
                Alternative::Greater,
                Alternative::TwoSided,
            ]
            .iter()
            .zip([less_expected, greater_expected, two_sided_expected])
            {
                let p_value = fishers_exact(table, *alternative).unwrap();
                prec::assert_relative_eq!(p_value, *expected);
            }
        }
    }

    #[test]
    fn test_fishers_exact_for_trivial() {
        let cases = [[0, 0, 1, 2], [1, 2, 0, 0], [1, 0, 2, 0], [0, 1, 0, 2]];

        for table in cases.iter() {
            assert_eq!(fishers_exact(table, Alternative::Less).unwrap(), 1.0)
        }
    }

    /// Strong effects used to lose all precision because the two-sided value
    /// was assembled from `1 - cdf`, where both operands saturate to 1.
    #[test]
    fn test_fishers_exact_strong_effect() {
        let table = [90, 10, 10, 90];
        let two_sided = fishers_exact(&table, Alternative::TwoSided).unwrap();
        let less = fishers_exact(&table, Alternative::Less).unwrap();
        let greater = fishers_exact(&table, Alternative::Greater).unwrap();

        // Exactly 2x the smaller one-sided tail, not 15 orders of magnitude
        // larger.
        prec::assert_relative_eq!(two_sided, 2.0 * greater, epsilon = 1e-25);
        assert!(two_sided < 1e-32);
        assert!(less > 0.999999);
    }

    /// Large tables used to return negative two-sided p-values (the old
    /// `1 - cdf` difference going below zero), and the two column orderings
    /// disagreed.
    #[test]
    fn test_fishers_exact_large_tables_stay_in_range() {
        let tables = [
            [5000, 95000, 4000, 96000],
            [95000, 5000, 96000, 4000],
            [260000, 240000, 240000, 260000],
        ];
        for table in tables.iter() {
            for alternative in [
                Alternative::TwoSided,
                Alternative::Less,
                Alternative::Greater,
            ] {
                let p_value = fishers_exact(table, alternative).unwrap();
                assert!(
                    (0.0..=1.0).contains(&p_value),
                    "{table:?} with {alternative:?} returned {p_value}"
                );
            }
        }

        let p_col_swap = fishers_exact(&tables[0], Alternative::TwoSided).unwrap();
        let p_mirrored = fishers_exact(&tables[1], Alternative::TwoSided).unwrap();
        prec::assert_relative_eq!(p_col_swap, p_mirrored, epsilon = 1e-25);
    }

    /// Swapping rows, swapping columns or transposing the table must not
    /// change the two-sided p-value.
    #[test]
    fn test_fishers_exact_symmetry() {
        let tables = [
            [20, 0, 0, 20],
            [90, 10, 10, 90],
            [3, 1, 1, 3],
            [127, 38, 112, 43],
            [124, 138, 159, 160],
            [5000, 95000, 4000, 96000],
        ];
        for table in tables.iter() {
            let [a, b, c, d] = *table;
            let expected = fishers_exact(table, Alternative::TwoSided).unwrap();
            for variant in [
                [b, a, d, c], // columns swapped
                [c, d, a, b], // rows swapped
                [a, c, b, d], // transposed
                [d, c, b, a], // 180 degree rotation
            ] {
                let got = fishers_exact(&variant, Alternative::TwoSided).unwrap();
                prec::assert_relative_eq!(got, expected);
            }
        }
    }

    #[test]
    fn test_fishers_exact_with_odds() {
        let table = [3, 5, 4, 50];
        let (odds_ratio, p_value) =
            fishers_exact_with_odds_ratio(&table, Alternative::Less).unwrap();
        prec::assert_abs_diff_eq!(p_value, 0.9963034765672599);
        prec::assert_abs_diff_eq!(odds_ratio, 7.5);
    }
}

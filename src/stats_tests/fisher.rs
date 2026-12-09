use super::Alternative;
use crate::distribution::{Hypergeometric, HypergeometricError, HypergeomEngine};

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
    let population = n1 + n2;

    let p_value = match alternative {
        Alternative::Less => {
            // Validate the margins the same way the Hypergeometric constructor did
            Hypergeometric::new(population, n1, n)?;
            HypergeomEngine::new(population, n1, n).cdf(table[0])
        }
        Alternative::Greater => {
            // Condition on the complementary column: the count of row-1
            // observations in that column is hypergeometric with the same
            // margins, and its CDF gives the upper-tail probability.
            let draws = table[1] + table[3];
            Hypergeometric::new(population, n1, draws)?;
            HypergeomEngine::new(population, n1, draws).cdf(table[1])
        }
        Alternative::TwoSided => {
            Hypergeometric::new(population, n1, n)?;
            HypergeomEngine::new(population, n1, n).two_sided_p_value(table[0])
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

    /// Regression tests for the numerically unstable tables reported by the
    /// association nightly report. Every p-value must land in `[0, 1]`,
    /// strong-effect tables must keep a two-sided p on the same (tiny) scale
    /// as the one-sided one rather than exploding, and re-arranging the same
    /// margins (row/column swap, transpose) must leave the two-sided p
    /// unchanged.
    #[test]
    fn test_fishers_exact_large_and_strong_tables() {
        let tables = [
            [90u64, 10, 10, 90],
            [20, 0, 0, 20],
            [5000, 95000, 4000, 96000],
            [95000, 5000, 96000, 4000],
            [260000, 240000, 240000, 260000],
            [200, 800, 800, 200],
        ];

        for table in tables {
            for alternative in [
                Alternative::Less,
                Alternative::Greater,
                Alternative::TwoSided,
            ] {
                let p = fishers_exact(&table, alternative).unwrap();
                assert!(p.is_finite(), "non-finite p for {table:?}");
                assert!((0.0..=1.0).contains(&p), "p out of [0,1]: {p}");
            }
        }

        // Strong effect: two-sided is about twice the directional tail,
        // never dozens of orders of magnitude larger.
        let strong = [90u64, 10, 10, 90];
        let two = fishers_exact(&strong, Alternative::TwoSided).unwrap();
        let greater = fishers_exact(&strong, Alternative::Greater).unwrap();
        prec::assert_relative_eq!(two, 6.699175284224034e-33);
        prec::assert_relative_eq!(greater, 3.349587642112017e-33);
        assert!(two >= greater);

        // These used to come back negative once the population reached the
        // tens of thousands; they are small positive numbers now.
        let biobank = [5000u64, 95000, 4000, 96000];
        let p = fishers_exact(&biobank, Alternative::TwoSided).unwrap();
        assert!(p > 0.0 && p <= 1.0);
        prec::assert_relative_eq!(p, 4.002062093627744e-27);
        let mirrored = [95000u64, 5000, 96000, 4000];
        let p_mirror = fishers_exact(&mirrored, Alternative::TwoSided).unwrap();
        prec::assert_relative_eq!(p, p_mirror);

        // Whole-cohort balanced table is effectively deterministic.
        let cohort = [260000u64, 240000, 240000, 260000];
        assert_eq!(fishers_exact(&cohort, Alternative::TwoSided).unwrap(), 0.0);
        assert_eq!(fishers_exact(&cohort, Alternative::Greater).unwrap(), 0.0);
        assert_eq!(fishers_exact(&cohort, Alternative::Less).unwrap(), 1.0);
    }

    #[test]
    fn test_fishers_exact_invariant_under_rearrangement() {
        let tables = [
            [20u64, 0, 0, 20],
            [90, 10, 10, 90],
            [5000, 95000, 4000, 96000],
            [172, 46, 90, 127],
            [124, 117, 119, 175],
        ];
        for table in tables {
            let base = fishers_exact(&table, Alternative::TwoSided).unwrap();
            let rearrangements = [
                [table[2], table[3], table[0], table[1]], // swap rows
                [table[1], table[0], table[3], table[2]], // swap columns
                [table[0], table[2], table[1], table[3]], // transpose
            ];
            for other in rearrangements {
                let p = fishers_exact(&other, Alternative::TwoSided).unwrap();
                if base == 0.0 {
                    assert!(p <= 1e-290);
                } else {
                    let log_error = (base.ln() - p.ln()).abs();
                    assert!(log_error <= 1e-6, "invariance: {table:?} vs {other:?}");
                }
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

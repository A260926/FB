//! Numerically stable cores for the summary statistics and correlation
//! routines.
//!
//! The previous implementation accumulated sums directly in the element
//! type with a single sequential fold and, for central moments, built a
//! shifted copy of the array and combined raw moments through a polynomial
//! correction. That is accurate enough for small arrays of well-conditioned
//! `f64` data, but on long channels (millions of samples) or on data whose
//! level is much larger than its dispersion (e.g. timestamp channels) the
//! cancellation and the long summation drifts made skewness, kurtosis,
//! weighted statistics and correlation diagonals diverge from high-precision
//! results.
//!
//! The cores in this module address those issues without changing any public
//! signature or return type:
//!
//! * all accumulation is performed in `f64`. For `f32` inputs the promotion
//!   is exact, which leaves ample margin under the required tolerances;
//! * central moments are computed in pivot-relative coordinates anchored at
//!   the first sample. Subtracting the pivot removes the absolute level
//!   before any cancellation, so the result is invariant (to within rounding)
//!   to an additive shift of the whole batch;
//! * sums use blocked plain accumulation with Kahan compensation when
//!   merging block totals. The inner loop stays a plain, register-friendly
//!   reduction while the merge keeps the accumulated rounding error at
//!   machine-epsilon scale;
//! * weighted statistics normalize the weights by their maximum absolute
//!   value, making them invariant to scaling the whole weight vector by
//!   dozens of orders of magnitude and making leading zero weights safe;
//! * the correlation matrix is accumulated as a streaming cross-product of
//!   pivot-centered lanes, with Pearson ratios clamped to `[-1, 1]`.

use ndarray::{Array2, ArrayBase, ArrayRef, ArrayRef2, Axis, Data, Dimension};
use num_traits::{FromPrimitive, ToPrimitive};

/// Number of elements summed with plain accumulators inside each block.
///
/// Small enough that the sequential rounding inside a block is far below the
/// required tolerances, large enough that the Kahan merge overhead is
/// amortized across the whole pass.
const BLOCK: usize = 128;

#[inline]
fn to_f64<A: ToPrimitive>(x: &A) -> f64 {
    x.to_f64()
        .expect("failed to convert a statistical element to `f64`")
}

#[inline]
fn from_f64<A: FromPrimitive>(x: f64) -> A {
    A::from_f64(x)
        .expect("failed to convert an `f64` statistic back to the element type")
}

/// Kahan compensated summation state for an `f64` accumulator.
#[derive(Clone, Copy, Default)]
struct Kahan64 {
    sum: f64,
    comp: f64,
}

impl Kahan64 {
    #[inline(always)]
    fn add(&mut self, x: f64) {
        let y = x - self.comp;
        let t = self.sum + y;
        self.comp = (t - self.sum) - y;
        self.sum = t;
    }

    #[inline(always)]
    fn value(self) -> f64 {
        self.sum
    }
}

/// Central moments μ₀..=μ_order of `a`.
///
/// Returns a vector of length `order + 1` laid out as
/// `[1, 0, μ₂, …, μ_order]`, matching the convention used by
/// [`crate::SummaryStatisticsExt::central_moments`].
///
/// The caller is responsible for the non-empty input check and for the
/// `order` semantics (0 and 1 return the conventional values).
pub(crate) fn central_moments<A, D>(a: &ArrayRef<A, D>, order: u16) -> Vec<A>
where
    A: FromPrimitive + ToPrimitive,
    D: Dimension,
{
    let n = a.len();
    let n_f = n as f64;
    let o = order as usize;

    let mut out = Vec::with_capacity(o + 1);
    out.push(from_f64(1.0));
    if o == 0 {
        return out;
    }
    out.push(from_f64(0.0));
    if o == 1 {
        return out;
    }

    let pivot = to_f64(
        a.iter()
            .next()
            .expect("central_moments requires a non-empty array"),
    );

    // First pass: mean of the pivot-relative deviations. Working in
    // `x_i - pivot` coordinates keeps every term at the dispersion scale.
    let mean_d = {
        let mut block = 0.0_f64;
        let mut count = 0_usize;
        let mut global = Kahan64::default();
        for x in a.iter() {
            block += to_f64(x) - pivot;
            count += 1;
            if count == BLOCK {
                global.add(block);
                block = 0.0;
                count = 0;
            }
        }
        if count > 0 {
            global.add(block);
        }
        global.value() / n_f
    };

    if o <= 4 {
        // Hot path for orders 2..=4 (skewness and kurtosis only need 3 and
        // 4). All per-moment block accumulators are scalar locals, so the
        // compiler keeps them in registers and the inner loop stays a plain
        // reduction with independent dependency chains.
        let mut g2 = Kahan64::default();
        let mut g3 = Kahan64::default();
        let mut g4 = Kahan64::default();
        let mut b2 = 0.0_f64;
        let mut b3 = 0.0_f64;
        let mut b4 = 0.0_f64;
        let mut count = 0_usize;

        for x in a.iter() {
            let e = (to_f64(x) - pivot) - mean_d;
            // Sequential power chain so the rounded per-term values match the
            // generic higher-order path exactly (needed for the single-order
            // vs bulk `central_moments` coherence guarantee).
            let p2 = e * e;
            let p3 = p2 * e;
            let p4 = p3 * e;
            b2 += p2;
            b3 += p3;
            b4 += p4;
            count += 1;
            if count == BLOCK {
                g2.add(b2);
                g3.add(b3);
                g4.add(b4);
                b2 = 0.0;
                b3 = 0.0;
                b4 = 0.0;
                count = 0;
            }
        }
        if count > 0 {
            g2.add(b2);
            g3.add(b3);
            g4.add(b4);
        }

        out.push(from_f64(g2.value() / n_f));
        if o >= 3 {
            out.push(from_f64(g3.value() / n_f));
        }
        if o >= 4 {
            out.push(from_f64(g4.value() / n_f));
        }
    } else {
        // Generic path for higher orders requested through the public API.
        let mut global: Vec<Kahan64> = vec![Kahan64::default(); o + 1];
        let mut block = vec![0.0_f64; o + 1];
        let mut count = 0_usize;

        for x in a.iter() {
            let e = (to_f64(x) - pivot) - mean_d;
            let mut power = e;
            for k in 2..=o {
                power *= e;
                block[k] += power;
            }
            count += 1;
            if count == BLOCK {
                for k in 2..=o {
                    global[k].add(block[k]);
                    block[k] = 0.0;
                }
                count = 0;
            }
        }
        if count > 0 {
            for k in 2..=o {
                global[k].add(block[k]);
            }
        }

        for k in 2..=o {
            out.push(from_f64(global[k].value() / n_f));
        }
    }

    out
}

/// Scale factor used to normalize a weight vector: the largest absolute
/// weight. Normalized weights lie in `[-1, 1]` (or are `NaN` if the weights
/// contain `NaN`), so the accumulation is insensitive to the overall scale of
/// the weights and cannot overflow or underflow when that scale is shifted by
/// dozens of orders of magnitude.
fn weight_scale<A, S, D>(weights: &ArrayBase<S, D>) -> f64
where
    A: ToPrimitive,
    S: Data<Elem = A>,
    D: Dimension,
{
    let mut scale = 0.0_f64;
    for w in weights.iter() {
        scale = scale.max(to_f64(w).abs());
    }
    scale
}

/// Weighted arithmetic mean `Σ wᵢxᵢ / Σ wᵢ`, computed in `f64` over
/// scale-normalized weights.
pub(crate) fn weighted_mean<A, SX, DX, SW, DW>(
    values: &ArrayBase<SX, DX>,
    weights: &ArrayBase<SW, DW>,
) -> A
where
    A: FromPrimitive + ToPrimitive,
    SX: Data<Elem = A>,
    SW: Data<Elem = A>,
    DX: Dimension,
    DW: Dimension,
{
    let scale = weight_scale(weights);
    let mut weight_sum = 0.0_f64;
    let mut weighted_sum = 0.0_f64;
    for (x, w) in values.iter().zip(weights.iter()) {
        let q = to_f64(w) / scale;
        weight_sum += q;
        weighted_sum += q * to_f64(x);
    }
    from_f64(weighted_sum / weight_sum)
}

/// Weighted variance with the same semantics as the original West
/// incremental algorithm: `Σ wᵢ (xᵢ - μ_w)² / (Σ wᵢ - ddof)`.
///
/// The recurrence runs on scale-normalized weights. The algebra is identical
/// to the raw-weight formula, but the per-step division uses the running
/// normalized weight sum and zero weights (including a zero first sample)
/// are skipped before any division.
pub(crate) fn weighted_var<A, SX, DX, SW, DW>(
    values: &ArrayBase<SX, DX>,
    weights: &ArrayBase<SW, DW>,
    ddof: A,
) -> A
where
    A: FromPrimitive + ToPrimitive,
    SX: Data<Elem = A>,
    SW: Data<Elem = A>,
    DX: Dimension,
    DW: Dimension,
{
    let scale = weight_scale(weights);
    let ddof_f = to_f64(&ddof);

    let mut weight_sum = 0.0_f64;
    let mut mean = 0.0_f64;
    let mut squared_deviations = 0.0_f64;

    for (x, w) in values.iter().zip(weights.iter()) {
        let q = to_f64(w) / scale;
        if q == 0.0 {
            continue;
        }
        weight_sum += q;
        let x_f = to_f64(x);
        let delta = x_f - mean;
        mean += (q / weight_sum) * delta;
        squared_deviations += q * delta * (x_f - mean);
    }

    from_f64(squared_deviations / (weight_sum - ddof_f / scale))
}

/// Streaming matrix of centered cross-products `Cᵢⱼ = Σₜ (xᵢₜ - μᵢ)(xⱼₜ - μⱼ)`
/// for a 2-D array whose rows are variables and whose columns are
/// observations.
///
/// Row means are computed in pivot-relative coordinates with Kahan
/// summation; the cross-product accumulators are plain `f64` sums (the
/// tolerance of the correlation API is `1e-5` after narrowing to `A`).
/// The returned matrix has shape `(n_variables, n_variables)`.
pub(crate) fn cross_matrix<A>(matrix: &ArrayRef2<A>) -> Array2<f64>
where
    A: FromPrimitive + ToPrimitive,
{
    let (n_variables, n_observations) = matrix.dim();
    let mut cross = vec![0.0_f64; n_variables * n_variables];
    if n_variables == 0 || n_observations == 0 {
        return Array2::from_shape_vec((n_variables, n_variables), cross)
            .expect("cross-product matrix shape matches its vector");
    }

    let n_obs_f = n_observations as f64;
    let mut pivots = Vec::with_capacity(n_variables);
    let mut mean_d = Vec::with_capacity(n_variables);

    for i in 0..n_variables {
        let row = matrix.row(i);
        let pivot = to_f64(
            row.iter()
                .next()
                .expect("a non-empty row has a first element"),
        );
        let mut sum = Kahan64::default();
        for x in row.iter() {
            sum.add(to_f64(x) - pivot);
        }
        pivots.push(pivot);
        mean_d.push(sum.value() / n_obs_f);
    }

    let mut centered = vec![0.0_f64; n_variables];
    for column in matrix.axis_iter(Axis(1)) {
        for (i, x) in column.iter().enumerate() {
            centered[i] = (to_f64(x) - pivots[i]) - mean_d[i];
        }
        for i in 0..n_variables {
            let e_i = centered[i];
            let row_offset = i * n_variables;
            for j in 0..n_variables {
                cross[row_offset + j] += e_i * centered[j];
            }
        }
    }

    Array2::from_shape_vec((n_variables, n_variables), cross)
        .expect("cross-product matrix shape matches its vector")
}

/// Pearson correlation matrix from a [`cross_matrix`] result.
///
/// Entries involving a zero-variance row are `NaN` (as in the previous
/// implementation, where `0 / 0` arose from the zero standard deviation).
/// Finite results are clamped to `[-1, 1]` so that rounding cannot produce
/// a correlation outside the valid range (which downstream consumers use
/// for angle reconstruction).
pub(crate) fn pearson_matrix<A>(cross: &Array2<f64>) -> Array2<A>
where
    A: FromPrimitive + ToPrimitive,
{
    let n_variables = cross.nrows();
    let mut result = Vec::with_capacity(n_variables * n_variables);

    for i in 0..n_variables {
        let std_i = cross[[i, i]].sqrt();
        for j in 0..n_variables {
            let denominator = std_i * cross[[j, j]].sqrt();
            let mut rho = cross[[i, j]] / denominator;
            if rho.is_finite() {
                rho = rho.clamp(-1.0, 1.0);
            }
            result.push(from_f64(rho));
        }
    }

    Array2::from_shape_vec((n_variables, n_variables), result)
        .expect("correlation matrix shape matches its vector")
}

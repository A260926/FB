use super::SummaryStatisticsExt;
use crate::errors::{EmptyInput, MultiInputError, ShapeMismatch};
use ndarray::{Array, ArrayRef, Axis, Dimension, Ix1, RemoveAxis};
use num_traits::{Float, FromPrimitive, ToPrimitive, Zero};
use std::ops::{Add, AddAssign, Div, Mul};

impl<A, D> SummaryStatisticsExt<A, D> for ArrayRef<A, D>
where
    D: Dimension,
{
    fn mean(&self) -> Result<A, EmptyInput>
    where
        A: Clone + FromPrimitive + Add<Output = A> + Div<Output = A> + Zero,
    {
        let n_elements = self.len();
        if n_elements == 0 {
            Err(EmptyInput)
        } else {
            let n_elements = A::from_usize(n_elements)
                .expect("Converting number of elements to `A` must not fail.");
            Ok(self.sum() / n_elements)
        }
    }

    fn weighted_mean(&self, weights: &Self) -> Result<A, MultiInputError>
    where
        A: Copy + Div<Output = A> + Mul<Output = A> + Zero + WidenFloat,
    {
        return_err_if_empty!(self);
        return_err_unless_same_shape!(self, weights);
        let scale = first_non_zero(weights.iter().copied());
        let mean = weighted_mean_scaled(
            self.iter().copied(),
            weights.iter().copied(),
            scale,
        );
        Ok(<A as WidenFloat>::from_f64(mean))
    }

    fn weighted_sum(&self, weights: &ArrayRef<A, D>) -> Result<A, MultiInputError>
    where
        A: Copy + Mul<Output = A> + Zero,
    {
        return_err_unless_same_shape!(self, weights);
        Ok(self
            .iter()
            .zip(weights)
            .fold(A::zero(), |acc, (&d, &w)| acc + d * w))
    }

    fn weighted_mean_axis(
        &self,
        axis: Axis,
        weights: &ArrayRef<A, Ix1>,
    ) -> Result<Array<A, D::Smaller>, MultiInputError>
    where
        A: Copy + Div<Output = A> + Mul<Output = A> + Zero + WidenFloat,
        D: RemoveAxis,
    {
        return_err_if_empty!(self);
        if self.shape()[axis.index()] != weights.len() {
            return Err(MultiInputError::ShapeMismatch(ShapeMismatch {
                first_shape: self.shape().to_vec(),
                second_shape: weights.shape().to_vec(),
            }));
        }
        // The scale is shared by every lane: scan the weights once so lanes
        // whose first samples carry zero weight need no extra work.
        let scale = first_non_zero(weights.iter().copied());
        Ok(self.map_axis(axis, |lane| {
            <A as WidenFloat>::from_f64(weighted_mean_scaled(
                lane.iter().copied(),
                weights.iter().copied(),
                scale,
            ))
        }))
    }

    fn weighted_sum_axis(
        &self,
        axis: Axis,
        weights: &ArrayRef<A, Ix1>,
    ) -> Result<Array<A, D::Smaller>, MultiInputError>
    where
        A: Copy + Mul<Output = A> + Zero,
        D: RemoveAxis,
    {
        if self.shape()[axis.index()] != weights.len() {
            return Err(MultiInputError::ShapeMismatch(ShapeMismatch {
                first_shape: self.shape().to_vec(),
                second_shape: weights.shape().to_vec(),
            }));
        }

        // We could use `lane.weighted_sum` here, but we're avoiding 2
        // conditions and an unwrap per lane.
        Ok(self.map_axis(axis, |lane| {
            lane.iter()
                .zip(weights)
                .fold(A::zero(), |acc, (&d, &w)| acc + d * w)
        }))
    }

    fn harmonic_mean(&self) -> Result<A, EmptyInput>
    where
        A: Float + FromPrimitive,
    {
        self.map(|x| x.recip())
            .mean()
            .map(|x| x.recip())
            .ok_or(EmptyInput)
    }

    fn geometric_mean(&self) -> Result<A, EmptyInput>
    where
        A: Float + FromPrimitive,
    {
        self.map(|x| x.ln())
            .mean()
            .map(|x| x.exp())
            .ok_or(EmptyInput)
    }

    fn weighted_var(&self, weights: &Self, ddof: A) -> Result<A, MultiInputError>
    where
        A: AddAssign + Float + FromPrimitive,
    {
        return_err_if_empty!(self);
        return_err_unless_same_shape!(self, weights);
        let zero = A::from_usize(0).expect("Converting 0 to `A` must not fail.");
        let one = A::from_usize(1).expect("Converting 1 to `A` must not fail.");
        assert!(
            !(ddof < zero || ddof > one),
            "`ddof` must not be less than zero or greater than one",
        );
        let scale = first_non_zero(weights.iter().copied());
        let variance = weighted_var_scaled(
            self.iter().copied(),
            weights.iter().copied(),
            scale,
            ddof.as_f64(),
        );
        Ok(<A as WidenFloat>::from_f64(variance))
    }

    fn weighted_std(&self, weights: &Self, ddof: A) -> Result<A, MultiInputError>
    where
        A: AddAssign + Float + FromPrimitive,
    {
        Ok(self.weighted_var(weights, ddof)?.sqrt())
    }

    fn weighted_var_axis(
        &self,
        axis: Axis,
        weights: &ArrayRef<A, Ix1>,
        ddof: A,
    ) -> Result<Array<A, D::Smaller>, MultiInputError>
    where
        A: AddAssign + Float + FromPrimitive,
        D: RemoveAxis,
    {
        return_err_if_empty!(self);
        if self.shape()[axis.index()] != weights.len() {
            return Err(MultiInputError::ShapeMismatch(ShapeMismatch {
                first_shape: self.shape().to_vec(),
                second_shape: weights.shape().to_vec(),
            }));
        }
        let zero = A::from_usize(0).expect("Converting 0 to `A` must not fail.");
        let one = A::from_usize(1).expect("Converting 1 to `A` must not fail.");
        assert!(
            !(ddof < zero || ddof > one),
            "`ddof` must not be less than zero or greater than one",
        );

        // `weights` must be a view because `lane` is a view in this context.
        let weights = weights.view();
        let scale = first_non_zero(weights.iter().copied());
        let ddof = ddof.as_f64();
        Ok(self.map_axis(axis, |lane| {
            <A as WidenFloat>::from_f64(weighted_var_scaled(
                lane.iter().copied(),
                weights.iter().copied(),
                scale,
                ddof,
            ))
        }))
    }

    fn weighted_std_axis(
        &self,
        axis: Axis,
        weights: &ArrayRef<A, Ix1>,
        ddof: A,
    ) -> Result<Array<A, D::Smaller>, MultiInputError>
    where
        A: AddAssign + Float + FromPrimitive,
        D: RemoveAxis,
    {
        Ok(self
            .weighted_var_axis(axis, weights, ddof)?
            .mapv_into(|x| x.sqrt()))
    }

    fn kurtosis(&self) -> Result<A, EmptyInput>
    where
        A: Float + FromPrimitive,
    {
        let central_moments = self.central_moments(4)?;
        Ok(central_moments[4] / central_moments[2].powi(2))
    }

    fn skewness(&self) -> Result<A, EmptyInput>
    where
        A: Float + FromPrimitive,
    {
        let central_moments = self.central_moments(3)?;
        Ok(central_moments[3] / central_moments[2].sqrt().powi(3))
    }

    fn central_moment(&self, order: u16) -> Result<A, EmptyInput>
    where
        A: Float + FromPrimitive,
    {
        if self.is_empty() {
            return Err(EmptyInput);
        }
        match order {
            0 => Ok(A::one()),
            1 => Ok(A::zero()),
            n => {
                let moments = central_moments_f64(self.iter().copied(), n as usize);
                Ok(<A as WidenFloat>::from_f64(moments[n as usize]))
            }
        }
    }

    fn central_moments(&self, order: u16) -> Result<Vec<A>, EmptyInput>
    where
        A: Float + FromPrimitive,
    {
        if self.is_empty() {
            return Err(EmptyInput);
        }
        match order {
            0 => Ok(vec![A::one()]),
            1 => Ok(vec![A::one(), A::zero()]),
            n => {
                let moments = central_moments_f64(self.iter().copied(), n as usize);
                Ok(moments
                    .into_iter()
                    .map(<A as WidenFloat>::from_f64)
                    .collect())
            }
        }
    }

    private_impl! {}
}

/// Element types whose values can be widened to the `f64` accumulator used by
/// the precision-sensitive numerical kernels.
///
/// All intermediate accumulation runs in `f64`: `f32` telemetry channels gain
/// extra mantissa bits during the computation, while `f64` keeps its native
/// precision. Values are narrowed back to the element type only when a result
/// is returned.
///
/// The blanket implementation covers every numeric element type already
/// supported by these routines (`f32`, `f64`, `N32`, `N64`): all of them
/// implement `ToPrimitive` and `FromPrimitive`.
pub(crate) trait WidenFloat: Copy {
    /// Widens the element to the `f64` accumulator type.
    fn as_f64(self) -> f64;
    /// Narrows an accumulator value back to the element type.
    fn from_f64(value: f64) -> Self;
}

impl<T> WidenFloat for T
where
    T: Copy + ToPrimitive + FromPrimitive,
{
    #[inline]
    fn as_f64(self) -> f64 {
        // Every element type used with these routines converts losslessly
        // enough to `f64`; a failed conversion signals an unsupported type.
        self.to_f64()
            .expect("Converting an element to `f64` must not fail.")
    }

    #[inline]
    fn from_f64(value: f64) -> Self {
        // The checked constructor preserves the previous semantics for
        // not-NaN wrappers such as `N32`/`N64`, which panic on NaN/infinity.
        T::from_f64(value).expect("Converting `f64` to the element type must not fail.")
    }
}

/// Number of terms accumulated in a plain register before the partial sum is
/// merged into the pairwise carry structure. Large enough to amortize the
/// merges and to keep the inner loop vectorizable, small enough that plain
/// register accumulation inside a block stays well conditioned.
pub(crate) const BLOCK: usize = 2048;

/// Binary-carry (pairwise) summation accumulator.
///
/// Slot `k` holds either nothing or a partial sum covering exactly `2^k`
/// input values. Merging equal-sized partial sums yields the rounding
/// behaviour of pairwise summation while requiring only `O(log n)` fixed-size
/// storage, i.e. memory that does not grow with the number of observations.
#[derive(Clone, Debug)]
pub(crate) struct PairwiseSum {
    slots: [f64; 64],
    used: usize,
}

impl PairwiseSum {
    fn new() -> Self {
        PairwiseSum {
            slots: [0.0; 64],
            used: 0,
        }
    }

    #[inline]
    pub(crate) fn add(&mut self, mut value: f64) {
        let mut level = 0;
        // Only occupied slots participate in a merge: empty slots simply
        // receive the incoming value, so `level` tracks the binary depth of
        // the number of values seen rather than growing on every call.
        while level < self.slots.len() && self.slots[level] != 0.0 {
            value += self.slots[level];
            self.slots[level] = 0.0;
            level += 1;
        }
        if level == self.slots.len() {
            // Unreachable for any practical input length (2^64 values); keep
            // the accumulation exact-ish instead of indexing out of bounds.
            self.slots[level - 1] += value;
        } else {
            if level >= self.used {
                self.used = level + 1;
            }
            self.slots[level] = value;
        }
    }

    pub(crate) fn total(&self) -> f64 {
        // Fold from the coarsest slot downwards so the largest terms lead.
        let mut result = 0.0;
        for level in (0..self.used).rev() {
            result += self.slots[level];
        }
        result
    }
}

/// Pairwise mean computed entirely in the `f64` accumulator type.
pub(crate) fn pairwise_mean<A, I>(values: I) -> f64
where
    A: WidenFloat,
    I: Iterator<Item = A>,
{
    let mut carry = PairwiseSum::new();
    let mut block_sum = 0.0f64;
    let mut in_block = 0usize;
    let mut count = 0usize;
    for value in values {
        block_sum += value.as_f64();
        in_block += 1;
        count += 1;
        if in_block == BLOCK {
            carry.add(block_sum);
            block_sum = 0.0;
            in_block = 0;
        }
    }
    carry.add(block_sum);
    carry.total() / count as f64
}

/// Computes central moments 0..=`order` in a single streaming pass.
///
/// A coarse location is removed before any arithmetic happens: the first
/// observation `x0` is used as the origin, so every value actually summed is
/// the shifted `x - x0`, whose magnitude is the data's fluctuation scale
/// rather than its absolute scale. Timestamps whose mean is a million times
/// their spread are therefore handled with the same rounding error as data
/// centered on zero - the computation is invariant under translation.
///
/// The pass accumulates the raw shifted moments `r_k = mean (x - x0)^k` with
/// pairwise summation; the requested central moments then follow from the
/// binomial expansion around the shifted mean `r1`. Because the shifted
/// quantities are all of fluctuation magnitude, the raw moments are
/// well-conditioned and the correction stays stable. No intermediate array is
/// allocated: the working set is bounded by `O(order)` however many
/// observations are fed in.
fn central_moments_f64<A, I>(values: I, order: usize) -> Vec<f64>
where
    A: WidenFloat,
    I: Iterator<Item = A> + Clone,
{
    debug_assert!(order >= 2);
    let origin = values
        .clone()
        .next()
        .expect("central moments require at least one element")
        .as_f64();

    // Orders 2..=4 cover variance, skewness and kurtosis. They get a
    // straight-line path so the compiler can keep every accumulator in
    // registers and vectorize the loop; higher orders use the generic path.
    if order <= 4 {
        let mut c1 = PairwiseSum::new();
        let mut c2 = PairwiseSum::new();
        let mut c3 = PairwiseSum::new();
        let mut c4 = PairwiseSum::new();
        let (mut b1, mut b2, mut b3, mut b4) = (0.0f64, 0.0, 0.0, 0.0);
        let mut in_block = 0usize;
        let mut count = 0usize;
        for value in values {
            let shifted = value.as_f64() - origin;
            let shifted2 = shifted * shifted;
            b1 += shifted;
            b2 += shifted2;
            b3 += shifted2 * shifted;
            b4 += shifted2 * shifted2;
            in_block += 1;
            count += 1;
            if in_block == BLOCK {
                c1.add(b1);
                c2.add(b2);
                c3.add(b3);
                c4.add(b4);
                b1 = 0.0;
                b2 = 0.0;
                b3 = 0.0;
                b4 = 0.0;
                in_block = 0;
            }
        }
        c1.add(b1);
        c2.add(b2);
        c3.add(b3);
        c4.add(b4);
        let n = count as f64;
        let r1 = c1.total() / n;
        let r2 = c2.total() / n;
        let r3 = c3.total() / n;
        let r4 = c4.total() / n;

        // Central moments from the binomial expansion around the shifted
        // mean r1:  mu_k = E[((x - x0) - r1)^k].
        let mut moments = Vec::with_capacity(5);
        moments.push(1.0);
        moments.push(0.0);
        moments.push(r2 - r1 * r1);
        moments.push(r3 - 3.0 * r2 * r1 + 2.0 * r1 * r1 * r1);
        moments.push(
            r4 - 4.0 * r3 * r1 + 6.0 * r2 * r1 * r1 - 3.0 * r1 * r1 * r1 * r1,
        );
        moments.truncate(order + 1);
        return moments;
    }

    // Generic path for orders above four.
    let mut carries: Vec<PairwiseSum> = (0..=order).map(|_| PairwiseSum::new()).collect();
    let mut block = vec![0.0f64; order + 1];
    let mut in_block = 0usize;
    let mut count = 0usize;
    for value in values {
        let shifted = value.as_f64() - origin;
        let mut power = shifted;
        for k in 1..order {
            block[k] += power;
            power *= shifted;
        }
        block[order] += power;
        in_block += 1;
        count += 1;
        if in_block == BLOCK {
            for k in 1..=order {
                carries[k].add(block[k]);
                block[k] = 0.0;
            }
            in_block = 0;
        }
    }

    // Raw shifted means r_k, with r_0 = 1.
    let n = count as f64;
    let mut raw = vec![0.0f64; order + 1];
    raw[0] = 1.0;
    for k in 1..=order {
        carries[k].add(block[k]);
        raw[k] = carries[k].total() / n;
    }

    // Central moment: mu_k = sum_j C(k, j) r_j (-r1)^(k-j).
    let shifted_mean = raw[1];
    let mut moments = Vec::with_capacity(order + 1);
    moments.push(1.0);
    moments.push(0.0);
    for k in 2..=order {
        let mut moment = 0.0;
        for (j, binomial) in binomial_coefficients(k).into_iter().enumerate() {
            let coefficient = binomial as f64;
            moment += coefficient * raw[j] * (-shifted_mean).powi((k - j) as i32);
        }
        moments.push(moment);
    }
    moments
}

/// Binomial coefficients `C(k, 0), C(k, 1), ..., C(k, k)` built with Pascal's
/// identity, avoiding any floating-point construction of integer coefficients.
fn binomial_coefficients(k: usize) -> Vec<usize> {
    let mut row = vec![0usize; k + 1];
    row[0] = 1;
    for i in 1..=k {
        let mut previous = 0usize;
        for cell in row.iter_mut().take(i + 1) {
            let current = *cell;
            *cell += previous;
            previous = current;
        }
    }
    row
}

/// Returns the first non-zero weight, or zero if every weight is zero.
fn first_non_zero<A, I>(weights: I) -> f64
where
    A: WidenFloat,
    I: Iterator<Item = A>,
{
    for weight in weights {
        let widened = weight.as_f64();
        if widened != 0.0 {
            return widened;
        }
    }
    0.0
}

/// Weighted mean with every weight rescaled by `1 / scale`.
///
/// Normalizing by the first non-zero weight makes the result invariant under
/// any common rescaling of the weights (including scales that would overflow
/// or underflow the element type) and makes leading zero-weight samples
/// harmless: they simply contribute nothing rather than taking part in a
/// division. The mean is the ratio of two pairwise sums, mirroring the
/// summation used by the unweighted `mean`, so uniform weights reproduce it.
fn weighted_mean_scaled<A, I>(values: I, weights: I, scale: f64) -> f64
where
    A: WidenFloat,
    I: Iterator<Item = A>,
{
    let (weight_total, weighted_total) = weighted_sums_scaled(values, weights, scale);
    weighted_total / weight_total
}

/// Pairwise `(sum of normalized weights, sum of normalized weight times
/// value)` accumulated in a single streaming pass.
fn weighted_sums_scaled<A, I>(values: I, weights: I, scale: f64) -> (f64, f64)
where
    A: WidenFloat,
    I: Iterator<Item = A>,
{
    let inv_scale = 1.0 / scale;
    let mut weight_carry = PairwiseSum::new();
    let mut weighted_carry = PairwiseSum::new();
    let mut block_weight = 0.0f64;
    let mut block_weighted = 0.0f64;
    let mut in_block = 0usize;
    for (value, weight) in values.zip(weights) {
        let normalized = weight.as_f64() * inv_scale;
        block_weight += normalized;
        block_weighted += normalized * value.as_f64();
        in_block += 1;
        if in_block == BLOCK {
            weight_carry.add(block_weight);
            weighted_carry.add(block_weighted);
            block_weight = 0.0;
            block_weighted = 0.0;
            in_block = 0;
        }
    }
    weight_carry.add(block_weight);
    weighted_carry.add(block_weighted);
    (weight_carry.total(), weighted_carry.total())
}

/// One-pass West (1979) weighted update carried out in the `f64` accumulator.
///
/// Returns `(normalized weight sum, weighted mean, weighted sum of squared
/// deviations)`. Zero-weight samples are skipped explicitly, so a leading zero
/// (or any zero weight) can never produce a `0 / 0` update; the weights are
/// normalized by `scale` first, making the result independent of the common
/// magnitude of the weights even when that magnitude overflows the element
/// type. NaN inputs propagate exactly as in ordinary floating-point arithmetic.
fn weighted_west<A, I>(values: I, weights: I, scale: f64) -> (f64, f64, f64)
where
    A: WidenFloat,
    I: Iterator<Item = A>,
{
    let inv_scale = 1.0 / scale;
    let mut weight_total = 0.0f64;
    let mut mean = 0.0f64;
    let mut squared_sum = 0.0f64;
    for (value, weight) in values.zip(weights) {
        let normalized = weight.as_f64() * inv_scale;
        if normalized == 0.0 {
            continue;
        }
        let x = value.as_f64();
        weight_total += normalized;
        let delta = x - mean;
        mean += (normalized / weight_total) * delta;
        squared_sum += normalized * delta * (x - mean);
    }
    (weight_total, mean, squared_sum)
}

/// Weighted variance with every weight rescaled by `1 / scale`.
///
/// The incremental West update is evaluated in `f64` against the normalized
/// weights; the explicit zero-weight skip removes the `0 / 0` hazard when the
/// first samples carry zero weight.
fn weighted_var_scaled<A, I>(values: I, weights: I, scale: f64, ddof: f64) -> f64
where
    A: WidenFloat,
    I: Iterator<Item = A>,
{
    let (weight_total, _mean, squared_sum) = weighted_west(values, weights, scale);
    squared_sum / (weight_total - ddof)
}

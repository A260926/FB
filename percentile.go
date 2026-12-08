package stats

import (
	"math"
)

// Percentile finds the relative standing in a slice of floats.
//
// The function uses the Linear Interpolation Between Closest Ranks method
// (Hyndman & Fan type 7), the default in Excel (PERCENTILE, PERCENTILE.INC),
// Google Sheets, NumPy, and R. Note that NIST [1] describes the closely
// related p(N+1) variant (Hyndman & Fan type 6, Excel PERCENTILE.EXC),
// which gives different results for the same input.
//
// Algorithm (for percent p and sorted data of length n):
//
//  1. Compute the rank: rank = (p / 100) * (n - 1)
//  2. Split into integer part k and fractional part f
//  3. Result = data[k] + f * (data[k+1] - data[k]), or data[k] when f is 0
//     or data[k] equals data[k+1]
//
// When data[k+1] - data[k] overflows because the endpoints are opposite-sign
// values near the float64 limits or an endpoint is infinite, the
// interpolation is evaluated overflow-safe (weighted endpoints, and a
// power-of-two scaled fallback at the extreme boundary), so finite inputs
// scaled close to math.MaxFloat64 stay finite and scale-equivariant.
//
// If the input contains a NaN the result is NaN.
//
// [1] https://www.itl.nist.gov/div898/handbook/prc/section2/prc262.htm
func Percentile(input Float64Data, percent float64) (percentile float64, err error) {
	length := input.Len()
	if length == 0 {
		return math.NaN(), EmptyInputErr
	}

	if math.IsNaN(percent) || percent <= 0 || percent > 100 {
		return math.NaN(), BoundsErr
	}

	// A single value is its own percentile for every valid percent. The
	// general path below gives the same answer (rank 0, no interpolation),
	// so this only skips the sortedCopy allocation. It must stay after the
	// bounds check so invalid percents are rejected at every length.
	if length == 1 {
		return input[0], nil
	}

	// Sorting places a NaN below every number, so it has no rank
	if hasNaN(input) {
		return math.NaN(), nil
	}

	// Use the standard linear interpolation method:
	// rank = (percent / 100) * (n - 1)
	// result = c[k] + f * (c[k+1] - c[k]), or c[k] for an exact rank or
	// when c[k] and c[k+1] are equal
	rank := (percent / 100) * float64(length-1)
	k := int(rank)
	f := rank - float64(k)

	// Large inputs only need ranks k and k+1 in place; selectRank settles
	// both so the same interpolation applies.
	if length >= selectThreshold {
		c := copyslice(input)
		selectRank(c, k, f != 0)
		return interpolateRank(c, k, f, length), nil
	}

	// Start by sorting a copy of the slice
	c := sortedCopy(input)
	return interpolateRank(c, k, f, length), nil
}

// interpolateRank applies the documented type-7 linear interpolation to the
// neighbours at ranks k and k+1 of c, which is either fully sorted or has
// had those ranks settled by selectRank. It returns c[k] for an exact rank
// (f == 0), a missing neighbour, or equal neighbours.
func interpolateRank(c Float64Data, k int, f float64, length int) float64 {
	if f == 0 || k+1 >= length || c[k+1] == c[k] {
		return c[k]
	}
	return linearInterpolate(c[k], c[k+1], f)
}

// linearInterpolate returns the Hyndman & Fan type-7 interpolated value
// x + f*(y-x) for sorted neighbours x <= y and 0 < f < 1, using the same
// operation order as the documented definition. The evaluation is guarded
// against overflow so that finite endpoints near the float64 range limits
// (for example gauge readings multiplied up to ~1e308) never yield Inf or
// NaN; infinite endpoints keep the library's documented limit behaviour.
func linearInterpolate(x, y, f float64) float64 {
	delta := y - x
	if !math.IsInf(delta, 0) {
		if r := x + f*delta; !math.IsInf(r, 0) && !math.IsNaN(r) {
			return r
		}
	}

	// Weight the endpoints separately. For finite opposite-sign endpoints
	// the two terms have opposite signs and their sum cannot overflow.
	r := (1-f)*x + f*y
	if !math.IsInf(r, 0) && !math.IsNaN(r) {
		return r
	}

	// An infinite or NaN endpoint defines the result as Inf or NaN,
	// matching the behaviour of the plain formula at those limits.
	if math.IsInf(x, 0) || math.IsInf(y, 0) || math.IsNaN(x) || math.IsNaN(y) {
		return r
	}

	// Last resort at the extreme boundary: scale both endpoints by an
	// exact power of two into the normal range, interpolate there, and
	// scale back. The interpolant is bounded by the finite endpoints, so
	// a rounded-back Inf can only be the top of the representable range.
	_, e := math.Frexp(math.Max(math.Abs(x), math.Abs(y)))
	xs := math.Ldexp(x, -e)
	ys := math.Ldexp(y, -e)
	out := math.Ldexp(xs+f*(ys-xs), e)
	if math.IsInf(out, 0) {
		if xs+f*(ys-xs) < 0 {
			return -math.MaxFloat64
		}
		return math.MaxFloat64
	}
	return out
}

// PercentileNearestRank finds the relative standing in a slice of floats using the Nearest Rank method.
// If the input contains a NaN the result is NaN.
func PercentileNearestRank(input Float64Data, percent float64) (percentile float64, err error) {

	// Find the length of items in the slice
	il := input.Len()

	// Return an error for empty slices
	if il == 0 {
		return math.NaN(), EmptyInputErr
	}

	// Return error for NaN, less than 0, or greater than 100 percentages
	if math.IsNaN(percent) || percent < 0 || percent > 100 {
		return math.NaN(), BoundsErr
	}

	// Sorting places a NaN below every number, so it has no rank
	if hasNaN(input) {
		return math.NaN(), nil
	}

	// Start by sorting a copy of the slice
	c := sortedCopy(input)

	// Return the last item
	if percent == 100.0 {
		return c[il-1], nil
	}

	// Find ordinal ranking
	or := int(math.Ceil(float64(il) * percent / 100))

	// Return the item that is in the place of the ordinal rank
	if or == 0 {
		return c[0], nil
	}
	return c[or-1], nil

}

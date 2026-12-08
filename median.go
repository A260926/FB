package stats

import "math"

// Median gets the median number in a slice of numbers. If the slice
// contains a NaN the result is NaN.
func Median(input Float64Data) (median float64, err error) {

	// Large inputs only need the middle ranks in place
	if l := len(input); l >= selectThreshold {
		if hasNaN(input) {
			return math.NaN(), nil
		}
		c := copyslice(input)
		m := l / 2
		if l%2 == 1 {
			selectRank(c, m, false)
			return c[m], nil
		}
		selectRank(c, m-1, true)
		// Type-7 interpolation at p=50, evaluated overflow-safe so two
		// near-MaxFloat64 middle values cannot sum to +Inf.
		return linearInterpolate(c[m-1], c[m], 0.5), nil
	}

	// Start by sorting a copy of the slice
	c := sortedCopy(input)

	// No math is needed if there are no numbers
	// For even numbers we add the two middle numbers
	// and divide by two using the mean function above
	// For odd numbers we just use the middle number
	l := len(c)
	if l == 0 {
		return math.NaN(), EmptyInputErr
	} else if hasNaN(c) {
		// Sorting places a NaN below every number, so it has no rank
		return math.NaN(), nil
	} else if l%2 == 0 {
		median, _ = Mean(c[l/2-1 : l/2+1])
	} else {
		median = c[l/2]
	}

	return median, nil
}

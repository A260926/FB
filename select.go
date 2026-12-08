package stats

// selectThreshold is the input length from which Percentile and Median
// place only the ranks they need instead of sorting the whole copy.
// Below it a full sort is cheaper than the bookkeeping.
const selectThreshold = 256

// selectCutoff is the window size at which selectRank stops partitioning
// and finishes with an insertion sort.
const selectCutoff = 12

// selectRank reorders c so that c[k] holds the value a full sort would put
// there, with every element before k no greater and every element after k
// no smaller. When pair is true and k+1 < len(c), c[k+1] is settled as the
// next order statistic as well, so callers that interpolate between
// neighbouring ranks can read both. The expected running time is linear.
func selectRank(c Float64Data, k int, pair bool) {
	lo, hi := 0, len(c)-1
	for hi-lo > selectCutoff {
		j := partitionHoare(c, lo, hi)
		if k <= j {
			hi = j
		} else {
			lo = j + 1
		}
	}

	// The narrowing invariant keeps k inside [lo, hi] and every element
	// outside the window on the correct side of it, so sorting the small
	// window settles c[k] exactly.
	insertionSortRange(c, lo, hi)

	if !pair || k+1 >= len(c) || k+1 <= hi {
		return
	}

	// Here k == hi: rank k+1 belongs to the upper region c[hi+1:], which
	// the partitions kept as the greater side but never ordered. The next
	// order statistic is the minimum of that region; bring it into c[k+1].
	min := hi + 1
	for i := hi + 2; i < len(c); i++ {
		if c[i] < c[min] {
			min = i
		}
	}
	c[hi+1], c[min] = c[min], c[hi+1]
}

// partitionHoare partitions c[lo..hi] around a median-of-three pivot and
// returns j such that c[lo..j] <= c[j+1..hi], with lo <= j < hi.
func partitionHoare(c Float64Data, lo, hi int) int {
	mid := lo + (hi-lo)/2
	if c[mid] < c[lo] {
		c[mid], c[lo] = c[lo], c[mid]
	}
	if c[hi] < c[lo] {
		c[hi], c[lo] = c[lo], c[hi]
	}
	if c[hi] < c[mid] {
		c[hi], c[mid] = c[mid], c[hi]
	}
	pivot := c[mid]

	i, j := lo-1, hi+1
	for {
		for {
			i++
			if c[i] >= pivot {
				break
			}
		}
		for {
			j--
			if c[j] <= pivot {
				break
			}
		}
		if i >= j {
			return j
		}
		c[i], c[j] = c[j], c[i]
	}
}

// insertionSortRange sorts c[lo..hi] in place.
func insertionSortRange(c Float64Data, lo, hi int) {
	for i := lo + 1; i <= hi; i++ {
		v := c[i]
		j := i - 1
		for j >= lo && c[j] > v {
			c[j+1] = c[j]
			j--
		}
		c[j+1] = v
	}
}

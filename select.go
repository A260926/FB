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
// no smaller. When pair is true and k+1 < len(c), c[k+1] is settled as well,
// so callers that interpolate between neighbouring ranks can read both.
// The expected running time is linear in len(c).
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

	// The window [lo, hi] holds rank k. Sorting it settles every rank
	// inside; reach one slot further when the caller also needs k+1 and
	// k sits on the window's last slot.
	end := hi
	if pair && k == hi && hi+1 < len(c) {
		end = hi + 1
	}
	insertionSortRange(c, lo, end)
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

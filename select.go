package stats

// selectThreshold is the input length from which Percentile and Median
// place only the ranks they need instead of sorting the whole copy.
// Below it a full sort is cheaper than the bookkeeping.
const selectThreshold = 256

// selectCutoff is the window size at which selectRank stops partitioning
// and finishes with an insertion sort.
const selectCutoff = 12

// selectRank reorders c so that c[k] holds the value a full sort would put
// at rank k (0-based). When pair is true and k+1 < len(c), c[k+1] is
// settled as the next order statistic as well, so callers interpolating
// between neighbouring ranks can read both. The expected running time is
// linear in len(c).
//
// The narrowing loop keeps a rank-aligned window [lo, hi]: the multiset of
// c[lo..hi] is exactly the values a full sort places at indices [lo..hi].
// Each Hoare cut is an ordered split (every left value is no greater than
// every right value), so keeping the side that contains k preserves the
// alignment. When the loop stops the window has at most selectCutoff+1
// elements; insertion-sorting it settles c[k].
//
// The paired rank can sit just past the window's right edge, i.e. k == hi.
// The complement c[hi+1..] is then the rank-aligned block for ranks
// [hi+1, len(c)-1], so its minimum is the k+1th order statistic. That
// minimum is moved into c[hi+1] before the tail sort extends over it.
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

	end := hi
	if pair && k+1 < len(c) && k+1 > hi {
		// k == hi: bring the next order statistic into slot hi+1.
		next := hi + 1
		m := minIndexRange(c, next, len(c)-1)
		if m != next {
			c[next], c[m] = c[m], c[next]
		}
		end = next
	}
	insertionSortRange(c, lo, end)
}

// minIndexRange returns the index of the smallest value in c[lo..hi].
func minIndexRange(c Float64Data, lo, hi int) int {
	m := lo
	for i := lo + 1; i <= hi; i++ {
		if c[i] < c[m] {
			m = i
		}
	}
	return m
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

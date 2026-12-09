package tdigest

import (
	"fmt"
	"math"
	"sort"
)

type summary struct {
	means  []float64
	counts []uint64

	// fen is a Fenwick tree (binary indexed tree) over counts. It answers
	// "how much weight lies before centroid i" in O(log n), which is what
	// the merge-candidate selection needs in order to know the real
	// quantile position of a centroid. A centroid's array index is a poor
	// stand-in for its quantile position: centroids are spread evenly in
	// the scale-function, not in weight, and in the tails the two differ
	// by orders of magnitude.
	//
	// The tree is kept up to date incrementally when a centroid's count
	// changes (the common case on the write path) and is rebuilt lazily
	// after an insertion shifts indices. len(fen) == len(counts)+1 while
	// valid.
	fen      []uint64
	fenValid bool
}

func newSummary(initialCapacity int) *summary {
	s := &summary{
		means:  make([]float64, 0, initialCapacity),
		counts: make([]uint64, 0, initialCapacity),
	}
	return s
}

// initialCapacity returns how many centroids a freshly created digest
// pre-allocates. Digests are often created in large numbers over tiny sets
// of samples (one per route, for instance), so this must stay small:
// pre-allocating for the configured compression would waste several
// kilobytes per digest. The slices grow geometrically on demand instead.
func initialCapacity(compression float64) int {
	const small = 8
	if c := int(compression); c < small {
		if c < 1 {
			return 1
		}
		return c
	}
	return small
}

func (s *summary) Len() int {
	return len(s.means)
}

func (s *summary) Add(key float64, value uint64) error {
	if math.IsNaN(key) {
		return fmt.Errorf("key must not be NaN")
	}
	if value == 0 {
		return fmt.Errorf("Count must be >0")
	}

	idx := s.findInsertionIndex(key)
	if idx == len(s.means) {
		// Appending at the end does not shift any existing centroid, so
		// the Fenwick tree can be extended instead of invalidated.
		s.appendSorted(key, value)
		return nil
	}

	s.means = append(s.means, math.NaN())
	s.counts = append(s.counts, 0)

	copy(s.means[idx+1:], s.means[idx:])
	copy(s.counts[idx+1:], s.counts[idx:])

	s.means[idx] = key
	s.counts[idx] = value
	s.fenValid = false

	return nil
}

// appendSorted adds a centroid whose mean is >= every existing centroid's
// mean. It is the fast path used both by Add's append case and by callers
// rebuilding a summary from an already sorted stream.
func (s *summary) appendSorted(key float64, value uint64) {
	s.means = append(s.means, key)
	s.counts = append(s.counts, value)

	if !s.fenValid {
		return
	}

	// Extend the tree by one leaf. The new element sits at 0-based index
	// len(counts)-1, i.e. 1-based index n, and fen[n] must hold the sum
	// over the range (n-lowbit(n), n]. Growing the tree creates nodes
	// whose range reaches back into positions that already existed, so
	// adding only the new value would undercount (badly, at every power
	// of two). Sum the range directly instead; the total work over N
	// appends is O(N log N) but amortizes to a few operations per sample.
	n := len(s.counts)
	s.fen = append(s.fen, 0)
	start := n - (n & (-n))
	var sum uint64
	for i := start; i < n; i++ {
		sum += s.counts[i]
	}
	s.fen[n] = sum
}

// Always insert to the right
func (s *summary) findInsertionIndex(x float64) int {
	// Binary search is only worthwhile if we have a lot of keys.
	if len(s.means) < 250 {
		for i, mean := range s.means {
			if mean > x {
				return i
			}
		}
		return len(s.means)
	}

	return sort.Search(len(s.means), func(i int) bool {
		return s.means[i] > x
	})
}

func (s *summary) HeadSum(idx int) (sum float64) {
	return float64(s.prefix(idx))
}

// fenThreshold is the centroid count below which prefix sums are computed
// directly instead of through the Fenwick tree. Small digests are both
// common (one per route, say) and cheap to scan, so paying for a tree
// there would add several hundred bytes of per-digest overhead for no
// speed benefit.
const fenThreshold = 128

// prefix returns the sum of counts[0:idx].
func (s *summary) prefix(idx int) uint64 {
	if idx <= 0 {
		return 0
	}
	if idx > len(s.counts) {
		idx = len(s.counts)
	}
	if len(s.counts) < fenThreshold {
		return sumUntilIndex(s.counts, idx)
	}
	s.ensureFen()

	var sum uint64
	for i := idx; i > 0; i -= i & (-i) {
		sum += s.fen[i]
	}
	return sum
}

// ensureFen rebuilds the Fenwick tree if it is stale. The tree is kept
// valid incrementally for count changes and end-appends, so a rebuild is
// only paid after an insertion in the middle of the summary (rare: new
// centroids are almost always appended in the region where the scale
// function stops allowing merges).
func (s *summary) ensureFen() {
	n := len(s.counts)
	if s.fenValid && len(s.fen) == n+1 {
		return
	}
	if cap(s.fen) < n+1 {
		s.fen = make([]uint64, n+1)
	} else {
		s.fen = s.fen[:n+1]
		for i := range s.fen {
			s.fen[i] = 0
		}
	}
	for i := 0; i < n; i++ {
		oneBased := i + 1
		s.fen[oneBased] += s.counts[i]
		if next := oneBased + (oneBased & (-oneBased)); next <= n {
			s.fen[next] += s.fen[oneBased]
		}
	}
	s.fenValid = true
}

// updateFen applies a signed delta to the count at the given index.
func (s *summary) updateFen(index int, delta int64) {
	if delta == 0 || !s.fenValid {
		return
	}
	n := len(s.counts)
	if delta > 0 {
		inc := uint64(delta)
		for i := index + 1; i <= n; i += i & (-i) {
			s.fen[i] += inc
		}
	} else {
		dec := uint64(-delta)
		for i := index + 1; i <= n; i += i & (-i) {
			s.fen[i] -= dec
		}
	}
}

func (s *summary) Floor(x float64) int {
	return s.findIndex(x) - 1
}

func (s *summary) findIndex(x float64) int {
	// Binary search is only worthwhile if we have a lot of keys.
	if len(s.means) < 250 {
		for i, mean := range s.means {
			if mean >= x {
				return i
			}
		}
		return len(s.means)
	}

	return sort.Search(len(s.means), func(i int) bool {
		return s.means[i] >= x
	})
}

func (s *summary) Mean(uncheckedIndex int) float64 {
	return s.means[uncheckedIndex]
}

func (s *summary) Count(uncheckedIndex int) uint64 {
	return s.counts[uncheckedIndex]
}

// return the index of the last item which the sum of counts
// of items before it is less than or equal to `sum`. -1 in
// case no centroid satisfies the requirement.
// Since it's cheap, this also returns the `HeadSum` until
// the found index (i.e. cumSum = HeadSum(FloorSum(x)))
func (s *summary) FloorSum(sum float64) (index int, cumSum float64) {
	index = -1
	for i, count := range s.counts {
		if cumSum <= sum {
			index = i
		} else {
			break
		}
		cumSum += float64(count)
	}
	if index != -1 {
		cumSum -= float64(s.counts[index])
	}
	return index, cumSum
}

func (s *summary) setAt(index int, mean float64, count uint64) {
	oldCount := s.counts[index]
	s.means[index] = mean
	s.counts[index] = count
	moved := s.adjustRight(index)
	if s.adjustLeft(index) {
		moved = true
	}
	if moved {
		// Swapping centroids reorders the counts, invalidating the tree.
		s.fenValid = false
		return
	}
	s.updateFen(index, int64(count)-int64(oldCount))
}

func (s *summary) adjustRight(index int) bool {
	moved := false
	for i := index + 1; i < len(s.means) && s.means[i-1] > s.means[i]; i++ {
		s.means[i-1], s.means[i] = s.means[i], s.means[i-1]
		s.counts[i-1], s.counts[i] = s.counts[i], s.counts[i-1]
		moved = true
	}
	return moved
}

func (s *summary) adjustLeft(index int) bool {
	moved := false
	for i := index - 1; i >= 0 && s.means[i] > s.means[i+1]; i-- {
		s.means[i], s.means[i+1] = s.means[i+1], s.means[i]
		s.counts[i], s.counts[i+1] = s.counts[i+1], s.counts[i]
		moved = true
	}
	return moved
}

func (s *summary) ForEach(f func(float64, uint64) bool) {
	for i, mean := range s.means {
		if !f(mean, s.counts[i]) {
			break
		}
	}
}

func (s *summary) Clone() *summary {
	return &summary{
		means:  append([]float64{}, s.means...),
		counts: append([]uint64{}, s.counts...),
		// fen is rebuilt on demand; not copying it keeps Clone cheap.
	}
}

func (s *summary) Reset() {
	s.means = s.means[:0]
	s.counts = s.counts[:0]
	s.fenValid = false
}

// for sort.Interface
func (s *summary) Swap(i, j int) {
	s.means[i], s.means[j] = s.means[j], s.means[i]
	s.counts[i], s.counts[j] = s.counts[j], s.counts[i]
	s.fenValid = false
}

func (s *summary) Less(i, j int) bool {
	return s.means[i] < s.means[j]
}

// A simple loop unroll saves a surprising amount of time.
func sumUntilIndex(s []uint64, idx int) uint64 {
	var cumSum uint64
	var i int
	for i = idx - 1; i >= 3; i -= 4 {
		cumSum += uint64(s[i])
		cumSum += uint64(s[i-1])
		cumSum += uint64(s[i-2])
		cumSum += uint64(s[i-3])
	}
	for ; i >= 0; i-- {
		cumSum += uint64(s[i])
	}
	return cumSum
}

package sliding

import "math/rand/v2"

// Bucket is a single counter together with its history and the corresponding item's fingerprint.
type Bucket struct {
	Fingerprint uint32

	// Counts is a circular buffer (with its newest entry at .First).
	// Cell i holds the counts collected during one aging interval; every
	// bucket retires exactly len(Counts) cells per window, round-robin with
	// the other buckets.
	Counts []uint32
	First  uint32
	// CountsSum is the current sum of Counts
	CountsSum uint32
}

// advance retires this bucket's oldest history cell and makes that slot the
// new current cell. Advancing an empty bucket still rotates the ring so that
// the circular buffer keeps its time alignment.
func (me *Bucket) advance() {
	next := me.First + 1
	if next == uint32(len(me.Counts)) {
		next = 0
	}
	// "next" is the oldest cell, which now leaves the window.
	me.CountsSum -= me.Counts[next]
	me.Counts[next] = 0
	me.First = next
}

// addToCurrent adds n counts to the current (newest) history cell.
func (me *Bucket) addToCurrent(n uint32) {
	me.Counts[me.First] += n
	me.CountsSum += n
}

// takeover resets the bucket and attributes n counts in the current history
// cell to the given fingerprint.
func (me *Bucket) takeover(fingerprint uint32, n uint32) {
	me.Fingerprint = fingerprint
	clear(me.Counts)
	me.Counts[me.First] = n
	me.CountsSum = n
}

// decayOne performs one HeavyKeeper collision step: with the given
// probability, one count is removed from the smallest nonzero history cell.
// It reports whether the bucket's total count reached zero.
func (me *Bucket) decayOne(decayProbability float32) bool {
	if rand.Float32() >= decayProbability {
		return false
	}
	idx := me.findNonzeroMinimumCount()
	me.Counts[idx]--
	me.CountsSum--
	return me.CountsSum == 0
}

func (me *Bucket) findNonzeroMinimumCount() int {
	countsMinIdx := uint32(0)
	first := true
	var countsMin uint32
	i := me.First
	for range me.Counts {
		if i == uint32(len(me.Counts)) {
			i = 0
		}
		c := me.Counts[i]
		if c == 0 {
			i++
			continue
		}
		if first || c < countsMin {
			countsMin = c
			countsMinIdx = i
			first = false
		}
		i++
	}
	return int(countsMinIdx)
}

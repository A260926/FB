// Package sliding implements a sliding-window HeavyKeeper, as described in "A Sketch Framework for Approximate Data Stream Processing in Sliding Windows" [1]
//
// [1] https://yangtonghome.github.io/uploads/SlidingSketch_TKDE2022_final.pdf
package sliding

import (
	"math"
	"slices"
	"sort"

	"github.com/keilerkonzept/topk"
	"github.com/keilerkonzept/topk/heap"
	"github.com/keilerkonzept/topk/internal/sizeof"
)

// Sketch is a sliding-window top-k sketch.
// The entire structure is serializable using any serialization method - all fields and sub-structs are exported and can be reasonably serialized.
type Sketch struct {
	K                   int // Keep track of top `K` items in the min-heap..
	Width               int // Number of buckets per hash function.
	Depth               int // Number of hash functions.
	WindowSize          int // N: window size in ticks.
	BucketHistoryLength int // d: Number of aged counters per bucket.

	// `math.Pow(Decay, i)` is the probability that a flow's counter with value `i` is decremented on collision.
	Decay float32
	// Look-up table for powers of `Decay`. The value at `i` is `math.Pow(Decay, i)`
	DecayLUT []float32

	// Index of the next bucket to expire.
	NextBucketToExpireIndex int

	// agingRemainder carries the fractional part of the aging work across
	// Tick/Ticks calls so that expirations are never lost or double-counted,
	// regardless of how ticks are batched or how the history length relates
	// to the window size.
	agingRemainder uint64

	Buckets []Bucket  // Sketch counters.
	Heap    *heap.Min // Top-K min-heap.
}

// defaultBucketHistoryLength is the number of aging intervals (and therefore
// history cells per bucket) used when the caller does not specify one.
// Keeping this fixed and independent of the window size bounds the memory of
// long windows: a day-sized window has the same per-bucket footprint as a
// minute-sized one.
const defaultBucketHistoryLength = 24

// New returns a sliding top-k sketch with the given `k` (number of top items to keep) and `windowSize` (in ticks).`
//
//   - The depth defaults to `max(3, log(k))` unless the [WithDepth] option is set.
//   - The width defaults to `max(256, k*log(k))` unless the [WithWidth] option is set.
//   - The bucket history length defaults to a fixed small number of aging intervals per window
//     (independent of the window size) unless the [WithBucketHistoryLength] option is set.
//   - The decay parameter defaults to 0.9 unless the [WithDecay] option is set.
//   - The decay LUT size defaults to 256 unless the [WithDecayLUTSize] option is set.
func New(k, windowSize int, opts ...Option) *Sketch {
	log_k := int(math.Log(float64(k)))
	k_log_k := int(float64(k) * math.Log(float64(k)))

	// default settings
	out := Sketch{
		K:                   k,
		Width:               max(256, k_log_k),
		Depth:               max(3, log_k),
		WindowSize:          windowSize,
		BucketHistoryLength: defaultBucketHistoryLength,
		Decay:               0.9,
	}

	for _, o := range opts {
		o(&out)
	}

	if len(out.DecayLUT) == 0 {
		// if not specified, default to 256
		out.DecayLUT = make([]float32, 256)
	}

	if out.BucketHistoryLength < 1 {
		out.BucketHistoryLength = 1
	}
	if out.BucketHistoryLength > out.WindowSize {
		out.BucketHistoryLength = out.WindowSize
	}

	out.Heap = heap.NewMin(out.K)
	out.initBuckets()
	out.initDecayLUT()

	return &out
}

func (me *Sketch) initDecayLUT() {
	for i := range me.DecayLUT {
		me.DecayLUT[i] = float32(math.Pow(float64(me.Decay), float64(i)))
	}
}

func (me *Sketch) initBuckets() {
	me.Buckets = make([]Bucket, me.Width*me.Depth)
	for i := range me.Buckets {
		me.Buckets[i].Counts = make([]uint32, me.BucketHistoryLength)
	}
}

// SizeBytes returns the current size of the sketch in bytes.
func (me *Sketch) SizeBytes() int {
	bucketsSize := (sizeofBucketStruct + sizeof.UInt32*me.BucketHistoryLength) * len(me.Buckets)
	heapSize := me.Heap.SizeBytes()
	decayTableSize := len(me.DecayLUT) * sizeof.Float32
	return sizeofSketchStruct +
		bucketsSize +
		heapSize +
		decayTableSize
}

// Tick advances time by one unit (of the N units in a window)
func (me *Sketch) Tick() { me.Ticks(1) }

// Ticks advances time by n units (of the N units in a window).
//
// Over one full window, every bucket retires exactly BucketHistoryLength
// history cells: the total aging work (n * d * number_of_buckets / N) is
// accumulated with its fractional part carried across calls and distributed
// round-robin over the buckets. Retirements are therefore dithered in time
// instead of all landing on the same interval boundary, and the window
// always spans exactly WindowSize ticks independently of the history length
// and the tick batch size.
func (me *Sketch) Ticks(n int) {
	if n <= 0 {
		return
	}

	numBuckets := uint64(len(me.Buckets))
	me.agingRemainder += uint64(n) * uint64(me.BucketHistoryLength) * numBuckets
	pending := me.agingRemainder / uint64(me.WindowSize)
	me.agingRemainder %= uint64(me.WindowSize)

	// A jump longer than one window cannot retain anything: every bucket
	// only holds BucketHistoryLength cells, so one full sweep of advances
	// already empties every bucket.
	if maxPending := uint64(me.BucketHistoryLength) * numBuckets; pending > maxPending {
		pending = maxPending
	}

	cursor := me.NextBucketToExpireIndex
	for i := uint64(0); i < pending; i++ {
		me.Buckets[cursor].advance()
		cursor++
		if cursor == len(me.Buckets) {
			cursor = 0
		}
	}
	me.NextBucketToExpireIndex = cursor
	me.recountHeapItems()
}

// Count returns the estimated count of the given item.
func (me *Sketch) Count(item string) uint32 {
	if i := me.Heap.Find(item); i >= 0 {
		b := me.Heap.Items[i]
		if b.Item == item {
			return b.Count
		}
	}

	fingerprint := topk.Fingerprint(item)
	var maxSum uint32

	for i := range me.Depth {
		b := &me.Buckets[topk.BucketIndex(item, i, me.Width)]
		if b.Fingerprint != fingerprint {
			continue
		}
		maxSum = max(maxSum, b.CountsSum)
	}

	return maxSum
}

func (me *Sketch) recountHeapItems() {
	// recompute each heap item's count from its buckets,
	// then re-initialize the heap.
	//
	// O(k * depth)
	for i := range me.Heap.Items {
		hb := &me.Heap.Items[i]
		if hb.Count == 0 {
			continue
		}
		fingerprint := hb.Fingerprint
		item := hb.Item
		width := me.Width
		var maxSum uint32

		for i := range me.Depth {
			b := &me.Buckets[topk.BucketIndex(item, i, width)]
			if b.Fingerprint != fingerprint {
				continue
			}
			maxSum = max(maxSum, b.CountsSum)
		}
		hb.Count = maxSum
	}

	// O(k)
	me.Heap.Reinit()
}

// Incr counts a single instance of the given item.
func (me *Sketch) Incr(item string) bool {
	return me.Add(item, 1)
}

// Add increments the given item's count by the given increment.
// Returns whether the item is in the top K.
func (me *Sketch) Add(item string, increment uint32) bool {
	var maxSum uint32
	fingerprint := topk.Fingerprint(item)

	width := me.Width
	for i := range me.Depth {
		k := topk.BucketIndex(item, i, width)
		b := &me.Buckets[k]
		count := b.CountsSum
		switch {
		// empty bucket (zero count)
		case count == 0:
			b.Fingerprint = fingerprint
			b.addToCurrent(increment)
			count = b.CountsSum
			maxSum = max(maxSum, count)

		// this flow's bucket (equal fingerprint)
		case b.Fingerprint == fingerprint:
			b.addToCurrent(increment)
			count = b.CountsSum
			maxSum = max(maxSum, count)

		// another flow's bucket (nonequal fingerprint)
		default:
			// can't be inlined, so not factored out
			var decay float32
			lookupTableSize := uint32(len(me.DecayLUT))
			for incrementRemaining := increment; incrementRemaining > 0; incrementRemaining-- {
				if count < lookupTableSize {
					decay = me.DecayLUT[count]
				} else {
					decay = float32(math.Pow(
						float64(me.DecayLUT[lookupTableSize-1]),
						float64(count/(lookupTableSize-1)))) * me.DecayLUT[count%(lookupTableSize-1)]
				}
				if b.decayOne(decay) {
					// The current attempted increment plus all remaining
					// increments belong to the new owner of this bucket.
					b.takeover(fingerprint, incrementRemaining)
					count = incrementRemaining
					maxSum = max(maxSum, count)
					break
				}
				count = b.CountsSum
			}
		}
	}

	return me.Heap.Update(item, fingerprint, maxSum)
}

// Query returns whether the given item is in the top K items by count.
func (me *Sketch) Query(item string) bool {
	return me.Heap.Contains(item)
}

// Iter iterates over the top K items.
func (me *Sketch) Iter(yield func(*heap.Item) bool) {
	for i := range me.Heap.Items {
		if me.Heap.Items[i].Count == 0 {
			continue
		}
		if !yield(&me.Heap.Items[i]) {
			break
		}
	}
}

// SortedSlice returns the top K items as a sorted slice.
func (me *Sketch) SortedSlice() []heap.Item {
	out := slices.Clone(me.Heap.Items)

	sort.SliceStable(out, func(i, j int) bool {
		ci, cj := out[i].Count, out[j].Count
		if ci == cj {
			return out[i].Item < out[j].Item
		}
		return ci > cj
	})

	end := len(out)
	for ; end > 0; end-- {
		if out[end-1].Count > 0 {
			break
		}
	}

	return out[:end]
}

// Reset resets the sketch to an empty state.
func (me *Sketch) Reset() {
	me.NextBucketToExpireIndex = 0
	me.agingRemainder = 0
	for i := range me.Buckets {
		me.Buckets[i].CountsSum = 0
		me.Buckets[i].Fingerprint = 0
		me.Buckets[i].First = 0
		clear(me.Buckets[i].Counts)
	}
	me.Heap.Reset()
}

// Unless explicitly stated otherwise all files in this repository are licensed
// under the Apache License 2.0.
// This product includes software developed at Datadog (https://www.datadoghq.com/).
// Copyright 2021 Datadog, Inc.

package store

import (
	"errors"
	"math"

	enc "github.com/DataDog/sketches-go/ddsketch/encoding"
)

// CollapsingLowestDenseStore is a dynamically growing contiguous (non-sparse) store.
// The lower bins get combined so that the total number of bins do not exceed maxNumBins.
type CollapsingLowestDenseStore struct {
	DenseStore
	maxNumBins  int
	isCollapsed bool
}

func NewCollapsingLowestDenseStore(maxNumBins int) *CollapsingLowestDenseStore {
	// Bins are not allocated until values are added.
	// When the first value is added, a small number of bins are allocated. The number of bins will
	// grow as needed up to maxNumBins.
	return &CollapsingLowestDenseStore{
		DenseStore:  DenseStore{minIndex: math.MaxInt32, maxIndex: math.MinInt32},
		maxNumBins:  maxNumBins,
		isCollapsed: false,
	}
}

func (s *CollapsingLowestDenseStore) Add(index int) {
	s.AddWithCount(index, float64(1))
}

func (s *CollapsingLowestDenseStore) AddBin(bin Bin) {
	index := bin.Index()
	count := bin.Count()
	if count == 0 {
		return
	}
	s.AddWithCount(index, count)
}

func (s *CollapsingLowestDenseStore) AddWithCount(index int, count float64) {
	if count == 0 {
		return
	}
	arrayIndex := s.normalize(index)
	s.bins[arrayIndex] += count
	s.count += count
}

// Normalize the store, if necessary, so that the counter of the specified index can be updated.
func (s *CollapsingLowestDenseStore) normalize(index int) int {
	if index < s.minIndex {
		if s.isCollapsed {
			return 0
		}
		s.extendRange(index, index)
		if s.isCollapsed {
			// The index is below the new lowest retained index: it folds
			// into the lowest bin.
			return 0
		}
	} else if index > s.maxIndex {
		s.extendRange(index, index)
	}
	return index - s.offset
}

func (s *CollapsingLowestDenseStore) getNewLength(newMinIndex, newMaxIndex int) int {
	return min(s.DenseStore.getNewLength(newMinIndex, newMaxIndex), s.maxNumBins)
}

func (s *CollapsingLowestDenseStore) extendRange(newMinIndex, newMaxIndex int) {
	newMinIndex = min(newMinIndex, s.minIndex)
	newMaxIndex = max(newMaxIndex, s.maxIndex)
	if s.IsEmpty() {
		initialLength := s.getNewLength(newMinIndex, newMaxIndex)
		s.bins = append(s.bins, make([]float64, initialLength)...)
		if newMaxIndex-newMinIndex+1 > initialLength {
			// The requested span already exceeds the bin limit on the very first
			// range. Retain only the highest initialLength indexes and mark the
			// store collapsed so that lower indexes fold into the lowest bin.
			newMinIndex = newMaxIndex - initialLength + 1
			s.isCollapsed = true
		}
		s.offset = newMinIndex
		s.minIndex = newMinIndex
		s.maxIndex = newMaxIndex
		s.centerCounts(newMinIndex, newMaxIndex)
	} else if newMinIndex >= s.offset && newMaxIndex < s.offset+len(s.bins) {
		s.minIndex = newMinIndex
		s.maxIndex = newMaxIndex
	} else {
		// To avoid shifting too often when nearing the capacity of the array,
		// we may grow it before we actually reach the capacity.
		newLength := s.getNewLength(newMinIndex, newMaxIndex)
		if newLength > len(s.bins) {
			s.bins = append(s.bins, make([]float64, newLength-len(s.bins))...)
		}
		s.adjust(newMinIndex, newMaxIndex)
	}
}

// Adjust bins, offset, minIndex and maxIndex, without resizing the bins slice in order to make it fit the
// specified range. When the range is wider than the bins slice, the bins with the lowest indices are
// collapsed so that no count is ever lost: the sum of the bin counts always stays equal to the total
// count.
func (s *CollapsingLowestDenseStore) adjust(newMinIndex, newMaxIndex int) {
	if newMaxIndex-newMinIndex+1 > len(s.bins) {
		// The range of indices is too wide, buckets of lowest indices need to be collapsed.
		newMinIndex = newMaxIndex - len(s.bins) + 1
		if newMinIndex >= s.maxIndex {
			// There will be only one non-empty bucket.
			s.bins = make([]float64, len(s.bins))
			s.offset = newMinIndex
			s.minIndex = newMinIndex
			s.bins[0] = s.count
		} else {
			shift := s.offset - newMinIndex
			if shift < 0 {
				// Collapse the buckets whose index is below the new lowest
				// retained index into that lowest bin. The reset range is
				// half-open: the bucket at newMinIndex is retained, only the
				// buckets strictly below it are cleared.
				n := float64(0)
				for i := s.minIndex; i < newMinIndex; i++ {
					n += s.bins[i-s.offset]
				}
				s.resetBins(s.minIndex, newMinIndex-1)
				s.bins[newMinIndex-s.offset] += n
				s.minIndex = newMinIndex
				// Shift the buckets to make room for newMaxIndex.
				s.shiftCounts(shift)
			} else {
				// Shift the buckets to make room for newMinIndex.
				s.shiftCounts(shift)
				s.minIndex = newMinIndex
			}
		}
		s.maxIndex = newMaxIndex
		s.isCollapsed = true
	} else {
		s.centerCounts(newMinIndex, newMaxIndex)
	}
}

// MergeWith merges the bins of other into the receiver, collapsing the bins whose index is below the
// receiver's lowest retained index into its lowest bin. Unlike a plain index-by-index merge, this never
// drops counts and never writes outside the receiver's bins slice, regardless of the relative index
// ranges of the two stores or of whether either one has already collapsed.
func (s *CollapsingLowestDenseStore) MergeWith(other Store) {
	if other.IsEmpty() {
		return
	}
	o, ok := other.(*CollapsingLowestDenseStore)
	if !ok {
		other.ForEach(func(index int, count float64) (stop bool) {
			s.AddWithCount(index, count)
			return false
		})
		return
	}
	// Grow/collapse the receiver so that the other store's index range can be
	// addressed. This grows the bins when there is room, and only collapses the
	// lowest bins once the maxNumBins limit is reached. After it returns, every
	// index in [o.minIndex, o.maxIndex] is either within the receiver's retained
	// range or, if it lies below the lowest retained index, has to fold into the
	// lowest bin.
	s.extendRange(o.minIndex, o.maxIndex)
	lowestArrayIndex := s.minIndex - s.offset
	for idx := o.minIndex; idx <= o.maxIndex; idx++ {
		c := o.bins[idx-o.offset]
		if c == 0 {
			continue
		}
		if idx < s.minIndex {
			// Below the retained range: fold into the lowest retained bin.
			s.bins[lowestArrayIndex] += c
		} else {
			s.bins[idx-s.offset] += c
		}
	}
	s.count += o.count
}

func (s *CollapsingLowestDenseStore) Copy() Store {
	bins := make([]float64, len(s.bins))
	copy(bins, s.bins)
	return &CollapsingLowestDenseStore{
		DenseStore: DenseStore{
			bins:     bins,
			count:    s.count,
			offset:   s.offset,
			minIndex: s.minIndex,
			maxIndex: s.maxIndex,
		},
		maxNumBins:  s.maxNumBins,
		isCollapsed: s.isCollapsed,
	}
}

func (s *CollapsingLowestDenseStore) Clear() {
	s.DenseStore.Clear()
	s.isCollapsed = false
}

// DecodeAndMergeWith decodes bins encoded for a store and merges them into the
// receiver. Whatever the bin encoding, the whole index span of a block is
// accommodated with a single range extension (hence at most one bins
// allocation per block) instead of growing the slice incrementally for every
// decoded bin. The sparse delta encodings are scanned twice over the byte
// buffer — a first, allocation-free pass that only tracks the index span, then
// the placing pass — so that no intermediate slice grows. Counts that fall
// below the lowest retained index, which happens once the bin limit is hit,
// are folded into the lowest bin exactly as on the insertion path.
func (s *CollapsingLowestDenseStore) DecodeAndMergeWith(b *[]byte, encodingMode enc.SubFlag) error {
	switch encodingMode {
	case enc.BinEncodingContiguousCounts:
		return s.decodeContiguousCounts(b)
	case enc.BinEncodingIndexDeltasAndCounts:
		return s.decodeIndexDeltasAndCounts(b)
	case enc.BinEncodingIndexDeltas:
		return s.decodeIndexDeltas(b)
	default:
		return errors.New("unknown bin encoding")
	}
}

// place adds count at index, folding it into the lowest retained bin when the
// index lies below the retained range. It keeps the running total count in
// sync with the bin counts.
func (s *CollapsingLowestDenseStore) place(index int, count float64) {
	if count == 0 {
		return
	}
	if index < s.minIndex {
		s.bins[s.minIndex-s.offset] += count
	} else {
		s.bins[index-s.offset] += count
	}
	s.count += count
}

func (s *CollapsingLowestDenseStore) decodeContiguousCounts(b *[]byte) error {
	numBins, err := enc.DecodeUvarint64(b)
	if err != nil {
		return err
	}
	firstIndex, err := enc.DecodeVarint64(b)
	if err != nil {
		return err
	}
	indexDelta, err := enc.DecodeVarint64(b)
	if err != nil {
		return err
	}
	if !isDecodableContiguousBlock(len(*b), firstIndex, numBins, indexDelta) {
		return errInvalidEncoding
	}
	if numBins == 0 {
		return nil
	}

	lastIndex := firstIndex + int64(numBins-1)*indexDelta
	lo, hi := firstIndex, lastIndex
	if lo > hi {
		lo, hi = hi, lo
	}
	s.extendRange(int(lo), int(hi))

	index := firstIndex
	for i := uint64(0); i < numBins; i++ {
		count, err := enc.DecodeVarfloat64(b)
		if err != nil {
			return err
		}
		s.place(int(index), count)
		index += indexDelta
	}
	return nil
}

func (s *CollapsingLowestDenseStore) decodeIndexDeltasAndCounts(b *[]byte) error {
	numBins, err := enc.DecodeUvarint64(b)
	if err != nil {
		return err
	}
	if numBins == 0 {
		return nil
	}

	// First pass: validate and track the index span without allocating.
	probe := *b
	spanMin, spanMax, err := probeDeltaSpan(&probe, numBins, true)
	if err != nil {
		return err
	}
	s.extendRange(spanMin, spanMax)

	// Second pass: place the bins, consuming the real buffer.
	index := int64(0)
	for i := uint64(0); i < numBins; i++ {
		indexDelta, err := enc.DecodeVarint64(b)
		if err != nil {
			return err
		}
		count, err := enc.DecodeVarfloat64(b)
		if err != nil {
			return err
		}
		index += indexDelta
		s.place(int(index), count)
	}
	return nil
}

func (s *CollapsingLowestDenseStore) decodeIndexDeltas(b *[]byte) error {
	numBins, err := enc.DecodeUvarint64(b)
	if err != nil {
		return err
	}
	if numBins == 0 {
		return nil
	}

	probe := *b
	spanMin, spanMax, err := probeDeltaSpan(&probe, numBins, false)
	if err != nil {
		return err
	}
	s.extendRange(spanMin, spanMax)

	index := int64(0)
	for i := uint64(0); i < numBins; i++ {
		indexDelta, err := enc.DecodeVarint64(b)
		if err != nil {
			return err
		}
		index += indexDelta
		s.place(int(index), 1)
	}
	return nil
}

// probeDeltaSpan walks a delta-encoded block on a copy of the slice header
// (so the caller's buffer is not consumed) and returns the smallest and
// largest indexes it contains. When withCounts is true every index is followed
// by a varfloat count that has to be skipped. No memory is allocated.
func probeDeltaSpan(b *[]byte, numBins uint64, withCounts bool) (spanMin, spanMax int, err error) {
	index := int64(0)
	var indexRange indexRangeTracker
	for i := uint64(0); i < numBins; i++ {
		indexDelta, derr := enc.DecodeVarint64(b)
		if derr != nil {
			return 0, 0, derr
		}
		index += indexDelta
		if !isValidIndex(index) || !indexRange.accept(index) {
			return 0, 0, errInvalidEncoding
		}
		if withCounts {
			if _, cerr := enc.DecodeVarfloat64(b); cerr != nil {
				return 0, 0, cerr
			}
		}
		if i == 0 {
			spanMin, spanMax = int(index), int(index)
		} else if int(index) < spanMin {
			spanMin = int(index)
		} else if int(index) > spanMax {
			spanMax = int(index)
		}
	}
	return spanMin, spanMax, nil
}

var _ Store = (*CollapsingLowestDenseStore)(nil)

func max(x, y int) int {
	if x > y {
		return x
	}
	return y
}

func min(x, y int) int {
	if x < y {
		return x
	}
	return y
}

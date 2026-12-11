/*
Original work Copyright (c) 2013 zhenjl
Modified work Copyright (c) 2015 Tyler Treat

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.
*/

package boom

import (
	"bytes"
	"encoding/binary"
	"hash"
	"io"
	"math"
)

// ScalableBloomFilter implements a Scalable Bloom Filter as described by
// Almeida, Baquero, Preguica, and Hutchison in Scalable Bloom Filters:
//
// http://gsd.di.uminho.pt/members/cbm/ps/dbloom.pdf
//
// A Scalable Bloom Filter dynamically adapts to the number of elements in the
// data set while enforcing a tight upper bound on the false-positive rate.
// This works by adding Bloom filters with geometrically increasing capacities
// and geometrically decreasing false-positive rates as filters become full.
// The tightening ratio, r, controls how fast the per-filter error rate
// shrinks. The compounded probability over the whole series converges to the
// target value, even accounting for an infinite series.
//
// Two implementation choices deviate from a naive reading of the paper, both
// aimed at keeping memory proportional to the data set size:
//
//   - The first filter is sized for at most maxScalableHint elements. The
//     capacity hint is frequently a wild overestimate (the default is 10000,
//     while many tenants store only a handful of items), and a geometric
//     series reaches any required capacity within a few growth steps anyway.
//   - The effective tightening ratio is clamped to [minTighteningRatio, 1).
//     Smaller ratios shrink the error budget so fast that, over a long
//     series, the compounded memory cost per element grows without bound.
//
// Scalable Bloom Filters are useful for cases where the size of the data set
// isn't known a priori and memory constraints aren't of particular concern.
// For situations where memory is bounded, consider using Inverse or Stable
// Bloom Filters.
type ScalableBloomFilter struct {
	filters []*PartitionedBloomFilter // filters with geometrically decreasing error rates
	r       float64                   // tightening ratio
	fp      float64                   // target false-positive rate
	p       float64                   // partition fill ratio
	hint    uint                      // filter size hint
}

const (
	// scalableGrowthFactor is the capacity growth factor between consecutive
	// filters in the series. A modest factor keeps the memory overhead of a
	// freshly allocated (still mostly empty) filter small, at the cost of
	// scanning a few more filters per lookup.
	scalableGrowthFactor = 1.25

	// minTighteningRatio is the lower bound applied to the effective
	// tightening ratio. Values far below this shrink each filter's error
	// rate so aggressively that the total memory of the series becomes
	// prohibitive long before the error budget is exhausted.
	minTighteningRatio = 0.96

	// maxScalableHint caps the capacity of the first filter in the series.
	maxScalableHint = 64

	// maxFilterCapacity is a sanity bound on the capacity of a single
	// filter, guarding the geometric growth against floating-point overflow
	// for absurdly long series.
	maxFilterCapacity = 1 << 32
)

// NewScalableBloomFilter creates a new Scalable Bloom Filter with the
// specified target false-positive rate and tightening ratio. Use
// NewDefaultScalableBloomFilter if you don't want to calculate these
// parameters.
func NewScalableBloomFilter(hint uint, fpRate, r float64) *ScalableBloomFilter {
	s := &ScalableBloomFilter{
		filters: make([]*PartitionedBloomFilter, 0, 1),
		r:       r,
		fp:      fpRate,
		p:       fillRatio,
		hint:    hint,
	}

	s.addFilter()
	return s
}

// NewDefaultScalableBloomFilter creates a new Scalable Bloom Filter with the
// specified target false-positive rate and an optimal tightening ratio.
func NewDefaultScalableBloomFilter(fpRate float64) *ScalableBloomFilter {
	return NewScalableBloomFilter(10000, fpRate, 0.8)
}

// Capacity returns the current Scalable Bloom Filter capacity, which is the
// sum of the capacities for the contained series of Bloom filters.
func (s *ScalableBloomFilter) Capacity() uint {
	capacity := uint(0)
	for _, bf := range s.filters {
		capacity += bf.Capacity()
	}
	return capacity
}

// K returns the number of hash functions used in each Bloom filter.
func (s *ScalableBloomFilter) K() uint {
	// K is the same across every filter.
	return s.filters[0].K()
}

// FillRatio returns the average ratio of set bits across every filter.
func (s *ScalableBloomFilter) FillRatio() float64 {
	sum := 0.0
	for _, filter := range s.filters {
		sum += filter.FillRatio()
	}
	return sum / float64(len(s.filters))
}

// Test will test for membership of the data and returns true if it is a
// member, false if not. This is a probabilistic test, meaning there is a
// non-zero probability of false positives but a zero probability of false
// negatives.
func (s *ScalableBloomFilter) Test(data []byte) bool {
	if len(s.filters) == 0 {
		return false
	}
	// Hash once, then test for the presence in each filter.
	lower, upper := hashKernel(data, s.filters[0].hash)
	for _, bf := range s.filters {
		if bf.testKernel(lower, upper) {
			return true
		}
	}

	return false
}

// Add will add the data to the Bloom filter. It returns the filter to allow
// for chaining.
func (s *ScalableBloomFilter) Add(data []byte) Filter {
	lower, upper := hashKernel(data, s.filters[0].hash)
	idx := len(s.filters) - 1

	// If the last filter has reached its fill ratio, add a new one.
	if s.filters[idx].EstimatedFillRatio() >= s.p {
		s.addFilter()
		idx++
	}

	s.filters[idx].addKernel(lower, upper)
	return s
}

// TestAndAdd is equivalent to calling Test followed by Add. It returns true if
// the data is a member, false if not.
func (s *ScalableBloomFilter) TestAndAdd(data []byte) bool {
	lower, upper := hashKernel(data, s.filters[0].hash)

	member := false
	for _, bf := range s.filters {
		if bf.testKernel(lower, upper) {
			member = true
			break
		}
	}

	idx := len(s.filters) - 1
	// If the last filter has reached its fill ratio, add a new one.
	if s.filters[idx].EstimatedFillRatio() >= s.p {
		s.addFilter()
		idx++
	}

	s.filters[idx].addKernel(lower, upper)
	return member
}

// Reset restores the Bloom filter to its original state. It returns the filter
// to allow for chaining.
func (s *ScalableBloomFilter) Reset() *ScalableBloomFilter {
	var h hash.Hash64
	if len(s.filters) > 0 {
		h = s.filters[0].hash
	}
	s.filters = make([]*PartitionedBloomFilter, 0, 1)
	s.addFilter()
	if h != nil {
		s.SetHash(h)
	}
	return s
}

// addFilter adds a new Bloom filter with a restricted false-positive rate to
// the Scalable Bloom Filter. Each successive filter holds scalableGrowthFactor
// times as many elements as its predecessor and is assigned a share of the
// remaining error budget, so the series' compounded false-positive rate
// converges to the configured target while memory stays proportional to the
// number of elements stored.
func (s *ScalableBloomFilter) addFilter() {
	i := uint(len(s.filters))
	r := s.tighteningRatio()
	fpRate := s.fp * (1 - r) * math.Pow(r, float64(i))
	if fpRate <= 0 {
		// The geometric schedule can underflow to zero for absurdly long
		// series; keep the filter constructible rather than dividing by
		// a zero rate downstream.
		fpRate = math.SmallestNonzeroFloat64
	}

	nf := math.Ceil(float64(s.initialHint()) * math.Pow(scalableGrowthFactor, float64(i)))
	if nf > maxFilterCapacity {
		nf = maxFilterCapacity
	}
	n := uint(nf)
	if n == 0 {
		n = 1
	}

	p := NewPartitionedBloomFilter(n, fpRate)
	if len(s.filters) > 0 {
		p.SetHash(s.filters[0].hash)
	}
	s.filters = append(s.filters, p)
}

// tighteningRatio returns the effective tightening ratio, clamped to the
// memory-efficient range [minTighteningRatio, 1).
func (s *ScalableBloomFilter) tighteningRatio() float64 {
	if s.r < minTighteningRatio || s.r >= 1 {
		return minTighteningRatio
	}
	return s.r
}

// initialHint returns the capacity of the first filter in the series.
func (s *ScalableBloomFilter) initialHint() uint {
	if s.hint > maxScalableHint {
		return maxScalableHint
	}
	return s.hint
}

// SetHash sets the hashing function used in the filter.
// For the effect on false positive rates see: https://github.com/tylertreat/BoomFilters/pull/1
func (s *ScalableBloomFilter) SetHash(h hash.Hash64) {
	for _, bf := range s.filters {
		bf.SetHash(h)
	}
}

// WriteTo writes a binary representation of the ScalableBloomFilter to an i/o stream.
// It returns the number of bytes written.
func (s *ScalableBloomFilter) WriteTo(stream io.Writer) (int64, error) {
	err := binary.Write(stream, binary.BigEndian, s.r)
	if err != nil {
		return 0, err
	}
	err = binary.Write(stream, binary.BigEndian, s.fp)
	if err != nil {
		return 0, err
	}
	err = binary.Write(stream, binary.BigEndian, s.p)
	if err != nil {
		return 0, err
	}
	err = binary.Write(stream, binary.BigEndian, uint64(s.hint))
	if err != nil {
		return 0, err
	}
	err = binary.Write(stream, binary.BigEndian, uint64(len(s.filters)))
	if err != nil {
		return 0, err
	}
	var numBytes int64
	for _, filter := range s.filters {
		num, err := filter.WriteTo(stream)
		if err != nil {
			return 0, err
		}
		numBytes += num
	}
	return numBytes + int64(5*binary.Size(uint64(0))), err
}

// ReadFrom reads a binary representation of ScalableBloomFilter (such as might
// have been written by WriteTo()) from an i/o stream. It returns the number
// of bytes read. The hash function is not part of the serialized state; if a
// custom one was installed with SetHash on this filter, it is kept and
// propagated to the restored filters.
func (s *ScalableBloomFilter) ReadFrom(stream io.Reader) (int64, error) {
	var h hash.Hash64
	if len(s.filters) > 0 {
		h = s.filters[0].hash
	}
	var r, fp, p float64
	var hint, len uint64
	err := binary.Read(stream, binary.BigEndian, &r)
	if err != nil {
		return 0, err
	}
	err = binary.Read(stream, binary.BigEndian, &fp)
	if err != nil {
		return 0, err
	}
	err = binary.Read(stream, binary.BigEndian, &p)
	if err != nil {
		return 0, err
	}
	err = binary.Read(stream, binary.BigEndian, &hint)
	if err != nil {
		return 0, err
	}
	err = binary.Read(stream, binary.BigEndian, &len)
	if err != nil {
		return 0, err
	}
	var numBytes int64
	filters := make([]*PartitionedBloomFilter, len)
	for i := range filters {
		filter := NewPartitionedBloomFilter(0, fp)
		num, err := filter.ReadFrom(stream)
		if err != nil {
			return 0, err
		}
		numBytes += num
		filters[i] = filter
	}
	s.r = r
	s.fp = fp
	s.p = p
	s.hint = uint(hint)
	s.filters = filters
	if h != nil {
		s.SetHash(h)
	}
	return numBytes + int64(5*binary.Size(uint64(0))), nil
}

// GobEncode implements gob.GobEncoder interface.
func (s *ScalableBloomFilter) GobEncode() ([]byte, error) {
	var buf bytes.Buffer
	_, err := s.WriteTo(&buf)
	if err != nil {
		return nil, err
	}

	return buf.Bytes(), nil
}

// GobDecode implements gob.GobDecoder interface.
func (s *ScalableBloomFilter) GobDecode(data []byte) error {
	buf := bytes.NewBuffer(data)
	_, err := s.ReadFrom(buf)

	return err
}

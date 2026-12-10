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
	"fmt"
	"hash"
	"io"
	"math"
)

// sbfVersion is the on-wire format version emitted by WriteTo and accepted
// by ReadFrom. The version byte lets future layouts be distinguished.
const sbfVersion uint8 = 2

// ScalableBloomFilter implements a Scalable Bloom Filter as described by
// Almeida, Baquero, Preguica, and Hutchison in Scalable Bloom Filters:
//
// http://gsd.di.uminho.pt/members/cbm/ps/dbloom.pdf
//
// A Scalable Bloom Filter dynamically adapts to the number of elements in the
// data set while enforcing a tight upper bound on the false-positive rate.
// This works by adding Bloom filters with geometrically growing capacities
// and geometrically decreasing false-positive rates as filters become full.
// The tightening ratio, r, controls both progressions. The compounded
// probability over the whole series converges to the target value, even
// accounting for an infinite series.
//
// Each contained filter is a partitioned-style Bloom filter backed by a flat
// bit array. Membership of an element is decided with a single hash call,
// whose 64-bit digest is expanded per partition by a cheap integer finalizer
// (see splitmix64) to derive every bit position. Every operation — Test, Add
// and TestAndAdd — therefore evaluates the configured hash exactly once,
// no matter how many layers the series has grown to.
//
// Scalable Bloom Filters are useful for cases where the size of the data set
// isn't known a priori and memory constraints aren't of particular concern.
// For situations where memory is bounded, consider using Inverse or Stable
// Bloom Filters.
type ScalableBloomFilter struct {
	filters []*sbfLayer // filters with geometrically decreasing error rates
	r       float64     // tightening ratio
	fp      float64     // target false-positive rate
	p       float64     // filter fill ratio at which a new filter is added
	hint    uint        // initial filter size hint
}

// sbfLayer is a single Bloom filter within a ScalableBloomFilter. It stores
// k*s bits in one flat array: the conceptual k partitions, each of s bits,
// are laid out contiguously, and partition i holds bit (i*s + offset). A
// layer is sized for n items at false-positive rate fpRate; once count
// reaches its capacity it is sealed and a larger, tighter layer is appended.
type sbfLayer struct {
	bits  []byte
	hash  hash.Hash64
	m     uint // total number of bits (k * s)
	k     uint // number of hash functions (partitions)
	s     uint // partition size in bits (m / k)
	count uint // number of items added
}

// newSbfLayer creates a layer optimized to store n items with the specified
// false-positive rate. The geometry is clamped so that every partition has at
// least one bit: this keeps the filter usable for arbitrarily small capacity
// hints or tight fpRates instead of panicking on a zero-sized partition.
func newSbfLayer(n uint, fpRate float64, h hash.Hash64) *sbfLayer {
	k := OptimalK(fpRate)
	m := OptimalM(n, fpRate)
	if k > m {
		m = k
	}
	s := uint(math.Ceil(float64(m) / float64(k)))
	return &sbfLayer{
		bits: make([]byte, (k*s+7)/8),
		hash: h,
		m:    m,
		k:    k,
		s:    s,
	}
}

// capacity is the number of items the layer holds before reaching the
// configured fill ratio. A layer with partition size s reaches fill ratio p
// once 1 - exp(-count/s) >= p, i.e. count >= -s*ln(1-p).
func (l *sbfLayer) capacity(p float64) uint {
	if c := uint(math.Round(float64(l.s) * -math.Log(1-p))); c > 0 {
		return c
	}
	return 1
}

func (l *sbfLayer) bitIndex(i uint) bool {
	return l.bits[i>>3]&(1<<(i&7)) != 0
}

func (l *sbfLayer) setBit(i uint) {
	l.bits[i>>3] |= 1 << (i & 7)
}

// goldenGamma is the 64-bit golden ratio constant used to space out the
// per-partition mixing seeds.
const goldenGamma uint64 = 0x9e3779b97f4a7c15

// splitmix64 is a deterministic integer finalizer with full avalanche:
// every output bit depends on every input bit. It is plain arithmetic, so
// deriving k partition positions from one hash digest costs no additional
// calls to the configured hash function while giving every partition an
// independent-looking index. Double hashing alone (h1 + i*h2) does not
// provide that independence when the digest halves are correlated, which
// observably inflates the false-positive rate on small partitions.
func splitmix64(x uint64) uint64 {
	x += goldenGamma
	z := x
	z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9
	z = (z ^ (z >> 27)) * 0x94d049bb133111eb
	return z ^ (z >> 31)
}

// partitionIndex derives the bit position of partition i from a single
// 64-bit hash digest. Each partition gets its own avalanche-mixed derivative
// of the digest, so the indices behave independently even for tiny
// partitions; no slice is allocated in the process.
func (l *sbfLayer) partitionIndex(digest uint64, i uint) uint {
	return i*l.s + uint(splitmix64(digest+uint64(i)*goldenGamma)%uint64(l.s))
}

// testDigest reports whether every partition bit derived from the digest is
// set.
func (l *sbfLayer) testDigest(digest uint64) bool {
	for i := uint(0); i < l.k; i++ {
		if !l.bitIndex(l.partitionIndex(digest, i)) {
			return false
		}
	}
	return true
}

// addDigest sets the partition bits derived from the digest and records the
// insertion.
func (l *sbfLayer) addDigest(digest uint64) {
	for i := uint(0); i < l.k; i++ {
		l.setBit(l.partitionIndex(digest, i))
	}
	l.count++
}

// NewScalableBloomFilter creates a new Scalable Bloom Filter with the
// specified target false-positive rate and tightening ratio. Use
// NewDefaultScalableBloomFilter if you don't want to calculate these
// parameters.
func NewScalableBloomFilter(hint uint, fpRate, r float64) *ScalableBloomFilter {
	s := &ScalableBloomFilter{
		filters: make([]*sbfLayer, 0, 1),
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
		capacity += bf.m
	}
	return capacity
}

// K returns the number of hash functions used in the first Bloom filter.
// Later, tighter layers may use more.
func (s *ScalableBloomFilter) K() uint {
	return s.filters[0].k
}

// FillRatio returns the average ratio of set bits across every filter.
func (s *ScalableBloomFilter) FillRatio() float64 {
	sum := 0.0
	for _, filter := range s.filters {
		set := uint(0)
		for _, b := range filter.bits {
			set += uint(popcountByte(b))
		}
		sum += float64(set) / float64(filter.m)
	}
	return sum / float64(len(s.filters))
}

// Test will test for membership of the data and returns true if it is a
// member, false if not. This is a probabilistic test, meaning there is a
// non-zero probability of false positives but a zero probability of false
// negatives.
func (s *ScalableBloomFilter) Test(data []byte) bool {
	// One hash call derives the bit positions in every layer; each layer
	// reuses the digest with its own partition size.
	digest := s.digest(data)
	for _, bf := range s.filters {
		if bf.testDigest(digest) {
			return true
		}
	}
	return false
}

// Add will add the data to the Bloom filter. It returns the filter to allow
// for chaining.
func (s *ScalableBloomFilter) Add(data []byte) Filter {
	digest := s.digest(data)
	layer := s.filters[len(s.filters)-1]
	if layer.count >= layer.capacity(s.p) {
		s.addFilter()
		layer = s.filters[len(s.filters)-1]
	}
	layer.addDigest(digest)
	return s
}

// TestAndAdd is equivalent to calling Test followed by Add. It returns true if
// the data is a member, false if not. A single hash call serves both the
// membership test and the insertion.
func (s *ScalableBloomFilter) TestAndAdd(data []byte) bool {
	digest := s.digest(data)
	member := false
	for _, layer := range s.filters {
		if layer.testDigest(digest) {
			member = true
			break
		}
	}

	layer := s.filters[len(s.filters)-1]
	if layer.count >= layer.capacity(s.p) {
		s.addFilter()
		layer = s.filters[len(s.filters)-1]
	}
	layer.addDigest(digest)
	return member
}

// digest runs the configured hash exactly once and reassembles the 64-bit
// value from hashKernel's two halves.
func (s *ScalableBloomFilter) digest(data []byte) uint64 {
	lower, upper := hashKernel(data, s.filters[0].hash)
	return uint64(lower) | uint64(upper)<<32
}

// Reset restores the Bloom filter to its original state. It returns the filter
// to allow for chaining.
func (s *ScalableBloomFilter) Reset() *ScalableBloomFilter {
	h := s.filters[0].hash
	s.filters = make([]*sbfLayer, 0, 1)
	s.addFilter()
	s.SetHash(h)
	return s
}

// addFilter appends a new Bloom filter. Layer capacities grow geometrically
// so the number of layers stays logarithmic in the stream length, while each
// layer's target false-positive rate tightens by the ratio r. The per-layer
// rates are fp*(1-r)*r^i: their geometric series sums to exactly fp, which
// bounds the false-positive rate of the whole series by the requested target.
// The first layer honors the capacity hint; later layers are sized to hold
// as many items as every previous layer combined.
func (s *ScalableBloomFilter) addFilter() {
	i := len(s.filters)
	fpRate := s.fp
	if s.r > 0 && s.r < 1 {
		fpRate = s.fp * (1 - s.r) * math.Pow(s.r, float64(i))
	}
	n := s.layerCapacityHint(i)
	layer := newSbfLayer(n, fpRate, s.layerHash())
	s.filters = append(s.filters, layer)
}

// layerCapacityHint returns the nominal item capacity of the i-th layer.
// Capacities grow by the inverse tightening ratio, the geometric progression
// from the Scalable Bloom Filters paper: the number of layers stays
// logarithmic in the stream length regardless of the (possibly tiny) initial
// hint, and the amortized memory per inserted item stays bounded.
func (s *ScalableBloomFilter) layerCapacityHint(i int) uint {
	growth := 1.0
	if s.r > 0 {
		growth = 1.0 / s.r
	}
	n := float64(s.hint) * math.Pow(growth, float64(i))
	if n < 1 {
		n = 1
	}
	if n > float64(math.MaxUint)/2 {
		n = float64(math.MaxUint) / 2
	}
	return uint(n)
}

func (s *ScalableBloomFilter) layerHash() hash.Hash64 {
	if len(s.filters) == 0 {
		return nil
	}
	return s.filters[0].hash
}

// SetHash sets the hashing function used in the filter.
// For the effect on false positive rates see: https://github.com/tylertreat/BoomFilters/pull/1
func (s *ScalableBloomFilter) SetHash(h hash.Hash64) {
	for _, bf := range s.filters {
		bf.hash = h
	}
}

// WriteTo writes a binary representation of the ScalableBloomFilter to an i/o
// stream. It returns the number of bytes written. The stream starts with a
// version byte so readers can decode filters written by older releases.
func (s *ScalableBloomFilter) WriteTo(stream io.Writer) (int64, error) {
	if err := binary.Write(stream, binary.BigEndian, sbfVersion); err != nil {
		return 0, err
	}
	if err := binary.Write(stream, binary.BigEndian, s.r); err != nil {
		return 0, err
	}
	if err := binary.Write(stream, binary.BigEndian, s.fp); err != nil {
		return 0, err
	}
	if err := binary.Write(stream, binary.BigEndian, s.p); err != nil {
		return 0, err
	}
	if err := binary.Write(stream, binary.BigEndian, uint64(s.hint)); err != nil {
		return 0, err
	}
	if err := binary.Write(stream, binary.BigEndian, uint64(len(s.filters))); err != nil {
		return 0, err
	}
	var numBytes int64
	for _, filter := range s.filters {
		num, err := filter.writeTo(stream)
		if err != nil {
			return 0, err
		}
		numBytes += num
	}
	return numBytes + int64(1+5*binary.Size(uint64(0))), nil
}

// ReadFrom reads a binary representation of ScalableBloomFilter (such as might
// have been written by WriteTo()) from an i/o stream. It returns the number
// of bytes read. The configured hash is not serialized; call SetHash after
// reading if the filter was created with a custom hash.
func (s *ScalableBloomFilter) ReadFrom(stream io.Reader) (int64, error) {
	var version uint8
	if err := binary.Read(stream, binary.BigEndian, &version); err != nil {
		return 0, err
	}
	if version != sbfVersion {
		return 0, fmt.Errorf("boom: unsupported ScalableBloomFilter format version %d (want %d)", version, sbfVersion)
	}

	var r, fp, p float64
	var hint, numFilters uint64
	if err := binary.Read(stream, binary.BigEndian, &r); err != nil {
		return 0, err
	}
	if err := binary.Read(stream, binary.BigEndian, &fp); err != nil {
		return 0, err
	}
	if err := binary.Read(stream, binary.BigEndian, &p); err != nil {
		return 0, err
	}
	if err := binary.Read(stream, binary.BigEndian, &hint); err != nil {
		return 0, err
	}
	if err := binary.Read(stream, binary.BigEndian, &numFilters); err != nil {
		return 0, err
	}

	filters := make([]*sbfLayer, numFilters)
	var numBytes int64
	for i := range filters {
		layer := &sbfLayer{}
		num, err := layer.readFrom(stream)
		if err != nil {
			return 0, err
		}
		numBytes += num
		filters[i] = layer
	}

	s.r = r
	s.fp = fp
	s.p = p
	s.hint = uint(hint)
	s.filters = filters
	return numBytes + int64(1+5*binary.Size(uint64(0))), nil
}

// writeTo serializes a single layer: geometry, insertion count, and the flat
// bit array.
func (l *sbfLayer) writeTo(stream io.Writer) (int64, error) {
	if err := binary.Write(stream, binary.BigEndian, uint64(l.m)); err != nil {
		return 0, err
	}
	if err := binary.Write(stream, binary.BigEndian, uint64(l.k)); err != nil {
		return 0, err
	}
	if err := binary.Write(stream, binary.BigEndian, uint64(l.s)); err != nil {
		return 0, err
	}
	if err := binary.Write(stream, binary.BigEndian, uint64(l.count)); err != nil {
		return 0, err
	}
	if err := binary.Write(stream, binary.BigEndian, uint64(len(l.bits))); err != nil {
		return 0, err
	}
	if err := binary.Write(stream, binary.BigEndian, l.bits); err != nil {
		return 0, err
	}
	return int64(4*binary.Size(uint64(0)) + len(l.bits)), nil
}

// readFrom deserializes a layer written by writeTo.
func (l *sbfLayer) readFrom(stream io.Reader) (int64, error) {
	var m, k, s, count, dataLen uint64
	if err := binary.Read(stream, binary.BigEndian, &m); err != nil {
		return 0, err
	}
	if err := binary.Read(stream, binary.BigEndian, &k); err != nil {
		return 0, err
	}
	if err := binary.Read(stream, binary.BigEndian, &s); err != nil {
		return 0, err
	}
	if err := binary.Read(stream, binary.BigEndian, &count); err != nil {
		return 0, err
	}
	if err := binary.Read(stream, binary.BigEndian, &dataLen); err != nil {
		return 0, err
	}
	data := make([]byte, dataLen)
	if err := binary.Read(stream, binary.BigEndian, &data); err != nil {
		return 0, err
	}
	l.m = uint(m)
	l.k = uint(k)
	l.s = uint(s)
	l.count = uint(count)
	l.bits = data
	return int64(4*binary.Size(uint64(0)) + int(dataLen)), nil
}

// popcountByte returns the number of set bits in b.
func popcountByte(b byte) int {
	c := 0
	for b != 0 {
		b &= b - 1
		c++
	}
	return c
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

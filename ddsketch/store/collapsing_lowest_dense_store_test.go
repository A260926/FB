// Unless explicitly stated otherwise all files in this repository are licensed
// under the Apache License 2.0.
// This product includes software developed at Datadog (https://www.datadoghq.com/).
// Copyright 2021 Datadog, Inc.

package store

import (
	"math"
	"math/rand"
	"sort"
	"testing"

	enc "github.com/DataDog/sketches-go/ddsketch/encoding"
	"github.com/stretchr/testify/assert"
)

// logicalBins returns the (index, count) bins of a store, sorted by index,
// independently of the underlying slice layout (offset/centering).
func logicalBins(s Store) []Bin {
	var bins []Bin
	s.ForEach(func(index int, count float64) bool {
		bins = append(bins, Bin{index: index, count: count})
		return false
	})
	sort.Slice(bins, func(i, j int) bool { return bins[i].index < bins[j].index })
	return bins
}

func binTotal(s Store) float64 {
	var total float64
	s.ForEach(func(_ int, count float64) bool {
		total += count
		return false
	})
	return total
}

// assertConserved checks the core accounting invariant: the sum of every bin
// count equals the total count the store reports, and both match the number of
// values actually written. Integer counts (the normal case: unit inserts and
// integer weights) are exact; arbitrary float weights are compared with a
// floating-point tolerance since re-summing bins in index order versus
// insertion order can differ by a single ULP even with a perfect implementation.
func assertConserved(t *testing.T, s Store, want float64) {
	t.Helper()
	tol := 1e-9 * math.Max(1, want)
	if math.Abs(s.TotalCount()-binTotal(s)) > tol {
		t.Fatalf("sum of bin counts %v != TotalCount %v", binTotal(s), s.TotalCount())
	}
	if math.Abs(s.TotalCount()-want) > tol {
		t.Fatalf("TotalCount %v != written total %v", s.TotalCount(), want)
	}
}

// assertConservedExact enforces strict equality, used for integer-count stores
// where bin summation order cannot introduce any rounding.
func assertConservedExact(t *testing.T, s Store, want float64) {
	t.Helper()
	assert.Equal(t, want, s.TotalCount(), "TotalCount")
	assert.Equal(t, want, binTotal(s), "sum of bin counts")
}

// assertSameLogicalBins checks that two stores hold exactly the same bins.
func assertSameLogicalBins(t *testing.T, a, b Store) {
	t.Helper()
	assert.Equal(t, logicalBins(a), logicalBins(b))
	assert.Equal(t, a.TotalCount(), b.TotalCount())
	minA, _ := a.MinIndex()
	minB, _ := b.MinIndex()
	maxA, _ := a.MaxIndex()
	maxB, _ := b.MaxIndex()
	assert.Equal(t, minA, minB)
	assert.Equal(t, maxA, maxB)
}

func TestCollapsingLowestInsertConservation(t *testing.T) {
	for _, maxBins := range []int{1, 2, 4, 8, 16, 32, 1024} {
		for _, seed := range []int64{1, 2, 3, 42} {
			r := rand.New(rand.NewSource(seed))
			s := NewCollapsingLowestDenseStore(maxBins)
			n := 0
			for i := 0; i < 50000; i++ {
				// Wide, long-tailed, sign-mixed range to force repeated collapses.
				idx := r.Intn(20000) - 1000
				s.Add(idx)
				n++
			}
			assertConservedExact(t, s, float64(n))
		}
	}
}

func TestCollapsingLowestWeightedConservation(t *testing.T) {
	r := rand.New(rand.NewSource(7))
	for _, maxBins := range []int{1, 3, 16, 1024} {
		s := NewCollapsingLowestDenseStore(maxBins)
		var want float64
		for i := 0; i < 20000; i++ {
			idx := r.Intn(20000) - 1000
			count := r.Float64() * 5
			s.AddWithCount(idx, count)
			want += count
		}
		assertConserved(t, s, want)
	}
}

// TestCollapsingLowestResetBoundary guards against the half-open interval bug
// that used to clear the collapse target bin itself.
func TestCollapsingLowestResetBoundary(t *testing.T) {
	s := NewCollapsingLowestDenseStore(4)
	for i := 0; i <= 4; i++ {
		s.Add(i)
	}
	// Indices 0 and 1 must collapse: the lowest retained bin (index 1) holds 2.
	assert.Equal(t, []Bin{
		{index: 1, count: 2},
		{index: 2, count: 1},
		{index: 3, count: 1},
		{index: 4, count: 1},
	}, logicalBins(s))
	assertConservedExact(t, s, 5)
}

// TestCollapsingLowestMergeEqualsSingle is the central merge invariant:
// merging per-host stores must produce exactly the same logical bins as adding
// every value directly into one store, regardless of how the values are split.
func TestCollapsingLowestMergeEqualsSingle(t *testing.T) {
	for _, maxBins := range []int{4, 16, 128, 1024} {
		for _, seed := range []int64{11, 22, 33} {
			r := rand.New(rand.NewSource(seed))
			const values = 40000
			const hosts = 8

			single := NewCollapsingLowestDenseStore(maxBins)
			parts := make([]*CollapsingLowestDenseStore, hosts)
			for h := range parts {
				parts[h] = NewCollapsingLowestDenseStore(maxBins)
			}
			for i := 0; i < values; i++ {
				idx := r.Intn(20000) - 1000
				single.Add(idx)
				parts[i%hosts].Add(idx)
			}

			merged := NewCollapsingLowestDenseStore(maxBins)
			for _, p := range parts {
				merged.MergeWith(p)
			}
			assertConservedExact(t, merged, values)
			assertSameLogicalBins(t, merged, single)
		}
	}
}

// TestCollapsingLowestTieredMerge checks multi-level (hierarchical) merging.
func TestCollapsingLowestTieredMerge(t *testing.T) {
	r := rand.New(rand.NewSource(99))
	maxBins := 32
	const numLeaves = 16
	const perLeaf = 3000

	single := NewCollapsingLowestDenseStore(maxBins)
	var leafStores []*CollapsingLowestDenseStore
	for i := 0; i < numLeaves; i++ {
		leaf := NewCollapsingLowestDenseStore(maxBins)
		for j := 0; j < perLeaf; j++ {
			idx := r.Intn(20000) - 1000
			leaf.Add(idx)
			single.Add(idx)
		}
		leafStores = append(leafStores, leaf)
	}

	// Two-level tree: merge pairs into intermediates, then into the root.
	var mids []*CollapsingLowestDenseStore
	for i := 0; i < len(leafStores); i += 2 {
		mid := NewCollapsingLowestDenseStore(maxBins)
		mid.MergeWith(leafStores[i])
		mid.MergeWith(leafStores[i+1])
		mids = append(mids, mid)
	}
	root := NewCollapsingLowestDenseStore(maxBins)
	for _, mid := range mids {
		root.MergeWith(mid)
	}
	assertConservedExact(t, root, numLeaves*perLeaf)
	assertSameLogicalBins(t, root, single)
}

// TestCollapsingLowestDecodeEqualsInsert covers every encoding mode: decoding
// a payload and merging it must equal adding the same values directly.
func TestCollapsingLowestDecodeEqualsInsert(t *testing.T) {
	modes := []enc.SubFlag{
		enc.BinEncodingContiguousCounts,
		enc.BinEncodingIndexDeltasAndCounts,
		enc.BinEncodingIndexDeltas,
	}
	for _, maxBins := range []int{4, 16, 1024} {
		for _, mode := range modes {
			r := rand.New(rand.NewSource(5))
			ref := NewCollapsingLowestDenseStore(maxBins)
			src := NewCollapsingLowestDenseStore(maxBins)
			n := 0
			for i := 0; i < 5000; i++ {
				idx := r.Intn(20000) - 1000
				src.Add(idx)
				ref.Add(idx)
				n++
			}
			var b []byte
			// Encode with the requested mode by routing through a matching store.
			encodeWithMode(t, src, &b, enc.FlagTypePositiveStore, mode)

			decoded := NewCollapsingLowestDenseStore(maxBins)
			// Strip the leading flag byte; DecodeAndMergeWith takes the body.
			flag, body := mustDecodeFlag(t, b)
			assert.Equal(t, mode, flag.SubFlag())
			if err := decoded.DecodeAndMergeWith(&body, mode); err != nil {
				t.Fatal(err)
			}
			assertConservedExact(t, decoded, float64(n))
			assertSameLogicalBins(t, decoded, ref)
		}
	}
}

// TestCollapsingLowestDecodeWideSpanEmpty ensures a single block wider than
// the bin limit, decoded into an empty store, folds instead of panicking.
func TestCollapsingLowestDecodeWideSpanEmpty(t *testing.T) {
	for _, maxBins := range []int{4, 16, 1024} {
		// contiguous block of 4096 indexes starting far from zero, delta 1
		src := NewDenseStore()
		for i := 0; i < 4096; i++ {
			src.AddWithCount(100000+i, float64(i+1))
		}
		var b []byte
		src.Encode(&b, enc.FlagTypePositiveStore)

		decoded := NewCollapsingLowestDenseStore(maxBins)
		var total float64
		src.ForEach(func(_ int, c float64) bool { total += c; return false })
		if err := decodeAll(t, decoded, b); err != nil {
			t.Fatal(err)
		}
		assertConservedExact(t, decoded, total)
		assert.LessOrEqual(t, len(decoded.bins), maxBins)
	}
}

// TestCollapsingHighestInsertConservation locks in conservation for the
// highest-collapsing store as well.
func TestCollapsingHighestInsertConservation(t *testing.T) {
	for _, maxBins := range []int{1, 4, 16, 1024} {
		r := rand.New(rand.NewSource(4))
		s := NewCollapsingHighestDenseStore(maxBins)
		n := 0
		for i := 0; i < 50000; i++ {
			s.Add(r.Intn(20000) - 1000)
			n++
		}
		assertConservedExact(t, s, float64(n))
	}
}

func TestCollapsingLowestMergeNonCollapsingType(t *testing.T) {
	// Merging a generic store falls back to ForEach/AddWithCount and still
	// conserves counts.
	s := NewCollapsingLowestDenseStore(8)
	other := NewSparseStore()
	var want float64
	for i := 0; i < 1000; i++ {
		other.AddWithCount(i, 1.5)
		want += 1.5
	}
	s.MergeWith(other)
	assertConserved(t, s, want)
}

func TestCollapsingLowestCopyAndClear(t *testing.T) {
	r := rand.New(rand.NewSource(3))
	s := NewCollapsingLowestDenseStore(16)
	for i := 0; i < 5000; i++ {
		s.Add(r.Intn(20000) - 1000)
	}
	cp := s.Copy()
	assertSameLogicalBins(t, s, cp)
	s.Clear()
	assert.True(t, s.IsEmpty())
	assertConservedExact(t, s, 0)
	// The copy must be unaffected by clearing the original.
	assert.False(t, cp.IsEmpty())
}

func TestCollapsingLowestRanksMatch(t *testing.T) {
	// KeyAtRank on the merged store must agree with the single-store one.
	r := rand.New(rand.NewSource(123))
	maxBins := 32
	single := NewCollapsingLowestDenseStore(maxBins)
	a := NewCollapsingLowestDenseStore(maxBins)
	b := NewCollapsingLowestDenseStore(maxBins)
	for i := 0; i < 10000; i++ {
		idx := r.Intn(20000) - 1000
		single.Add(idx)
		if i%2 == 0 {
			a.Add(idx)
		} else {
			b.Add(idx)
		}
	}
	a.MergeWith(b)
	for _, rank := range []float64{0, 1, 10, 99, 500, 4999, 9999} {
		assert.Equal(t, single.KeyAtRank(rank), a.KeyAtRank(rank), "rank %v", rank)
	}
}

// --- helpers to force a specific encoding mode for tests ---

func encodeWithMode(t *testing.T, s Store, b *[]byte, typ enc.FlagType, mode enc.SubFlag) {
	t.Helper()
	bins := logicalBins(s)
	if len(bins) == 0 {
		return
	}
	enc.EncodeFlag(b, enc.NewFlag(typ, mode))
	switch mode {
	case enc.BinEncodingContiguousCounts:
		minIdx := bins[0].index
		maxIdx := bins[len(bins)-1].index
		counts := make(map[int]float64)
		for _, bin := range bins {
			counts[bin.index] = bin.count
		}
		enc.EncodeUvarint64(b, uint64(maxIdx-minIdx+1))
		enc.EncodeVarint64(b, int64(minIdx))
		enc.EncodeVarint64(b, 1)
		for idx := minIdx; idx <= maxIdx; idx++ {
			enc.EncodeVarfloat64(b, counts[idx])
		}
	case enc.BinEncodingIndexDeltasAndCounts:
		enc.EncodeUvarint64(b, uint64(len(bins)))
		prev := 0
		for _, bin := range bins {
			enc.EncodeVarint64(b, int64(bin.index-prev))
			enc.EncodeVarfloat64(b, bin.count)
			prev = bin.index
		}
	case enc.BinEncodingIndexDeltas:
		// Unit-count bins only: expand each bin into count copies.
		var indexes []int
		for _, bin := range bins {
			for k := float64(0); k < bin.count; k++ {
				indexes = append(indexes, bin.index)
			}
		}
		sort.Ints(indexes)
		enc.EncodeUvarint64(b, uint64(len(indexes)))
		prev := 0
		for _, idx := range indexes {
			enc.EncodeVarint64(b, int64(idx-prev))
			prev = idx
		}
	default:
		t.Fatalf("unsupported mode %v", mode)
	}
}

func decodeAll(t *testing.T, s Store, b []byte) error {
	for len(b) > 0 {
		flag, err := enc.DecodeFlag(&b)
		if err != nil {
			return err
		}
		if err := s.DecodeAndMergeWith(&b, flag.SubFlag()); err != nil {
			return err
		}
	}
	return nil
}

func mustDecodeFlag(t *testing.T, b []byte) (enc.Flag, []byte) {
	t.Helper()
	flag, err := enc.DecodeFlag(&b)
	if err != nil {
		t.Fatal(err)
	}
	return flag, b
}

func TestCollapsingLowestNoFloatDrift(t *testing.T) {
	// Reweight keeps conservation.
	r := rand.New(rand.NewSource(8))
	s := NewCollapsingLowestDenseStore(16)
	var want float64
	for i := 0; i < 10000; i++ {
		c := r.Float64()*3 + 0.1
		s.AddWithCount(r.Intn(20000)-1000, c)
		want += c
	}
	if err := s.Reweight(2.5); err != nil {
		t.Fatal(err)
	}
	assert.True(t, math.Abs(binTotal(s)-want*2.5) < 1e-6*want)
}

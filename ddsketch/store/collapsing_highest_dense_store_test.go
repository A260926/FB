// Unless explicitly stated otherwise all files in this repository are licensed
// under the Apache License 2.0.
// This product includes software developed at Datadog (https://www.datadoghq.com/).
// Copyright 2021 Datadog, Inc.

package store

import (
	"math/rand"
	"testing"

	"github.com/stretchr/testify/assert"

	enc "github.com/DataDog/sketches-go/ddsketch/encoding"
)

func TestCollapsingHighestMergeEqualsSingle(t *testing.T) {
	for _, maxBins := range []int{4, 16, 128, 1024} {
		for _, seed := range []int64{11, 22} {
			r := rand.New(rand.NewSource(seed))
			const values = 40000
			const hosts = 8

			single := NewCollapsingHighestDenseStore(maxBins)
			parts := make([]*CollapsingHighestDenseStore, hosts)
			for h := range parts {
				parts[h] = NewCollapsingHighestDenseStore(maxBins)
			}
			for i := 0; i < values; i++ {
				idx := r.Intn(20000) - 1000
				single.Add(idx)
				parts[i%hosts].Add(idx)
			}

			merged := NewCollapsingHighestDenseStore(maxBins)
			for _, p := range parts {
				merged.MergeWith(p)
			}
			assertConservedExact(t, merged, values)
			assertSameLogicalBins(t, merged, single)
		}
	}
}

func TestCollapsingHighestTieredMerge(t *testing.T) {
	r := rand.New(rand.NewSource(99))
	maxBins := 32
	const numLeaves = 16
	const perLeaf = 3000

	single := NewCollapsingHighestDenseStore(maxBins)
	var leafStores []*CollapsingHighestDenseStore
	for i := 0; i < numLeaves; i++ {
		leaf := NewCollapsingHighestDenseStore(maxBins)
		for j := 0; j < perLeaf; j++ {
			idx := r.Intn(20000) - 1000
			leaf.Add(idx)
			single.Add(idx)
		}
		leafStores = append(leafStores, leaf)
	}
	var mids []*CollapsingHighestDenseStore
	for i := 0; i < len(leafStores); i += 2 {
		mid := NewCollapsingHighestDenseStore(maxBins)
		mid.MergeWith(leafStores[i])
		mid.MergeWith(leafStores[i+1])
		mids = append(mids, mid)
	}
	root := NewCollapsingHighestDenseStore(maxBins)
	for _, mid := range mids {
		root.MergeWith(mid)
	}
	assertConservedExact(t, root, numLeaves*perLeaf)
	assertSameLogicalBins(t, root, single)
}

func TestCollapsingHighestDecodeEqualsInsert(t *testing.T) {
	modes := []enc.SubFlag{
		enc.BinEncodingContiguousCounts,
		enc.BinEncodingIndexDeltasAndCounts,
		enc.BinEncodingIndexDeltas,
	}
	for _, maxBins := range []int{4, 16, 1024} {
		for _, mode := range modes {
			r := rand.New(rand.NewSource(5))
			ref := NewCollapsingHighestDenseStore(maxBins)
			src := NewCollapsingHighestDenseStore(maxBins)
			n := 0
			for i := 0; i < 5000; i++ {
				idx := r.Intn(20000) - 1000
				src.Add(idx)
				ref.Add(idx)
				n++
			}
			var b []byte
			encodeWithMode(t, src, &b, enc.FlagTypePositiveStore, mode)
			flag, body := mustDecodeFlag(t, b)
			if flag.SubFlag() != mode {
				t.Fatalf("mode mismatch: got %v want %v", flag.SubFlag(), mode)
			}
			decoded := NewCollapsingHighestDenseStore(maxBins)
			if err := decoded.DecodeAndMergeWith(&body, mode); err != nil {
				t.Fatal(err)
			}
			assertConservedExact(t, decoded, float64(n))
			assertSameLogicalBins(t, decoded, ref)
		}
	}
}

func TestCollapsingHighestWeightedConservation(t *testing.T) {
	r := rand.New(rand.NewSource(7))
	for _, maxBins := range []int{1, 3, 16, 1024} {
		s := NewCollapsingHighestDenseStore(maxBins)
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

func TestCollapsingHighestDecodeWideSpanEmpty(t *testing.T) {
	for _, maxBins := range []int{4, 16, 1024} {
		src := NewDenseStore()
		for i := 0; i < 4096; i++ {
			src.AddWithCount(-100000+i, float64(i+1))
		}
		var b []byte
		src.Encode(&b, enc.FlagTypePositiveStore)
		var total float64
		src.ForEach(func(_ int, c float64) bool { total += c; return false })

		decoded := NewCollapsingHighestDenseStore(maxBins)
		if err := decodeAll(t, decoded, b); err != nil {
			t.Fatal(err)
		}
		assertConserved(t, decoded, total)
		assert.LessOrEqual(t, len(decoded.bins), maxBins)
	}
}

// Unless explicitly stated otherwise all files in this repository are licensed
// under the Apache License 2.0.
// This product includes software developed at Datadog (https://www.datadoghq.com/).
// Copyright 2021 Datadog, Inc.

package store

import (
	"math/rand"
	"testing"
)

// TestAllStoresConserveCount verifies the headline accounting invariant for
// every store implementation: the sum of the per-bin counts equals both the
// reported total count and the number of values written, including weighted
// writes and data spanning a wide, sign-mixed range.
func TestAllStoresConserveCount(t *testing.T) {
	providers := map[string]func() Store{
		"dense":                  func() Store { return NewDenseStore() },
		"sparse":                 func() Store { return NewSparseStore() },
		"buffered-paginated":     func() Store { return NewBufferedPaginatedStore() },
		"collapsing-lowest-8":    func() Store { return NewCollapsingLowestDenseStore(8) },
		"collapsing-lowest-1024": func() Store { return NewCollapsingLowestDenseStore(1024) },
		"collapsing-highest-8":   func() Store { return NewCollapsingHighestDenseStore(8) },
	}
	for name, provider := range providers {
		t.Run(name, func(t *testing.T) {
			r := rand.New(rand.NewSource(2026))
			s := provider()

			// Integer unit inserts (exact conservation).
			n := 0
			for i := 0; i < 30000; i++ {
				s.Add(r.Intn(20000) - 1000)
				n++
			}
			assertConservedExact(t, s, float64(n))

			// Integer weighted inserts (still exact).
			var weighted float64
			for i := 0; i < 5000; i++ {
				w := float64(1 + r.Intn(4))
				s.AddWithCount(r.Intn(20000)-1000, w)
				weighted += w
			}
			assertConservedExact(t, s, float64(n)+weighted)
		})
	}
}

// TestAllStoresMergeConserves checks that merging two populated stores of every
// type never loses a count, including merges that force a collapse.
func TestAllStoresMergeConserves(t *testing.T) {
	providers := map[string]func() Store{
		"dense":                 func() Store { return NewDenseStore() },
		"sparse":                func() Store { return NewSparseStore() },
		"buffered-paginated":    func() Store { return NewBufferedPaginatedStore() },
		"collapsing-lowest-16":  func() Store { return NewCollapsingLowestDenseStore(16) },
		"collapsing-highest-16": func() Store { return NewCollapsingHighestDenseStore(16) },
	}
	for name, provider := range providers {
		t.Run(name, func(t *testing.T) {
			r := rand.New(rand.NewSource(77))
			a := provider()
			b := provider()
			na, nb := 0, 0
			for i := 0; i < 10000; i++ {
				a.Add(r.Intn(20000) - 1000)
				na++
				b.Add(r.Intn(20000) - 1000)
				nb++
			}
			a.MergeWith(b)
			assertConservedExact(t, a, float64(na+nb))
		})
	}
}

package stats

import (
	"math/rand"
	"sort"
	"testing"
)

// TestSelectRankSettlesRequestedRanks is a property check: after selectRank
// returns, c[k] (and c[k+1] when pair) must hold exactly the values a full
// sort places at those ranks, for every length, target and distribution
// including heavy duplication. Selection only permutes values, so equality
// is bit-exact.
func TestSelectRankSettlesRequestedRanks(t *testing.T) {
	r := rand.New(rand.NewSource(20261209))

	for iter := 0; iter < 50000; iter++ {
		n := 1 + r.Intn(600)
		k := r.Intn(n)
		pair := r.Intn(2) == 0
		kind := r.Intn(5)

		d := make(Float64Data, n)
		for i := range d {
			switch kind {
			case 0: // continuous
				d[i] = r.Float64() * 1000
			case 1: // tiny alphabet, many duplicates
				d[i] = float64(r.Intn(3))
			case 2:
				d[i] = float64(r.Intn(50))
			case 3: // signed continuous
				d[i] = r.NormFloat64()
			case 4: // constant
				d[i] = 7.5
			}
		}

		ref := append(Float64Data(nil), d...)
		sort.Float64s(ref)

		c := append(Float64Data(nil), d...)
		wantPair := pair && k+1 < n
		selectRank(c, k, wantPair)

		if c[k] != ref[k] {
			t.Fatalf("iter=%d n=%d k=%d kind=%d pair=%v: c[k]=%.17g want ref[k]=%.17g",
				iter, n, k, kind, pair, c[k], ref[k])
		}
		if wantPair && c[k+1] != ref[k+1] {
			t.Fatalf("iter=%d n=%d k=%d kind=%d: c[k+1]=%.17g want ref[k+1]=%.17g; c[k]=%.17g ref[k]=%.17g",
				iter, n, k, kind, c[k+1], ref[k+1], c[k], ref[k])
		}
	}
}

// TestSelectRankBoundaryShapes pins the specific shapes that broke the
// previous one-slot extension: the target sits on the narrowed window's
// last slot and the next rank lives in the unsorted upper region.
func TestSelectRankBoundaryShapes(t *testing.T) {
	cases := []struct {
		name string
		d    []float64
		k    int
	}{
		{"duplicate-groups-256", func() []float64 {
			d := make([]float64, 256)
			for i := range d {
				if i%2 == 0 {
					d[i] = -1
				} else {
					d[i] = 1
				}
			}
			return d
		}(), 127},
		{"integer-blocks-100-k71", []float64{
			0, 3, 2, 4, 2, 2, 2, 2, 0, 3, 3, 0, 2, 4, 0, 3, 4, 3, 1, 0,
			4, 2, 4, 2, 3, 0, 0, 4, 0, 0, 2, 1, 1, 1, 0, 4, 3, 1, 0, 2,
			4, 2, 4, 1, 2, 2, 2, 1, 3, 1, 2, 4, 4, 2, 0, 4, 4, 4, 2, 3,
			3, 3, 0, 2, 4, 2, 1, 0, 2, 0, 2, 1, 3, 1, 4, 1, 2, 4, 1, 1,
			0, 0, 1, 3, 3, 2, 1, 4, 1, 3, 4, 2, 3, 1, 1, 2, 2, 1, 4, 3,
		}, 71},
		{"all-equal-300", make([]float64, 300), 149},
		{"sorted-257", func() []float64 {
			d := make([]float64, 257)
			for i := range d {
				d[i] = float64(i)
			}
			return d
		}(), 255},
		{"reverse-300", func() []float64 {
			d := make([]float64, 300)
			for i := range d {
				d[i] = float64(300 - i)
			}
			return d
		}(), 150},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			ref := append([]float64(nil), tc.d...)
			sort.Float64s(ref)
			c := Float64Data(append([]float64(nil), tc.d...))
			selectRank(c, tc.k, true)
			if c[tc.k] != ref[tc.k] {
				t.Errorf("c[k]=%v want %v", c[tc.k], ref[tc.k])
			}
			if tc.k+1 < len(c) && c[tc.k+1] != ref[tc.k+1] {
				t.Errorf("c[k+1]=%v want %v (k=%d)", c[tc.k+1], ref[tc.k+1], tc.k)
			}
		})
	}
}

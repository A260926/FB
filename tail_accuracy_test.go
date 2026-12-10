package tdigest

import (
	"math"
	"math/rand"
	"sort"
	"testing"
)

// TestTailQuantileRankBands mirrors the gateway acceptance criterion:
// after a few million (here one million) latency samples, the rank of
// each estimated quantile when put back into the full sample set must
// deviate from the requested quantile by at most one tenth of the tail
// probability for the extreme percentiles and by 0.2 percentage points
// for p50/p90/p99.
//
// The generator is the same lognormal-with-slow-tail stream used by
// cmd/latencyreplay (seed 1), so the test is deterministic.
func TestTailQuantileRankBands(t *testing.T) {
	const n = 1_000_000

	r := rand.New(rand.NewSource(1))
	data := make([]float64, n)
	for i := range data {
		// milliseconds, lognormal body with a slow tail
		data[i] = math.Exp(3 + 1.3*r.NormFloat64())
	}

	digest, err := New(LocalRandomNumberGenerator(1))
	if err != nil {
		t.Fatal(err)
	}
	for _, v := range data {
		if err := digest.Add(v); err != nil {
			t.Fatal(err)
		}
	}

	sorted := append([]float64(nil), data...)
	sort.Float64s(sorted)

	cases := []struct {
		q   float64
		tol float64
	}{
		{0.5, 0.002},
		{0.9, 0.002},
		{0.99, 0.002},
		{0.999, (1 - 0.999) / 10},
		{0.9999, (1 - 0.9999) / 10},
		{0.99999, (1 - 0.99999) / 10},
	}

	for _, c := range cases {
		est := digest.Quantile(c.q)
		rank := float64(sort.SearchFloat64s(sorted, est)) / float64(n)
		if math.Abs(rank-c.q) > c.tol {
			t.Errorf("q=%.5f estimate=%.3f rank=%.7f deviates %.2e > tolerance %.0e (centroids=%d)",
				c.q, est, rank, math.Abs(rank-c.q), c.tol, digest.summary.Len())
		}
	}
}

// TestPerRouteDigestMemoryShape guards the memory fix: thousands of
// short-lived route digests with a few dozen samples each must stay
// compact. The eager cap-1000 backing arrays plus the heavy math/rand
// source used to cost about 22 KiB per route.
func TestPerRouteDigestMemoryShape(t *testing.T) {
	const routes = 2000
	rs := make([]*TDigest, routes)
	for i := range rs {
		d, err := New(LocalRandomNumberGenerator(int64(i)))
		if err != nil {
			t.Fatal(err)
		}
		k := 5 + (i % 60)
		for j := 0; j < k; j++ {
			if err := d.Add(math.Exp(3 + 1.3*float64((i+j)%97)/97)); err != nil {
				t.Fatal(err)
			}
		}
		rs[i] = d
	}
	for i, d := range rs {
		if d.summary.Len() > 64 {
			t.Fatalf("route %d holds %d centroids, expected a compact small digest", i, d.summary.Len())
		}
		if cap(d.summary.means) > 128 || cap(d.summary.counts) > 128 {
			t.Fatalf("route %d backing capacity too large: %d/%d", i, cap(d.summary.means), cap(d.summary.counts))
		}
	}
}

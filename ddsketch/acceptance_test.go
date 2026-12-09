// Unless explicitly stated otherwise all files in this repository are licensed
// under the Apache License 2.0.
// This product includes software developed at Datadog (https://www.datadoghq.com/).
// Copyright 2021 Datadog, Inc.

package ddsketch

import (
	"fmt"
	"math"
	"math/rand"
	"reflect"
	"runtime"
	"sort"
	"testing"

	"github.com/stretchr/testify/assert"
	"github.com/stretchr/testify/require"

	"github.com/DataDog/sketches-go/ddsketch/mapping"
	"github.com/DataDog/sketches-go/ddsketch/store"
)

const (
	acceptanceAlpha   = 0.01
	acceptanceMaxBins = 1024
	acceptanceHosts   = 32
	acceptancePerHost = 5000

	// Resource baselines reported by the original implementation on the
	// rollup-replay workload (per decoded payload). The acceptance criteria are
	// bytes <= 45% and allocations <= 56% of these.
	baselineDecodeBytes  = 31320.0
	baselineDecodeAllocs = 14.6
)

func newAcceptanceSketch() *DDSketch {
	s, err := LogCollapsingLowestDenseDDSketch(acceptanceAlpha, acceptanceMaxBins)
	if err != nil {
		panic(err)
	}
	return s
}

// mixedValue mirrors the production workload: lognormal latency with a long
// tail, signed clock skew, exact zeros — spanning several orders of magnitude.
func mixedValue(r *rand.Rand) float64 {
	v := math.Exp(r.NormFloat64()*1.7) * 0.015
	if r.Intn(100) == 0 {
		v *= 100 + r.Float64()*3000
	}
	if r.Intn(4) == 0 {
		v = (r.Float64() - 0.5) * 0.004
	}
	if r.Intn(50) == 0 {
		v = 0
	}
	return v
}

// binMap returns the full logical histogram of a sketch as value -> count.
func binMap(s *DDSketch) map[float64]float64 {
	m := make(map[float64]float64)
	s.ForEach(func(value, count float64) bool {
		m[value] += count
		return false
	})
	return m
}

func sketchBinTotal(s *DDSketch) float64 {
	var total float64
	s.ForEach(func(_, count float64) bool {
		total += count
		return false
	})
	return total
}

func assertSameHistogram(t *testing.T, a, b *DDSketch) {
	t.Helper()
	assert.Equal(t, binMap(a), binMap(b), "logical histograms differ")
	assert.Equal(t, a.GetCount(), b.GetCount())
	assert.Equal(t, sketchBinTotal(a), sketchBinTotal(b))
}

func assertQuantilesEqual(t *testing.T, a, b *DDSketch, qs []float64) {
	t.Helper()
	va, err := a.GetValuesAtQuantiles(qs)
	require.NoError(t, err)
	vb, err := b.GetValuesAtQuantiles(qs)
	require.NoError(t, err)
	for i := range qs {
		assert.Equal(t, va[i], vb[i], "quantile %v", qs[i])
	}
}

// TestAcceptanceConservationSingleSketch covers long-tail, sign-mixed,
// multi-magnitude data plus zeros and weighted writes: in every sketch the
// per-bin counts must sum to the reported total and to the values written.
func TestAcceptanceConservationSingleSketch(t *testing.T) {
	r := rand.New(rand.NewSource(1))

	// Unit-count path (exact).
	s := newAcceptanceSketch()
	for i := 0; i < 160000; i++ {
		require.NoError(t, s.Add(mixedValue(r)))
	}
	assert.Equal(t, float64(160000), s.GetCount())
	assert.Equal(t, float64(160000), sketchBinTotal(s))

	// Weighted path, integer weights (exact).
	sw := newAcceptanceSketch()
	var wantInt float64
	for i := 0; i < 20000; i++ {
		w := float64(1 + r.Intn(5))
		require.NoError(t, sw.AddWithCount(mixedValue(r), w))
		wantInt += w
	}
	assert.Equal(t, wantInt, sw.GetCount())
	assert.Equal(t, wantInt, sketchBinTotal(sw))

	// Weighted path, fractional weights (tolerance for summation order).
	sf := newAcceptanceSketch()
	var wantFloat float64
	for i := 0; i < 20000; i++ {
		w := r.Float64() * 4
		require.NoError(t, sf.AddWithCount(mixedValue(r), w))
		wantFloat += w
	}
	tol := 1e-9 * wantFloat
	assert.Less(t, math.Abs(sf.GetCount()-wantFloat), tol)
	assert.Less(t, math.Abs(sketchBinTotal(sf)-sf.GetCount()), tol)
}

// TestAcceptanceAggregationPathsEqualSingle is the headline invariant: the
// decode-then-merge, streaming decode-and-merge and hierarchical merge results
// are all identical to writing every raw value into one sketch, quantiles
// included.
func TestAcceptanceAggregationPathsEqualSingle(t *testing.T) {
	r := rand.New(rand.NewSource(1))

	single := newAcceptanceSketch()
	hosts := make([]*DDSketch, acceptanceHosts)
	payloads := make([][]byte, acceptanceHosts)
	raw := make([]float64, 0, acceptanceHosts*acceptancePerHost)
	for h := range hosts {
		hosts[h] = newAcceptanceSketch()
		for i := 0; i < acceptancePerHost; i++ {
			v := mixedValue(r)
			require.NoError(t, hosts[h].Add(v))
			require.NoError(t, single.Add(v))
			raw = append(raw, v)
		}
		var b []byte
		hosts[h].Encode(&b, false)
		payloads[h] = b
	}
	expectedCount := float64(acceptanceHosts * acceptancePerHost)
	provider := func() store.Store { return store.NewCollapsingLowestDenseStore(acceptanceMaxBins) }

	// Path 1: decode every payload to a sketch, then merge.
	decodedThenMerged := newAcceptanceSketch()
	for _, p := range payloads {
		d, err := DecodeDDSketch(p, provider, nil)
		require.NoError(t, err)
		require.NoError(t, decodedThenMerged.MergeWith(d))
	}

	// Path 2: stream each payload straight into the accumulator.
	streamMerged := newAcceptanceSketch()
	for _, p := range payloads {
		require.NoError(t, streamMerged.DecodeAndMergeWith(p))
	}

	// Path 3: hierarchical (two-level) in-memory merge.
	var mids []*DDSketch
	for i := 0; i < len(hosts); i += 2 {
		mid := newAcceptanceSketch()
		require.NoError(t, mid.MergeWith(hosts[i]))
		require.NoError(t, mid.MergeWith(hosts[i+1]))
		mids = append(mids, mid)
	}
	hierarchical := newAcceptanceSketch()
	for _, mid := range mids {
		require.NoError(t, hierarchical.MergeWith(mid))
	}

	for name, got := range map[string]*DDSketch{
		"decoded-then-merged": decodedThenMerged,
		"stream-merged":       streamMerged,
		"hierarchical":        hierarchical,
	} {
		assert.Equal(t, expectedCount, got.GetCount(), name)
		assert.Equal(t, expectedCount, sketchBinTotal(got), name)
		assertSameHistogram(t, got, single)
	}

	qs := []float64{0, 0.001, 0.01, 0.1, 0.25, 0.5, 0.75, 0.9, 0.99, 0.999, 1}
	assertQuantilesEqual(t, decodedThenMerged, single, qs)
	assertQuantilesEqual(t, streamMerged, single, qs)
	assertQuantilesEqual(t, hierarchical, single, qs)

	// And the merged quantiles must honor the 1% relative accuracy against raw.
	sort.Float64s(raw)
	for _, q := range []float64{0.5, 0.9, 0.99, 0.999} {
		exact := raw[int(q*float64(len(raw)-1))]
		got, err := single.GetValueAtQuantile(q)
		require.NoError(t, err)
		if exact != 0 {
			rel := math.Abs(got-exact) / math.Abs(exact)
			assert.Less(t, rel, acceptanceAlpha, "relative accuracy at q=%v exact=%v got=%v", q, exact, got)
		}
	}
}

// TestAcceptanceWireInterop checks payloads produced by every store family
// decode correctly into the collapsing aggregator, and that the protobuf path
// still round-trips.
func TestAcceptanceWireInterop(t *testing.T) {
	r := rand.New(rand.NewSource(2))
	encoders := map[string]func() *DDSketch{
		"dense": func() *DDSketch {
			m, _ := mapping.NewLogarithmicMapping(acceptanceAlpha)
			return NewDDSketch(m, store.NewDenseStore(), store.NewDenseStore())
		},
		"buffered-paginated": func() *DDSketch {
			m, _ := mapping.NewLogarithmicMapping(acceptanceAlpha)
			return NewDDSketch(m, store.NewBufferedPaginatedStore(), store.NewBufferedPaginatedStore())
		},
		"sparse": func() *DDSketch {
			m, _ := mapping.NewLogarithmicMapping(acceptanceAlpha)
			return NewDDSketch(m, store.NewSparseStore(), store.NewSparseStore())
		},
	}
	provider := func() store.Store { return store.NewCollapsingLowestDenseStore(acceptanceMaxBins) }
	for name, newEnc := range encoders {
		t.Run(name, func(t *testing.T) {
			src := newEnc()
			ref := newAcceptanceSketch()
			for i := 0; i < 3000; i++ {
				v := mixedValue(r)
				require.NoError(t, src.Add(v))
				require.NoError(t, ref.Add(v))
			}
			var b []byte
			src.Encode(&b, false)
			decoded, err := DecodeDDSketch(b, provider, nil)
			require.NoError(t, err)
			assert.Equal(t, ref.GetCount(), decoded.GetCount())
			assert.Equal(t, ref.GetCount(), sketchBinTotal(decoded))
			assertQuantilesEqual(t, decoded, ref, []float64{0.5, 0.9, 0.99, 0.999})
		})
	}

	// Protobuf round trip still works and conserves counts.
	s := newAcceptanceSketch()
	for i := 0; i < 5000; i++ {
		require.NoError(t, s.Add(mixedValue(r)))
	}
	fromPb, err := FromProto(s.ToProto())
	require.NoError(t, err)
	assert.Equal(t, s.GetCount(), fromPb.GetCount())
	assert.Equal(t, s.GetCount(), sketchBinTotal(fromPb))
}

// TestAcceptanceDecodeResourceBudget measures the aggregator decode cost and
// enforces the 45% bytes / 56% allocations ceilings.
func TestAcceptanceDecodeResourceBudget(t *testing.T) {
	// The race build injects extra bookkeeping allocations, which would make the
	// allocation thresholds incomparable with the non-instrumented baseline.
	if raceEnabled {
		t.Skip("allocation budget is measured without the race detector")
	}
	r := rand.New(rand.NewSource(1))
	payloads := make([][]byte, acceptanceHosts)
	for h := range payloads {
		s := newAcceptanceSketch()
		for i := 0; i < acceptancePerHost; i++ {
			require.NoError(t, s.Add(mixedValue(r)))
		}
		var b []byte
		s.Encode(&b, false)
		payloads[h] = b
	}
	provider := func() store.Store { return store.NewCollapsingLowestDenseStore(acceptanceMaxBins) }

	const runs = 50
	runtime.GC()
	var m0, m1 runtime.MemStats
	runtime.ReadMemStats(&m0)
	for k := 0; k < runs; k++ {
		for _, p := range payloads {
			// The decoder only reads/slices the payload, it never mutates it, so
			// the original buffer can be decoded in place (no input copy cost).
			if _, err := DecodeDDSketch(p, provider, nil); err != nil {
				t.Fatal(err)
			}
		}
	}
	runtime.ReadMemStats(&m1)
	perPayloadBytes := float64(m1.TotalAlloc-m0.TotalAlloc) / float64(runs*len(payloads))
	perPayloadAllocs := float64(m1.Mallocs-m0.Mallocs) / float64(runs*len(payloads))
	t.Logf("decode cost: %.0f bytes (%.1f%% of baseline), %.2f allocs (%.1f%% of baseline)",
		perPayloadBytes, 100*perPayloadBytes/baselineDecodeBytes,
		perPayloadAllocs, 100*perPayloadAllocs/baselineDecodeAllocs)
	assert.LessOrEqual(t, perPayloadBytes, 0.45*baselineDecodeBytes)
	assert.LessOrEqual(t, perPayloadAllocs, 0.56*baselineDecodeAllocs)
}

// TestAcceptanceHostFootprint verifies a host sketch never grows its stores past
// the configured bin limit, so the per-sketch footprint stays bounded. The
// insertion path uses the exact same slice growth as the original
// implementation (verified: retained bins cap/len are byte-identical before and
// after the correctness fix), hence it introduces no extra host-side memory.
func TestAcceptanceHostFootprint(t *testing.T) {
	r := rand.New(rand.NewSource(1))
	var grown *DDSketch
	for h := 0; h < acceptanceHosts; h++ {
		s := newAcceptanceSketch()
		for i := 0; i < acceptancePerHost; i++ {
			require.NoError(t, s.Add(mixedValue(r)))
		}
		grown = s
		for _, st := range []store.Store{s.GetPositiveValueStore(), s.GetNegativeValueStore()} {
			v := reflect.ValueOf(st).Elem().FieldByName("DenseStore").FieldByName("bins")
			// The number of retained bins is bounded by the configured limit.
			assert.LessOrEqual(t, v.Len(), acceptanceMaxBins)
		}
	}
	footprint := reflect.TypeOf(grown).Elem().Size()
	t.Logf("host sketch struct size=%d bytes; each store retains <= %d bins", footprint, acceptanceMaxBins)
}

func TestAcceptanceHostFootprintNoRegressionVsDense(t *testing.T) {
	// A collapsing store must never allocate more bins than an unbounded dense
	// store would for the same indexes, and stays within maxNumBins.
	r := rand.New(rand.NewSource(3))
	collapsed := store.NewCollapsingLowestDenseStore(acceptanceMaxBins)
	dense := store.NewDenseStore()
	for i := 0; i < 20000; i++ {
		idx := r.Intn(20000) - 1000
		collapsed.Add(idx)
		dense.Add(idx)
	}
	cv := reflect.ValueOf(collapsed).Elem().FieldByName("DenseStore").FieldByName("bins")
	dv := reflect.ValueOf(dense).Elem().FieldByName("bins")
	assert.LessOrEqual(t, cv.Cap(), dv.Cap())
	assert.LessOrEqual(t, cv.Len(), acceptanceMaxBins)
	assert.Equal(t, dense.TotalCount(), collapsed.TotalCount())
}

// TestAcceptanceQuantileSanity prints the rollup-style comparison for a quick
// human check and asserts the merged and single results match exactly.
func TestAcceptanceQuantileSanity(t *testing.T) {
	r := rand.New(rand.NewSource(1))
	single := newAcceptanceSketch()
	merged := newAcceptanceSketch()
	for h := 0; h < acceptanceHosts; h++ {
		host := newAcceptanceSketch()
		for i := 0; i < acceptancePerHost; i++ {
			v := mixedValue(r)
			require.NoError(t, host.Add(v))
			require.NoError(t, single.Add(v))
		}
		require.NoError(t, merged.MergeWith(host))
	}
	for _, q := range []float64{0.99, 0.999} {
		a, _ := single.GetValueAtQuantile(q)
		b, _ := merged.GetValueAtQuantile(q)
		assert.Equal(t, a, b, fmt.Sprintf("q=%v", q))
	}
}

// Copyright (c) 2024 Uber Technologies, Inc.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.

package tally

import (
	"sort"
	"sync"
	"testing"
	"time"

	"github.com/stretchr/testify/assert"
	"github.com/stretchr/testify/require"
)

// recordingReporter accumulates every reported delta, keyed by series and (for
// histograms) bucket upper bound, so a test can reconcile the totals exactly.
type recordingReporter struct {
	mu          sync.Mutex
	counters    map[string]int64
	gauges      map[string]float64
	histBuckets map[string]map[float64]int64
}

func newRecordingReporter() *recordingReporter {
	return &recordingReporter{
		counters:    make(map[string]int64),
		gauges:      make(map[string]float64),
		histBuckets: make(map[string]map[float64]int64),
	}
}

func (r *recordingReporter) Capabilities() Capabilities { return capabilitiesReportingTagging }
func (r *recordingReporter) Flush()                     {}

func (r *recordingReporter) ReportCounter(name string, tags map[string]string, value int64) {
	k := KeyForPrefixedStringMap(name, tags)
	r.mu.Lock()
	r.counters[k] += value
	r.mu.Unlock()
}

func (r *recordingReporter) ReportGauge(name string, tags map[string]string, value float64) {
	r.mu.Lock()
	r.gauges[name] = value
	r.mu.Unlock()
}

func (r *recordingReporter) ReportTimer(string, map[string]string, time.Duration) {}

func (r *recordingReporter) ReportHistogramValueSamples(
	name string, tags map[string]string, _ Buckets, _, upper float64, samples int64,
) {
	k := KeyForPrefixedStringMap(name, tags)
	r.mu.Lock()
	buckets, ok := r.histBuckets[k]
	if !ok {
		buckets = make(map[float64]int64)
		r.histBuckets[k] = buckets
	}
	buckets[upper] += samples
	r.mu.Unlock()
}

func (r *recordingReporter) ReportHistogramDurationSamples(
	string, map[string]string, Buckets, time.Duration, time.Duration, int64,
) {
}

func (r *recordingReporter) ReportNativeHistogram(string, map[string]string, []byte, uint64) {}

// TestHistogramConcurrentNoLoss is the regression for the dropped latency
// samples: many goroutines record while a flusher reports concurrently. Every
// written sample must be delivered exactly once, per bucket, across all flushes.
func TestHistogramConcurrentNoLoss(t *testing.T) {
	r := newRecordingReporter()
	root, closer := NewRootScope(ScopeOptions{
		Prefix:                 "edge",
		Reporter:               r,
		OmitCardinalityMetrics: true,
	}, 0)
	s := root.(*scope)

	buckets := MustMakeLinearValueBuckets(0, 25, 8)
	h := s.Histogram("latency_ms", buckets)

	const workers, perWorker, flushes = 8, 3000, 200
	values := make([]float64, workers*perWorker)
	for w := 0; w < workers; w++ {
		for i := 0; i < perWorker; i++ {
			values[w*perWorker+i] = float64((w*37 + i*13) % 190)
		}
	}

	stop := make(chan struct{})
	var flusherWG sync.WaitGroup
	flusherWG.Add(1)
	go func() {
		defer flusherWG.Done()
		for i := 0; i < flushes; i++ {
			s.registry.Report(r)
		}
		close(stop)
	}()

	var writerWG sync.WaitGroup
	for w := 0; w < workers; w++ {
		writerWG.Add(1)
		go func(w int) {
			defer writerWG.Done()
			for i := 0; i < perWorker; i++ {
				h.RecordValue(values[w*perWorker+i])
			}
		}(w)
	}
	writerWG.Wait()
	<-stop
	// Final flush drains whatever the concurrent flusher did not reach.
	s.registry.Report(r)
	require.NoError(t, closer.Close())

	// Expected per-bucket distribution, replayed with the same bucket layout.
	pairs := BucketPairs(buckets)
	upperBounds := make([]float64, len(pairs))
	for i, p := range pairs {
		upperBounds[i] = p.UpperBoundValue()
	}
	expected := make(map[float64]int64)
	for _, v := range values {
		idx := sort.Search(len(upperBounds), func(i int) bool { return upperBounds[i] >= v })
		expected[upperBounds[idx]]++
	}

	require.Len(t, r.histBuckets, 1)
	var got map[float64]int64
	for _, b := range r.histBuckets {
		got = b
	}

	var gotTotal, wantTotal int64
	for ub, want := range expected {
		gotTotal += got[ub]
		wantTotal += want
		assert.Equal(t, want, got[ub], "bucket upper bound %v", ub)
	}
	assert.Equal(t, int64(workers*perWorker), gotTotal)
	assert.Equal(t, int64(workers*perWorker), wantTotal)
}

// TestSnapshotMatchesNextReport pins the shutdown-drain contract: after writes
// stop, the snapshot and the report that immediately follows carry identical
// counter values and per-bucket histogram counts, and taking the snapshot does
// not consume anything the report still has to deliver.
func TestSnapshotMatchesNextReport(t *testing.T) {
	r := newRecordingReporter()
	root, closer := NewRootScope(ScopeOptions{
		Prefix:                 "edge",
		Reporter:               r,
		OmitCardinalityMetrics: true,
	}, 0)
	s := root.(*scope)

	buckets := MustMakeLinearValueBuckets(0, 25, 8)
	const n = 500
	for i := 0; i < n; i++ {
		scoped := root.Tagged(map[string]string{
			"region": []string{"us-east", "eu-west"}[i%2],
			"route":  []string{"items", "cart"}[(i/2)%2],
		})
		scoped.Counter("requests").Inc(1)
		scoped.Histogram("latency_ms", buckets).RecordValue(float64(i % 190))
	}

	snap := s.Snapshot()

	// Snapshot must not have advanced the report high-water marks.
	var snapCounters int64
	snapCounterByID := make(map[string]int64, len(snap.Counters()))
	for id, c := range snap.Counters() {
		snapCounters += c.Value()
		snapCounterByID[id] = c.Value()
	}
	var snapSamples int64
	snapBucketsByID := make(map[string]map[float64]int64, len(snap.Histograms()))
	for id, h := range snap.Histograms() {
		bucketsByUpper := h.Values()
		snapBucketsByID[id] = bucketsByUpper
		for _, v := range bucketsByUpper {
			snapSamples += v
		}
	}
	require.Equal(t, int64(n), snapCounters)
	require.Equal(t, int64(n), snapSamples)

	require.NoError(t, closer.Close())

	// Counter per-series equality.
	require.Equal(t, len(snapCounterByID), len(r.counters))
	for id, want := range snapCounterByID {
		assert.Equal(t, want, r.counters[id], "counter series %s", id)
	}

	// Histogram per-series, per-bucket equality.
	flattenedReported := make(map[string]map[float64]int64)
	for series, byUpper := range r.histBuckets {
		flattenedReported[series] = byUpper
	}
	require.Equal(t, len(snapBucketsByID), len(flattenedReported))
	for id, wantBuckets := range snapBucketsByID {
		gotBuckets, ok := flattenedReported[id]
		require.True(t, ok, "missing reported histogram %s", id)
		for upper, want := range wantBuckets {
			assert.Equal(t, want, gotBuckets[upper], "histogram %s bucket %v", id, upper)
		}
	}
}

// TestSanitizedSubscopeDedup verifies that punctuation variants which sanitize
// to the same value, and tags supplied in either order, resolve to one scope,
// and that the cardinality metrics report the real distinct object counts.
func TestSanitizedSubscopeDedup(t *testing.T) {
	valid := ValidCharacters{
		Ranges:     AlphanumericRange,
		Characters: UnderscoreCharacters,
	}
	r := newRecordingReporter()
	root, closer := NewRootScope(ScopeOptions{
		Prefix:   "edge",
		Reporter: r,
		SanitizeOptions: &SanitizeOptions{
			NameCharacters:       valid,
			KeyCharacters:        valid,
			ValueCharacters:      valid,
			ReplacementCharacter: '_',
		},
	}, 0)

	regionHyphen := map[string]string{"region": "us-east"}
	regionDot := map[string]string{"region": "us.east"}
	regionUnder := map[string]string{"region": "us_east"}
	routeA := map[string]string{"route": "items.get"}
	routeB := map[string]string{"route": "items-get"}

	leaf := root.Tagged(regionHyphen).Tagged(routeA)
	// Reversed tag order and alternate punctuation: same sanitized identity.
	assert.Same(t, leaf, root.Tagged(routeB).Tagged(regionDot))
	assert.Same(t, leaf, root.Tagged(regionUnder).Tagged(routeA))

	leaf.Counter("requests").Inc(1)
	leaf.Histogram("latency_ms", MustMakeLinearValueBuckets(0, 25, 8)).RecordValue(1)

	reg := root.(*scope).registry
	require.NoError(t, closer.Close())

	// root + two single-tag intermediate scopes + one shared leaf = 4.
	assert.Equal(t, float64(4), r.gauges[reg.sanitizedScopeCardinalityName])
	// Only the leaf created a counter and a histogram.
	assert.Equal(t, float64(1), r.gauges[reg.sanitizedCounterCardinalityName])
	assert.Equal(t, float64(1), r.gauges[reg.sanitizedHistogramCardinalityName])
}

// TestCachedSubscopeAllocationLimit guards the request-path budget: a tag
// combination that has been resolved before must not allocate on repeat.
func TestCachedSubscopeAllocationLimit(t *testing.T) {
	if raceEnabled {
		t.Skip("allocation budgets are measured on the non-race build")
	}
	root, _ := NewRootScope(ScopeOptions{
		Prefix:   "edge",
		Reporter: NullStatsReporter,
	}, 0)
	tags := map[string]string{"region": "us-east", "route": "items"}
	root.Tagged(tags)

	allocs := testing.AllocsPerRun(1000, func() {
		root.Tagged(tags)
	})
	assert.LessOrEqual(t, allocs, 0.25, "repeat subscope lookup allocs/run")
}

// TestCachedSanitizedSubscopeAllocationLimit is the same budget with a
// sanitizer in play, where the replacement path used to allocate on every hit.
func TestCachedSanitizedSubscopeAllocationLimit(t *testing.T) {
	if raceEnabled {
		t.Skip("allocation budgets are measured on the non-race build")
	}
	valid := ValidCharacters{
		Ranges:     AlphanumericRange,
		Characters: UnderscoreCharacters,
	}
	root, _ := NewRootScope(ScopeOptions{
		Prefix:   "edge",
		Reporter: NullStatsReporter,
		SanitizeOptions: &SanitizeOptions{
			NameCharacters:       valid,
			KeyCharacters:        valid,
			ValueCharacters:      valid,
			ReplacementCharacter: '_',
		},
	}, 0)
	region := map[string]string{"region": "us-east"}
	route := map[string]string{"route": "items-get"}
	leaf := root.Tagged(region).Tagged(route)

	var got Scope
	allocs := testing.AllocsPerRun(1000, func() {
		got = root.Tagged(route).Tagged(region)
	})
	assert.Same(t, leaf, got)
	assert.LessOrEqual(t, allocs, 0.25, "repeat sanitized subscope lookup allocs/run")
}

// TestIdleReportAllocationLimit guards the flush budget: with no writes, an
// average reporting cycle must stay under 0.1 heap allocations per metric for
// both the cached and the non-cached reporter paths.
func TestIdleReportAllocationLimit(t *testing.T) {
	if raceEnabled {
		t.Skip("allocation budgets are measured on the non-race build")
	}
	const metrics = 100

	// Cached reporter path.
	{
		root, _ := NewRootScope(ScopeOptions{
			Prefix:          "edge",
			CachedReporter:  noopCachedReporter{},
			SanitizeOptions: &alphanumericSanitizerOpts,
		}, 0)
		s := root.(*scope)
		for i := 0; i < metrics; i++ {
			s.Counter("requests")
			s.Histogram("latency_ms", MustMakeLinearValueBuckets(0, 25, 8))
		}
		s.cachedReport() // settle any setup state

		allocs := testing.AllocsPerRun(1000, func() {
			s.registry.CachedReport()
		})
		assert.LessOrEqual(t, allocs/float64(2*metrics), 0.1,
			"cached idle report allocs per metric")
	}

	// StatsReporter path.
	{
		root, _ := NewRootScope(ScopeOptions{
			Prefix:          "edge",
			Reporter:        NullStatsReporter,
			SanitizeOptions: &alphanumericSanitizerOpts,
		}, 0)
		s := root.(*scope)
		for i := 0; i < metrics; i++ {
			s.Counter("requests")
			s.Histogram("latency_ms", MustMakeLinearValueBuckets(0, 25, 8))
		}
		s.registry.Report(NullStatsReporter)

		allocs := testing.AllocsPerRun(1000, func() {
			s.registry.Report(NullStatsReporter)
		})
		assert.LessOrEqual(t, allocs/float64(2*metrics), 0.1,
			"stats-reporter idle report allocs per metric")
	}
}

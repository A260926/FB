package boom

import (
	"bytes"
	"encoding/gob"
	"hash"
	"hash/fnv"
	"strconv"
	"testing"
)

// Regression tests for the Scalable Bloom Filter dedup incident: a small
// capacity hint combined with a long event stream drove the measured
// false-positive rate to ~98% (target 1%), memory per event grew without
// bound, queries fanned out to hundreds of hash calls, and extreme
// configurations panicked.

// countingHash64 wraps a hash.Hash64 and counts Sum64 invocations.
type countingHash64 struct {
	hash.Hash64
	calls *int
}

func (c countingHash64) Sum64() uint64 {
	*c.calls++
	return c.Hash64.Sum64()
}

func scalableTestID(i int) []byte { return []byte("evt-" + strconv.Itoa(i)) }

func measureFalsePositiveRate(f *ScalableBloomFilter, probes, offset int) float64 {
	hits := 0
	for j := 0; j < probes; j++ {
		if f.Test(scalableTestID(offset + j)) {
			hits++
		}
	}
	return float64(hits) / float64(probes)
}

// The measured false-positive rate must stay at or below the configured
// target for every production configuration, no matter how long the stream
// runs, and memory must stay proportional to the stream length.
func TestScalableBloomFalsePositiveRateBound(t *testing.T) {
	var configs []struct {
		name string
		new  func(fp float64) *ScalableBloomFilter
		fp   float64
	}
	for _, fp := range []float64{0.01, 0.001} {
		for _, r := range []float64{0.7, 0.8, 0.9} {
			fp, r := fp, r
			configs = append(configs, struct {
				name string
				new  func(fp float64) *ScalableBloomFilter
				fp   float64
			}{
				name: "hint=64",
				new:  func(float64) *ScalableBloomFilter { return NewScalableBloomFilter(64, fp, r) },
				fp:   fp,
			})
		}
		configs = append(configs, struct {
			name string
			new  func(fp float64) *ScalableBloomFilter
			fp   float64
		}{
			name: "default",
			new:  func(float64) *ScalableBloomFilter { return NewDefaultScalableBloomFilter(fp) },
			fp:   fp,
		})
	}
	for _, n := range []int{50000, 100000, 300000} {
		for _, cfg := range configs {
			f := cfg.new(cfg.fp)
			for i := 0; i < n; i++ {
				f.Add(scalableTestID(i))
			}
			if rate := measureFalsePositiveRate(f, 100000, 10000000); rate > cfg.fp {
				t.Errorf("%s fp=%.3f n=%d: false-positive rate %f exceeds target %f", cfg.name, cfg.fp, n, rate, cfg.fp)
			}
			if bpi := float64(f.Capacity()) / float64(n); bpi > 32 {
				t.Errorf("%s fp=%.3f n=%d: %f bits/item exceeds 32", cfg.name, cfg.fp, n, bpi)
			}
		}
	}
}

// Thousands of tenants each storing only tens of events must average no more
// than 200 bits of filter capacity per event.
func TestScalableBloomSmallTenants(t *testing.T) {
	for _, fp := range []float64{0.01, 0.001} {
		var totalBits, totalItems int
		for tenant := 0; tenant < 2000; tenant++ {
			f := NewScalableBloomFilter(64, fp, 0.8)
			items := 10 + tenant%50 // 10..59 events per tenant
			for i := 0; i < items; i++ {
				f.Add(scalableTestID(tenant*1000 + i))
			}
			totalBits += int(f.Capacity())
			totalItems += items
		}
		if avg := float64(totalBits) / float64(totalItems); avg > 200 {
			t.Errorf("fp=%.3f: %f bits/item across small tenants exceeds 200", fp, avg)
		}
	}
}

// Every membership operation must evaluate the (potentially expensive,
// keyed) hash function at most twice per call, regardless of how many
// sub-filters the series has grown.
func TestScalableBloomHashCalls(t *testing.T) {
	f := NewScalableBloomFilter(64, 0.01, 0.8)
	calls := 0
	f.SetHash(countingHash64{Hash64: fnv.New64a(), calls: &calls})
	for i := 0; i < 100000; i++ {
		f.Add(scalableTestID(i))
	}
	if len(f.filters) < 2 {
		t.Fatalf("expected the series to have grown, got %d filter(s)", len(f.filters))
	}

	calls = 0
	f.Test(scalableTestID(1))
	if calls > 2 {
		t.Errorf("Test used %d hash calls, want <= 2", calls)
	}

	calls = 0
	f.TestAndAdd(scalableTestID(200000))
	if calls > 2 {
		t.Errorf("TestAndAdd used %d hash calls, want <= 2", calls)
	}

	calls = 0
	f.Add(scalableTestID(200001))
	if calls > 2 {
		t.Errorf("Add used %d hash calls, want <= 2", calls)
	}
}

// Extreme configurations (tiny hint, aggressive tightening, very strict
// target) must not panic or lose items on long streams.
func TestScalableBloomExtremeParams(t *testing.T) {
	f := NewScalableBloomFilter(1, 0.000001, 0.5)
	for i := 0; i < 50000; i++ {
		f.Add(scalableTestID(i))
	}
	for i := 0; i < 50000; i++ {
		if !f.Test(scalableTestID(i)) {
			t.Fatalf("inserted item %d reported as not a member", i)
		}
	}
}

// Inserted items must always be found (no false negatives), even after the
// series has grown through many generations.
func TestScalableBloomNoFalseNegatives(t *testing.T) {
	f := NewScalableBloomFilter(64, 0.01, 0.8)
	for i := 0; i < 300000; i++ {
		f.Add(scalableTestID(i))
	}
	for i := 0; i < 300000; i++ {
		if !f.Test(scalableTestID(i)) {
			t.Fatalf("inserted item %d reported as not a member", i)
		}
	}
}

// A serialized and restored filter must answer queries identically to the
// original and must accept further inserts.
func TestScalableBloomRoundTripContinue(t *testing.T) {
	f := NewScalableBloomFilter(64, 0.01, 0.8)
	for i := 0; i < 100000; i++ {
		f.Add(scalableTestID(i))
	}

	var buf bytes.Buffer
	if _, err := f.WriteTo(&buf); err != nil {
		t.Fatal(err)
	}
	g := NewScalableBloomFilter(1, 0.5, 0.5)
	if _, err := g.ReadFrom(&buf); err != nil {
		t.Fatal(err)
	}

	for _, q := range []int{0, 1, 50000, 99999} {
		if !g.Test(scalableTestID(q)) {
			t.Errorf("restored filter lost member %d", q)
		}
	}
	for j := 0; j < 10000; j++ {
		if f.Test(scalableTestID(10000000+j)) != g.Test(scalableTestID(10000000+j)) {
			t.Fatalf("restored filter disagrees with original on probe %d", j)
		}
	}

	// Keep inserting into the restored filter; old and new members are found.
	for i := 100000; i < 120000; i++ {
		g.Add(scalableTestID(i))
	}
	for i := 0; i < 120000; i += 1000 {
		if !g.Test(scalableTestID(i)) {
			t.Errorf("restored filter lost member %d after further inserts", i)
		}
	}

	// Same for gob.
	var gbuf bytes.Buffer
	if err := gob.NewEncoder(&gbuf).Encode(f); err != nil {
		t.Fatal(err)
	}
	h := NewScalableBloomFilter(1, 0.5, 0.5)
	if err := gob.NewDecoder(&gbuf).Decode(h); err != nil {
		t.Fatal(err)
	}
	for j := 0; j < 10000; j++ {
		if f.Test(scalableTestID(10000000+j)) != h.Test(scalableTestID(10000000+j)) {
			t.Fatalf("gob-restored filter disagrees with original on probe %d", j)
		}
	}
}

// A hash function installed with SetHash must be the one used for lookups,
// including on filters added to the series later.
func TestScalableBloomSetHashUsed(t *testing.T) {
	f := NewScalableBloomFilter(64, 0.01, 0.8)
	calls := 0
	f.SetHash(countingHash64{Hash64: fnv.New64a(), calls: &calls})
	for i := 0; i < 100000; i++ {
		f.Add(scalableTestID(i))
	}
	before := calls
	for i := 0; i < 100000; i++ {
		if !f.Test(scalableTestID(i)) {
			t.Fatalf("inserted item %d reported as not a member with custom hash", i)
		}
	}
	if calls <= before {
		t.Error("custom hash was not used for lookups")
	}
}

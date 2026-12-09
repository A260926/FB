package boom

import (
	"bytes"
	"encoding/gob"
	"fmt"
	"hash"
	"hash/fnv"
	"runtime"
	"strconv"
	"testing"
)

// countingHash wraps a hash.Hash64 and counts how many times it is invoked
// (one invocation = one Write+Sum64 pair, i.e. one hashed element).
type countingHash struct {
	hash.Hash64
	calls *int
}

func (c *countingHash) Write(p []byte) (int, error) {
	*c.calls++
	return c.Hash64.Write(p)
}

func newCountingHash(counter *int) hash.Hash64 {
	return &countingHash{Hash64: fnv.New64(), calls: counter}
}

func ids(prefix string, i int) []byte {
	return []byte(prefix + strconv.Itoa(i))
}

// Ensures the observed false-positive rate stays within the configured
// target across the supported configuration range, for streams from tens of
// thousands to hundreds of thousands of elements.
func TestVerifyScalableFpRate(t *testing.T) {
	for _, fp := range []float64{0.01, 0.001} {
		for _, r := range []float64{0.7, 0.8, 0.9} {
			for _, hint := range []uint{64, 1000, 10000} {
				for _, n := range []int{50000, 200000} {
					f := NewScalableBloomFilter(hint, fp, r)
					for i := 0; i < n; i++ {
						f.Add(ids("evt-", i))
					}
					probes := 100000
					hits := 0
					for j := 0; j < probes; j++ {
						if f.Test(ids("fresh-", j)) {
							hits++
						}
					}
					rate := float64(hits) / float64(probes)
					if rate > fp {
						t.Errorf("fp=%g r=%g hint=%d n=%d: observed fp %.5f exceeds target %g",
							fp, r, hint, n, rate, fp)
					} else {
						t.Logf("fp=%g r=%g hint=%d n=%d: observed %.5f (%.2fx target), bits/item=%.1f",
							fp, r, hint, n, rate, rate/fp, float64(f.Capacity())/float64(n))
					}
				}
			}
		}
	}
}

// Ensures no false negatives and stable TestAndAdd semantics on long streams.
func TestVerifyScalableNoFalseNegatives(t *testing.T) {
	f := NewScalableBloomFilter(64, 0.01, 0.8)
	n := 100000
	positives := 0
	for i := 0; i < n; i++ {
		// TestAndAdd may report a first-time element as a member (that is
		// the false-positive side of the filter), but only within budget.
		if f.TestAndAdd(ids("evt-", i)) {
			positives++
		}
	}
	if rate := float64(positives) / float64(n); rate > 0.01 {
		t.Errorf("first-insert positive rate %.4f exceeds target 0.01", rate)
	}
	for i := 0; i < n; i++ {
		if !f.Test(ids("evt-", i)) {
			t.Fatalf("item %d not found after insert (false negative)", i)
		}
		if !f.TestAndAdd(ids("evt-", i)) {
			t.Fatalf("item %d not reported as member on re-insert", i)
		}
	}
}

// Ensures memory stays bounded: small-hint long streams average <= 32 bits
// per element, and many tiny filters average <= 200 bits per element.
func TestVerifyScalableMemory(t *testing.T) {
	// Long stream, small hint.
	for _, cfg := range []struct {
		fp   float64
		r    float64
		hint uint
		n    int
	}{
		{0.01, 0.8, 64, 60000},
		{0.01, 0.8, 64, 300000},
		{0.01, 0.7, 64, 100000},
		{0.001, 0.8, 64, 100000},
		{0.01, 0.9, 64, 500000},
	} {
		f := NewScalableBloomFilter(cfg.hint, cfg.fp, cfg.r)
		for i := 0; i < cfg.n; i++ {
			f.Add(ids("evt-", i))
		}
		bitsPerItem := float64(f.Capacity()) / float64(cfg.n)
		if bitsPerItem > 32 {
			t.Errorf("fp=%g r=%g hint=%d n=%d: %.1f bits/item exceeds 32",
				cfg.fp, cfg.r, cfg.hint, cfg.n, bitsPerItem)
		} else {
			t.Logf("fp=%g r=%g hint=%d n=%d: %.1f bits/item", cfg.fp, cfg.r, cfg.hint, cfg.n, bitsPerItem)
		}
	}

	// Thousands of small tenants with tens of events each.
	tenants := 3000
	perTenant := 40
	totalBits := 0
	for u := 0; u < tenants; u++ {
		f := NewScalableBloomFilter(64, 0.01, 0.8)
		for i := 0; i < perTenant; i++ {
			f.Add(ids(fmt.Sprintf("t%d-", u), i))
		}
		totalBits += int(f.Capacity())
	}
	avg := float64(totalBits) / float64(tenants*perTenant)
	if avg > 200 {
		t.Errorf("small tenants: %.1f bits/item exceeds 200", avg)
	} else {
		t.Logf("small tenants: %.1f bits/item", avg)
	}
}

// Ensures a single query invokes the custom hash at most twice.
func TestVerifyScalableHashCalls(t *testing.T) {
	var calls int
	f := NewScalableBloomFilter(64, 0.01, 0.8)
	f.SetHash(newCountingHash(&calls))
	for i := 0; i < 100000; i++ {
		f.Add(ids("evt-", i))
	}
	if len(f.filters) < 4 {
		t.Fatalf("expected several filters by now, got %d", len(f.filters))
	}

	calls = 0
	f.Test(ids("fresh-", 1))
	if calls > 2 {
		t.Errorf("Test invoked the hash %d times, want <= 2", calls)
	}

	calls = 0
	f.Add(ids("evt-", 100001))
	if calls > 2 {
		t.Errorf("Add invoked the hash %d times, want <= 2", calls)
	}

	calls = 0
	f.TestAndAdd(ids("fresh-", 2))
	if calls > 2 {
		t.Errorf("TestAndAdd invoked the hash %d times, want <= 2", calls)
	}
	t.Logf("filters=%d calls per Test/Add/TestAndAdd: <= 2", len(f.filters))
}

// Ensures degenerate configurations (tiny hint, low tightening ratio, very
// strict target) do not crash on tens of thousands of inserts.
func TestVerifyScalableNoCrash(t *testing.T) {
	configs := []struct {
		hint uint
		fp   float64
		r    float64
	}{
		{1, 1e-6, 0.5},
		{1, 1e-6, 0.9},
		{64, 1e-6, 0.5},
		{1, 0.01, 0.5},
		{2, 1e-6, 0.5},
	}
	for _, cfg := range configs {
		f := NewScalableBloomFilter(cfg.hint, cfg.fp, cfg.r)
		for i := 0; i < 30000; i++ {
			f.Add(ids("evt-", i))
		}
		// Spot-check membership.
		for i := 0; i < 30000; i += 1000 {
			if !f.Test(ids("evt-", i)) {
				t.Errorf("hint=%d fp=%g r=%g: item %d missing", cfg.hint, cfg.fp, cfg.r, i)
			}
		}
		t.Logf("hint=%d fp=%g r=%g: ok, filters=%d, capacity=%d bits",
			cfg.hint, cfg.fp, cfg.r, len(f.filters), f.Capacity())
	}
}

// Ensures WriteTo/ReadFrom and Gob round-trips preserve query results and
// that a restored filter can keep accepting new elements.
func TestVerifyScalableSerialization(t *testing.T) {
	build := func() *ScalableBloomFilter {
		f := NewScalableBloomFilter(64, 0.01, 0.8)
		for i := 0; i < 50000; i++ {
			f.Add(ids("evt-", i))
		}
		return f
	}

	// Binary round-trip.
	f := build()
	var buf bytes.Buffer
	if _, err := f.WriteTo(&buf); err != nil {
		t.Fatal(err)
	}
	f2 := NewScalableBloomFilter(1, 0.5, 0.5)
	if _, err := f2.ReadFrom(&buf); err != nil {
		t.Fatal(err)
	}

	// Gob round-trip.
	var gbuf bytes.Buffer
	if err := gob.NewEncoder(&gbuf).Encode(f); err != nil {
		t.Fatal(err)
	}
	f3 := NewScalableBloomFilter(1, 0.5, 0.5)
	if err := gob.NewDecoder(&gbuf).Decode(f3); err != nil {
		t.Fatal(err)
	}

	for name, g := range map[string]*ScalableBloomFilter{"binary": f2, "gob": f3} {
		// Members must still be members.
		for i := 0; i < 50000; i += 97 {
			if !g.Test(ids("evt-", i)) {
				t.Fatalf("%s: item %d lost after round-trip", name, i)
			}
		}
		// Non-members must answer exactly like the original filter.
		for j := 0; j < 20000; j += 101 {
			if g.Test(ids("fresh-", j)) != f.Test(ids("fresh-", j)) {
				t.Fatalf("%s: probe %d disagrees with original filter", name, j)
			}
		}
		// The restored filter keeps accepting elements without losing old
		// ones or breaking its error budget.
		for i := 50000; i < 70000; i++ {
			g.Add(ids("evt-", i))
		}
		for i := 0; i < 70000; i += 131 {
			if !g.Test(ids("evt-", i)) {
				t.Fatalf("%s: item %d lost after continued inserts", name, i)
			}
		}
		hits := 0
		for j := 0; j < 50000; j++ {
			if g.Test(ids("fresh-", j)) {
				hits++
			}
		}
		if rate := float64(hits) / 50000; rate > 0.01 {
			t.Errorf("%s: fp rate %.4f exceeds target after continued inserts", name, rate)
		}
	}
}

// Ensures SetHash replaces the hash function used for subsequent operations.
func TestVerifyScalableSetHash(t *testing.T) {
	var calls int
	f := NewScalableBloomFilter(64, 0.01, 0.8)
	f.SetHash(newCountingHash(&calls))
	for i := 0; i < 20000; i++ {
		f.Add(ids("evt-", i))
	}
	if calls == 0 {
		t.Fatal("custom hash was never used")
	}
	for i := 0; i < 20000; i++ {
		if !f.Test(ids("evt-", i)) {
			t.Fatalf("item %d missing with custom hash", i)
		}
	}
	// New filters created after SetHash must keep using the custom hash.
	for i := 20000; i < 120000; i++ {
		f.Add(ids("evt-", i))
	}
	prev := calls
	for i := 0; i < 120000; i++ {
		if !f.Test(ids("evt-", i)) {
			t.Fatalf("item %d missing after filter growth with custom hash", i)
		}
	}
	if calls <= prev {
		t.Fatal("custom hash not used after filter growth")
	}
}

// Measures resident memory per element for many small tenants (informational).
func TestVerifyScalableSmallTenantMemstats(t *testing.T) {
	tenants := 3000
	perTenant := 40
	filters := make([]*ScalableBloomFilter, tenants)
	for u := 0; u < tenants; u++ {
		f := NewScalableBloomFilter(64, 0.01, 0.8)
		for i := 0; i < perTenant; i++ {
			f.Add(ids(fmt.Sprintf("t%d-", u), i))
		}
		filters[u] = f
	}
	runtime.GC()
	var withFilters runtime.MemStats
	runtime.ReadMemStats(&withFilters)
	runtime.KeepAlive(filters)
	filters = nil
	runtime.GC()
	var withoutFilters runtime.MemStats
	runtime.ReadMemStats(&withoutFilters)
	delta := int64(withFilters.HeapAlloc) - int64(withoutFilters.HeapAlloc)
	bitsPerItem := float64(delta) * 8 / float64(tenants*perTenant)
	t.Logf("small tenants resident memory: %.1f bits/item (%d bytes/tenant)",
		bitsPerItem, delta/int64(tenants))
}

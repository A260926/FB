package boom

import (
	"bytes"
	"encoding/gob"
	"hash"
	"strconv"
	"testing"

	"github.com/d4l3k/messagediff"
)

// Ensures that NewDefaultScalableBloomFilter creates a Scalable Bloom Filter
// with hint = 10000 and r = 0.8.
func TestNewDefaultScalableBloomFilter(t *testing.T) {
	f := NewDefaultScalableBloomFilter(0.1)

	if f.fp != 0.1 {
		t.Errorf("Expected 0.1, got %f", f.fp)
	}

	if f.hint != 10000 {
		t.Errorf("Expected 10000, got %d", f.hint)
	}

	if f.r != 0.8 {
		t.Errorf("Expected 0.8, got %f", f.r)
	}
}

// Ensures that Capacity returns the sum of the capacities for the contained
// Bloom filters.
func TestScalableBloomCapacity(t *testing.T) {
	f := NewScalableBloomFilter(1, 0.1, 1)
	f.addFilter()
	f.addFilter()

	if capacity := f.Capacity(); capacity != 15 {
		t.Errorf("Expected 15, got %d", capacity)
	}
}

// Ensures that K returns the number of hash functions used in the first
// Bloom filter. Tightening layers may use more hash functions as their
// per-layer false-positive rate decreases.
func TestScalableBloomK(t *testing.T) {
	f := NewScalableBloomFilter(10, 0.1, 0.8)

	// The first layer targets fp*(1-r) = 0.02, i.e. k = ceil(log2(50)).
	if k := f.K(); k != 6 {
		t.Errorf("Expected 6, got %d", k)
	}
}

// Ensures that FillRatio returns the average fill ratio of the contained
// filters.
func TestScalableFillRatio(t *testing.T) {
	f := NewScalableBloomFilter(100, 0.1, 0.8)
	for i := 0; i < 200; i++ {
		f.Add([]byte(strconv.Itoa(i)))
	}

	if ratio := f.FillRatio(); ratio > 0.5 {
		t.Errorf("Expected less than or equal to 0.5, got %f", ratio)
	}
}

// Ensures that Test, Add, and TestAndAdd behave correctly.
func TestScalableBloomTestAndAdd(t *testing.T) {
	f := NewScalableBloomFilter(1000, 0.01, 0.8)

	// `a` isn't in the filter.
	if f.Test([]byte(`a`)) {
		t.Error("`a` should not be a member")
	}

	if f.Add([]byte(`a`)) != f {
		t.Error("Returned ScalableBloomFilter should be the same instance")
	}

	// `a` is now in the filter.
	if !f.Test([]byte(`a`)) {
		t.Error("`a` should be a member")
	}

	// `a` is still in the filter.
	if !f.TestAndAdd([]byte(`a`)) {
		t.Error("`a` should be a member")
	}

	// `b` is not in the filter.
	if f.TestAndAdd([]byte(`b`)) {
		t.Error("`b` should not be a member")
	}

	// `a` is still in the filter.
	if !f.Test([]byte(`a`)) {
		t.Error("`a` should be a member")
	}

	// `b` is now in the filter.
	if !f.Test([]byte(`b`)) {
		t.Error("`b` should be a member")
	}

	// `c` is not in the filter.
	if f.Test([]byte(`c`)) {
		t.Error("`c` should not be a member")
	}

	for i := 0; i < 10000; i++ {
		f.Add([]byte(strconv.Itoa(i)))
	}

	// `x` should not be a false positive.
	if f.Test([]byte(`x`)) {
		t.Error("`x` should not be a member")
	}
}

// Ensures that Reset removes all Bloom filters and resets the initial one.
func TestScalableBloomReset(t *testing.T) {
	f := NewScalableBloomFilter(10, 0.1, 0.8)
	for i := 0; i < 1000; i++ {
		f.Add([]byte(strconv.Itoa(i)))
	}

	if len(f.filters) < 2 {
		t.Errorf("Expected more than 1 filter, got %d", len(f.filters))
	}

	if f.Reset() != f {
		t.Error("Returned ScalableBloomFilter should be the same instance")
	}

	if len(f.filters) != 1 {
		t.Errorf("Expected 1 filter, got %d", len(f.filters))
	}

	for _, b := range f.filters[0].bits {
		if b != 0 {
			t.Error("Expected all bits to be unset")
		}
	}
}

// Ensures that ScalableBloomFilter can be serialized and deserialized without errors.
func TestScalableBloomGob(t *testing.T) {
	f := NewScalableBloomFilter(10, 0.1, 0.8)
	for i := 0; i < 1000; i++ {
		f.Add([]byte(strconv.Itoa(i)))
	}

	var buf bytes.Buffer
	if err := gob.NewEncoder(&buf).Encode(f); err != nil {
		t.Error(err)
	}

	f2 := NewScalableBloomFilter(10, 0.1, 0.8)
	if err := gob.NewDecoder(&buf).Decode(f2); err != nil {
		t.Error(err)
	}

	if diff, equal := messagediff.PrettyDiff(f, f2); !equal {
		t.Errorf("ScalableBoomFilter Gob Encode and Decode = %+v; not %+v\n%s", f2, f, diff)
	}
}

func BenchmarkScalableBloomAdd(b *testing.B) {
	b.StopTimer()
	f := NewScalableBloomFilter(100000, 0.1, 0.8)
	data := make([][]byte, b.N)
	for i := 0; i < b.N; i++ {
		data[i] = []byte(strconv.Itoa(i))
	}
	b.StartTimer()

	for n := 0; n < b.N; n++ {
		f.Add(data[n])
	}
}

func BenchmarkScalableBloomTest(b *testing.B) {
	b.StopTimer()
	f := NewScalableBloomFilter(100000, 0.1, 0.8)
	data := make([][]byte, b.N)
	for i := 0; i < b.N; i++ {
		data[i] = []byte(strconv.Itoa(i))
	}
	b.StartTimer()

	for n := 0; n < b.N; n++ {
		f.Test(data[n])
	}
}

func BenchmarkScalableBloomTestAndAdd(b *testing.B) {
	b.StopTimer()
	f := NewScalableBloomFilter(100000, 0.1, 0.8)
	data := make([][]byte, b.N)
	for i := 0; i < b.N; i++ {
		data[i] = []byte(strconv.Itoa(i))
	}
	b.StartTimer()

	for n := 0; n < b.N; n++ {
		f.TestAndAdd(data[n])
	}
}

// countingHash64 computes FNV-1a digests while counting Sum64 invocations, so
// tests can assert how many times the configured (potentially expensive) hash
// is evaluated per operation.
type countingHash64 struct {
	buf   []byte
	calls int
}

func (c *countingHash64) Write(p []byte) (int, error) {
	c.buf = append(c.buf, p...)
	return len(p), nil
}
func (c *countingHash64) Sum(b []byte) []byte { return append(b, c.buf...) }
func (c *countingHash64) Reset()              { c.buf = c.buf[:0] }
func (c *countingHash64) Size() int           { return 8 }
func (c *countingHash64) BlockSize() int      { return 1 }
func (c *countingHash64) Sum64() uint64 {
	c.calls++
	sum := hash64DefaultFnv(c.buf, nil)
	c.buf = c.buf[:0]
	return sum
}

var _ hash.Hash64 = (*countingHash64)(nil)

// keyedHash64 is a deterministic custom hash distinct from the package
// default, used to verify SetHash survives a serialization round trip.
type keyedHash64 struct {
	key uint64
	buf []byte
}

func (h *keyedHash64) Write(p []byte) (int, error) {
	h.buf = append(h.buf, p...)
	return len(p), nil
}
func (h *keyedHash64) Sum(b []byte) []byte { return append(b, h.buf...) }
func (h *keyedHash64) Reset()              { h.buf = h.buf[:0] }
func (h *keyedHash64) Size() int           { return 8 }
func (h *keyedHash64) BlockSize() int      { return 1 }
func (h *keyedHash64) Sum64() uint64 {
	sum := h.key
	for _, c := range h.buf {
		sum ^= uint64(c)
		sum *= prime64
	}
	h.buf = h.buf[:0]
	return sum
}

var _ hash.Hash64 = (*keyedHash64)(nil)

// Ensures the observed false-positive rate never exceeds the construction
// target across the production configuration range, with zero false
// negatives.
func TestScalableBloomFalsePositiveBound(t *testing.T) {
	id := func(i int) []byte { return []byte("evt-" + strconv.Itoa(i)) }
	const (
		inserted = 80000
		probes   = 40000
	)
	for _, fp := range []float64{0.001, 0.01} {
		for _, r := range []float64{0.7, 0.8, 0.9} {
			for _, hint := range []uint{64, 10000} {
				f := NewScalableBloomFilter(hint, fp, r)
				for i := 0; i < inserted; i++ {
					f.Add(id(i))
				}
				for i := 0; i < inserted; i++ {
					if !f.Test(id(i)) {
						t.Fatalf("fp=%g r=%g hint=%d: false negative at %d", fp, r, hint, i)
					}
				}
				hits := 0
				for j := 0; j < probes; j++ {
					if f.Test(id(70000000 + j)) {
						hits++
					}
				}
				observed := float64(hits) / probes
				// Sampling headroom: a correct filter lands near the target,
				// while the defective behavior exceeded it by multiples.
				if observed > 2*fp {
					t.Errorf("fp=%g r=%g hint=%d: observed %g exceeds 2x target %g", fp, r, hint, observed, fp)
				}
			}
		}
	}
}

// Ensures long streams keep the false-positive bound and stay free of false
// negatives past the hundred-thousand-event scale.
func TestScalableBloomLongStream(t *testing.T) {
	id := func(i int) []byte { return []byte("evt-" + strconv.Itoa(i)) }
	f := NewDefaultScalableBloomFilter(0.01)
	const n = 200000
	for i := 0; i < n; i++ {
		f.Add(id(i))
	}
	for i := 0; i < n; i++ {
		if !f.Test(id(i)) {
			t.Fatalf("false negative at %d", i)
		}
	}
	const probes = 50000
	hits := 0
	for j := 0; j < probes; j++ {
		if f.Test(id(90000000 + j)) {
			hits++
		}
	}
	if observed := float64(hits) / probes; observed > 2*0.01 {
		t.Errorf("observed %g exceeds 2x target 0.01", observed)
	}
}

// Ensures small-hint long streams stay within 32 resident bits per item at
// the 60k-event operating point.
func TestScalableBloomSmallHintMemory(t *testing.T) {
	id := func(i int) []byte { return []byte("evt-" + strconv.Itoa(i)) }
	for _, fp := range []float64{0.001, 0.01} {
		for _, r := range []float64{0.7, 0.8, 0.9} {
			f := NewScalableBloomFilter(64, fp, r)
			for i := 0; i < 60000; i++ {
				f.Add(id(i))
			}
			if bpi := float64(f.Capacity()) / 60000; bpi > 32 {
				t.Errorf("fp=%g r=%g: %.2f bits/item exceeds 32", fp, r, bpi)
			}
		}
	}
}

// Ensures thousands of tiny per-tenant filters average under 200 bits/item.
func TestScalableBloomSmallTenantMemory(t *testing.T) {
	const tenants, perTenant = 2000, 40
	var totalBits, totalItems uint64
	for tn := 0; tn < tenants; tn++ {
		f := NewScalableBloomFilter(64, 0.01, 0.8)
		for i := 0; i < perTenant; i++ {
			f.Add([]byte(strconv.Itoa(tn) + ":" + strconv.Itoa(i)))
		}
		totalBits += uint64(f.Capacity())
		totalItems += perTenant
	}
	if bpi := float64(totalBits) / float64(totalItems); bpi > 200 {
		t.Errorf("small-tenant %.2f bits/item exceeds 200", bpi)
	}
}

// Ensures extreme configurations (hint 1, r 0.5, fp as tight as 1e-6) never
// panic and never lose inserted items over tens of thousands of inserts.
func TestScalableBloomExtremeConfigsDoNotPanic(t *testing.T) {
	cfgs := []struct {
		hint uint
		fp   float64
		r    float64
	}{
		{1, 1e-6, 0.5},
		{1, 1e-6, 0.7},
		{1, 0.01, 0.5},
		{1, 0.001, 0.9},
	}
	for _, c := range cfgs {
		func() {
			defer func() {
				if r := recover(); r != nil {
					t.Errorf("hint=%d fp=%g r=%g panicked: %v", c.hint, c.fp, c.r, r)
				}
			}()
			f := NewScalableBloomFilter(c.hint, c.fp, c.r)
			for i := 0; i < 30000; i++ {
				f.Add([]byte("x-" + strconv.Itoa(i)))
			}
			for i := 0; i < 30000; i++ {
				if !f.Test([]byte("x-" + strconv.Itoa(i))) {
					t.Errorf("hint=%d fp=%g r=%g: false negative at %d", c.hint, c.fp, c.r, i)
					break
				}
			}
		}()
	}
}

// Ensures the custom hash is evaluated exactly once per Add, Test and
// TestAndAdd, regardless of how many layers exist.
func TestScalableBloomHashCallBudget(t *testing.T) {
	h := &countingHash64{}
	f := NewScalableBloomFilter(64, 0.01, 0.8)
	f.SetHash(h)
	for i := 0; i < 5000; i++ {
		f.Add([]byte("k-" + strconv.Itoa(i)))
	}
	if h.calls != 5000 {
		t.Errorf("Add: got %d hash calls, want 5000", h.calls)
	}
	before := h.calls
	for i := 0; i < 2000; i++ {
		f.Test([]byte("q-" + strconv.Itoa(i)))
	}
	if h.calls-before != 2000 {
		t.Errorf("Test: got %d hash calls, want 2000", h.calls-before)
	}
	before = h.calls
	for i := 0; i < 2000; i++ {
		f.TestAndAdd([]byte("ta-" + strconv.Itoa(i)))
	}
	if got := h.calls - before; got != 2000 {
		t.Errorf("TestAndAdd: got %d hash calls, want 2000 (one per op)", got)
	}
}

// Ensures TestAndAdd keeps its first-sight/repeat semantics through many
// layer rollovers, never loses an item, and keeps fresh-ID probes bounded.
func TestScalableBloomTestAndAddSemantics(t *testing.T) {
	id := func(i int) []byte { return []byte("e-" + strconv.Itoa(i)) }
	f := NewScalableBloomFilter(64, 0.01, 0.8)
	const n = 40000
	for i := 0; i < n; i++ {
		if f.TestAndAdd(id(i)) {
			t.Fatalf("fresh id %d reported as member", i)
		}
		if !f.TestAndAdd(id(i)) {
			t.Fatalf("repeat id %d reported as non-member", i)
		}
	}
	for i := 0; i < n; i++ {
		if !f.Test(id(i)) {
			t.Fatalf("false negative at %d", i)
		}
	}
	const probes = 20000
	hits := 0
	for j := 0; j < probes; j++ {
		if f.TestAndAdd(id(8000000 + j)) {
			hits++
		}
	}
	if got := float64(hits) / probes; got > 2*0.01 {
		t.Errorf("TestAndAdd observed fp %g exceeds 2x target", got)
	}
}

// Ensures SetHash makes the filter use the supplied hash.
func TestScalableBloomSetHashApplies(t *testing.T) {
	h := &countingHash64{}
	f := NewScalableBloomFilter(64, 0.01, 0.8)
	f.SetHash(h)
	f.Add([]byte("a"))
	f.Test([]byte("b"))
	if h.calls != 2 {
		t.Fatalf("custom hash not used: got %d calls, want 2", h.calls)
	}
}

// Ensures WriteTo/ReadFrom and Gob round trips preserve membership, agree on
// fresh-ID probes, and leave a filter that can keep accepting inserts.
func TestScalableBloomRoundTripAndResume(t *testing.T) {
	id := func(i int) []byte { return []byte("evt-" + strconv.Itoa(i)) }
	f := NewScalableBloomFilter(64, 0.01, 0.8)
	for i := 0; i < 5000; i++ {
		f.Add(id(i))
	}

	var buf bytes.Buffer
	if _, err := f.WriteTo(&buf); err != nil {
		t.Fatal(err)
	}
	f2 := NewScalableBloomFilter(1, 0.5, 0.5) // stream parameters override these
	if _, err := f2.ReadFrom(&buf); err != nil {
		t.Fatal(err)
	}
	for i := 0; i < 5000; i++ {
		if !f2.Test(id(i)) {
			t.Fatalf("ReadFrom: false negative at %d", i)
		}
	}
	for j := 0; j < 1000; j++ {
		if f.Test(id(900000+j)) != f2.Test(id(900000+j)) {
			t.Fatalf("ReadFrom: membership divergence at probe %d", j)
		}
	}
	for i := 5000; i < 8000; i++ {
		f2.Add(id(i))
	}
	for i := 0; i < 8000; i++ {
		if !f2.Test(id(i)) {
			t.Fatalf("resume after ReadFrom: false negative at %d", i)
		}
	}

	var gbuf bytes.Buffer
	if err := gob.NewEncoder(&gbuf).Encode(f); err != nil {
		t.Fatal(err)
	}
	f3 := NewScalableBloomFilter(1, 0.5, 0.5)
	if err := gob.NewDecoder(&gbuf).Decode(f3); err != nil {
		t.Fatal(err)
	}
	for i := 0; i < 5000; i++ {
		if !f3.Test(id(i)) {
			t.Fatalf("Gob: false negative at %d", i)
		}
	}
}

// Ensures a filter using a custom hash round-trips correctly once the same
// hash is reinstalled after decoding (the hash itself is not serialized).
func TestScalableBloomCustomHashRoundTrip(t *testing.T) {
	f := NewScalableBloomFilter(64, 0.01, 0.8)
	f.SetHash(&keyedHash64{key: 0xabcdef})
	for i := 0; i < 3000; i++ {
		f.Add([]byte("k-" + strconv.Itoa(i)))
	}
	var buf bytes.Buffer
	if _, err := f.WriteTo(&buf); err != nil {
		t.Fatal(err)
	}
	f2 := NewScalableBloomFilter(1, 0.5, 0.5)
	if _, err := f2.ReadFrom(&buf); err != nil {
		t.Fatal(err)
	}
	f2.SetHash(&keyedHash64{key: 0xabcdef})
	for i := 0; i < 3000; i++ {
		if !f2.Test([]byte("k-" + strconv.Itoa(i))) {
			t.Fatalf("custom-hash round trip: false negative at %d", i)
		}
	}
}

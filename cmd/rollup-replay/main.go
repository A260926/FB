// Command rollup-replay replays a synthetic day of per-host latency and
// clock-skew samples through the same path as the metrics pipeline: every host
// keeps its own sketch, ships it encoded, and the aggregator decodes and merges
// the payloads. It prints what the aggregator reports next to the raw data.
package main

import (
	"flag"
	"fmt"
	"math"
	"math/rand"
	"runtime"
	"sort"

	"github.com/DataDog/sketches-go/ddsketch"
	"github.com/DataDog/sketches-go/ddsketch/store"
)

func main() {
	hosts := flag.Int("hosts", 32, "number of hosts")
	samples := flag.Int("samples", 5000, "samples per host")
	seed := flag.Int64("seed", 1, "random seed")
	alpha := flag.Float64("alpha", 0.01, "relative accuracy of the sketches")
	maxBins := flag.Int("max-bins", 1024, "bin limit per store")
	flag.Parse()

	r := rand.New(rand.NewSource(*seed))
	newSketch := func() *ddsketch.DDSketch {
		s, err := ddsketch.LogCollapsingLowestDenseDDSketch(*alpha, *maxBins)
		if err != nil {
			panic(err)
		}
		return s
	}

	single := newSketch()
	var raw []float64
	var payloads [][]byte
	var hostSketches []*ddsketch.DDSketch
	for h := 0; h < *hosts; h++ {
		s := newSketch()
		for i := 0; i < *samples; i++ {
			// request latency in seconds with a long tail, plus signed clock skew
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
			s.Add(v)
			single.Add(v)
			raw = append(raw, v)
		}
		var b []byte
		s.Encode(&b, false)
		payloads = append(payloads, b)
		hostSketches = append(hostSketches, s)
	}

	provider := func() store.Store { return store.NewCollapsingLowestDenseStore(*maxBins) }
	decoded := newSketch()
	var m0, m1 runtime.MemStats
	runtime.GC()
	runtime.ReadMemStats(&m0)
	parts := make([]*ddsketch.DDSketch, len(payloads))
	for i, p := range payloads {
		d, err := ddsketch.DecodeDDSketch(p, provider, nil)
		if err != nil {
			panic(err)
		}
		parts[i] = d
	}
	runtime.ReadMemStats(&m1)
	for _, d := range parts {
		if err := decoded.MergeWith(d); err != nil {
			panic(err)
		}
	}
	inMemory := newSketch()
	for _, s := range hostSketches {
		if err := inMemory.MergeWith(s); err != nil {
			panic(err)
		}
	}

	binTotal := func(s *ddsketch.DDSketch) float64 {
		t := s.GetZeroCount()
		s.GetPositiveValueStore().ForEach(func(_ int, c float64) bool { t += c; return false })
		s.GetNegativeValueStore().ForEach(func(_ int, c float64) bool { t += c; return false })
		return t
	}
	fmt.Printf("raw samples            %d\n", len(raw))
	for _, x := range []struct {
		name string
		s    *ddsketch.DDSketch
	}{{"single sketch", single}, {"in-memory merge", inMemory}, {"decoded + merged", decoded}} {
		fmt.Printf("%-22s count=%.0f  sum of bins=%.0f\n", x.name, x.s.GetCount(), binTotal(x.s))
	}

	sort.Float64s(raw)
	fmt.Printf("\n%8s %14s %14s %14s %14s\n", "q", "raw", "single", "in-memory", "decoded")
	for _, q := range []float64{0.001, 0.01, 0.1, 0.25, 0.5, 0.75, 0.9, 0.99, 0.999} {
		exact := raw[int(q*float64(len(raw)-1))]
		a, _ := single.GetValueAtQuantile(q)
		b, _ := inMemory.GetValueAtQuantile(q)
		c, _ := decoded.GetValueAtQuantile(q)
		fmt.Printf("%8.3f %14.6g %14.6g %14.6g %14.6g\n", q, exact, a, b, c)
	}

	fmt.Printf("\ndecode: %.0f bytes and %.1f allocations per payload (%d payloads, %d bins max per store)\n",
		float64(m1.TotalAlloc-m0.TotalAlloc)/float64(len(payloads)),
		float64(m1.Mallocs-m0.Mallocs)/float64(len(payloads)), len(payloads), *maxBins)
}

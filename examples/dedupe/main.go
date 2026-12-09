// Command dedupe feeds a synthetic event stream into a Scalable Bloom Filter
// and reports how the filter behaves as the stream grows: observed false
// positives on fresh event IDs, allocated filter bits and lookup cost.
package main

import (
	"flag"
	"fmt"
	"os"
	"strconv"
	"time"

	boom "github.com/tylertreat/BoomFilters"
)

func main() {
	hint := flag.Uint("hint", 64, "initial capacity hint passed to NewScalableBloomFilter")
	fp := flag.Float64("fp", 0.01, "target false-positive rate")
	r := flag.Float64("r", 0.8, "tightening ratio")
	n := flag.Int("n", 40000, "number of distinct events to insert")
	probes := flag.Int("probes", 100000, "number of never-seen events to look up")
	every := flag.Int("report", 10000, "print a progress line every N inserted events")
	flag.Parse()

	f := boom.NewScalableBloomFilter(*hint, *fp, *r)
	id := func(i int) []byte { return []byte("evt-" + strconv.Itoa(i)) }

	fmt.Printf("target fp=%g r=%g hint=%d\n", *fp, *r, *hint)
	for i := 0; i < *n; i++ {
		f.Add(id(i))
		if (i+1)%*every == 0 || i+1 == *n {
			hits := 0
			sample := *probes / 10
			for j := 0; j < sample; j++ {
				if f.Test(id(10000000 + j)) {
					hits++
				}
			}
			fmt.Printf("inserted=%-8d bits=%-10d bits/item=%-8.1f fp(sample)=%.4f\n",
				i+1, f.Capacity(), float64(f.Capacity())/float64(i+1), float64(hits)/float64(sample))
		}
	}

	missing := 0
	for i := 0; i < *n; i++ {
		if !f.Test(id(i)) {
			missing++
		}
	}

	hits := 0
	start := time.Now()
	for j := 0; j < *probes; j++ {
		if f.Test(id(20000000 + j)) {
			hits++
		}
	}
	el := time.Since(start)
	rate := float64(hits) / float64(*probes)
	fmt.Printf("final: inserted=%d missing=%d fresh_lookups=%d false_positives=%d observed_fp=%.5f (%.1fx target) lookup=%v/op\n",
		*n, missing, *probes, hits, rate, rate / *fp, el/time.Duration(*probes))
	if rate > *fp {
		os.Exit(1)
	}
}

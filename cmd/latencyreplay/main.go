// Command latencyreplay replays a synthetic gateway latency stream through
// tdigest and compares the digest against exact quantiles.
package main

import (
	"flag"
	"fmt"
	"math"
	"math/rand"
	"os"
	"runtime"
	"sort"
	"time"

	tdigest "github.com/caio/go-tdigest/v5"
)

func main() {
	n := flag.Int("n", 3000000, "number of requests to replay")
	routes := flag.Int("routes", 2000, "number of per-route digests")
	seed := flag.Int64("seed", 1, "random seed")
	flag.Parse()

	r := rand.New(rand.NewSource(*seed))
	lat := make([]float64, *n)
	for i := range lat {
		// milliseconds, lognormal body with a slow tail
		lat[i] = math.Exp(3 + 1.3*r.NormFloat64())
	}

	d, err := tdigest.New(tdigest.LocalRandomNumberGenerator(*seed))
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	start := time.Now()
	for _, v := range lat {
		d.Add(v)
	}
	elapsed := time.Since(start)

	exact := append([]float64(nil), lat...)
	sort.Float64s(exact)

	fmt.Printf("requests=%d count=%d ns/add=%.0f\n", *n, d.Count(), float64(elapsed.Nanoseconds())/float64(*n))
	fmt.Printf("%-9s %14s %14s %10s\n", "quantile", "digest", "exact", "rank")
	labels := []string{"p50", "p90", "p99", "p99.9", "p99.99", "p99.999"}
	for i, q := range []float64{0.5, 0.9, 0.99, 0.999, 0.9999, 0.99999} {
		est := d.Quantile(q)
		rank := float64(sort.SearchFloat64s(exact, est)) / float64(len(exact))
		idx := int(math.Ceil(q*float64(len(exact)))) - 1
		fmt.Printf("%-9s %14.3f %14.3f %10.6f\n", labels[i], est, exact[idx], rank)
	}

	var before, after runtime.MemStats
	runtime.GC()
	runtime.ReadMemStats(&before)
	perRoute := make([]*tdigest.TDigest, *routes)
	for i := range perRoute {
		perRoute[i], _ = tdigest.New(tdigest.LocalRandomNumberGenerator(int64(i)))
		k := 5 + r.Intn(60)
		for j := 0; j < k; j++ {
			perRoute[i].Add(math.Exp(3 + 1.3*r.NormFloat64()))
		}
	}
	runtime.GC()
	runtime.ReadMemStats(&after)
	fmt.Printf("routes=%d heap=%.1f MiB (%.0f B/route)\n", *routes,
		float64(after.HeapAlloc-before.HeapAlloc)/(1<<20),
		float64(after.HeapAlloc-before.HeapAlloc)/float64(*routes))
	runtime.KeepAlive(perRoute)
}

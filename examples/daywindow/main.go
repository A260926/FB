// Command daywindow replays two days of per-second traffic through a sliding
// top-k sketch with a 24h window and compares the reported counts of a few
// steady clients with their exact counts over the last 24h.
//
//	go run ./examples/daywindow            # hourly history (24 counters per bucket)
//	go run ./examples/daywindow -history 0 # library defaults
package main

import (
	"flag"
	"fmt"
	"math/rand/v2"
	"runtime"
	"strconv"

	"github.com/keilerkonzept/topk/sliding"
)

func main() {
	history := flag.Int("history", 24, "counters kept per bucket (0 = library default)")
	k := flag.Int("k", 50, "top-k size")
	flag.Parse()

	const window = 24 * 60 * 60 // one tick per second

	clients := []string{"api-gw-1", "api-gw-2", "batch-ingest", "mobile-edge"}
	rates := []int{12, 7, 4, 2} // mean events per second
	perSecond := make([][]uint32, len(clients))
	for i := range perSecond {
		perSecond[i] = make([]uint32, 2*window)
	}

	var before, after runtime.MemStats
	runtime.GC()
	runtime.ReadMemStats(&before)

	var opts []sliding.Option
	if *history > 0 {
		opts = append(opts, sliding.WithBucketHistoryLength(*history))
	}
	s := sliding.New(*k, window, opts...)

	r := rand.New(rand.NewPCG(2024, 12))

	for t := 0; t < 2*window; t++ {
		for i, c := range clients {
			n := uint32(r.IntN(2*rates[i] + 1))
			if n > 0 {
				s.Add(c, n)
				perSecond[i][t] = n
			}
		}
		for j := 0; j < 4; j++ { // long tail
			s.Add("tail-"+strconv.Itoa(r.IntN(100000)), 1)
		}
		s.Tick()
	}

	runtime.GC()
	runtime.ReadMemStats(&after)

	fmt.Printf("window=%ds history=%d buckets=%d\n", window, s.BucketHistoryLength, s.Width*s.Depth)
	fmt.Printf("%-14s %12s %12s %8s\n", "client", "last24h", "reported", "ratio")
	for i, c := range clients {
		var exact uint64
		for t := window; t < 2*window; t++ {
			exact += uint64(perSecond[i][t])
		}
		got := s.Count(c)
		fmt.Printf("%-14s %12d %12d %8.3f\n", c, exact, got, float64(got)/float64(exact))
	}
	fmt.Printf("sketch heap: %.1f MiB (SizeBytes %.1f MiB)\n",
		float64(after.HeapAlloc-before.HeapAlloc)/(1<<20),
		float64(s.SizeBytes())/(1<<20))
	runtime.KeepAlive(s)
}

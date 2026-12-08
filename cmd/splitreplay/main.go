// Command splitreplay replays a captured event stream through sse.Read,
// first as one read and then cut into random small reads, and reports
// whether the events differ and how many heap allocations were made per
// input byte.
package main

import (
	"flag"
	"fmt"
	"io"
	"math/rand/v2"
	"os"
	"runtime"
	"runtime/debug"

	"github.com/tmaxmax/go-sse"
)

// chunkReader hands out data one cut at a time: every Read returns at most
// the bytes up to the next cut.
type chunkReader struct {
	data []byte
	cuts []int
	pos  int
}

func (c *chunkReader) Read(p []byte) (int, error) {
	for len(c.cuts) > 0 && c.cuts[0] <= c.pos {
		c.cuts = c.cuts[1:]
	}
	if c.pos >= len(c.data) || len(c.cuts) == 0 {
		return 0, io.EOF
	}
	n := copy(p, c.data[c.pos:c.cuts[0]])
	c.pos += n
	return n, nil
}

func cuts(n int, rng *rand.Rand, maxChunk int) []int {
	var out []int
	for off := 0; off < n; {
		off += 1 + rng.IntN(maxChunk)
		if off > n {
			off = n
		}
		out = append(out, off)
	}
	return out
}

func main() {
	in := flag.String("in", "cmd/splitreplay/testdata/chat_crlf.sse", "captured event stream")
	runs := flag.Int("runs", 20, "number of random cuttings")
	maxChunk := flag.Int("max", 64, "largest read size in bytes")
	seed := flag.Uint64("seed", 1, "first random seed")
	flag.Parse()

	data, err := os.ReadFile(*in)
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}

	var want []sse.Event
	for ev, err := range sse.Read(&chunkReader{data: data, cuts: []int{len(data)}}, nil) {
		if err != nil {
			fmt.Fprintln(os.Stderr, "whole read:", err)
			os.Exit(1)
		}
		want = append(want, ev)
	}
	fmt.Printf("input: %d bytes, %d events when read in one piece\n", len(data), len(want))

	debug.SetGCPercent(-1)
	defer debug.SetGCPercent(100)

	bad, totalBytes := 0, 0
	var mallocs uint64
	for i := 0; i < *runs; i++ {
		rng := rand.New(rand.NewPCG(*seed+uint64(i), 0))
		r := &chunkReader{data: data, cuts: cuts(len(data), rng, *maxChunk)}

		got, mismatch, firstDiff := 0, false, -1
		var before, after runtime.MemStats
		runtime.ReadMemStats(&before)
		for ev, err := range sse.Read(r, nil) {
			if err != nil {
				mismatch = true
				break
			}
			if got >= len(want) || ev != want[got] {
				if !mismatch {
					firstDiff = got
				}
				mismatch = true
			}
			got++
		}
		runtime.ReadMemStats(&after)
		mallocs += after.Mallocs - before.Mallocs
		totalBytes += len(data)

		if got != len(want) {
			mismatch = true
		}
		if mismatch {
			bad++
			fmt.Printf("  seed %d: %d events (want %d), first difference at event #%d\n", *seed+uint64(i), got, len(want), firstDiff)
		}
	}

	fmt.Printf("random cuttings (1..%d bytes per read): %d/%d produced different events\n", *maxChunk, bad, *runs)
	fmt.Printf("heap allocations per input byte: %.4f\n", float64(mallocs)/float64(totalBytes))
}

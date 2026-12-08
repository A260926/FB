// Command sse-replay feeds a captured text/event-stream body through the
// Decoder the way a network connection would, and prints what came out.
//
//	go run ./cmd/sse-replay -in testdata/gateway-capture.sse -chunk 1
//	go run ./cmd/sse-replay -in testdata/gateway-capture.sse -chunk rand:1-64 -seed 7
//	go run ./cmd/sse-replay -in testdata/gateway-capture.sse -repeat 3000 -chunk 1460
//
// -chunk 0 hands the whole body to the Decoder at once (as far as its reads
// allow); -chunk N delivers at most N bytes per Read; -chunk rand:A-B picks a
// random size in [A,B] for every Read. -repeat concatenates the capture with
// itself to simulate a long-lived connection. Like the gateway, events are
// held back and forwarded in batches of -batch events.
package main

import (
	"crypto/sha256"
	"flag"
	"fmt"
	"io"
	"math/rand"
	"os"
	"runtime"
	"strconv"
	"strings"

	"github.com/launchdarkly/eventsource"
)

type chunkedReader struct {
	src    []byte
	repeat int
	off    int
	size   func() int
}

func (c *chunkedReader) Read(p []byte) (int, error) {
	if c.repeat == 0 {
		return 0, io.EOF
	}
	n := c.size()
	if n <= 0 || n > len(p) {
		n = len(p)
	}
	if rest := len(c.src) - c.off; n > rest {
		n = rest
	}
	copy(p, c.src[c.off:c.off+n])
	c.off += n
	if c.off == len(c.src) {
		c.off = 0
		c.repeat--
	}
	return n, nil
}

func main() {
	in := flag.String("in", "testdata/gateway-capture.sse", "captured event-stream body")
	chunk := flag.String("chunk", "0", "bytes per Read: 0 (whole), N, or rand:A-B")
	seed := flag.Int64("seed", 1, "seed for rand chunk sizes")
	repeat := flag.Int("repeat", 1, "replay the capture this many times back to back")
	verbose := flag.Bool("v", false, "print every event")
	batch := flag.Int("batch", 64, "forward events in batches of this size")
	flag.Parse()

	src, err := os.ReadFile(*in)
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(2)
	}
	size := func() int { return 0 }
	switch {
	case strings.HasPrefix(*chunk, "rand:"):
		lo, hi, ok := strings.Cut(strings.TrimPrefix(*chunk, "rand:"), "-")
		a, _ := strconv.Atoi(lo)
		b, _ := strconv.Atoi(hi)
		if !ok || a < 1 || b < a {
			fmt.Fprintln(os.Stderr, "bad -chunk")
			os.Exit(2)
		}
		rng := rand.New(rand.NewSource(*seed))
		size = func() int { return a + rng.Intn(b-a+1) }
	default:
		n, err := strconv.Atoi(*chunk)
		if err != nil || n < 0 {
			fmt.Fprintln(os.Stderr, "bad -chunk")
			os.Exit(2)
		}
		size = func() int { return n }
	}

	dec := eventsource.NewDecoder(&chunkedReader{src: src, repeat: *repeat, size: size})
	h := sha256.New()
	var peak uint64
	var ms runtime.MemStats
	count := 0
	var held []eventsource.Event
	forward := func() {
		for i, ev := range held {
			fmt.Fprintf(h, "%q|%q|%q\n", ev.Event(), ev.Id(), ev.Data())
			if *verbose {
				fmt.Printf("#%d event=%q id=%q data=%q\n", count-len(held)+i+1, ev.Event(), ev.Id(), ev.Data())
			}
		}
		held = held[:0]
	}
	for {
		ev, err := dec.Decode()
		if err != nil {
			forward()
			fmt.Printf("end: %v\n", err)
			break
		}
		count++
		held = append(held, ev)
		if len(held) >= *batch {
			forward()
		}
		if count%1000 == 0 {
			runtime.GC()
			runtime.ReadMemStats(&ms)
			if ms.HeapAlloc > peak {
				peak = ms.HeapAlloc
			}
		}
	}
	runtime.GC()
	runtime.ReadMemStats(&ms)
	if ms.HeapAlloc > peak {
		peak = ms.HeapAlloc
	}
	fmt.Printf("events: %d\ndigest: %x\nbytes in: %d\nlive heap peak: %.1f MiB\n",
		count, h.Sum(nil)[:8], len(src)**repeat, float64(peak)/(1<<20))
}

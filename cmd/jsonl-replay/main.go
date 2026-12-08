// jsonl-replay decodes a JSON Lines capture the way the ingest service
// does (one value per line, emitted at depth 0) and replays it through
// readers that deliver the bytes in different chunk sizes.
package main

import (
	"bytes"
	"encoding/json"
	"flag"
	"fmt"
	"hash/fnv"
	"io"
	"math/rand"
	"os"
	"runtime"
	"strconv"
	"strings"

	"github.com/bcicen/jstream"
)

var (
	chunkFlag  = flag.String("chunk", "0", "read size per Read call: 0 = whole capture, N = fixed N bytes, A-B = random in [A,B]")
	seedFlag   = flag.Int64("seed", 1, "random seed for A-B chunking")
	trialsFlag = flag.Int("trials", 1, "number of chunkings to replay (seeds seed..seed+trials-1)")
	repeatFlag = flag.Int("repeat", 1, "concatenate the capture this many times")
)

type chunkReader struct {
	data   []byte
	lo, hi int
	rng    *rand.Rand
}

func (r *chunkReader) Read(p []byte) (int, error) {
	if len(r.data) == 0 {
		return 0, io.EOF
	}
	n := len(r.data)
	if r.hi > 0 {
		n = r.lo
		if r.hi > r.lo {
			n += r.rng.Intn(r.hi - r.lo + 1)
		}
	}
	if n > len(p) {
		n = len(p)
	}
	if n > len(r.data) {
		n = len(r.data)
	}
	copy(p, r.data[:n])
	r.data = r.data[n:]
	return n, nil
}

type result struct {
	values int
	digest uint64
	err    string
	allocs uint64
}

func run(data []byte, lo, hi int, seed int64) result {
	var res result

	// first pass: only drain the stream, counting heap allocations
	r := &chunkReader{data: data, lo: lo, hi: hi, rng: rand.New(rand.NewSource(seed))}
	var ms runtime.MemStats
	runtime.GC()
	runtime.ReadMemStats(&ms)
	before := ms.Mallocs
	for range jstream.NewDecoder(r, 0).Stream() {
	}
	runtime.ReadMemStats(&ms)
	res.allocs = ms.Mallocs - before

	// second pass: digest of the emitted values and the final error
	r = &chunkReader{data: data, lo: lo, hi: hi, rng: rand.New(rand.NewSource(seed))}
	h := fnv.New64a()
	d := jstream.NewDecoder(r, 0)
	for mv := range d.Stream() {
		res.values++
		b, _ := json.Marshal(mv.Value)
		fmt.Fprintf(h, "%d:%d:%s\n", mv.Offset, mv.Length, b)
	}
	if err := d.Err(); err != nil {
		res.err = err.Error()
	}
	res.digest = h.Sum64()
	return res
}

func parseChunk(s string) (int, int) {
	if s == "0" {
		return 0, 0
	}
	if i := strings.IndexByte(s, '-'); i > 0 {
		a, _ := strconv.Atoi(s[:i])
		b, _ := strconv.Atoi(s[i+1:])
		return a, b
	}
	n, _ := strconv.Atoi(s)
	return n, n
}

func main() {
	flag.Parse()
	if flag.NArg() != 1 {
		fmt.Fprintln(os.Stderr, "usage: jsonl-replay [-chunk 0|N|A-B] [-seed S] [-trials K] [-repeat R] capture.jsonl")
		os.Exit(2)
	}
	raw, err := os.ReadFile(flag.Arg(0))
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	data := bytes.Repeat(raw, *repeatFlag)
	lo, hi := parseChunk(*chunkFlag)

	whole := run(data, 0, 0, 0)
	fmt.Printf("whole:  values=%d digest=%016x\n        err=%s\n", whole.values, whole.digest, whole.err)
	if lo == 0 {
		fmt.Printf("        allocs/byte=%.4f\n", float64(whole.allocs)/float64(len(data)))
		return
	}
	differ := 0
	var allocs uint64
	for t := 0; t < *trialsFlag; t++ {
		seed := *seedFlag + int64(t)
		res := run(data, lo, hi, seed)
		allocs += res.allocs
		same := res.values == whole.values && res.digest == whole.digest && res.err == whole.err
		if !same {
			differ++
		}
		if *trialsFlag <= 8 || !same && differ <= 5 {
			fmt.Printf("chunk %s seed %d: values=%d digest=%016x same=%v\n        err=%s\n", *chunkFlag, seed, res.values, res.digest, same, res.err)
		}
	}
	fmt.Printf("chunk %s: %d/%d replays differ from whole; allocs/byte=%.4f (%d bytes)\n",
		*chunkFlag, differ, *trialsFlag, float64(allocs)/float64(len(data))/float64(*trialsFlag), len(data))
}

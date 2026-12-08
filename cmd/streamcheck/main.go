// Command streamcheck replays a synthetic tool-call stream through the
// Decoder, once from a single in-memory reader and once through a reader
// that hands the bytes over in small random pieces, the way our gateway
// receives them from upstream.
package main

import (
	"bytes"
	"flag"
	"fmt"
	"io"
	"math/rand"
	"os"
	"runtime"
	"strings"
	"time"

	"github.com/pkg/json"
)

var (
	calls    = flag.Int("calls", 2000, "number of tool-call deltas in the stream")
	blob     = flag.Int("blob", 128<<10, "size of the attachment argument in bytes")
	maxChunk = flag.Int("chunk", 16, "largest piece handed over by one Read")
	empty    = flag.Float64("empty", 0.05, "fraction of Reads that return no bytes and no error")
	seed     = flag.Int64("seed", 1, "random seed for the stream and the piece sizes")
)

// pieceReader returns at most max bytes per Read, sometimes none at all.
type pieceReader struct {
	data  []byte
	rnd   *rand.Rand
	max   int
	empty float64
}

func (p *pieceReader) Read(buf []byte) (int, error) {
	if len(p.data) == 0 {
		return 0, io.EOF
	}
	if p.empty > 0 && p.rnd.Float64() < p.empty {
		return 0, nil
	}
	n := 1 + p.rnd.Intn(p.max)
	n = min(n, len(buf), len(p.data))
	copy(buf, p.data[:n])
	p.data = p.data[n:]
	return n, nil
}

func genStream(rnd *rand.Rand) []byte {
	var b bytes.Buffer
	words := []string{"search", "fetch_url", "run_sql", "read_file", "summarise"}
	b.WriteString("[\n")
	for i := 0; i < *calls; i++ {
		if i > 0 {
			b.WriteString(",\n")
		}
		name := words[rnd.Intn(len(words))]
		fmt.Fprintf(&b, `  {"id": "call_%05d", "index": %d, "type": "function", "function": {"name": %q, "arguments": "{\"q\": \"line %d\\nwith \\\"quotes\\\" and a tab\\t\", \"k\": %d}"}, "score": %.4e, "partial": %t, "meta": null}`,
			i, rnd.Intn(16), name, rnd.Intn(1000), rnd.Intn(50), (rnd.Float64()-0.5)*1e-3, i%3 == 0)
	}
	if *blob > 0 {
		const alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+"
		var s strings.Builder
		for s.Len() < *blob {
			if rnd.Intn(64) == 0 {
				s.WriteString(`\/`)
				continue
			}
			s.WriteByte(alphabet[rnd.Intn(len(alphabet))])
		}
		fmt.Fprintf(&b, ",\n  {\"id\": \"call_attach\", \"function\": {\"name\": \"upload\", \"arguments\": \"%s\"}, \"size\": %d}", s.String(), *blob)
	}
	b.WriteString("\n]\n")
	return b.Bytes()
}

type result struct {
	tokens []string
	err    error
}

func decode(r io.Reader) result {
	var res result
	dec := json.NewDecoder(r)
	for {
		tok, err := dec.NextToken()
		if err != nil {
			if err != io.EOF {
				res.err = err
			}
			return res
		}
		res.tokens = append(res.tokens, string(tok))
	}
}

func countAllocs(r io.Reader) (allocs uint64, tokens int, elapsed time.Duration) {
	dec := json.NewDecoder(r)
	var before, after runtime.MemStats
	runtime.GC()
	runtime.ReadMemStats(&before)
	start := time.Now()
	for {
		_, err := dec.NextToken()
		if err != nil {
			break
		}
		tokens++
	}
	elapsed = time.Since(start)
	runtime.ReadMemStats(&after)
	return after.Mallocs - before.Mallocs, tokens, elapsed
}

func main() {
	flag.Parse()
	rnd := rand.New(rand.NewSource(*seed))
	input := genStream(rnd)

	whole := decode(bytes.NewReader(input))
	fmt.Printf("input: %d bytes, whole read: %d tokens, err=%v\n", len(input), len(whole.tokens), whole.err)

	pieces := decode(&pieceReader{data: input, rnd: rand.New(rand.NewSource(*seed + 1)), max: *maxChunk, empty: *empty})
	fmt.Printf("pieces of 1..%d bytes, %.0f%% empty reads: %d tokens, err=%v\n", *maxChunk, *empty*100, len(pieces.tokens), pieces.err)
	mismatch := -1
	for i := 0; i < max(len(whole.tokens), len(pieces.tokens)); i++ {
		if i >= len(whole.tokens) || i >= len(pieces.tokens) || whole.tokens[i] != pieces.tokens[i] {
			mismatch = i
			break
		}
	}
	if mismatch >= 0 {
		fmt.Printf("token streams differ from token #%d\n", mismatch)
	} else {
		fmt.Printf("token streams identical\n")
	}

	allocs, n, elapsed := countAllocs(&pieceReader{data: input, rnd: rand.New(rand.NewSource(*seed + 2)), max: *maxChunk})
	fmt.Printf("pieces of 1..%d bytes, no empty reads: %d tokens, %d allocs, %.4f allocs/byte, %.1f MB/s\n",
		*maxChunk, n, allocs, float64(allocs)/float64(len(input)), float64(len(input))/elapsed.Seconds()/1e6)

	if mismatch >= 0 {
		os.Exit(1)
	}
}

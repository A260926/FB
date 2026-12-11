// Command slowlink replays a CBOR sequence the way the ingest gateway
// receives it from field devices: the same bytes either arrive in one
// piece or trickle in as small network reads. It prints how long the
// Decoder takes and how much memory Skip allocates for each case.
package main

import (
	"bytes"
	"fmt"
	"io"
	"os"
	"runtime"
	"time"

	"github.com/fxamacker/cbor/v2"
)

// trickle hands out at most n bytes per Read, like a slow TCP link.
type trickle struct {
	r io.Reader
	n int
}

func (t *trickle) Read(p []byte) (int, error) {
	if len(p) > t.n {
		p = p[:t.n]
	}
	return t.r.Read(p)
}

// blob streams a CBOR byte string header followed by size payload bytes
// without holding the payload in memory.
type blob struct {
	head []byte
	size int64
	pos  int64
}

func (b *blob) Read(p []byte) (int, error) {
	total := int64(len(b.head)) + b.size
	if b.pos >= total {
		return 0, io.EOF
	}
	n := 0
	for n < len(p) && b.pos < total {
		if b.pos < int64(len(b.head)) {
			p[n] = b.head[b.pos]
		} else {
			p[n] = byte(b.pos * 31)
		}
		n++
		b.pos++
	}
	return n, nil
}

func decodeAll(r io.Reader) (int, time.Duration) {
	start := time.Now()
	dec := cbor.NewDecoder(r)
	items := 0
	for {
		var v any
		if err := dec.Decode(&v); err != nil {
			if err != io.EOF {
				fmt.Fprintln(os.Stderr, "decode:", err)
				os.Exit(1)
			}
			break
		}
		items++
	}
	return items, time.Since(start)
}

func main() {
	// One telemetry batch: a single array with many small readings.
	readings := make([]int, 120000)
	for i := range readings {
		readings[i] = i % 20
	}
	batch, err := cbor.Marshal(readings)
	if err != nil {
		panic(err)
	}

	n1, d1 := decodeAll(bytes.NewReader(batch))
	n2, d2 := decodeAll(&trickle{r: bytes.NewReader(batch), n: 64})
	fmt.Printf("telemetry batch %d bytes: one read %v (%d items), 64-byte reads %v (%d items)\n",
		len(batch), d1, n1, d2, n2)

	// A firmware image the consumer is not interested in and skips.
	for _, mib := range []int64{4, 16} {
		size := mib << 20
		head := []byte{0x5a, byte(size >> 24), byte(size >> 16), byte(size >> 8), byte(size)}
		var before, after runtime.MemStats
		runtime.GC()
		runtime.ReadMemStats(&before)
		dec := cbor.NewDecoder(&trickle{r: &blob{head: head, size: size}, n: 4096})
		if err := dec.Skip(); err != nil {
			fmt.Fprintln(os.Stderr, "skip:", err)
			os.Exit(1)
		}
		runtime.ReadMemStats(&after)
		fmt.Printf("skip %d MiB image over 4 KiB reads: allocated %.1f MiB, consumed %d bytes\n",
			mib, float64(after.TotalAlloc-before.TotalAlloc)/(1<<20), dec.NumBytesRead())
	}
}

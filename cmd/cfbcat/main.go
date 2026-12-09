// Command cfbcat lists the streams of compound files, prints a SHA-256 of each
// stream and reports how many requests were issued to the underlying storage.
//
//	go run ./cmd/cfbcat test/test.doc
//	go run ./cmd/cfbcat -random test/large.cfb
//
// With -random every stream is read a second time through ReadAt in small
// chunks at shuffled offsets (the access pattern of parsers that jump around
// inside a stream) and the elapsed time is printed.
package main

import (
	"bytes"
	"crypto/sha256"
	"flag"
	"fmt"
	"io"
	"math/rand"
	"os"
	"strings"
	"time"

	"github.com/richardlehane/mscfb"
)

type countingReaderAt struct {
	r     io.ReaderAt
	calls int
	bytes int64
}

func (c *countingReaderAt) ReadAt(p []byte, off int64) (int, error) {
	c.calls++
	c.bytes += int64(len(p))
	return c.r.ReadAt(p, off)
}

func main() {
	random := flag.Bool("random", false, "also read each stream with ReadAt at shuffled offsets")
	chunk := flag.Int("chunk", 512, "chunk size for -random")
	flag.Parse()
	status := 0
	for _, name := range flag.Args() {
		data, err := os.ReadFile(name)
		if err != nil {
			fmt.Fprintln(os.Stderr, err)
			status = 1
			continue
		}
		src := &countingReaderAt{r: bytes.NewReader(data)}
		doc, err := mscfb.New(src)
		if err != nil {
			fmt.Printf("%s: open: %v\n", name, err)
			status = 1
			continue
		}
		fmt.Printf("%s (%d bytes)\n", name, len(data))
		for _, f := range doc.File {
			if f.Size <= 0 {
				continue
			}
			path := strings.Join(append(append([]string{}, f.Path...), f.Name), "/")
			h := sha256.New()
			n, err := io.Copy(h, f)
			line := fmt.Sprintf("  %-40q size=%-9d read=%-9d sha256=%x", path, f.Size, n, h.Sum(nil)[:8])
			if err != nil {
				line += "  error: " + err.Error()
				status = 1
			}
			if *random && err == nil {
				line += randomPass(f, *chunk)
			}
			fmt.Println(line)
		}
		fmt.Printf("  storage requests=%d bytes requested=%d\n", src.calls, src.bytes)
	}
	os.Exit(status)
}

func randomPass(f *mscfb.File, chunk int) string {
	offs := make([]int64, 0, f.Size/int64(chunk)+1)
	for o := int64(0); o < f.Size; o += int64(chunk) {
		offs = append(offs, o)
	}
	rand.New(rand.NewSource(1)).Shuffle(len(offs), func(i, j int) { offs[i], offs[j] = offs[j], offs[i] })
	buf := make([]byte, chunk)
	h := make([]byte, f.Size)
	start := time.Now()
	for _, o := range offs {
		n, err := f.ReadAt(buf, o)
		if err != nil && err != io.EOF {
			return "  random: error: " + err.Error()
		}
		copy(h[o:], buf[:n])
	}
	sum := sha256.Sum256(h)
	return fmt.Sprintf("  random: %d reads in %v sha256=%x", len(offs), time.Since(start).Round(time.Millisecond), sum[:8])
}

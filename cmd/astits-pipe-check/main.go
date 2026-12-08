// astits-pipe-check demuxes a capture twice: once from the file itself and
// once through a pipe-like reader that hands out the bytes in small, randomly
// sized reads (what a socket or os.Pipe does). It prints a short summary of
// both runs, the first point where they disagree, and the peak live heap seen
// while demuxing the file.
package main

import (
	"bytes"
	"context"
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"flag"
	"fmt"
	"io"
	"log"
	"math/rand"
	"os"
	"runtime"

	"github.com/asticode/go-astits"
)

type chunkedReader struct {
	r   io.Reader
	rnd *rand.Rand
	max int
}

func (c *chunkedReader) Read(p []byte) (int, error) {
	n := 1 + c.rnd.Intn(c.max)
	if n < len(p) {
		p = p[:n]
	}
	return c.r.Read(p)
}

type result struct {
	events   []string
	err      error
	peakHeap uint64
}

func describe(d *astits.DemuxerData) string {
	switch {
	case d.PAT != nil:
		s := fmt.Sprintf("PAT ts=%d", d.PAT.TransportStreamID)
		for _, p := range d.PAT.Programs {
			s += fmt.Sprintf(" %d->%d", p.ProgramNumber, p.ProgramMapID)
		}
		return s
	case d.PMT != nil:
		s := fmt.Sprintf("PMT pid=%d prog=%d pcr=%d", d.PID, d.PMT.ProgramNumber, d.PMT.PCRPID)
		for _, e := range d.PMT.ElementaryStreams {
			s += fmt.Sprintf(" %d:%d", e.ElementaryPID, e.StreamType)
		}
		return s
	case d.PES != nil:
		h := sha256.Sum256(d.PES.Data)
		var pts int64 = -1
		if d.PES.Header != nil && d.PES.Header.OptionalHeader != nil && d.PES.Header.OptionalHeader.PTS != nil {
			pts = d.PES.Header.OptionalHeader.PTS.Base
		}
		return fmt.Sprintf("PES pid=%d sid=%d pts=%d len=%d %s", d.PID, d.PES.Header.StreamID, pts, len(d.PES.Data), hex.EncodeToString(h[:6]))
	case d.SDT != nil:
		return fmt.Sprintf("SDT pid=%d", d.PID)
	case d.EIT != nil:
		return fmt.Sprintf("EIT pid=%d", d.PID)
	case d.NIT != nil:
		return fmt.Sprintf("NIT pid=%d", d.PID)
	case d.TOT != nil:
		return fmt.Sprintf("TOT pid=%d", d.PID)
	}
	return fmt.Sprintf("OTHER pid=%d", d.PID)
}

func demux(r io.Reader, sample int) (res result) {
	dmx := astits.NewDemuxer(context.Background(), r)
	var ms runtime.MemStats
	for i := 0; ; i++ {
		d, err := dmx.NextData()
		if err != nil {
			if !errors.Is(err, astits.ErrNoMorePackets) {
				res.err = err
			}
			break
		}
		res.events = append(res.events, describe(d))
		if sample > 0 && i%sample == 0 {
			runtime.GC()
			runtime.ReadMemStats(&ms)
			if ms.HeapAlloc > res.peakHeap {
				res.peakHeap = ms.HeapAlloc
			}
		}
	}
	return
}

func main() {
	maxRead := flag.Int("max-read", 1460, "largest single read handed out by the pipe")
	seed := flag.Int64("seed", 1, "seed for read sizes")
	sample := flag.Int("sample", 16, "measure live heap every N demuxed items (0 = off)")
	flag.Parse()
	if flag.NArg() != 1 {
		log.Fatalf("usage: astits-pipe-check [flags] capture.ts")
	}
	raw, err := os.ReadFile(flag.Arg(0))
	if err != nil {
		log.Fatal(err)
	}

	runtime.GC()
	var base runtime.MemStats
	runtime.ReadMemStats(&base)
	file := demux(bytes.NewReader(raw), *sample)

	pr, pw := io.Pipe()
	src := bytes.NewReader(raw)
	go func() {
		_, err := io.Copy(pw, src)
		pw.CloseWithError(err)
	}()
	pipe := demux(&chunkedReader{r: pr, rnd: rand.New(rand.NewSource(*seed)), max: *maxRead}, 0)

	fmt.Printf("file: %d items, err=%v\n", len(file.events), file.err)
	fmt.Printf("pipe: %d items, err=%v\n", len(pipe.events), pipe.err)
	diff := -1
	for i := 0; i < len(file.events) || i < len(pipe.events); i++ {
		if i >= len(file.events) || i >= len(pipe.events) || file.events[i] != pipe.events[i] {
			diff = i
			break
		}
	}
	if diff >= 0 {
		get := func(l []string) string {
			if diff < len(l) {
				return l[diff]
			}
			return "<none>"
		}
		fmt.Printf("first difference at item %d\n  file: %s\n  pipe: %s\n", diff, get(file.events), get(pipe.events))
	} else if file.err == nil && pipe.err == nil {
		fmt.Println("outputs identical")
	}
	if *sample > 0 {
		var extra uint64
		if file.peakHeap > base.HeapAlloc {
			extra = file.peakHeap - base.HeapAlloc
		}
		fmt.Printf("file: %.1f MiB demuxed, peak live heap %.2f MiB above the loaded capture\n", float64(len(raw))/(1<<20), float64(extra)/(1<<20))
	}
}

// Command outage simulates a machine losing power while the WAL is being
// appended to, then reopens the directory the same way a storage engine does
// at startup and reports what survived.
//
//	go run ./examples/outage -rounds 6
package main

import (
	"bytes"
	"errors"
	"flag"
	"fmt"
	"io"
	"math/rand"
	"os"
	"path/filepath"
	"sort"
	"time"

	"github.com/rosedblabs/wal"
)

var (
	flagRounds  = flag.Int("rounds", 9, "number of simulated power cuts")
	flagRecords = flag.Int("records", 30000, "records written and synced before the cut")
	flagSeed    = flag.Int64("seed", 1, "random seed")
	flagSegment = flag.Int64("segment", 4*wal.MB, "segment size in bytes")
	flagKeep    = flag.Bool("keep", false, "keep the scratch directories")
)

const pageSize = 4096

func opts(dir string) wal.Options {
	o := wal.DefaultOptions
	o.DirPath = dir
	o.SegmentSize = *flagSegment
	return o
}

func record(r *rand.Rand, i int) []byte {
	n := 20 + r.Intn(180)
	if i%97 == 0 {
		n = 1000 + r.Intn(3000)
	}
	b := make([]byte, n)
	r.Read(b)
	copy(b, fmt.Sprintf("rec-%08d|", i))
	return b
}

func lastSegment(dir string) string {
	names, _ := filepath.Glob(filepath.Join(dir, "*.SEG"))
	sort.Strings(names)
	return names[len(names)-1]
}

// replay opens the directory and reads everything back, like rosedb does when
// rebuilding its index.
func replay(dir string) (out [][]byte, dur time.Duration, err error) {
	defer func() {
		if p := recover(); p != nil {
			err = fmt.Errorf("panic: %v", p)
		}
	}()
	start := time.Now()
	w, err := wal.Open(opts(dir))
	if err != nil {
		return nil, 0, err
	}
	defer w.Close()
	w.SetIsStartupTraversal(true)
	rd := w.NewReader()
	for {
		v, _, e := rd.Next()
		if e == io.EOF {
			break
		}
		if e != nil {
			return out, time.Since(start), e
		}
		out = append(out, v)
	}
	w.SetIsStartupTraversal(false)
	return out, time.Since(start), nil
}

func prefixOK(got, want [][]byte) int {
	n := 0
	for n < len(got) && n < len(want) && bytes.Equal(got[n], want[n]) {
		n++
	}
	return n
}

func round(id int, r *rand.Rand) error {
	dir, _ := os.MkdirTemp("", "outage-")
	if !*flagKeep {
		defer os.RemoveAll(dir)
	}
	w, err := wal.Open(opts(dir))
	if err != nil {
		return err
	}
	var acked [][]byte
	for i := 0; i < *flagRecords; i++ {
		b := record(r, i)
		if _, err := w.Write(b); err != nil {
			return err
		}
		acked = append(acked, b)
	}
	if err := w.Sync(); err != nil {
		return err
	}
	segBefore := lastSegment(dir)
	sizeBefore := int64(0)
	if st, err := os.Stat(segBefore); err == nil {
		sizeBefore = st.Size()
	}

	// The append that was in flight when the power went out.
	for i := 0; i < 8; i++ {
		b := record(r, *flagRecords+i)
		if i == 3 {
			b = make([]byte, 40*wal.KB+r.Intn(60*wal.KB))
			r.Read(b)
		}
		if _, err := w.Write(b); err != nil {
			return err
		}
	}
	w.Close()
	seg := lastSegment(dir)
	if seg != segBefore {
		sizeBefore = 0
	}
	full, _ := os.ReadFile(seg)
	tail := full[sizeBefore:]
	cut := 1 + r.Intn(len(tail))
	torn := append([]byte{}, full[:sizeBefore]...)
	var kind string
	switch id % 3 {
	case 0:
		// whole 4 KiB pages made it to disk, the rest did not
		kind = "page-aligned write"
		end := (sizeBefore + int64(cut)) / pageSize * pageSize
		if end < sizeBefore {
			end = sizeBefore
		}
		torn = append([]byte{}, full[:end]...)
	case 1:
		kind = "zero-filled extent"
		torn = append(torn, make([]byte, cut)...)
	default:
		kind = "stale sectors"
		junk := make([]byte, cut)
		r.Read(junk)
		torn = append(torn, junk...)
	}
	if err := os.WriteFile(seg, torn, 0644); err != nil {
		return err
	}
	cut = len(torn) - int(sizeBefore)

	got, dur, rerr := replay(dir)
	fmt.Printf("round %d (%s, %d stray bytes): open+replay %v, %d/%d synced records back",
		id, kind, cut, dur.Round(time.Microsecond), prefixOK(got, acked), len(acked))
	if rerr != nil {
		fmt.Printf(", error: %v", rerr)
	}
	fmt.Println()

	// Keep using the log after the restart.
	defer func() {
		if p := recover(); p != nil {
			fmt.Printf("  after restart: panic: %v\n", p)
		}
	}()
	w2, err := wal.Open(opts(dir))
	if err != nil {
		fmt.Printf("  reopen for writing failed: %v\n", err)
		return nil
	}
	var after [][]byte
	for i := 0; i < 50; i++ {
		b := record(r, 1_000_000+i)
		if _, err := w2.Write(b); err != nil {
			return err
		}
		after = append(after, b)
	}
	w2.Sync()
	w2.Close()
	got2, _, rerr2 := replay(dir)
	seen := 0
	for _, a := range after {
		for _, g := range got2 {
			if bytes.Equal(a, g) {
				seen++
				break
			}
		}
	}
	fmt.Printf("  after restart: wrote and synced %d more records, %d readable on next open",
		len(after), seen)
	if rerr2 != nil {
		fmt.Printf(", error: %v", rerr2)
	}
	fmt.Println()
	return nil
}

func main() {
	flag.Parse()
	r := rand.New(rand.NewSource(*flagSeed))
	for i := 1; i <= *flagRounds; i++ {
		if err := round(i, r); err != nil {
			fmt.Fprintln(os.Stderr, errors.Unwrap(err), err)
			os.Exit(1)
		}
	}
}

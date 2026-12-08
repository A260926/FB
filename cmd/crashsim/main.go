// Command crashsim simulates a power loss on a write ahead log and checks what
// comes back after reopening it.
//
// Each trial writes a run of entries, calls Sync (everything up to this point
// counts as acknowledged), keeps writing without syncing, closes the log and
// then damages the newest segment file the way a power cut can: the file is
// cut somewhere after the acknowledged data ("cut"), a run of zero bytes shows
// up at the end of the file ("zero"), or both ("mixed", the default).
//
// After the damage the log is reopened and checked:
//
//   - Open must succeed;
//   - every acknowledged entry must still be there with its original bytes;
//   - entries past the acknowledged point may be missing, but anything that is
//     returned must be exactly what was written at that index;
//   - a few more entries are appended, the log is closed and reopened, and
//     everything must read back again.
//
// Usage:
//
//	go run -mod=vendor ./cmd/crashsim                    # 200 trials, mixed damage
//	go run -mod=vendor ./cmd/crashsim -fault zero -v     # print every failing trial
//	go run -mod=vendor ./cmd/crashsim -bench             # time Open on a large log, clean and torn
package main

import (
	"bytes"
	"flag"
	"fmt"
	"math/rand"
	"os"
	"path/filepath"
	"sort"
	"time"

	"github.com/tidwall/wal"
)

var (
	trials  = flag.Int("trials", 200, "number of trials")
	seed    = flag.Int64("seed", 1, "random seed")
	fault   = flag.String("fault", "mixed", "damage to apply: cut, zero or mixed")
	segSize = flag.Int("segsize", 32<<10, "segment size in bytes")
	verbose = flag.Bool("v", false, "print every failing trial")
	bench   = flag.Bool("bench", false, "time Open on a large log instead, clean and with a torn newest entry")
	benchMB = flag.Int("bench-mb", 256, "size of the log built by -bench, in MB")
)

func main() {
	flag.Parse()
	if *bench {
		runBench()
		return
	}
	rng := rand.New(rand.NewSource(*seed))
	fails := map[string]int{}
	ok := 0
	for t := 0; t < *trials; t++ {
		kind, detail := trial(rng)
		if kind == "" {
			ok++
			continue
		}
		fails[kind]++
		if *verbose {
			fmt.Printf("trial %d: %s: %s\n", t, kind, detail)
		}
	}
	fmt.Printf("trials=%d ok=%d", *trials, ok)
	keys := make([]string, 0, len(fails))
	for k := range fails {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	for _, k := range keys {
		fmt.Printf(" %s=%d", k, fails[k])
	}
	fmt.Println()
	if ok != *trials {
		os.Exit(1)
	}
}

func options() *wal.Options {
	opts := *wal.DefaultOptions
	opts.NoSync = true
	opts.SegmentSize = *segSize
	return &opts
}

func entry(rng *rand.Rand) []byte {
	if rng.Intn(8) == 0 {
		return []byte{}
	}
	b := make([]byte, 1+rng.Intn(300))
	rng.Read(b)
	return b
}

// segments returns the segment files of the log in index order.
func segments(dir string) []string {
	var out []string
	fis, _ := os.ReadDir(dir)
	for _, fi := range fis {
		if len(fi.Name()) == 20 {
			out = append(out, filepath.Join(dir, fi.Name()))
		}
	}
	sort.Strings(out)
	return out
}

func fileSize(path string) int64 {
	fi, err := os.Stat(path)
	if err != nil {
		return 0
	}
	return fi.Size()
}

func writeSome(l *wal.Log, rng *rand.Rand, data *[][]byte, n int) error {
	for n > 0 {
		k := 1 + rng.Intn(6)
		if k > n {
			k = n
		}
		var b wal.Batch
		for i := 0; i < k; i++ {
			e := entry(rng)
			*data = append(*data, e)
			b.Write(uint64(len(*data)), e)
		}
		if k == 1 {
			if err := l.Write(uint64(len(*data)), (*data)[len(*data)-1]); err != nil {
				return err
			}
		} else if err := l.WriteBatch(&b); err != nil {
			return err
		}
		n -= k
	}
	return nil
}

func trial(rng *rand.Rand) (string, string) {
	dir, err := os.MkdirTemp("", "crashsim")
	if err != nil {
		panic(err)
	}
	defer os.RemoveAll(dir)
	opts := options()
	l, err := wal.Open(dir, opts)
	if err != nil {
		return "setup", err.Error()
	}
	var data [][]byte
	if err := writeSome(l, rng, &data, 20+rng.Intn(400)); err != nil {
		return "setup", err.Error()
	}
	if err := l.Sync(); err != nil {
		return "setup", err.Error()
	}
	acked := len(data)
	segs := segments(dir)
	ackTail, ackSize := segs[len(segs)-1], fileSize(segs[len(segs)-1])
	if err := writeSome(l, rng, &data, 1+rng.Intn(40)); err != nil {
		return "setup", err.Error()
	}
	if err := l.Close(); err != nil {
		return "setup", err.Error()
	}

	// Damage the newest segment file. Older segments were synced when the
	// log moved past them, so they are left alone.
	segs = segments(dir)
	tail := segs[len(segs)-1]
	size := fileSize(tail)
	var lo int64
	if tail == ackTail {
		lo = ackSize
	}
	mode := *fault
	if mode == "mixed" {
		mode = []string{"cut", "zero", "cutzero"}[rng.Intn(3)]
	}
	cut := size
	if mode == "cut" || mode == "cutzero" {
		if size > lo {
			cut = lo + rng.Int63n(size-lo)
		}
		if err := os.Truncate(tail, cut); err != nil {
			panic(err)
		}
	}
	zeros := 0
	if mode == "zero" || mode == "cutzero" {
		zeros = 1 + rng.Intn(4096)
		f, err := os.OpenFile(tail, os.O_WRONLY|os.O_APPEND, 0)
		if err != nil {
			panic(err)
		}
		f.Write(make([]byte, zeros))
		f.Close()
	}
	where := fmt.Sprintf("acked=%d written=%d mode=%s tail=%s size=%d cut=%d zeros=%d",
		acked, len(data), mode, filepath.Base(tail), size, cut, zeros)

	l, err = wal.Open(dir, opts)
	if err != nil {
		return "open_fail", fmt.Sprintf("%s: %v", where, err)
	}
	last, err := l.LastIndex()
	if err != nil {
		return "open_fail", fmt.Sprintf("%s: %v", where, err)
	}
	if last < uint64(acked) {
		l.Close()
		return "lost_acked", fmt.Sprintf("%s last=%d", where, last)
	}
	if last > uint64(len(data)) {
		l.Close()
		return "phantom", fmt.Sprintf("%s last=%d", where, last)
	}
	for i := uint64(1); i <= last; i++ {
		got, err := l.Read(i)
		if err != nil || !bytes.Equal(got, data[i-1]) {
			l.Close()
			return "bad_entry", fmt.Sprintf("%s index=%d err=%v", where, i, err)
		}
	}
	data = data[:last]
	for i := 0; i < 3; i++ {
		e := entry(rng)
		data = append(data, e)
		if err := l.Write(uint64(len(data)), e); err != nil {
			l.Close()
			return "append_after_recover", fmt.Sprintf("%s: %v", where, err)
		}
	}
	if err := l.Close(); err != nil {
		return "append_after_recover", fmt.Sprintf("%s: %v", where, err)
	}
	l, err = wal.Open(dir, opts)
	if err != nil {
		return "append_after_recover", fmt.Sprintf("%s: reopen: %v", where, err)
	}
	defer l.Close()
	last, _ = l.LastIndex()
	if last != uint64(len(data)) {
		return "append_after_recover", fmt.Sprintf("%s: reopen last=%d want=%d", where, last, len(data))
	}
	for i := uint64(1); i <= last; i++ {
		got, err := l.Read(i)
		if err != nil || !bytes.Equal(got, data[i-1]) {
			return "append_after_recover", fmt.Sprintf("%s: reopen index=%d err=%v", where, i, err)
		}
	}
	return "", ""
}

func runBench() {
	dir, err := os.MkdirTemp("", "crashsim-bench")
	if err != nil {
		panic(err)
	}
	defer os.RemoveAll(dir)
	opts := options()
	opts.SegmentSize = 32 << 20
	l, err := wal.Open(dir, opts)
	if err != nil {
		panic(err)
	}
	rng := rand.New(rand.NewSource(*seed))
	payload := make([]byte, 512)
	rng.Read(payload)
	var b wal.Batch
	var idx uint64
	// Leave the newest segment about half full.
	total := int64(*benchMB)<<20 + int64(opts.SegmentSize/2)
	for written := int64(0); written < total; {
		b.Clear()
		for i := 0; i < 256; i++ {
			idx++
			n := 64 + rng.Intn(400)
			b.Write(idx, payload[:n])
			written += int64(n) + 2
		}
		if err := l.WriteBatch(&b); err != nil {
			panic(err)
		}
	}
	if err := l.Close(); err != nil {
		panic(err)
	}
	median := func(torn bool) (float64, error) {
		var times []time.Duration
		for i := 0; i < 7; i++ {
			want := idx
			if torn {
				// cut the newest entry short, as a power cut would
				segs := segments(dir)
				tail := segs[len(segs)-1]
				if err := os.Truncate(tail, fileSize(tail)-1); err != nil {
					return 0, err
				}
				want = idx - uint64(i) - 1
			}
			start := time.Now()
			l, err := wal.Open(dir, opts)
			if err != nil {
				return 0, err
			}
			times = append(times, time.Since(start))
			last, _ := l.LastIndex()
			l.Close()
			if last != want {
				return 0, fmt.Errorf("last index %d, want %d", last, want)
			}
		}
		sort.Slice(times, func(i, j int) bool { return times[i] < times[j] })
		return float64(times[len(times)/2].Microseconds()) / 1000, nil
	}
	clean, err := median(false)
	if err != nil {
		panic(err)
	}
	fmt.Printf("entries=%d segments=%d open_ms=%.2f", idx, len(segments(dir)), clean)
	torn, err := median(true)
	if err != nil {
		fmt.Printf(" recover_ms=failed (%v)\n", err)
		os.Exit(1)
	}
	fmt.Printf(" recover_ms=%.2f\n", torn)
}

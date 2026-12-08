// Copyright IBM Corp. 2020, 2025
// SPDX-License-Identifier: MPL-2.0

// powercut drives the WAL the way a raft leader does (one writer appending
// batches, segments rolling over) and cuts the power at a random operation in
// every cycle. After each restart it checks what came back against what the
// writer was told is durable.
//
//	powercut -seed 7 -cycles 200            # crash/restart soak
//	powercut -mode bench -dir /tmp/w -build # build a large unclean log once
//	powercut -mode bench -dir /tmp/w        # time re-opening it
package main

import (
	"bytes"
	"encoding/binary"
	"encoding/json"
	"flag"
	"fmt"
	"math/rand"
	"os"
	"path/filepath"
	"sort"
	"time"

	"github.com/hashicorp/go-hclog"
	"github.com/hashicorp/raft"
	wal "github.com/hashicorp/raft-wal"
	"github.com/hashicorp/raft-wal/metadb"
	"github.com/hashicorp/raft-wal/segment"
)

type config struct {
	mode     string
	dir      string
	seed     int64
	cycles   int
	segSize  int
	pageSize int64
	maxOps   int
	maxBatch int
	minSize  int
	maxSize  int
	bigProb  float64
	bigMin   int
	bigMax   int
	verbose  bool

	build   bool
	entries int
	size    int
	reps    int
}

func main() {
	var c config
	flag.StringVar(&c.mode, "mode", "soak", "soak | bench")
	flag.StringVar(&c.dir, "dir", "", "data dir (soak: temp dir if empty)")
	flag.Int64Var(&c.seed, "seed", 1, "random seed")
	flag.IntVar(&c.cycles, "cycles", 100, "crash/restart cycles")
	flag.IntVar(&c.segSize, "seg", 0, "segment size limit in bytes (soak default 128 KiB, bench default 64 MiB)")
	flag.Int64Var(&c.pageSize, "page", 4096, "page size used for torn writes")
	flag.IntVar(&c.maxOps, "maxops", 300, "power is cut somewhere in the first N mutating ops of a cycle")
	flag.IntVar(&c.maxBatch, "batch", 24, "max entries per StoreLogs call")
	flag.IntVar(&c.minSize, "min", 40, "min entry size")
	flag.IntVar(&c.maxSize, "max", 300, "max entry size")
	flag.Float64Var(&c.bigProb, "big", 0.02, "probability an entry is large")
	flag.IntVar(&c.bigMin, "bigmin", 6*1024, "min large entry size")
	flag.IntVar(&c.bigMax, "bigmax", 20*1024, "max large entry size")
	flag.BoolVar(&c.verbose, "v", false, "print every cycle")
	flag.BoolVar(&c.build, "build", false, "bench: (re)build the data dir")
	flag.IntVar(&c.entries, "entries", 500000, "bench: entries to write")
	flag.IntVar(&c.size, "size", 96, "bench: entry payload size")
	flag.IntVar(&c.reps, "reps", 5, "bench: open repetitions")
	flag.Parse()
	if c.segSize == 0 {
		c.segSize = 128 * 1024
		if c.mode == "bench" {
			c.segSize = 64 * 1024 * 1024
		}
	}

	switch c.mode {
	case "soak":
		os.Exit(soak(c))
	case "bench":
		os.Exit(bench(c))
	default:
		fmt.Fprintln(os.Stderr, "unknown mode", c.mode)
		os.Exit(2)
	}
}

func payload(rng *rand.Rand, idx uint64, epoch int, size int) []byte {
	if size < 16 {
		size = 16
	}
	b := make([]byte, size)
	binary.LittleEndian.PutUint64(b[0:8], idx)
	binary.LittleEndian.PutUint64(b[8:16], uint64(epoch))
	rng.Read(b[16:])
	return b
}

type result struct {
	Seed       int64    `json:"seed"`
	Cycles     int      `json:"cycles"`
	Crashes    int      `json:"crashes"`
	Reverted   int      `json:"reverted_pages"`
	Rotations  int      `json:"segments"`
	LastIndex  uint64   `json:"last_index"`
	Violations int      `json:"violations"`
	Samples    []string `json:"samples,omitempty"`
}

func soak(c config) int {
	dir := c.dir
	if dir != "" {
		if err := os.MkdirAll(dir, 0755); err != nil {
			fmt.Fprintln(os.Stderr, err)
			return 2
		}
	}
	if dir == "" {
		d, err := os.MkdirTemp("", "powercut-*")
		if err != nil {
			fmt.Fprintln(os.Stderr, err)
			return 2
		}
		defer os.RemoveAll(d)
		dir = d
	}
	rng := rand.New(rand.NewSource(c.seed))
	res := result{Seed: c.seed, Cycles: c.cycles}

	durable := map[uint64][]byte{} // what the writer was told is on disk
	var acked uint64
	inflight := map[uint64][]byte{}
	var attempted uint64

	violate := func(cycle int, format string, args ...interface{}) {
		res.Violations++
		msg := fmt.Sprintf("cycle %d: ", cycle) + fmt.Sprintf(format, args...)
		if len(res.Samples) < 8 {
			res.Samples = append(res.Samples, msg)
		}
		if c.verbose {
			fmt.Fprintln(os.Stderr, msg)
		}
	}

	logger := hclog.NewNullLogger()
	fatal := false

	for cycle := 0; cycle < c.cycles && !fatal; cycle++ {
		cfs := newCrashFS(c.pageSize, 1+rng.Intn(c.maxOps))
		meta := &crashMeta{fs: cfs}
		w, err := wal.Open(dir,
			wal.WithSegmentFiler(segment.NewFiler(dir, cfs)),
			wal.WithMetaStore(meta),
			wal.WithSegmentSize(c.segSize),
			wal.WithLogger(logger),
		)
		if err != nil {
			if cfs.isCrashed() {
				res.Crashes++
				res.Reverted += cfs.powerLoss(rng)
				continue
			}
			violate(cycle, "reopen failed: %v", err)
			fatal = true
			break
		}

		// ---- check what came back ----
		last, err := w.LastIndex()
		if err != nil {
			violate(cycle, "LastIndex: %v", err)
		}
		first, _ := w.FirstIndex()
		if acked > 0 && first != 1 {
			violate(cycle, "FirstIndex=%d, expected 1", first)
		}
		if last < acked {
			violate(cycle, "acknowledged entries lost: LastIndex=%d < acked=%d", last, acked)
		}
		if last > attempted {
			violate(cycle, "LastIndex=%d beyond anything ever written (%d)", last, attempted)
		}
		// Entries past acked that came back must be exactly what was in flight.
		lo := uint64(1)
		if last > 600 {
			lo = last - 600
		}
		var lg raft.Log
		for i := lo; i <= last; i++ {
			want, ok := durable[i]
			if i > acked {
				want, ok = inflight[i]
			}
			if !ok {
				violate(cycle, "index %d returned but never written", i)
				break
			}
			if err := w.GetLog(i, &lg); err != nil {
				violate(cycle, "GetLog(%d): %v", i, err)
				break
			}
			if !bytes.Equal(lg.Data, want) {
				violate(cycle, "GetLog(%d) content differs from what was written", i)
				break
			}
		}
		// Adopt what survived, forget the rest.
		for i := acked + 1; i <= last; i++ {
			if d, ok := inflight[i]; ok {
				durable[i] = d
			}
		}
		for i := last + 1; i <= attempted; i++ {
			delete(durable, i)
		}
		if last > acked || last < acked {
			acked = last
		}
		attempted = acked
		inflight = map[uint64][]byte{}

		// ---- keep writing until the power goes ----
		next := acked + 1
		for {
			n := 1 + rng.Intn(c.maxBatch)
			logs := make([]*raft.Log, n)
			for k := 0; k < n; k++ {
				size := c.minSize + rng.Intn(c.maxSize-c.minSize+1)
				if rng.Float64() < c.bigProb {
					size = c.bigMin + rng.Intn(c.bigMax-c.bigMin+1)
				}
				d := payload(rng, next, cycle, size)
				logs[k] = &raft.Log{Index: next, Term: uint64(cycle + 1), Type: raft.LogCommand, Data: d}
				inflight[next] = d
				next++
			}
			attempted = next - 1
			err := w.StoreLogs(logs)
			if err != nil {
				if !cfs.isCrashed() {
					violate(cycle, "StoreLogs(%d..%d) failed with the disk still healthy: %v", logs[0].Index, logs[n-1].Index, err)
				}
				break
			}
			for _, l := range logs {
				durable[l.Index] = l.Data
				delete(inflight, l.Index)
			}
			acked = attempted
		}
		res.Crashes++
		res.Reverted += cfs.powerLoss(rng)
		// Release the dead instance's file handles; nothing it does can reach
		// the disk any more.
		w.Close()
	}

	// Final clean open and full scan.
	if !fatal {
		w, err := wal.Open(dir, wal.WithSegmentSize(c.segSize), wal.WithLogger(logger),
			wal.WithMetaStore(&crashMeta{fs: newCrashFS(c.pageSize, 0)}))
		if err != nil {
			violate(c.cycles, "final open failed: %v", err)
		} else {
			last, _ := w.LastIndex()
			res.LastIndex = last
			if last < acked {
				violate(c.cycles, "final: acknowledged entries lost: LastIndex=%d < acked=%d", last, acked)
			}
			var lg raft.Log
			// Everything near the end, plus a deterministic sample of the rest.
			check := []uint64{}
			for i := uint64(1); i <= last && i <= acked; i++ {
				if i+2000 > acked || i%37 == 0 {
					check = append(check, i)
				}
			}
			for _, i := range check {
				if err := w.GetLog(i, &lg); err != nil {
					violate(c.cycles, "final GetLog(%d): %v", i, err)
					break
				}
				if !bytes.Equal(lg.Data, durable[i]) {
					violate(c.cycles, "final GetLog(%d) content differs", i)
					break
				}
			}
			w.Close()
		}
		files, _ := filepath.Glob(filepath.Join(dir, "*.wal"))
		res.Rotations = len(files)
	}

	out, _ := json.Marshal(res)
	fmt.Println(string(out))
	if res.Violations > 0 {
		return 1
	}
	return 0
}

func bench(c config) int {
	if c.dir == "" {
		fmt.Fprintln(os.Stderr, "bench needs -dir")
		return 2
	}
	logger := hclog.NewNullLogger()
	if c.build {
		os.RemoveAll(c.dir)
		if err := os.MkdirAll(c.dir, 0755); err != nil {
			fmt.Fprintln(os.Stderr, err)
			return 2
		}
		rng := rand.New(rand.NewSource(c.seed))
		// Build through the crash-simulating FS with power never cut: it skips
		// the per-batch fsync so building a big log takes seconds, not minutes.
		meta := &metadb.BoltMetaDB{}
		w, err := wal.Open(c.dir, wal.WithSegmentSize(c.segSize), wal.WithLogger(logger), wal.WithMetaStore(meta),
			wal.WithSegmentFiler(segment.NewFiler(c.dir, newCrashFS(c.pageSize, 0))))
		if err != nil {
			fmt.Fprintln(os.Stderr, err)
			return 2
		}
		idx := uint64(1)
		for idx <= uint64(c.entries) {
			n := 64
			logs := make([]*raft.Log, 0, n)
			for k := 0; k < n && idx <= uint64(c.entries); k++ {
				logs = append(logs, &raft.Log{Index: idx, Term: 1, Data: payload(rng, idx, 0, c.size)})
				idx++
			}
			if err := w.StoreLogs(logs); err != nil {
				fmt.Fprintln(os.Stderr, err)
				return 2
			}
		}
		// Leave without a clean shutdown: the process just stops.
		meta.Close()
		return 0
	}

	times := make([]float64, 0, c.reps)
	var last uint64
	for r := 0; r < c.reps; r++ {
		t0 := time.Now()
		w, err := wal.Open(c.dir, wal.WithSegmentSize(c.segSize), wal.WithLogger(logger))
		if err != nil {
			fmt.Fprintln(os.Stderr, "open:", err)
			return 1
		}
		last, _ = w.LastIndex()
		times = append(times, float64(time.Since(t0).Microseconds())/1000)
		w.Close()
	}
	sort.Float64s(times)
	out, _ := json.Marshal(map[string]interface{}{
		"last_index": last,
		"open_ms":    times,
		"median_ms":  times[len(times)/2],
	})
	fmt.Println(string(out))
	return 0
}

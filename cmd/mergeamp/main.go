// Merge workload driver for nutsdb (BTree buckets, merge v2 + hint files).
//
//	-mode wa     one process: load a cold key set, then rounds of hot churn and
//	             cold deletes with a Merge after each round. Reports how many
//	             bytes merges wrote compared to user writes, disk usage after
//	             each Merge relative to live payload, and whether a reopen
//	             returns exactly the expected contents.
//	-mode crash  kill -9 a writer process (writes, deletes, background merges,
//	             concurrent readers) at random moments, reopen, check every
//	             acknowledged write and delete, merge again, reopen, check.
package main

import (
	"bufio"
	"bytes"
	"errors"
	"flag"
	"fmt"
	"hash/crc32"
	"math/rand"
	"os"
	"os/exec"
	"path/filepath"
	"sort"
	"strconv"
	"strings"
	"sync"
	"sync/atomic"
	"syscall"
	"time"

	"github.com/nutsdb/nutsdb"
)

const bucket = "kv"

// entryHeader is the fixed per-record header of the data file format.
const entryHeader = 27

var segSize = int64(1 << 20)

func options(dir string) nutsdb.Options {
	opt := nutsdb.DefaultOptions
	opt.Dir = dir
	opt.SegmentSize = segSize
	opt.SyncEnable = false
	opt.EnableHintFile = true
	opt.EnableMergeV2 = true
	opt.MergeInterval = 0
	opt.RWMode = nutsdb.FileIO
	return opt
}

// value is self-describing: key, version, crc of the padding.
func value(key string, ver int) []byte {
	r := rand.New(rand.NewSource(int64(crc32.ChecksumIEEE([]byte(key)))*7919 + int64(ver)))
	n := 60 + r.Intn(260)
	if strings.HasPrefix(key, "c") {
		n = 180 + r.Intn(60)
	}
	pad := make([]byte, n)
	r.Read(pad)
	return []byte(fmt.Sprintf("%s#%d#%08x#%s", key, ver, crc32.ChecksumIEEE(pad), pad))
}

func wellFormed(key string, v []byte) bool {
	parts := bytes.SplitN(v, []byte("#"), 4)
	if len(parts) != 4 || string(parts[0]) != key {
		return false
	}
	ver, err := strconv.Atoi(string(parts[1]))
	if err != nil {
		return false
	}
	return bytes.Equal(v, value(key, ver))
}

func openDB(dir string) (*nutsdb.DB, error) {
	return nutsdb.Open(options(dir))
}

func ensureBucket(db *nutsdb.DB) error {
	return db.Update(func(tx *nutsdb.Tx) error {
		if tx.ExistBucket(nutsdb.DataStructureBTree, bucket) {
			return nil
		}
		return tx.NewKVBucket(bucket)
	})
}

// dump reads every key through a fresh transaction.
func dump(db *nutsdb.DB) (map[string][]byte, error) {
	out := map[string][]byte{}
	err := db.View(func(tx *nutsdb.Tx) error {
		keys, vals, err := tx.GetAll(bucket)
		if err != nil {
			if errors.Is(err, nutsdb.ErrBucketEmpty) || errors.Is(err, nutsdb.ErrBucketNotExist) {
				return nil
			}
			return err
		}
		for i := range keys {
			out[string(keys[i])] = append([]byte(nil), vals[i]...)
		}
		return nil
	})
	return out, err
}

// usedBytes: data files are preallocated, so count up to the last non-zero byte.
func usedBytes(path string) int64 {
	b, err := os.ReadFile(path)
	if err != nil {
		return 0
	}
	i := len(b) - 1
	for i >= 0 && b[i] == 0 {
		i--
	}
	return int64(i + 1)
}

func dataFiles(dir string) (user, merge map[string]int64) {
	user, merge = map[string]int64{}, map[string]int64{}
	ents, _ := os.ReadDir(dir)
	for _, e := range ents {
		n := e.Name()
		if !strings.HasSuffix(n, ".dat") {
			continue
		}
		sz := usedBytes(filepath.Join(dir, n))
		if strings.HasPrefix(n, "merge_") {
			merge[n] = sz
		} else {
			user[n] = sz
		}
	}
	return
}

// ---------------------------------------------------------------- wa mode

func runWA(seed int64, cold, hot, rounds, opsPerRound, coldDelPct int) {
	dir, _ := os.MkdirTemp("", "nutswa")
	defer os.RemoveAll(dir)
	r := rand.New(rand.NewSource(seed))
	db, err := openDB(dir)
	must(err)
	must(ensureBucket(db))

	model := map[string]int{} // key -> version, absent = deleted
	ver := 0
	put := func(tx *nutsdb.Tx, k string) error {
		ver++
		model[k] = ver
		return tx.Put(bucket, []byte(k), value(k, ver), 0)
	}
	batch := func(keys []string, del []bool) {
		must(db.Update(func(tx *nutsdb.Tx) error {
			for i, k := range keys {
				if del != nil && del[i] {
					if _, ok := model[k]; !ok {
						continue
					}
					delete(model, k)
					if err := tx.Delete(bucket, []byte(k)); err != nil {
						return err
					}
					continue
				}
				if err := put(tx, k); err != nil {
					return err
				}
			}
			return nil
		}))
	}
	for i := 0; i < cold; i += 200 {
		var ks []string
		for j := i; j < i+200 && j < cold; j++ {
			ks = append(ks, fmt.Sprintf("c%06d", j))
		}
		batch(ks, nil)
	}

	userSeen := map[string]int64{}
	var mergeBytes int64
	maxSpace := 0.0
	snapshotUser := func() {
		u, _ := dataFiles(dir)
		for n, s := range u {
			if s > userSeen[n] {
				userSeen[n] = s
			}
		}
	}
	doMerge := func() {
		snapshotUser()
		before := map[string]bool{}
		_, m0 := dataFiles(dir)
		for n := range m0 {
			before[n] = true
		}
		if err := db.Merge(); err != nil && !errors.Is(err, nutsdb.ErrDontNeedMerge) {
			must(err)
		}
		u, m := dataFiles(dir)
		for n, s := range m {
			if !before[n] {
				mergeBytes += s
			}
		}
		var disk int64
		for _, s := range u {
			disk += s
		}
		for _, s := range m {
			disk += s
		}
		var live int64
		for k, v := range model {
			live += entryHeader + int64(len(k)+len(value(k, v)))
		}
		if sp := float64(disk)/float64(live) - 1; sp > maxSpace {
			maxSpace = sp
		}
	}
	// setup: the cold set is compacted once; only what follows is counted
	if err := db.Merge(); err != nil && !errors.Is(err, nutsdb.ErrDontNeedMerge) {
		must(err)
	}
	setupSize, _ := dataFiles(dir)

	for rd := 0; rd < rounds; rd++ {
		for op := 0; op < opsPerRound; op += 50 {
			var ks []string
			var del []bool
			for j := 0; j < 50; j++ {
				if r.Intn(100) < coldDelPct {
					ks = append(ks, fmt.Sprintf("c%06d", r.Intn(cold)))
					del = append(del, true)
				} else {
					ks = append(ks, fmt.Sprintf("h%05d", r.Intn(hot)))
					del = append(del, r.Intn(10) == 0)
				}
			}
			batch(ks, del)
		}
		doMerge()
	}
	snapshotUser()
	var userBytes int64
	for n, s := range userSeen {
		userBytes += s - setupSize[n]
	}
	must(db.Close())

	// reopen twice (second time after one more merge) and compare
	bad := 0
	for pass := 0; pass < 2; pass++ {
		db, err = openDB(dir)
		must(err)
		got, err := dump(db)
		must(err)
		bad += diff(model, nil, got, nil)
		if pass == 0 {
			if err := db.Merge(); err != nil && !errors.Is(err, nutsdb.ErrDontNeedMerge) {
				must(err)
			}
		}
		must(db.Close())
	}
	wa := float64(userBytes+mergeBytes) / float64(userBytes)
	fmt.Printf("wa: user_bytes=%d merge_bytes=%d write_amp=%.3f max_garbage=%.3f live_keys=%d reopen_mismatch=%d\n",
		userBytes, mergeBytes, wa, maxSpace, len(model), bad)
}

// diff compares the expected model (key->version) with what the DB returned.
// pend lists keys whose last operation may or may not have landed (the op
// in flight when the writer was killed): version -1 means delete.
func diff(model map[string]int, pend map[string]int, got map[string][]byte, report func(string)) int {
	bad := 0
	note := func(s string) {
		bad++
		if report != nil {
			report(s)
		}
	}
	for k, v := range model {
		g, ok := got[k]
		if ok && bytes.Equal(g, value(k, v)) {
			continue
		}
		if pv, isPend := pend[k]; isPend {
			if (pv < 0 && !ok) || (pv >= 0 && ok && bytes.Equal(g, value(k, pv))) {
				continue
			}
		}
		if !ok {
			note("lost " + k)
		} else {
			note("stale " + k)
		}
	}
	for k, g := range got {
		if _, ok := model[k]; ok {
			continue
		}
		if pv, isPend := pend[k]; isPend && pv >= 0 && bytes.Equal(g, value(k, pv)) {
			continue
		}
		_ = g
		note("resurrected " + k)
	}
	return bad
}

// ---------------------------------------------------------------- crash mode

// child: append-only op log next to the db: "I key ver" before commit
// (ver -1 = delete), "A" after the commit returned.
func runChild(dir string, seed int64, cold, hot, mergeEvery, coldDelPct int) {
	r := rand.New(rand.NewSource(seed))
	db, err := openDB(filepath.Join(dir, "db"))
	if err != nil {
		fmt.Fprintln(os.Stderr, "child open:", err)
		os.Exit(3)
	}
	must(ensureBucket(db))
	lf, err := os.OpenFile(filepath.Join(dir, "ops.log"), os.O_CREATE|os.O_WRONLY|os.O_APPEND, 0644)
	must(err)
	w := bufio.NewWriter(lf)
	flush := func() { w.Flush() }
	ef, _ := os.OpenFile(filepath.Join(dir, "reader.err"), os.O_CREATE|os.O_WRONLY|os.O_APPEND, 0644)

	vers := readVersions(filepath.Join(dir, "ops.log"))
	maxVer := 0
	for _, v := range vers {
		if v > maxVer {
			maxVer = v
		}
	}
	maxVer += 1000000 * (1 + int(seed%997))

	// first cycle: cold keys and stable keys
	if _, err := os.Stat(filepath.Join(dir, "loaded")); err != nil {
		for i := 0; i < cold; i += 200 {
			var ks []string
			for j := i; j < i+200 && j < cold; j++ {
				ks = append(ks, fmt.Sprintf("c%06d", j))
			}
			for j := 0; j < 10; j++ {
				ks = append(ks, fmt.Sprintf("s%04d", i/20+j))
			}
			for _, k := range ks {
				fmt.Fprintf(w, "I %s %d\n", k, 1)
			}
			flush()
			must(db.Update(func(tx *nutsdb.Tx) error {
				for _, k := range ks {
					if err := tx.Put(bucket, []byte(k), value(k, 1), 0); err != nil {
						return err
					}
				}
				return nil
			}))
			fmt.Fprintln(w, "A")
			flush()
		}
		if err := db.Merge(); err != nil && !errors.Is(err, nutsdb.ErrDontNeedMerge) {
			must(err)
		}
		os.WriteFile(filepath.Join(dir, "loaded"), nil, 0644)
	}

	// readers: stable keys must always read back exactly; any value must be well formed
	var stop atomic.Bool
	var rwg sync.WaitGroup
	for g := 0; g < 3; g++ {
		rwg.Add(1)
		go func(g int) {
			defer rwg.Done()
			rr := rand.New(rand.NewSource(seed*31 + int64(g)))
			for !stop.Load() {
				_ = db.View(func(tx *nutsdb.Tx) error {
					for i := 0; i < 20; i++ {
						var k string
						switch rr.Intn(3) {
						case 0:
							k = fmt.Sprintf("s%04d", rr.Intn(cold/20))
						case 1:
							k = fmt.Sprintf("c%06d", rr.Intn(cold))
						default:
							k = fmt.Sprintf("h%05d", rr.Intn(hot))
						}
						v, err := tx.Get(bucket, []byte(k))
						if err != nil {
							if k[0] == 's' && !errors.Is(err, nutsdb.ErrDBClosed) {
								fmt.Fprintf(ef, "stable %s: %v\n", k, err)
							}
							continue
						}
						if !wellFormed(k, v) || (k[0] == 's' && !bytes.Equal(v, value(k, 1))) {
							fmt.Fprintf(ef, "bad value for %s\n", k)
						}
					}
					return nil
				})
			}
		}(g)
	}

	var mergeRunning atomic.Bool
	ppid := os.Getppid()
	for op := 0; ; op++ {
		if op%64 == 0 && os.Getppid() != ppid {
			os.Exit(4) // the driver is gone
		}
		n := 1 + r.Intn(8)
		var ks []string
		var vs []int
		for j := 0; j < n; j++ {
			var k string
			v := -1
			if r.Intn(100) < coldDelPct {
				// cold keys are only ever deleted after the initial load
				k = fmt.Sprintf("c%06d", r.Intn(cold))
			} else {
				k = fmt.Sprintf("h%05d", r.Intn(hot))
				if r.Intn(4) != 0 {
					maxVer++
					v = maxVer
				}
			}
			ks = append(ks, k)
			vs = append(vs, v)
		}
		for j := range ks {
			fmt.Fprintf(w, "I %s %d\n", ks[j], vs[j])
		}
		flush()
		err := db.Update(func(tx *nutsdb.Tx) error {
			for j, k := range ks {
				if vs[j] < 0 {
					if err := tx.Delete(bucket, []byte(k)); err != nil && !errors.Is(err, nutsdb.ErrKeyNotFound) {
						return err
					}
					continue
				}
				if err := tx.Put(bucket, []byte(k), value(k, vs[j]), 0); err != nil {
					return err
				}
			}
			return nil
		})
		if err != nil {
			fmt.Fprintln(w, "X")
		} else {
			fmt.Fprintln(w, "A")
		}
		flush()
		if op%mergeEvery == mergeEvery-1 && !mergeRunning.Load() {
			mergeRunning.Store(true)
			go func() {
				_ = db.Merge()
				mergeRunning.Store(false)
			}()
		}
	}
}

func readVersions(path string) map[string]int {
	m, _, _ := replayLog(path)
	return m
}

// replayLog: model after all acknowledged groups, plus the in-flight group.
func replayLog(path string) (model map[string]int, pend map[string]int, ok bool) {
	model, pend = map[string]int{}, map[string]int{}
	f, err := os.Open(path)
	if err != nil {
		return model, pend, false
	}
	defer f.Close()
	sc := bufio.NewScanner(f)
	type op struct {
		k string
		v int
	}
	var group []op
	for sc.Scan() {
		line := sc.Text()
		switch {
		case strings.HasPrefix(line, "I "):
			p := strings.Fields(line)
			if len(p) != 3 {
				continue
			}
			v, _ := strconv.Atoi(p[2])
			group = append(group, op{p[1], v})
		case line == "A":
			for _, o := range group {
				if o.v < 0 {
					delete(model, o.k)
				} else {
					model[o.k] = o.v
				}
			}
			group = nil
		case line == "X":
			group = nil
		}
	}
	for _, o := range group {
		pend[o.k] = o.v
	}
	return model, pend, true
}

func runCrash(base int64, trials, cycles, cold, hot, mergeEvery, coldDelPct int, minMs, maxMs int, par int, verbose bool) {
	self, _ := os.Executable()
	var mu sync.Mutex
	var st struct{ trials, bad, lost, stale, resurrected, openErr, readerErr int }
	var wg sync.WaitGroup
	sem := make(chan struct{}, par)
	for t := 0; t < trials; t++ {
		wg.Add(1)
		sem <- struct{}{}
		go func(t int) {
			defer func() { <-sem; wg.Done() }()
			r := rand.New(rand.NewSource(base*7777 + int64(t)))
			dir, _ := os.MkdirTemp("", "nutscrash")
			defer os.RemoveAll(dir)
			var lost, stale, res, openErr, readerErr int
			bad := false
			report := func(s string) {
				switch {
				case strings.HasPrefix(s, "lost"):
					lost++
				case strings.HasPrefix(s, "stale"):
					stale++
				default:
					res++
				}
				if verbose {
					fmt.Printf("trial %d: %s\n", t, s)
				}
			}
			for c := 0; c < cycles && !bad; c++ {
				cmd := exec.Command(self, "-mode", "child", "-dir", dir,
					"-seed", strconv.FormatInt(base*1000+int64(t)*10+int64(c), 10),
					"-cold", strconv.Itoa(cold), "-hot", strconv.Itoa(hot), "-mergeevery", strconv.Itoa(mergeEvery), "-colddel", strconv.Itoa(coldDelPct), "-segkb", strconv.FormatInt(segSize/1024, 10))
				cmd.Stderr = os.Stderr
				if err := cmd.Start(); err != nil {
					panic(err)
				}
				done := make(chan error, 1)
				go func() { done <- cmd.Wait() }()
				wait := time.Duration(minMs+r.Intn(maxMs-minMs+1)) * time.Millisecond
				if c == 0 {
					wait += 400 * time.Millisecond
				}
				select {
				case err := <-done:
					if verbose {
						fmt.Printf("trial %d: child exited early: %v\n", t, err)
					}
					openErr++
					bad = true
					continue
				case <-time.After(wait):
				}
				cmd.Process.Signal(syscall.SIGKILL)
				<-done
				if _, err := os.Stat(filepath.Join(dir, "loaded")); err != nil {
					c-- // killed during the initial load; try again
					continue
				}
				model, pend, _ := replayLog(filepath.Join(dir, "ops.log"))
				for pass := 0; pass < 2; pass++ {
					db, err := openDB(filepath.Join(dir, "db"))
					if err != nil {
						openErr++
						bad = true
						if verbose {
							fmt.Printf("trial %d: reopen: %v\n", t, err)
						}
						break
					}
					got, err := dump(db)
					if err != nil {
						openErr++
						bad = true
						db.Close()
						break
					}
					if diff(model, pend, got, report) > 0 {
						bad = true
					}
					if pass == 0 {
						_ = db.Merge()
					}
					db.Close()
				}
				// what the DB holds now is the truth for the next cycle: resolve pending
				if !bad {
					db, _ := openDB(filepath.Join(dir, "db"))
					got, _ := dump(db)
					db.Close()
					lf, _ := os.OpenFile(filepath.Join(dir, "ops.log"), os.O_WRONLY|os.O_APPEND, 0644)
					keys := make([]string, 0, len(pend))
					for k := range pend {
						keys = append(keys, k)
					}
					sort.Strings(keys)
					fmt.Fprintln(lf, "X")
					for _, k := range keys {
						g, ok := got[k]
						if !ok {
							fmt.Fprintf(lf, "I %s -1\n", k)
						} else {
							parts := bytes.SplitN(g, []byte("#"), 3)
							fmt.Fprintf(lf, "I %s %s\n", k, parts[1])
						}
					}
					fmt.Fprintln(lf, "A")
					lf.Close()
				}
			}
			if b, err := os.ReadFile(filepath.Join(dir, "reader.err")); err == nil && len(b) > 0 {
				readerErr++
				bad = true
				if verbose {
					fmt.Printf("trial %d: reader: %s", t, firstLine(b))
				}
			}
			mu.Lock()
			st.trials++
			if bad {
				st.bad++
			}
			st.lost += lost
			st.stale += stale
			st.resurrected += res
			st.openErr += openErr
			st.readerErr += readerErr
			mu.Unlock()
		}(t)
	}
	wg.Wait()
	fmt.Printf("crash: trials=%d bad=%d lost=%d stale=%d resurrected=%d open_err=%d reader_err=%d\n",
		st.trials, st.bad, st.lost, st.stale, st.resurrected, st.openErr, st.readerErr)
}

func firstLine(b []byte) string {
	if i := bytes.IndexByte(b, '\n'); i >= 0 {
		return string(b[:i+1])
	}
	return string(b) + "\n"
}

func must(err error) {
	if err != nil {
		panic(err)
	}
}

func main() {
	mode := flag.String("mode", "wa", "wa | crash | child")
	seed := flag.Int64("seed", 1, "seed")
	cold := flag.Int("cold", 0, "cold keys (default 20000 for wa, 3000 for crash)")
	hot := flag.Int("hot", 0, "hot keys (default 2000 for wa, 800 for crash)")
	rounds := flag.Int("rounds", 8, "wa: rounds")
	ops := flag.Int("ops", 3000, "wa: key operations per round")
	coldDel := flag.Int("colddel", 0, "(default 2 for wa, 4 for crash) percent of operations deleting a cold key")
	trials := flag.Int("trials", 6, "crash: trials")
	cycles := flag.Int("cycles", 3, "crash: kill/reopen cycles per trial")
	mergeEvery := flag.Int("mergeevery", 60, "crash/child: background Merge every N write transactions")
	minMs := flag.Int("minms", 300, "crash: earliest kill")
	maxMs := flag.Int("maxms", 1500, "crash: latest kill")
	par := flag.Int("par", 6, "crash: trials in parallel")
	dir := flag.String("dir", "", "child: work dir")
	seg := flag.Int64("segkb", 0, "segment size KiB (default 1024 for wa, 128 for crash)")
	verbose := flag.Bool("v", false, "verbose")
	flag.Parse()
	def := func(p *int, wa, crash int) {
		if *p == 0 {
			if *mode == "wa" {
				*p = wa
			} else {
				*p = crash
			}
		}
	}
	def(cold, 20000, 3000)
	def(hot, 2000, 800)
	def(coldDel, 2, 4)
	if *seg == 0 {
		*seg = 1024
		if *mode != "wa" {
			*seg = 128
		}
	}
	segSize = *seg * 1024

	switch *mode {
	case "wa":
		runWA(*seed, *cold, *hot, *rounds, *ops, *coldDel)
	case "crash":
		runCrash(*seed, *trials, *cycles, *cold, *hot, *mergeEvery, *coldDel, *minMs, *maxMs, *par, *verbose)
	case "child":
		runChild(*dir, *seed, *cold, *hot, *mergeEvery, *coldDel)
	}
}

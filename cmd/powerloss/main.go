// powerloss replays what a power cut leaves in a buntdb data file and checks
// what comes back after a restart.
//
//	go run ./cmd/powerloss                      # 30 deterministic crash/restart scenarios
//	go run ./cmd/powerloss -seeds 1-500 -v      # more scenarios, print every failure
//	go run ./cmd/powerloss -mode residue        # restart time with zero residue at the tail
//
// Each scenario writes transactions, records the file size at the last
// confirmed point (Sync), keeps writing, then rebuilds the file the way a
// disk may leave it after losing power: the unconfirmed tail cut short, some
// of its pages read back as zeros, zero residue after the end. The database is
// reopened, used for another round of confirmed writes, cut again and
// reopened twice more.
package main

import (
	"errors"
	"flag"
	"fmt"
	"math/rand"
	"os"
	"path/filepath"
	"sort"
	"strconv"
	"strings"
	"syscall"
	"time"

	"github.com/tidwall/buntdb"
)

const pageSize = 4096

type op struct {
	del      bool
	key, val string
}

type txn []op

const alphabet = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_:{},\"\r\n$ "

func randVal(r *rand.Rand) string {
	n := r.Intn(700)
	b := make([]byte, n)
	for i := range b {
		if r.Intn(16) == 0 {
			b[i] = 0
		} else {
			b[i] = alphabet[r.Intn(len(alphabet))]
		}
	}
	return string(b)
}

func genTxns(r *rand.Rand, n, keyspace int) []txn {
	out := make([]txn, n)
	for i := range out {
		k := 1 + r.Intn(4)
		t := make(txn, 0, k)
		seen := map[string]bool{}
		for j := 0; j < k; j++ {
			key := fmt.Sprintf("k%04d", r.Intn(keyspace))
			if seen[key] {
				continue
			}
			seen[key] = true
			if r.Intn(8) == 0 {
				t = append(t, op{del: true, key: key})
			} else {
				t = append(t, op{key: key, val: randVal(r)})
			}
		}
		out[i] = t
	}
	return out
}

// state is key -> value; absence means deleted / never written.
type state map[string]string

func (s state) clone() state {
	c := make(state, len(s))
	for k, v := range s {
		c[k] = v
	}
	return c
}

func (s state) apply(t txn) {
	for _, o := range t {
		if o.del {
			delete(s, o.key)
		} else {
			s[o.key] = o.val
		}
	}
}

func runTxns(db *buntdb.DB, path string, ts []txn) ([]int64, error) {
	sizes := make([]int64, 0, len(ts))
	for _, t := range ts {
		err := db.Update(func(tx *buntdb.Tx) error {
			for _, o := range t {
				if o.del {
					if _, err := tx.Delete(o.key); err != nil && err != buntdb.ErrNotFound {
						return err
					}
				} else if _, _, err := tx.Set(o.key, o.val, nil); err != nil {
					return err
				}
			}
			return nil
		})
		if err != nil {
			return nil, err
		}
		fi, err := os.Stat(path)
		if err != nil {
			return nil, err
		}
		sizes = append(sizes, fi.Size())
	}
	return sizes, nil
}

func readAll(db *buntdb.DB) (state, error) {
	s := state{}
	err := db.View(func(tx *buntdb.Tx) error {
		return tx.Ascend("", func(k, v string) bool {
			s[k] = v
			return true
		})
	})
	return s, err
}

// damage builds the bytes that survive a power cut: everything up to ack is
// durable, the region written after it may be cut short, lose whole pages
// (read back as zeros), or be followed by zero residue left by the file system.
func damage(r *rand.Rand, b []byte, ack int64, txEnds []int64, mode string) []byte {
	out := append([]byte(nil), b...)
	n := int64(len(out))
	switch mode {
	case "cut":
		out = out[:ack+r.Int63n(n-ack+1)]
	case "pages":
		for p := ack / pageSize; p*pageSize < n; p++ {
			if r.Intn(5) < 2 {
				lo, hi := p*pageSize, (p+1)*pageSize
				if lo < ack {
					lo = ack
				}
				if hi > n {
					hi = n
				}
				for i := lo; i < hi; i++ {
					out[i] = 0
				}
			}
		}
		if r.Intn(2) == 0 {
			out = out[:ack+r.Int63n(n-ack+1)]
		}
	case "gap":
		// a whole run of later transactions never reached the disk while
		// the transactions after them did.
		if len(txEnds) >= 3 {
			i := r.Intn(len(txEnds) - 2)
			j := i + 1 + r.Intn(len(txEnds)-i-2)
			start := ack
			if i > 0 {
				start = txEnds[i-1]
			}
			for x := start; x < txEnds[j]; x++ {
				out[x] = 0
			}
			last := txEnds[len(txEnds)-2]
			if n > last && r.Intn(2) == 0 {
				out = out[:last+r.Int63n(n-last)]
			}
		}
	}
	if r.Intn(2) == 0 {
		out = append(out, make([]byte, r.Intn(3)*pageSize+r.Intn(pageSize))...)
	}
	return out
}

// allowed reports whether got is a legal recovery of acked plus any subset of
// the unacknowledged transactions.
func checkState(got, acked state, unacked []txn) []string {
	cand := map[string]map[string]bool{} // key -> allowed values ("" key absent encoded by present flag)
	absentOK := map[string]bool{}
	keys := map[string]bool{}
	for k := range acked {
		keys[k] = true
	}
	for _, t := range unacked {
		for _, o := range t {
			keys[o.key] = true
		}
	}
	for k := range keys {
		cand[k] = map[string]bool{}
		if v, ok := acked[k]; ok {
			cand[k][v] = true
		} else {
			absentOK[k] = true
		}
	}
	for _, t := range unacked {
		for _, o := range t {
			if o.del {
				absentOK[o.key] = true
			} else {
				cand[o.key][o.val] = true
			}
		}
	}
	var bad []string
	for k := range got {
		if !keys[k] {
			bad = append(bad, fmt.Sprintf("phantom key %q", k))
		}
	}
	for k := range keys {
		v, ok := got[k]
		if !ok {
			if !absentOK[k] {
				bad = append(bad, fmt.Sprintf("confirmed key %s missing", k))
			}
			continue
		}
		if !cand[k][v] {
			if _, was := acked[k]; was {
				bad = append(bad, fmt.Sprintf("key %s has a value that was never written for it (len %d)", k, len(v)))
			} else {
				bad = append(bad, fmt.Sprintf("key %s resurrected or mangled", k))
			}
		}
	}
	sort.Strings(bad)
	if len(bad) > 3 {
		bad = append(bad[:3], fmt.Sprintf("... %d more", len(bad)-3))
	}
	return bad
}

func openQuiet(path string) (*buntdb.DB, error) {
	db, err := buntdb.Open(path)
	if err != nil {
		return nil, err
	}
	if err := db.SetConfig(buntdb.Config{SyncPolicy: buntdb.Never, AutoShrinkDisabled: true}); err != nil {
		db.Close()
		return nil, err
	}
	return db, nil
}

type result struct {
	Seed   int64  `json:"seed"`
	Modes  string `json:"modes"`
	Stage  string `json:"stage,omitempty"`
	Detail string `json:"detail,omitempty"`
}

var modes = []string{"cut", "pages", "gap"}

func scenario(seed int64, dir string) (res result) {
	r := rand.New(rand.NewSource(seed))
	res.Seed = seed
	path := filepath.Join(dir, fmt.Sprintf("s%d.db", seed))
	os.Remove(path)
	defer os.Remove(path)
	fail := func(stage, f string, a ...interface{}) result {
		res.Stage = stage
		res.Detail = fmt.Sprintf(f, a...)
		return res
	}
	keyspace := 30 + r.Intn(200)

	// round 1: build a log, confirm a prefix, keep writing, cut the power.
	db, err := openQuiet(path)
	if err != nil {
		return fail("setup", "%v", err)
	}
	acked := genTxns(r, 40+r.Intn(160), keyspace)
	if _, err := runTxns(db, path, acked); err != nil {
		return fail("setup", "%v", err)
	}
	if err := db.Sync(); err != nil {
		return fail("setup", "sync: %v", err)
	}
	fi, _ := os.Stat(path)
	ack := fi.Size()
	unacked := genTxns(r, 3+r.Intn(14), keyspace)
	ends, err := runTxns(db, path, unacked)
	if err != nil {
		return fail("setup", "%v", err)
	}
	db.Close()
	raw, err := os.ReadFile(path)
	if err != nil {
		return fail("setup", "%v", err)
	}
	m1 := modes[r.Intn(len(modes))]
	img := damage(r, raw, ack, ends, m1)
	res.Modes = m1
	if err := os.WriteFile(path, img, 0644); err != nil {
		return fail("setup", "%v", err)
	}
	model := state{}
	for _, t := range acked {
		model.apply(t)
	}

	db, err = openQuiet(path)
	if err != nil {
		return fail("reopen-1", "Open: %v", err)
	}
	got, err := readAll(db)
	if err != nil {
		db.Close()
		return fail("reopen-1", "read: %v", err)
	}
	if bad := checkState(got, model, unacked); len(bad) > 0 {
		db.Close()
		return fail("reopen-1", "%s", strings.Join(bad, "; "))
	}

	// round 2: keep using the recovered database, confirm more, cut again.
	model = got.clone()
	acked2 := genTxns(r, 20+r.Intn(80), keyspace)
	if _, err := runTxns(db, path, acked2); err != nil {
		db.Close()
		return fail("write-2", "%v", err)
	}
	if err := db.Sync(); err != nil {
		db.Close()
		return fail("write-2", "sync: %v", err)
	}
	fi, _ = os.Stat(path)
	ack2 := fi.Size()
	unacked2 := genTxns(r, 3+r.Intn(10), keyspace)
	ends2, err := runTxns(db, path, unacked2)
	if err != nil {
		db.Close()
		return fail("write-2", "%v", err)
	}
	db.Close()
	for _, t := range acked2 {
		model.apply(t)
	}
	raw, err = os.ReadFile(path)
	if err != nil {
		return fail("write-2", "%v", err)
	}
	if int64(len(raw)) < ack2 {
		return fail("write-2", "file shorter than confirmed size")
	}
	m2 := modes[r.Intn(len(modes))]
	res.Modes += "," + m2
	if err := os.WriteFile(path, damage(r, raw, ack2, ends2, m2), 0644); err != nil {
		return fail("write-2", "%v", err)
	}
	db, err = openQuiet(path)
	if err != nil {
		return fail("reopen-2", "Open: %v", err)
	}
	got2, err := readAll(db)
	db.Close()
	if err != nil {
		return fail("reopen-2", "read: %v", err)
	}
	if bad := checkState(got2, model, unacked2); len(bad) > 0 {
		return fail("reopen-2", "%s", strings.Join(bad, "; "))
	}
	// a clean restart must see exactly the same data again.
	db, err = openQuiet(path)
	if err != nil {
		return fail("reopen-3", "Open: %v", err)
	}
	got3, err := readAll(db)
	db.Close()
	if err != nil {
		return fail("reopen-3", "read: %v", err)
	}
	if len(got3) != len(got2) {
		return fail("reopen-3", "%d keys after clean restart, %d before", len(got3), len(got2))
	}
	for k, v := range got2 {
		if got3[k] != v {
			return fail("reopen-3", "key %s changed across a clean restart", k)
		}
	}
	return res
}

func parseSeeds(s string) []int64 {
	var out []int64
	for _, part := range strings.Split(s, ",") {
		if part == "" {
			continue
		}
		if i := strings.Index(part, "-"); i > 0 {
			a, _ := strconv.ParseInt(part[:i], 10, 64)
			b, _ := strconv.ParseInt(part[i+1:], 10, 64)
			for x := a; x <= b; x++ {
				out = append(out, x)
			}
		} else {
			x, _ := strconv.ParseInt(part, 10, 64)
			out = append(out, x)
		}
	}
	return out
}

func cpuNow() time.Duration {
	var ru syscall.Rusage
	syscall.Getrusage(syscall.RUSAGE_SELF, &ru)
	return time.Duration(ru.Utime.Nano() + ru.Stime.Nano())
}

func main() {
	mode := flag.String("mode", "crash", "crash | residue")
	seeds := flag.String("seeds", "1-30", "crash: scenario seeds, e.g. 1-30,77")
	dir := flag.String("dir", "", "scratch directory (default: a temp dir)")
	n := flag.Int("n", 100000, "residue: number of set commands")
	zero := flag.Int64("zero", 192<<20, "residue: bytes of zero residue after the last command")
	verbose := flag.Bool("v", false, "crash: print every failing scenario")
	flag.Parse()

	d := *dir
	if d == "" {
		d, _ = os.MkdirTemp("", "powerloss")
		defer os.RemoveAll(d)
	}
	os.MkdirAll(d, 0755)

	switch *mode {
	case "crash":
		list := parseSeeds(*seeds)
		byStage := map[string]int{}
		shown := 0
		for _, s := range list {
			r := scenario(s, d)
			if r.Stage == "" {
				continue
			}
			byStage[r.Stage]++
			if *verbose || shown < 8 {
				shown++
				fmt.Printf("seed %-4d %-12s %-9s %s\n", r.Seed, r.Modes, r.Stage, r.Detail)
			}
		}
		fmt.Printf("%d scenarios, %d failed", len(list), sum(byStage))
		if len(byStage) > 0 {
			fmt.Printf(" %v", byStage)
		}
		fmt.Println()
	case "residue":
		p := filepath.Join(d, "residue.db")
		if err := buildResidue(p, *n, *zero); err != nil {
			fmt.Fprintln(os.Stderr, err)
			os.Exit(2)
		}
		fi, _ := os.Stat(p)
		fmt.Printf("file %.1f MiB\n", float64(fi.Size())/(1<<20))
		for i := 1; i <= 2; i++ {
			c0, t0 := cpuNow(), time.Now()
			db, err := buntdb.Open(p)
			c1, t1 := cpuNow(), time.Now()
			if err != nil {
				fmt.Printf("open #%d: %v\n", i, err)
				os.Exit(1)
			}
			var k int
			db.View(func(tx *buntdb.Tx) error { k, _ = tx.Len(); return nil })
			db.Close()
			fi, _ = os.Stat(p)
			fmt.Printf("open #%d: cpu %v, wall %v, %d keys, file now %.1f MiB\n",
				i, (c1 - c0).Round(time.Millisecond), t1.Sub(t0).Round(time.Millisecond), k, float64(fi.Size())/(1<<20))
		}
	default:
		fmt.Fprintln(os.Stderr, errors.New("unknown mode"))
		os.Exit(2)
	}
}

func buildResidue(path string, n int, zero int64) error {
	os.Remove(path)
	db, err := openQuiet(path)
	if err != nil {
		return err
	}
	r := rand.New(rand.NewSource(7))
	for i := 0; i < n; i += 200 {
		err := db.Update(func(tx *buntdb.Tx) error {
			for j := 0; j < 200 && i+j < n; j++ {
				k := fmt.Sprintf("series:%07d", r.Intn(n/2+1))
				if _, _, err := tx.Set(k, strings.Repeat("x", r.Intn(80))+strconv.Itoa(i+j), nil); err != nil {
					return err
				}
			}
			return nil
		})
		if err != nil {
			return err
		}
	}
	db.Close()
	f, err := os.OpenFile(path, os.O_WRONLY|os.O_APPEND, 0644)
	if err != nil {
		return err
	}
	defer f.Close()
	buf := make([]byte, 1<<20)
	for left := zero; left > 0; {
		c := int64(len(buf))
		if c > left {
			c = left
		}
		if _, err := f.Write(buf[:c]); err != nil {
			return err
		}
		left -= c
	}
	return nil
}

func sum(m map[string]int) int {
	t := 0
	for _, v := range m {
		t += v
	}
	return t
}

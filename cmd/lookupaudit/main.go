// Command lookupaudit replays customer-uploaded databases the way the
// lookup service consumes them: open, Verify, then decode every network's
// record into a generic value. Each step gets a fixed time allowance so a
// single upload cannot stall the whole replay; each file is replayed in its
// own child process, which is stopped once its heap passes 2 GiB.
//
// Usage:
//
//	go run ./cmd/lookupaudit [file.mmdb ...]
//
// Without arguments it replays the files in cmd/lookupaudit/testdata.
package main

import (
	"context"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"sort"
	"time"

	"github.com/oschwald/maxminddb-golang/v2"
)

const allowance = 5 * time.Second

type outcome struct {
	err     error
	note    string
	elapsed time.Duration
	alloc   uint64
}

func timed(fn func() (string, error)) (outcome, bool) {
	done := make(chan outcome, 1)
	go func() {
		var before, after runtime.MemStats
		runtime.ReadMemStats(&before)
		start := time.Now()
		note, err := fn()
		runtime.ReadMemStats(&after)
		done <- outcome{err: err, note: note, elapsed: time.Since(start), alloc: after.TotalAlloc - before.TotalAlloc}
	}()
	select {
	case o := <-done:
		return o, true
	case <-time.After(allowance):
		return outcome{}, false
	}
}

func report(file, step string, o outcome, finished bool) bool {
	if !finished {
		fmt.Printf("%-18s %-8s STILL RUNNING after %v\n", file, step, allowance)
		return false
	}
	status := "ok"
	if o.err != nil {
		status = "error: " + o.err.Error()
		if len(status) > 110 {
			status = status[:110] + "..."
		}
	}
	fmt.Printf("%-18s %-8s %8.1fms %9.1fMiB  %s %s\n", file, step,
		float64(o.elapsed.Microseconds())/1000, float64(o.alloc)/(1<<20), status, o.note)
	return true
}

const childEnv = "LOOKUPAUDIT_FILE"

func heapGuard() {
	for {
		time.Sleep(50 * time.Millisecond)
		var ms runtime.MemStats
		runtime.ReadMemStats(&ms)
		if ms.HeapAlloc > 2<<30 {
			fmt.Printf("%-18s heap passed 2 GiB, replay of this file stopped\n", filepath.Base(os.Getenv(childEnv)))
			os.Exit(3)
		}
	}
}

func replayOne(path string) int {
	go heapGuard()
	name := filepath.Base(path)
	buf, err := os.ReadFile(path)
	if err != nil {
		fmt.Printf("%-18s read error: %v\n", name, err)
		return 1
	}
	r, err := maxminddb.OpenBytes(buf)
	if err != nil {
		fmt.Printf("%-18s open     error: %v\n", name, err)
		return 0
	}
	stuck := 0
	o, ok := timed(func() (string, error) { return "", r.Verify() })
	if !report(name, "verify", o, ok) {
		stuck++
	}
	o, ok = timed(func() (string, error) {
		n, failed := 0, 0
		var firstErr error
		for res := range r.Networks() {
			if res.Err() != nil {
				return "", res.Err()
			}
			var v any
			if err := res.Decode(&v); err != nil {
				failed++
				if firstErr == nil {
					firstErr = fmt.Errorf("%s: %w", res.Prefix(), err)
				}
			}
			n++
		}
		return fmt.Sprintf("(%d networks, %d failed)", n, failed), firstErr
	})
	if !report(name, "lookups", o, ok) {
		stuck++
	}
	if stuck > 0 {
		return 2
	}
	return 0
}

func main() {
	if path := os.Getenv(childEnv); path != "" {
		os.Exit(replayOne(path))
	}
	files := os.Args[1:]
	if len(files) == 0 {
		files, _ = filepath.Glob(filepath.Join("cmd", "lookupaudit", "testdata", "*.mmdb"))
		sort.Strings(files)
	}
	self, err := os.Executable()
	if err != nil {
		fmt.Println(err)
		os.Exit(1)
	}
	bad := 0
	for _, path := range files {
		ctx, cancel := context.WithTimeout(context.Background(), 3*allowance)
		cmd := exec.CommandContext(ctx, self)
		cmd.Env = append(os.Environ(), childEnv+"="+path)
		cmd.Stdout, cmd.Stderr = os.Stdout, os.Stderr
		if err := cmd.Run(); err != nil {
			bad++
		}
		cancel()
	}
	if bad > 0 {
		fmt.Printf("%d of %d file(s) could not be replayed cleanly\n", bad, len(files))
		os.Exit(1)
	}
}

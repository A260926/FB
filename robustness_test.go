package regparser

import (
	"io"
	"os"
	"path/filepath"
	"runtime"
	"runtime/debug"
	"sync/atomic"
	"testing"
	"time"
)

type countingReaderAt struct {
	r     io.ReaderAt
	calls int64
}

func (c *countingReaderAt) ReadAt(p []byte, off int64) (int, error) {
	atomic.AddInt64(&c.calls, 1)
	return c.r.ReadAt(p, off)
}

// walkHive visits every key reachable from the root once, reading all
// of its values.
func walkHive(t *testing.T, reader io.ReaderAt) (keys, values int) {
	reg, err := NewRegistry(reader)
	if err != nil {
		t.Logf("open: %v", err)
		return
	}
	root := reg.OpenKey("")
	if root == nil {
		return
	}
	seen := map[int64]bool{}
	var walk func(nk *CM_KEY_NODE, depth int)
	walk = func(nk *CM_KEY_NODE, depth int) {
		if seen[nk.Offset] || depth > 512 {
			return
		}
		seen[nk.Offset] = true
		keys++
		for _, v := range nk.Values() {
			values++
			_ = v.ValueName()
			_ = v.ValueData()
		}
		for _, s := range nk.Subkeys() {
			_ = s.Name()
			walk(s, depth+1)
		}
	}
	walk(root, 0)
	return
}

// Damaged hives collected from the field. Parsing them must finish
// quickly, without crashing, and without unbounded memory use.
func TestDamagedHives(t *testing.T) {
	debug.SetMaxStack(256 << 20)
	files, _ := filepath.Glob("testdata/malformed/*.hive")
	if len(files) == 0 {
		t.Skip("no samples")
	}
	for _, f := range files {
		f := f
		t.Run(filepath.Base(f), func(t *testing.T) {
			fd, err := os.Open(f)
			if err != nil {
				t.Fatal(err)
			}
			defer fd.Close()

			done := make(chan struct{})
			go func() {
				var ms runtime.MemStats
				deadline := time.Now().Add(10 * time.Second)
				for {
					select {
					case <-done:
						return
					case <-time.After(20 * time.Millisecond):
					}
					runtime.ReadMemStats(&ms)
					if ms.HeapAlloc > 512<<20 {
						panic(f + ": heap above 512 MiB")
					}
					if time.Now().After(deadline) {
						panic(f + ": still parsing after 10s")
					}
				}
			}()
			defer close(done)
			keys, values := walkHive(t, fd)
			t.Logf("%d keys, %d values", keys, values)
		})
	}
}

// Walks the bundled NTUSER.DAT and reports how many reads it took.
func TestNTUSERWalk(t *testing.T) {
	fd, err := os.Open("testdata/NTUSER.DAT")
	if err != nil {
		t.Fatal(err)
	}
	defer fd.Close()
	cr := &countingReaderAt{r: fd}
	start := time.Now()
	keys, values := walkHive(t, cr)
	t.Logf("%d keys, %d values, %d ReadAt calls, %v", keys, values,
		atomic.LoadInt64(&cr.calls), time.Since(start))
	if keys != 1127 || values != 5602 {
		t.Fatalf("unexpected key/value count %d/%d", keys, values)
	}
}

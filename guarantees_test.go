package regparser

import (
	"os"
	"path/filepath"
	"runtime"
	"sync/atomic"
	"testing"
	"time"
)

// Baseline measured before the caching/bulk-read rewrite: a full walk
// of the bundled NTUSER.DAT issued this many ReadAt calls.
const baselineReadAtCalls = 322364

// TestReadAmplification asserts the full walk stays below 30% of the
// pre-optimization read count (requirement #4).
func TestReadAmplification(t *testing.T) {
	fd, err := os.Open("testdata/NTUSER.DAT")
	if err != nil {
		t.Fatal(err)
	}
	defer fd.Close()

	cr := &countingReaderAt{r: fd}
	keys, values := walkHive(t, cr)
	if keys != 1127 || values != 5602 {
		t.Fatalf("unexpected key/value count %d/%d", keys, values)
	}

	calls := atomic.LoadInt64(&cr.calls)
	limit := int64(baselineReadAtCalls * 30 / 100)
	if calls >= limit {
		t.Fatalf("ReadAt calls %d exceed 30%% budget %d", calls, limit)
	}
	t.Logf("ReadAt calls=%d (%.2f%% of baseline %d)",
		calls, 100*float64(calls)/baselineReadAtCalls,
		baselineReadAtCalls)
}

// TestDamagedHiveLimits enforces the per-file wall time (3s) and heap
// peak (32 MiB) budgets directly, in addition to the monitor in
// TestDamagedHives (requirement #2 and #5).
func TestDamagedHiveLimits(t *testing.T) {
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

			runtime.GC()
			var before runtime.MemStats
			runtime.ReadMemStats(&before)

			done := make(chan struct{})
			var peak uint64
			go func() {
				var ms runtime.MemStats
				for {
					select {
					case <-done:
						return
					case <-time.After(10 * time.Millisecond):
						runtime.ReadMemStats(&ms)
						if ms.HeapAlloc > peak {
							peak = ms.HeapAlloc
						}
					}
				}
			}()

			start := time.Now()
			keys, values := walkHive(t, fd)
			elapsed := time.Since(start)
			close(done)

			runtime.GC()
			var after runtime.MemStats
			runtime.ReadMemStats(&after)
			if after.HeapAlloc > peak {
				peak = after.HeapAlloc
			}

			if elapsed > 3*time.Second {
				t.Fatalf("walk took %v, want < 3s", elapsed)
			}
			if peak > 32<<20 {
				t.Fatalf("heap peak %d exceeds 32 MiB", peak)
			}
			// Every shipped sample still yields its reachable content.
			if keys == 0 || values == 0 {
				t.Fatalf("recovered no content: %d keys %d values", keys, values)
			}
			t.Logf("%d keys, %d values, %v, heap peak %d bytes",
				keys, values, elapsed, peak)
		})
	}
}

// TestTruncatedIntegerValueErrors checks requirement #3 end to end:
// a value whose declared integer length does not match its type is
// still enumerated, carries the recoverable bytes, and reports an
// error rather than panicking.
func TestTruncatedIntegerValueErrors(t *testing.T) {
	fd, err := os.Open("testdata/malformed/short_qword.hive")
	if err != nil {
		t.Fatal(err)
	}
	defer fd.Close()

	reg, err := NewRegistry(fd)
	if err != nil {
		t.Fatal(err)
	}
	root := reg.OpenKey("")
	if root == nil {
		t.Fatal("root key not recovered")
	}

	found := false
	for _, v := range root.Values() {
		vd := v.ValueData()
		if vd.Type == REG_QWORD {
			found = true
			if vd.Error == nil {
				t.Fatal("truncated QWORD value did not report an error")
			}
			if len(vd.Data) > 4 {
				t.Fatalf("recovered %d bytes from a 4 byte cell", len(vd.Data))
			}
		}
	}
	if !found {
		t.Fatal("damaged QWORD value was dropped instead of listed")
	}
}

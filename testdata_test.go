package rardecode

import (
	"bytes"
	"io"
	"os"
	"path/filepath"
	"runtime"
	"testing"
)

// TestTestdataArchives decodes the sample archives and reports how much
// output each produced and how much heap was allocated doing so.
func TestTestdataArchives(t *testing.T) {
	files, _ := filepath.Glob(filepath.Join("testdata", "*.rar"))
	if len(files) == 0 {
		t.Skip("no sample archives")
	}
	for _, name := range files {
		b, err := os.ReadFile(name)
		if err != nil {
			t.Fatal(err)
		}
		var m0, m1 runtime.MemStats
		runtime.GC()
		runtime.ReadMemStats(&m0)
		r, err := NewReader(bytes.NewReader(b))
		if err != nil {
			t.Fatalf("%s: %v", name, err)
		}
		var out int64
		nfiles := 0
		for {
			_, err := r.Next()
			if err == io.EOF {
				break
			}
			if err != nil {
				t.Fatalf("%s: %v", name, err)
			}
			n, err := io.Copy(io.Discard, r)
			if err != nil {
				t.Fatalf("%s: %v", name, err)
			}
			out += n
			nfiles++
		}
		runtime.ReadMemStats(&m1)
		t.Logf("%s: files=%d out=%d heap_alloc=%d", filepath.Base(name), nfiles, out, m1.TotalAlloc-m0.TotalAlloc)
	}
}

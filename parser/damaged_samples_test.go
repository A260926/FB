package parser

import (
	"bytes"
	"compress/gzip"
	"context"
	"io"
	"os"
	"path/filepath"
	"runtime"
	"testing"
)

// Journals collected from machines that crashed or ran out of disk while
// writing. Run with -v to see how much each one costs to read.
var damagedSamples = []string{
	"data_size.journal.gz",
	"zstd_size.journal.gz",
	"lz4_size.journal.gz",
}

func TestDamagedSamples(t *testing.T) {
	for _, name := range damagedSamples {
		t.Run(name, func(t *testing.T) {
			fd, err := os.Open(filepath.Join("testdata", "damaged", name))
			if err != nil {
				t.Fatal(err)
			}
			defer fd.Close()
			gz, err := gzip.NewReader(fd)
			if err != nil {
				t.Fatal(err)
			}
			data, err := io.ReadAll(gz)
			if err != nil {
				t.Fatal(err)
			}

			var before, after runtime.MemStats
			runtime.GC()
			runtime.ReadMemStats(&before)

			journal, err := OpenFile(struct{ io.ReaderAt }{bytes.NewReader(data)})
			if err != nil {
				t.Fatal(err)
			}
			entries := 0
			for range journal.GetLogs(context.Background()) {
				entries++
			}
			journal.Close()

			runtime.ReadMemStats(&after)
			t.Logf("%d bytes on disk, %d entries, %.1f MiB allocated",
				len(data), entries,
				float64(after.TotalAlloc-before.TotalAlloc)/(1<<20))
		})
	}
}

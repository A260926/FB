package parser_test

import (
	"bytes"
	"io"
	"os"
	"runtime"
	"testing"

	"github.com/stretchr/testify/assert"
	"www.velocidex.com/golang/go-ntfs/parser"
)

// openOnesBin opens the compressed ones.bin stream in the bundled test
// image.
func openOnesBin(t *testing.T, image string) (parser.RangeReaderAt, int64) {
	fd, err := os.Open(image)
	assert.NoError(t, err)

	ntfs, err := parser.GetNTFSContext(fd, 0, parser.GetDefaultOptions())
	assert.NoError(t, err)

	stream, err := parser.GetDataForPath(ntfs, "ones.bin")
	assert.NoError(t, err)

	return stream, parser.RangeSize(stream)
}

func readAll(t *testing.T, stream parser.RangeReaderAt, size int64, block int) []byte {
	out := make([]byte, 0, size)
	buf := make([]byte, block)
	for off := int64(0); off < size; {
		n, err := stream.ReadAt(buf, off)
		if n == 0 {
			if err == io.EOF {
				break
			}
			t.Fatalf("unexpected read error: %v", err)
		}
		out = append(out, buf[:n]...)
		off += int64(n)
	}
	return out
}

// Reading a compressed file in tiny sequential blocks must return the
// exact same bytes as reading it in large blocks.
func TestCompressedSmallBlockContentIdentical(t *testing.T) {
	stream, size := openOnesBin(t, "test_data/test.ntfs.dd")
	small := readAll(t, stream, size, 512)

	stream2, size2 := openOnesBin(t, "test_data/test.ntfs.dd")
	large := readAll(t, stream2, size2, 1024*1024)

	assert.Equal(t, size, int64(len(small)))
	assert.True(t, bytes.Equal(small, large),
		"small-block reads must be byte-identical to large-block reads")
}

// Small-block sequential reads of a compressed file must not reallocate
// the whole compression unit on every read. Before the fix this file
// produced ~350 MiB of cumulative allocations; the cached, pooled path
// stays well under a few MiB.
func TestCompressedSmallBlockAllocationsBounded(t *testing.T) {
	stream, size := openOnesBin(t, "test_data/test.ntfs.dd")
	buf := make([]byte, 512)

	var m0, m1 runtime.MemStats
	runtime.GC()
	runtime.ReadMemStats(&m0)

	for off := int64(0); off < size; {
		n, err := stream.ReadAt(buf, off)
		if n == 0 {
			if err == io.EOF {
				break
			}
			t.Fatalf("unexpected read error: %v", err)
		}
		off += int64(n)
	}

	runtime.ReadMemStats(&m1)
	allocated := m1.TotalAlloc - m0.TotalAlloc
	t.Logf("compressed small-block cumulative allocations: %d bytes", allocated)

	// Non-instrumented builds must stay far below the old ~350 MiB
	// behaviour. The race detector inflates every allocation, so under
	// -race we only assert the allocations stay bounded (they do not
	// grow with the number of reads).
	allocLimit := uint64(4 * 1024 * 1024)
	heapLimit := int64(1024 * 1024)
	if raceEnabled {
		allocLimit = 64 * 1024 * 1024
		heapLimit = 16 * 1024 * 1024
	}
	assert.Less(t, allocated, allocLimit,
		"cumulative allocations must stay bounded regardless of read count")

	// Resident heap growth must stay small too: no whole-file cache.
	grew := int64(m1.HeapAlloc) - int64(m0.HeapAlloc)
	t.Logf("compressed small-block heap growth: %d bytes", grew)
	assert.Less(t, grew, heapLimit,
		"resident heap must not grow beyond a MiB while reading")
}

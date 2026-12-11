package parser

import (
	"io"
	"sync"
)

// Reusable scratch buffers for decompressing NTFS compression units.
// A compression unit is at most one compression unit size (normally
// 16 clusters) when uncompressed, so steady-state allocations settle
// to a handful of fixed-size buffers regardless of how many small
// reads a caller issues.
var (
	compressedBufPool = sync.Pool{
		New: func() interface{} { b := make([]byte, 0, 64*1024); return &b },
	}
	decompressedBufPool = sync.Pool{
		New: func() interface{} { b := make([]byte, 0, 64*1024); return &b },
	}
)

func getPooledBuf(pool *sync.Pool, need int) []byte {
	bp := pool.Get().(*[]byte)
	if cap(*bp) < need {
		// The pooled buffer is too small for this (unusually large)
		// unit; replace it and let the undersized one be collected.
		b := make([]byte, 0, need)
		*bp = b
	}
	return (*bp)[:0]
}

func putPooledBuf(pool *sync.Pool, b []byte) {
	// Only recycle reasonably sized buffers so a single pathological
	// unit can not pin a huge allocation in the pool forever.
	if cap(b) <= 1024*1024 {
		bb := b
		pool.Put(&bb)
	}
}

// decompressCache remembers the most recently decompressed compression
// unit. Callers that read a compressed stream sequentially in small
// blocks hit the same unit many times in a row; caching one unit with
// reused buffers turns those repeated full-unit decompressions into
// byte copies without caching whole files and without growing the
// resident heap beyond a couple of compression units.
type decompressCache struct {
	mu sync.Mutex

	// File-space start offset of the buffered unit, or -1 when empty.
	key int64

	// Full uncompressed unit, zero padded. Bytes that could not be
	// decompressed (a damaged unit) stay zero so reads still complete
	// deterministically and later units remain reachable.
	data []byte
}

func newDecompressCache() *decompressCache {
	return &decompressCache{key: -1}
}

// invalidate drops the cached unit, forcing the next read to
// decompress again. Used by Flush().
func (dc *decompressCache) invalidate() {
	dc.mu.Lock()
	dc.key = -1
	dc.data = nil
	dc.mu.Unlock()
}

// readCompressed serves bytes from a compressed MappedReader run into
// buf starting at run_offset (bytes inside the uncompressed unit).
func (dc *decompressCache) readCompressed(
	run *MappedReader, buf []byte, run_offset int) int {

	unitStart := run.FileOffset * run.ClusterSize
	unitLen := run.Length * run.ClusterSize

	dc.mu.Lock()
	defer dc.mu.Unlock()

	if dc.key != unitStart {
		dc.fill(run, unitStart, unitLen)
	}

	if run_offset >= len(dc.data) {
		return 0
	}
	return copy(buf, dc.data[run_offset:])
}

// fill decompresses the unit identified by key into the cache. The
// buffer is always unitLen long; anything the decompressor can not
// produce (corrupt input) is left zero. Caller holds dc.mu.
func (dc *decompressCache) fill(run *MappedReader, key, unitLen int64) {
	need := int(unitLen)

	if cap(dc.data) < need {
		dc.data = make([]byte, need)
	}
	data := dc.data[:need]
	for i := range data {
		data[i] = 0
	}

	compressedLen := run.CompressedLength * run.ClusterSize
	if compressedLen > 0 && run.Reader != nil {
		compressed := getPooledBuf(&compressedBufPool, int(compressedLen))
		compressed = compressed[:compressedLen]

		n, err := run.Reader.ReadAt(compressed,
			run.TargetOffset*run.ClusterSize)
		if err != nil && err != io.EOF {
			n = 0
		}

		out := getPooledBuf(&decompressedBufPool, need)
		parsed, _ := lznt1DecompressInto(compressed[:n], out, need)
		// Overlay whatever decoded cleanly; the rest stays zero.
		copy(data, parsed)
		putPooledBuf(&decompressedBufPool, parsed)
		putPooledBuf(&compressedBufPool, compressed)
	}

	dc.key = key
	dc.data = data
}

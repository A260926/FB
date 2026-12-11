package regparser

/*
This file implements a cached, bounds-checked view over the underlying
io.ReaderAt. Registry hives are read in tiny increments (often a single
byte at a time); without caching a full walk of a normal hive issues
hundreds of thousands of ReadAt calls, which is unusable on network
storage. The cache coalesces those into page-sized bulk reads.

The same layer records the file size and hard bounds so that corrupted
fields can never drive unbounded allocations or reads past the file.
*/

import (
	"io"
	"sync"
)

const (
	cachePageSize  = 4096
	cachePageCount = 2048 // 8 MiB of cached hive data at most
	readaheadPages = 16   // coalesce up to 64 KiB contiguous misses

	// Backstop for readers whose size cannot be determined. Real hive
	// cells never approach this; it only stops corrupted length fields
	// from triggering giant allocations. Kept at 8 MiB so even two live
	// buffers stay inside the 32 MiB per-file heap budget.
	maxArrayBytes = 8 << 20
)

// cachedReaderAt wraps an io.ReaderAt with a fixed-size page cache. It
// is safe for concurrent use. All parsing in this package goes through
// this wrapper.
type cachedReaderAt struct {
	src io.ReaderAt

	mu    sync.Mutex
	pages map[int64]*[cachePageSize]byte
	eof   map[int64]struct{}

	// FIFO eviction ring of page indices held in pages.
	ring []int64
	head int

	size int64 // exact file size in bytes, discovered lazily
}

func newCachedReaderAt(src io.ReaderAt) *cachedReaderAt {
	return &cachedReaderAt{
		src:   src,
		pages: make(map[int64]*[cachePageSize]byte),
		eof:   make(map[int64]struct{}),
		ring:  make([]int64, 0, cachePageCount),
		size:  probeReaderSize(src),
	}
}

// Size returns the exact size of the underlying data, or -1 if it
// cannot be determined.
func (c *cachedReaderAt) Size() int64 {
	return c.size
}

func (c *cachedReaderAt) ReadAt(p []byte, off int64) (int, error) {
	if len(p) == 0 {
		return c.src.ReadAt(p, off)
	}
	if off < 0 {
		return 0, io.EOF
	}

	c.mu.Lock()
	defer c.mu.Unlock()

	written := 0
	for written < len(p) {
		cur := off + int64(written)
		pageIdx := cur / cachePageSize
		pageOff := int(cur % cachePageSize)

		if _, gone := c.eof[pageIdx]; gone {
			if written > 0 {
				return written, io.EOF
			}
			return 0, io.EOF
		}

		page := c.pages[pageIdx]
		if page == nil {
			page = c.loadLocked(pageIdx)
			if page == nil {
				if written > 0 {
					return written, io.EOF
				}
				return 0, io.EOF
			}
		}

		written += copy(p[written:], page[pageOff:])
	}
	return written, nil
}

// loadLocked fetches the requested page, coalescing contiguous missing
// pages into one bulk read. Returns nil if the page lies past EOF.
// Caller holds c.mu.
func (c *cachedReaderAt) loadLocked(want int64) *[cachePageSize]byte {
	// Determine the contiguous run of missing pages to fetch.
	run := 0
	for run < readaheadPages {
		idx := want + int64(run)
		if _, cached := c.pages[idx]; cached {
			break
		}
		if _, gone := c.eof[idx]; gone {
			break
		}
		// Do not read past the known end of the file.
		if c.size >= 0 && idx*cachePageSize >= c.size {
			break
		}
		run++
	}
	if run == 0 {
		if _, gone := c.eof[want]; gone {
			return nil
		}
		return c.pages[want]
	}

	buf := make([]byte, run*cachePageSize)
	base := want * cachePageSize
	n, err := c.src.ReadAt(buf, base)

	// Split the bytes actually returned into whole pages.
	gotPages := n / cachePageSize
	partial := n % cachePageSize
	for i := 0; i < gotPages; i++ {
		c.storeLocked(want+int64(i), buf[i*cachePageSize:(i+1)*cachePageSize])
	}
	if partial > 0 {
		var page [cachePageSize]byte
		copy(page[:], buf[gotPages*cachePageSize:n])
		c.storeLocked(want+int64(gotPages), page[:])
		gotPages++
	}

	// Everything beyond the bytes returned is end of file.
	if err != nil {
		for i := gotPages; i < run; i++ {
			c.markEOFLocked(want + int64(i))
		}
		if gotPages == 0 {
			c.markEOFLocked(want)
			return nil
		}
	}
	return c.pages[want]
}

func (c *cachedReaderAt) storeLocked(idx int64, src []byte) {
	if _, exists := c.pages[idx]; !exists {
		if len(c.ring) < cachePageCount {
			c.ring = append(c.ring, idx)
		} else {
			victim := c.ring[c.head]
			delete(c.pages, victim)
			c.ring[c.head] = idx
			c.head = (c.head + 1) % cachePageCount
		}
	}
	var page [cachePageSize]byte
	copy(page[:], src)
	c.pages[idx] = &page
}

func (c *cachedReaderAt) markEOFLocked(idx int64) {
	if len(c.eof) < cachePageCount*2 {
		c.eof[idx] = struct{}{}
	}
}

// probeReaderSize discovers the exact data size through ReadAt alone,
// using an exponential probe followed by a binary search. The hive
// header is always present, so the first probes are cheap and cached.
func probeReaderSize(r io.ReaderAt) int64 {
	var probe [1]byte

	readable := func(off int64) bool {
		n, _ := r.ReadAt(probe[:], off)
		return n == 1
	}

	high := int64(cachePageSize)
	for high < (int64(1) << 40) {
		if !readable(high) {
			break
		}
		high <<= 1
	}
	low := high >> 1
	if !readable(low) {
		return -1
	}

	// Invariant: low is readable, high is not. Size is in (low, high].
	for high-low > 1 {
		mid := low + (high-low)/2
		if readable(mid) {
			low = mid
		} else {
			high = mid
		}
	}
	return high
}

// asCachedReader returns the cached wrapper for r, or nil if r is a
// plain reader supplied directly by an external caller.
func asCachedReader(r io.ReaderAt) *cachedReaderAt {
	if c, ok := r.(*cachedReaderAt); ok {
		return c
	}
	return nil
}

// readerSize returns the known data size for r, or -1.
func readerSize(r io.ReaderAt) int64 {
	if c := asCachedReader(r); c != nil {
		return c.size
	}
	return -1
}

// cappedCount clamps a requested byte range so it can never run past
// the end of the data or the hard allocation backstop. Returns the
// number of bytes that may safely be read at off.
func cappedByteCount(r io.ReaderAt, off int64, count int) int {
	if count <= 0 || off < 0 {
		return 0
	}
	if size := readerSize(r); size >= 0 {
		if off >= size {
			return 0
		}
		remaining := size - off
		if int64(count) > remaining {
			count = int(remaining)
		}
	} else if count > maxArrayBytes {
		count = maxArrayBytes
	}
	return count
}

// readBulk performs a single bounded ReadAt and returns the bytes
// obtained. Short reads (truncated files) yield a shorter slice rather
// than an error, matching the historical tolerant behavior.
func readBulk(r io.ReaderAt, off int64, count int) []byte {
	count = cappedByteCount(r, off, count)
	if count == 0 {
		return nil
	}
	buf := make([]byte, count)
	n, _ := r.ReadAt(buf, off)
	if n <= 0 {
		return nil
	}
	return buf[:n]
}

// validCellOffset translates a hive-relative cell offset (relative to
// the 0x1000 hbin base) into an absolute file offset, rejecting offsets
// that cannot point at a valid cell.
func validCellOffset(r io.ReaderAt, rel uint32) (int64, bool) {
	abs := int64(0x1000) + int64(rel)
	if abs < int64(0x1000) {
		return 0, false
	}
	if size := readerSize(r); size >= 0 && abs+4 > size {
		return 0, false
	}
	return abs, true
}

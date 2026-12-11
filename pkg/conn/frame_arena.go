package conn

// frameSlabSize is the capacity of the memory slabs that back interleaved
// frame payloads. It is a power of two and an exact Go size class, so a
// slab allocation is not rounded up by the allocator. Packing many frames
// into each slab makes the number of heap allocations per received frame
// negligible.
const frameSlabSize = 8 * 1024

// frameArena hands out payload buffers carved from large slabs.
//
// Ownership rules:
//   - Every returned slice has cap == len, so a caller that appends to it
//     gets a new backing array instead of writing into the next frame.
//   - Slabs are never reused to store newer frames. A payload retained by
//     the upper layer (jitter buffer, recording queue) therefore keeps
//     its bytes untouched even while the reader keeps parsing later
//     frames, and zeroing or mutating a handed-out payload cannot affect
//     any other frame.
//
// The only cost of sharing a slab is that a retained payload pins the whole
// slab; this is bounded by frameSlabSize per slab and is the same retention
// the upper layer already performs for the payloads themselves.
type frameArena struct {
	slab []byte
	off  int
}

// alloc returns a buffer of exactly n bytes whose length and capacity are
// both n.
func (a *frameArena) alloc(n int) []byte {
	if n == 0 {
		return []byte{}
	}

	if n <= frameSlabSize && a.slab != nil && a.off+n <= frameSlabSize {
		p := a.slab[a.off : a.off+n : a.off+n]
		a.off += n
		return p
	}

	// A frame larger than a slab gets its own exact-sized buffer instead
	// of wasting most of a slab.
	if n > frameSlabSize {
		return make([]byte, n)
	}

	a.slab = make([]byte, frameSlabSize)
	a.off = n
	return a.slab[0:n:n]
}

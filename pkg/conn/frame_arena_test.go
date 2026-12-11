package conn

import (
	"bytes"
	"testing"

	"github.com/stretchr/testify/require"
)

func TestFrameArenaAllocOwnership(t *testing.T) {
	var a frameArena

	// Zero-length payloads return an empty, non-aliasing slice.
	p0 := a.alloc(0)
	require.Len(t, p0, 0)
	require.NotNil(t, p0)

	// Carve many slices across several slabs, including frames larger than a
	// slab (dedicated allocations).
	var slices [][]byte
	total := 0
	for i := 0; i < 1000; i++ {
		n := 1 + (i*137)%(frameSlabSize*2+100)
		p := a.alloc(n)
		require.Len(t, p, n)
		requireCap(t, p, n)
		for j := range p {
			p[j] = byte(i + j)
		}
		slices = append(slices, p)
		total += n
	}

	// Every handed-out region keeps its own contents; carving new frames and
	// mutating them never disturbs earlier slices.
	for i, p := range slices {
		for j := range p {
			require.Equal(t, byte(i+j), p[j], "slice %d byte %d", i, j)
		}
	}
	require.Greater(t, total, frameSlabSize)

	// Appending to a slice with cap == len must allocate independently and
	// must not write into the neighboring carved region.
	before := a.alloc(4)
	copy(before, []byte("abcd"))
	neighbor := a.alloc(4)
	copy(neighbor, []byte("WXYZ"))
	extended := append(before, 'e', 'f')
	require.Equal(t, []byte("abcdef"), extended)
	require.Equal(t, []byte("WXYZ"), neighbor)
	require.Equal(t, []byte("abcd"), before)

	// Large frames get exact buffers.
	big := a.alloc(frameSlabSize + 123)
	require.Len(t, big, frameSlabSize+123)
	requireCap(t, big, frameSlabSize+123)
	big[len(big)-1] = 0x7F
	require.Equal(t, byte(0x7F), big[len(big)-1])
}

func requireCap(t *testing.T, p []byte, want int) {
	t.Helper()
	require.Equal(t, want, cap(p), "payload slice must have cap == len so appends do not touch neighbors")
}

func TestFrameArenaNoSharedWrites(t *testing.T) {
	var a frameArena
	p1 := a.alloc(frameSlabSize - 10)
	p2 := a.alloc(10) // fills the rest of the first slab exactly
	p3 := a.alloc(1)  // forces a new slab

	for i := range p1 {
		p1[i] = 1
	}
	for i := range p2 {
		p2[i] = 2
	}
	p3[0] = 3

	require.True(t, bytes.Equal(bytes.Repeat([]byte{1}, len(p1)), p1))
	require.True(t, bytes.Equal(bytes.Repeat([]byte{2}, len(p2)), p2))
	require.Equal(t, []byte{3}, p3)
}

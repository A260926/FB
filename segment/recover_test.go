// Copyright IBM Corp. 2020, 2025
// SPDX-License-Identifier: MPL-2.0

package segment

import (
	"bytes"
	"fmt"
	"testing"

	"github.com/hashicorp/raft-wal/types"
	"github.com/stretchr/testify/require"
)

// writeEntries appends n entries starting at baseIndex to w using the same
// value encoding as the other recovery tests.
func writeEntries(t *testing.T, w types.SegmentWriter, baseIndex uint64, n int, size int) {
	t.Helper()
	for i := 0; i < n; i++ {
		idx := baseIndex + uint64(i)
		v := append([]byte(fmt.Sprintf("%05d:", idx)), bytes.Repeat([]byte("P"), size-6)...)
		require.NoError(t, w.Append([]types.LogEntry{{Index: idx, Data: v}}))
	}
}

func TestReopenTailUnsealedStaysWritable(t *testing.T) {
	vfs := newTestVFS()
	f := NewFiler("test", vfs)
	seg := testSegment(1)

	w, err := f.Create(seg)
	require.NoError(t, err)
	writeEntries(t, w, 1, 20, 16)
	require.NoError(t, w.Close())

	rw, seal, err := f.ReopenTail(seg)
	require.NoError(t, err)
	require.False(t, seal.Sealed, "an unsealed file must not report a seal")
	require.Equal(t, uint64(20), rw.LastIndex())

	// It must accept further appends immediately.
	writeEntries(t, rw, 21, 5, 16)
	require.Equal(t, uint64(25), rw.LastIndex())
	for idx := uint64(1); idx <= 25; idx++ {
		got, err := rw.GetLog(idx)
		require.NoError(t, err)
		got.Close()
	}
}

func TestReopenTailSealedFileStaysWritable(t *testing.T) {
	vfs := newTestVFS()
	f := NewFiler("test", vfs)
	seg := testSegment(1)

	w, err := f.Create(seg)
	require.NoError(t, err)

	// Force a seal with oversized entries (one append seals the segment).
	big := make([]byte, minBufSize+10)
	require.NoError(t, w.Append([]types.LogEntry{{Index: 1, Data: big}}))
	sealed, indexStart, err := w.Sealed()
	require.NoError(t, err)
	require.True(t, sealed)
	require.NoError(t, w.Close())

	// RecoverTail preserves the historical contract: a durably sealed file is
	// recovered sealed and rejects appends.
	rec, err := f.RecoverTail(seg)
	require.NoError(t, err)
	gotSealed, gotIndex, err := rec.Sealed()
	require.NoError(t, err)
	require.True(t, gotSealed)
	require.Equal(t, indexStart, gotIndex)
	err = rec.Append([]types.LogEntry{{Index: 2, Data: []byte("nope")}})
	require.ErrorIs(t, err, types.ErrSealed)
	require.NoError(t, rec.Close())

	// ReopenTail reports the same seal but hands back a writer that can still
	// append, which is the property recovery relies on to avoid a wedged WAL.
	rw, tailSeal, err := f.ReopenTail(seg)
	require.NoError(t, err)
	require.True(t, tailSeal.Sealed)
	require.Equal(t, indexStart, tailSeal.IndexStart)
	require.Equal(t, uint64(1), rw.LastIndex())

	require.NoError(t, rw.Append([]types.LogEntry{{Index: 2, Data: []byte("ok")}}))
	require.Equal(t, uint64(2), rw.LastIndex())
	got, err := rw.GetLog(2)
	require.NoError(t, err)
	require.Equal(t, "ok", string(got.Bs))
	got.Close()
}

func TestReopenTailTornFinalCommit(t *testing.T) {
	vfs := newTestVFS()
	f := NewFiler("test", vfs)
	seg := testSegment(1)

	w, err := f.Create(seg)
	require.NoError(t, err)
	writeEntries(t, w, 1, 10, 16)

	// A second batch (single Append = single commit) whose commit frame is then
	// zeroed out, simulating a torn write of the final uncommitted batch.
	batch := make([]types.LogEntry, 4)
	for i := range batch {
		idx := uint64(11 + i)
		batch[i] = types.LogEntry{Index: idx, Data: []byte(fmt.Sprintf("%05d:batch", idx))}
	}
	require.NoError(t, w.Append(batch))
	file := testFileFor(t, w)
	_, err = file.WriteAt(bytes.Repeat([]byte{0}, frameHeaderLen), int64(file.maxWritten-frameHeaderLen))
	require.NoError(t, err)
	require.NoError(t, w.Close())

	rw, seal, err := f.ReopenTail(seg)
	require.NoError(t, err)
	require.False(t, seal.Sealed)
	// The whole uncommitted batch must be invisible, not just its last entry.
	require.Equal(t, uint64(10), rw.LastIndex())

	// And appending continues from the recovered prefix without an error.
	writeEntries(t, rw, 11, 2, 16)
	require.Equal(t, uint64(12), rw.LastIndex())
}

func TestReopenTailEmptyFile(t *testing.T) {
	vfs := newTestVFS()
	f := NewFiler("test", vfs)
	seg := testSegment(1)

	w, err := f.Create(seg)
	require.NoError(t, err)
	require.NoError(t, w.Close())

	rw, seal, err := f.ReopenTail(seg)
	require.NoError(t, err)
	require.False(t, seal.Sealed)
	require.Equal(t, uint64(0), rw.LastIndex())

	require.NoError(t, rw.Append([]types.LogEntry{{Index: 1, Data: []byte("first")}}))
	require.Equal(t, uint64(1), rw.LastIndex())
}

// TestReopenTailSpansScanBuffer makes sure the buffered scan stays correct when
// the file is much larger than a single recovery read buffer.
func TestReopenTailSpansScanBuffer(t *testing.T) {
	vfs := newTestVFS()
	f := NewFiler("test", vfs)
	seg := testSegment(1)
	// Large enough that the ~12k entries below never seal it.
	seg.SizeLimit = 8 << 20

	w, err := f.Create(seg)
	require.NoError(t, err)
	const numEntries = 12000
	writeEntries(t, w, 1, numEntries, 128)
	require.NoError(t, w.Close())

	rw, seal, err := f.ReopenTail(seg)
	require.NoError(t, err)
	require.False(t, seal.Sealed)
	require.Equal(t, uint64(numEntries), rw.LastIndex())

	// Spot-check entries across buffer boundaries.
	for _, idx := range []uint64{1, 100, 5000, 9001, numEntries} {
		got, err := rw.GetLog(idx)
		require.NoError(t, err)
		require.True(t, bytes.HasPrefix(got.Bs, []byte(fmt.Sprintf("%05d:", idx))))
		got.Close()
	}

	// The recovered writer keeps appending at the right offset.
	require.NoError(t, rw.Append([]types.LogEntry{{Index: numEntries + 1, Data: []byte("tail")}}))
	require.Equal(t, uint64(numEntries+1), rw.LastIndex())
}

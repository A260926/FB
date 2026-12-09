// Copyright IBM Corp. 2020, 2025
// SPDX-License-Identifier: MPL-2.0

package wal

import (
	"bytes"
	"fmt"
	"testing"
	"time"

	"github.com/hashicorp/go-hclog"
	"github.com/hashicorp/raft"
	"github.com/hashicorp/raft-wal/fs"
	"github.com/hashicorp/raft-wal/metadb"
	"github.com/hashicorp/raft-wal/segment"
	"github.com/hashicorp/raft-wal/types"
	"github.com/stretchr/testify/require"
)

// TestWALRecoversInterruptedRotation reproduces the production failure seen
// after power-cut drills: a tail segment had filled and its sealing index frame
// plus commit were fsynced (so the final StoreLogs could have returned), but
// the power was cut before the background rotation committed the sealed
// metadata and created the next segment. On reopen the segment layer correctly
// reports the tail as sealed; Open must finish the rotation so the WAL comes
// back immediately appendable instead of returning ErrSealed forever. The
// scenario is exercised with the real segment format, real files and BoltDB
// metadata, across repeated close/reopen cycles.
func TestWALRecoversInterruptedRotation(t *testing.T) {
	dir := t.TempDir()
	logger := hclog.NewNullLogger()
	codec := &BinaryCodec{}

	// Build a sealed tail segment directly through the real segment layer,
	// with metadata that still describes it as an unsealed tail.
	sf := segment.NewFiler(dir, fs.New())
	info := types.SegmentInfo{
		ID:         0,
		BaseIndex:  1,
		MinIndex:   1,
		Codec:      CodecBinaryV1,
		SizeLimit:  4 * 1024, // small enough that five ~1KiB entries force a seal
		CreateTime: time.Now(),
	}
	sw, err := sf.Create(info)
	require.NoError(t, err)

	const n = 5
	entries := make([]types.LogEntry, n)
	wantData := make([][]byte, n)
	for i := 0; i < n; i++ {
		idx := uint64(i + 1)
		payload := bytes.Repeat([]byte{byte('a' + i)}, 1024)
		wantData[i] = payload
		lg := &raft.Log{Index: idx, Term: 1, Type: raft.LogCommand, Data: payload}
		var buf bytes.Buffer
		require.NoError(t, codec.Encode(lg, &buf))
		entries[i] = types.LogEntry{Index: idx, Data: buf.Bytes()}
	}
	require.NoError(t, sw.Append(entries))

	sealed, indexStart, err := sw.Sealed()
	require.NoError(t, err)
	require.True(t, sealed, "test setup should have sealed the segment")
	require.Greater(t, int(indexStart), 0)
	require.NoError(t, sw.Close())

	// Commit metadata exactly as it was before the interrupted rotation: the
	// sealed-on-disk segment is still the unsealed tail with NextSegmentID
	// pointing at the ID the rotation would have used for the new segment.
	meta := &metadb.BoltMetaDB{}
	_, err = meta.Load(dir)
	require.NoError(t, err)
	require.NoError(t, meta.CommitState(types.PersistentState{
		NextSegmentID: info.ID + 1,
		Segments:      []types.SegmentInfo{info},
	}))
	require.NoError(t, meta.Close())

	// Open the WAL with the production defaults (BoltMetaDB + real filer).
	w, err := Open(dir, WithSegmentSize(1<<20), WithLogger(logger))
	require.NoError(t, err)

	last, err := w.LastIndex()
	require.NoError(t, err)
	require.Equal(t, uint64(n), last)
	first, err := w.FirstIndex()
	require.NoError(t, err)
	require.Equal(t, uint64(1), first)

	var lg raft.Log
	for i := uint64(1); i <= n; i++ {
		require.NoError(t, w.GetLog(i, &lg))
		require.Equal(t, i, lg.Index)
		require.Equal(t, wantData[i-1], lg.Data)
	}

	// The reported bug: every append after such a restart failed with
	// ErrSealed. Recovery must have completed the rotation and left a fresh
	// tail ready for writes.
	nextData := []byte("after-recovery-append")
	require.NoError(t, w.StoreLog(&raft.Log{Index: n + 1, Term: 1, Type: raft.LogCommand, Data: nextData}))
	require.NoError(t, w.GetLog(n+1, &lg))
	require.Equal(t, uint64(n+1), lg.Index)
	require.Equal(t, nextData, lg.Data)
	require.NoError(t, w.Close())

	// The rotation must now be durably reflected in metadata: the old tail is
	// sealed with the recovered index offset/MaxIndex and a new unsealed tail
	// exists at BaseIndex n+1.
	meta2 := &metadb.BoltMetaDB{}
	st, err := meta2.Load(dir)
	require.NoError(t, err)
	require.Len(t, st.Segments, 2)
	require.False(t, st.Segments[0].SealTime.IsZero())
	require.Equal(t, uint64(n), st.Segments[0].MaxIndex)
	require.Equal(t, indexStart, st.Segments[0].IndexStart)
	require.True(t, st.Segments[1].SealTime.IsZero())
	require.Equal(t, info.ID+1, st.Segments[1].ID)
	require.Equal(t, uint64(n+1), st.Segments[1].BaseIndex)
	require.NoError(t, meta2.Close())

	// A second abnormal-ish restart must come up clean and keep appending.
	w2, err := Open(dir, WithSegmentSize(1<<20), WithLogger(logger))
	require.NoError(t, err)
	last2, err := w2.LastIndex()
	require.NoError(t, err)
	require.Equal(t, uint64(n+1), last2)
	require.NoError(t, w2.GetLog(n+1, &lg))
	require.Equal(t, nextData, lg.Data)

	secondData := []byte("second-restart-append")
	require.NoError(t, w2.StoreLog(&raft.Log{Index: n + 2, Term: 1, Data: secondData}))
	require.NoError(t, w2.Close())

	// Third open: all six original entries plus both post-recovery appends
	// must read back byte-for-byte.
	w3, err := Open(dir, WithSegmentSize(1<<20), WithLogger(logger))
	require.NoError(t, err)
	defer w3.Close()

	last3, err := w3.LastIndex()
	require.NoError(t, err)
	require.Equal(t, uint64(n+2), last3)
	for i := uint64(1); i <= n; i++ {
		require.NoError(t, w3.GetLog(i, &lg))
		require.Equal(t, wantData[i-1], lg.Data, "original entry %d changed", i)
	}
	require.NoError(t, w3.GetLog(n+1, &lg))
	require.Equal(t, nextData, lg.Data)
	require.NoError(t, w3.GetLog(n+2, &lg))
	require.Equal(t, secondData, lg.Data)

	// And one more append on the twice-recovered WAL.
	thirdData := []byte(fmt.Sprintf("third-open-%d", 7))
	require.NoError(t, w3.StoreLog(&raft.Log{Index: n + 3, Term: 1, Data: thirdData}))
	require.NoError(t, w3.GetLog(n+3, &lg))
	require.Equal(t, thirdData, lg.Data)
}

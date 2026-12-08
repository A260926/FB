// Copyright IBM Corp. 2020, 2025
// SPDX-License-Identifier: MPL-2.0

package wal

import (
	"sync"
	"testing"
	"time"

	"github.com/hashicorp/raft"
	"github.com/hashicorp/raft-wal/fs"
	"github.com/hashicorp/raft-wal/metadb"
	"github.com/hashicorp/raft-wal/segment"
	"github.com/hashicorp/raft-wal/types"
	"github.com/stretchr/testify/require"
)

// memMetaStore is a minimal crash-safe MetaStore for recovery tests: each
// CommitState is an atomic in-memory replacement, mirroring the guarantee a
// real bolt-backed store provides.
type memMetaStore struct {
	mu     sync.Mutex
	state  types.PersistentState
	stable map[string][]byte
}

func (m *memMetaStore) Load(string) (types.PersistentState, error) {
	m.mu.Lock()
	defer m.mu.Unlock()
	return copyMetaState(m.state), nil
}

func (m *memMetaStore) CommitState(s types.PersistentState) error {
	m.mu.Lock()
	defer m.mu.Unlock()
	m.state = copyMetaState(s)
	return nil
}

func (m *memMetaStore) GetStable(key []byte) ([]byte, error) {
	m.mu.Lock()
	defer m.mu.Unlock()
	return m.stable[string(key)], nil
}

func (m *memMetaStore) SetStable(key, value []byte) error {
	m.mu.Lock()
	defer m.mu.Unlock()
	m.stable[string(key)] = append([]byte(nil), value...)
	return nil
}

func (m *memMetaStore) Close() error { return nil }

func copyMetaState(s types.PersistentState) types.PersistentState {
	out := s
	out.Segments = append([]types.SegmentInfo(nil), s.Segments...)
	return out
}

// sealedSegment builds a segment file that is durably sealed on disk and
// returns its info (as the WAL would have had it before sealing) and the index
// offset recorded by the seal.
func sealedSegment(t *testing.T, f *segment.Filer, baseIndex, id uint64, numEntries int) (types.SegmentInfo, uint64) {
	t.Helper()
	info := types.SegmentInfo{
		ID:         id,
		BaseIndex:  baseIndex,
		MinIndex:   baseIndex,
		SizeLimit:  64 * 1024,
		Codec:      CodecBinaryV1,
		CreateTime: time.Now(),
	}
	w, err := f.Create(info)
	require.NoError(t, err)

	require.NoError(t, w.Append(makeLogEntries(baseIndex, numEntries)))
	indexStart, err := w.ForceSeal()
	require.NoError(t, err)
	require.NoError(t, w.Close())
	return info, indexStart
}

// TestOpenRecoversInterruptedRotation reproduces the production failure: a
// segment file was sealed and fsynced, but power was lost before the metadata
// commit recording the rotation. Re-opening must finish the rotation and leave
// a writable tail instead of wedging on ErrSealed.
func TestOpenRecoversInterruptedRotation(t *testing.T) {
	dir := t.TempDir()
	meta := &memMetaStore{stable: map[string][]byte{}}

	const numEntries = 25
	info, indexStart := sealedSegment(t, segment.NewFiler(dir, fs.New()), 1, 1, numEntries)

	// Metadata still describes the sealed file as the unsealed tail.
	meta.state = types.PersistentState{
		NextSegmentID: info.ID + 1,
		Segments:      []types.SegmentInfo{info},
	}

	w, err := Open(dir,
		WithSegmentFiler(segment.NewFiler(dir, fs.New())),
		WithMetaStore(meta),
		WithSegmentSize(64*1024),
	)
	require.NoError(t, err)

	// All acknowledged entries survive and read back byte-for-byte.
	last, err := w.LastIndex()
	require.NoError(t, err)
	require.Equal(t, uint64(numEntries), last)
	var lg raft.Log
	for idx := uint64(1); idx <= numEntries; idx++ {
		require.NoError(t, w.GetLog(idx, &lg))
		require.Equal(t, idx, lg.Index)
	}

	// The recovery must have completed the rotation in metadata: the old tail
	// is now sealed with the on-disk index offset, and a fresh unsealed tail
	// exists.
	meta.mu.Lock()
	segs := meta.state.Segments
	require.Len(t, segs, 2)
	require.False(t, segs[0].SealTime.IsZero())
	require.Equal(t, indexStart, segs[0].IndexStart)
	require.Equal(t, uint64(numEntries), segs[0].MaxIndex)
	require.True(t, segs[1].SealTime.IsZero())
	require.Equal(t, uint64(numEntries+1), segs[1].BaseIndex)
	meta.mu.Unlock()

	// Appending works immediately rather than failing with ErrSealed.
	next := makeRaftLogs(numEntries+1, 3)
	require.NoError(t, w.StoreLogs(next))
	last, err = w.LastIndex()
	require.NoError(t, err)
	require.Equal(t, uint64(numEntries+3), last)
	require.NoError(t, w.Close())

	// A second unclean re-open on the same directory must also succeed and
	// stay writable: repeated power cuts can't wedge the log.
	w2, err := Open(dir,
		WithSegmentFiler(segment.NewFiler(dir, fs.New())),
		WithMetaStore(meta),
		WithSegmentSize(64*1024),
	)
	require.NoError(t, err)
	last, err = w2.LastIndex()
	require.NoError(t, err)
	require.Equal(t, uint64(numEntries+3), last)
	require.NoError(t, w2.StoreLogs(makeRaftLogs(numEntries+4, 1)))
	require.NoError(t, w2.Close())
}

// TestOpenPrunesOrphanBeforeCompletingRotation covers the case where the
// interrupted rotation had already created the next segment file on disk
// before losing its metadata commit. That orphan shares the ID the recovery
// wants to reuse and must be pruned first, otherwise the exclusive create would
// fail and the WAL could not be re-opened.
func TestOpenPrunesOrphanBeforeCompletingRotation(t *testing.T) {
	dir := t.TempDir()
	meta := &memMetaStore{stable: map[string][]byte{}}

	const numEntries = 10
	info, _ := sealedSegment(t, segment.NewFiler(dir, fs.New()), 1, 1, numEntries)
	meta.state = types.PersistentState{
		NextSegmentID: info.ID + 1,
		Segments:      []types.SegmentInfo{info},
	}

	// Recreate the file the failed rotation would have left behind: same ID and
	// same BaseIndex the completed rotation will choose for the new tail.
	orphan := types.SegmentInfo{
		ID:         info.ID + 1,
		BaseIndex:  numEntries + 1,
		MinIndex:   numEntries + 1,
		SizeLimit:  64 * 1024,
		Codec:      CodecBinaryV1,
		CreateTime: time.Now(),
	}
	ow, err := segment.NewFiler(dir, fs.New()).Create(orphan)
	require.NoError(t, err)
	require.NoError(t, ow.Close())

	w, err := Open(dir,
		WithSegmentFiler(segment.NewFiler(dir, fs.New())),
		WithMetaStore(meta),
		WithSegmentSize(64*1024),
	)
	require.NoError(t, err)
	defer w.Close()

	last, err := w.LastIndex()
	require.NoError(t, err)
	require.Equal(t, uint64(numEntries), last)
	require.NoError(t, w.StoreLogs(makeRaftLogs(numEntries+1, 2)))
	last, err = w.LastIndex()
	require.NoError(t, err)
	require.Equal(t, uint64(numEntries+2), last)
}

// TestOpenRecoversInterruptedRotationBolt exercises the same interrupted
// rotation through the production BoltMetaDB, so the test covers the real
// metadata persistence path rather than an in-memory double.
func TestOpenRecoversInterruptedRotationBolt(t *testing.T) {
	dir := t.TempDir()

	const numEntries = 20
	info, indexStart := sealedSegment(t, segment.NewFiler(dir, fs.New()), 1, 1, numEntries)

	// Seed the real bolt store with the pre-rotation state: the sealed file is
	// still recorded as the unsealed tail. Load opens (or crash-safe
	// initializes) the bolt file in the target dir first.
	meta := &metadb.BoltMetaDB{}
	_, err := meta.Load(dir)
	require.NoError(t, err)
	require.NoError(t, meta.CommitState(types.PersistentState{
		NextSegmentID: info.ID + 1,
		Segments:      []types.SegmentInfo{info},
	}))

	w, err := Open(dir,
		WithMetaStore(meta),
		WithSegmentSize(64*1024),
	)
	require.NoError(t, err)
	defer w.Close()

	last, err := w.LastIndex()
	require.NoError(t, err)
	require.Equal(t, uint64(numEntries), last)
	_ = indexStart

	require.NoError(t, w.StoreLogs(makeRaftLogs(numEntries+1, 2)))
	last, err = w.LastIndex()
	require.NoError(t, err)
	require.Equal(t, uint64(numEntries+2), last)
}

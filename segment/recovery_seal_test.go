// Copyright IBM Corp. 2020, 2025
// SPDX-License-Identifier: MPL-2.0

package segment

import (
	"fmt"
	"strings"
	"testing"

	"github.com/hashicorp/raft-wal/types"
	"github.com/stretchr/testify/require"
)

// TestRecoveryTornSealRewinds verifies that a sealing batch which turns out to
// be torn does not leave the recovered tail permanently reported as sealed:
// recovery must fall back to the newest CRC-valid prefix (or an empty segment)
// with indexStart cleared so the Writer is immediately appendable again. This
// is the segment-layer half of the "segment is sealed after restart" failure.
func TestRecoveryTornSealRewinds(t *testing.T) {
	t.Run("torn first sealing batch resets to empty", func(t *testing.T) {
		vfs := newTestVFS()
		f := NewFiler("test", vfs)
		seg0 := testSegment(1) // SizeLimit 4KiB

		w, err := f.Create(seg0)
		require.NoError(t, err)

		batch := make([]types.LogEntry, 0, 5)
		for i := 0; i < 5; i++ {
			idx := uint64(i + 1)
			v := fmt.Sprintf("%05d:%s", idx, strings.Repeat("P", 1024-6))
			batch = append(batch, types.LogEntry{Index: idx, Data: []byte(v)})
		}
		require.NoError(t, w.Append(batch))
		sealed, _, err := w.Sealed()
		require.NoError(t, err)
		require.True(t, sealed, "setup should seal the segment")
		require.NoError(t, w.Close())

		// Corrupt the first payload byte of the sole (sealing) commit so its
		// CRC no longer matches.
		twf := testFileFor(t, w)
		_, err = twf.WriteAt([]byte{0x7f}, int64(fileHeaderLen+frameHeaderLen))
		require.NoError(t, err)

		w2, err := f.RecoverTail(seg0)
		require.NoError(t, err)
		require.Equal(t, uint64(0), w2.LastIndex())
		sealed, indexStart, err := w2.Sealed()
		require.NoError(t, err)
		require.False(t, sealed, "torn seal must not be reported as sealed")
		require.Equal(t, uint64(0), indexStart)

		// The recovered writer must accept a new append at index 1.
		require.NoError(t, w2.Append([]types.LogEntry{{Index: 1, Data: []byte("fresh")}}))
		got, err := w2.GetLog(1)
		require.NoError(t, err)
		require.Equal(t, []byte("fresh"), got.Bs)
		got.Close()
		require.NoError(t, w2.Close())
	})

	t.Run("torn seal after good prefix rewinds to last commit", func(t *testing.T) {
		vfs := newTestVFS()
		f := NewFiler("test", vfs)
		seg0 := testSegment(1) // SizeLimit 4KiB

		w, err := f.Create(seg0)
		require.NoError(t, err)

		// Ten small individually-committed entries form a durable prefix.
		for i := 0; i < 10; i++ {
			idx := uint64(i + 1)
			v := fmt.Sprintf("%05d: blah", idx)
			require.NoError(t, w.Append([]types.LogEntry{{Index: idx, Data: []byte(v)}}))
		}

		// A large batch that forces a seal (indices 11..15).
		batch := make([]types.LogEntry, 0, 5)
		for i := 0; i < 5; i++ {
			idx := uint64(11 + i)
			v := fmt.Sprintf("%05d:%s", idx, strings.Repeat("Q", 1024-6))
			batch = append(batch, types.LogEntry{Index: idx, Data: []byte(v)})
		}
		require.NoError(t, w.Append(batch))
		sealed, _, err := w.Sealed()
		require.NoError(t, err)
		require.True(t, sealed)

		twf := testFileFor(t, w)
		batchStart := twf.lastSyncStart
		require.NoError(t, w.Close())

		// Tear the first payload byte of the sealing batch (first entry frame
		// header is at batchStart, payload starts +frameHeaderLen).
		_, err = twf.WriteAt([]byte{0x00}, int64(batchStart+frameHeaderLen))
		require.NoError(t, err)

		w2, err := f.RecoverTail(seg0)
		require.NoError(t, err)
		require.Equal(t, uint64(10), w2.LastIndex(), "must rewind to the last good commit")
		sealed, indexStart, err := w2.Sealed()
		require.NoError(t, err)
		require.False(t, sealed, "discarded torn seal must not mark writer sealed")
		require.Equal(t, uint64(0), indexStart)

		// All ten prefix entries remain readable and byte-exact.
		for i := uint64(1); i <= 10; i++ {
			got, err := w2.GetLog(i)
			require.NoError(t, err)
			require.True(t, strings.HasPrefix(string(got.Bs), fmt.Sprintf("%05d:", i)))
			got.Close()
		}

		// Appending restarts at index 11 (the discarded seal batch's range).
		require.NoError(t, w2.Append([]types.LogEntry{{Index: 11, Data: []byte("rewound")}}))
		got, err := w2.GetLog(11)
		require.NoError(t, err)
		require.Equal(t, []byte("rewound"), got.Bs)
		got.Close()
		require.NoError(t, w2.Close())
	})
}

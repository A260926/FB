package wal

import (
	"bytes"
	"fmt"
	"io"
	"math/rand"
	"os"
	"path/filepath"
	"sort"
	"testing"
	"time"
)

// tornSetup captures everything needed to replay many crash shapes against the
// same on-disk history.
type tornSetup struct {
	dir        string
	segPath    string
	syncedSize int64
	full       []byte
	acked      [][]byte
}

func (s *tornSetup) cleanup() { os.RemoveAll(s.dir) }

// buildTornSetup writes synced records, then unsynced in-flight records (one of
// them spanning multiple blocks), closes, and returns the intact segment bytes
// together with the offset of the synced boundary. bigSize overrides the size
// of the multi-block in-flight record when > 0.
func buildTornSetup(t *testing.T, seed int64, syncedCount int, bigSize int) *tornSetup {
	t.Helper()
	r := rand.New(rand.NewSource(seed))
	dir, err := os.MkdirTemp("", "wal-torn-")
	if err != nil {
		t.Fatalf("mkdir: %v", err)
	}
	opts := Options{DirPath: dir, SegmentFileExt: ".SEG", SegmentSize: 4 * MB}
	w, err := Open(opts)
	if err != nil {
		t.Fatalf("open: %v", err)
	}
	var acked [][]byte
	mk := func(i int) []byte {
		n := 20 + r.Intn(180)
		if i%97 == 0 {
			n = 1000 + r.Intn(3000)
		}
		b := make([]byte, n)
		r.Read(b)
		copy(b, fmt.Sprintf("rec-%08d|", i))
		return b
	}
	for i := 0; i < syncedCount; i++ {
		b := mk(i)
		if _, err := w.Write(b); err != nil {
			t.Fatalf("write: %v", err)
		}
		acked = append(acked, b)
	}
	if err := w.Sync(); err != nil {
		t.Fatalf("sync: %v", err)
	}
	sizes := map[string]int64{}
	pre, _ := filepath.Glob(filepath.Join(dir, "*.SEG"))
	for _, n := range pre {
		st, _ := os.Stat(n)
		sizes[n] = st.Size()
	}
	// in-flight appends; the 4th one is a multi-block record.
	for i := 0; i < 8; i++ {
		b := mk(syncedCount + i)
		if i == 3 {
			n := 40*KB + r.Intn(60*KB)
			if bigSize > 0 {
				n = bigSize
			}
			b = make([]byte, n)
			r.Read(b)
		}
		if _, err := w.Write(b); err != nil {
			t.Fatalf("inflight write: %v", err)
		}
	}
	if err := w.Close(); err != nil {
		t.Fatalf("close: %v", err)
	}
	names, _ := filepath.Glob(filepath.Join(dir, "*.SEG"))
	sort.Strings(names)
	segPath := names[len(names)-1]
	full, err := os.ReadFile(segPath)
	if err != nil {
		t.Fatalf("readfile: %v", err)
	}
	return &tornSetup{
		dir:        dir,
		segPath:    segPath,
		syncedSize: sizes[segPath],
		full:       full,
		acked:      acked,
	}
}

// tornBytes returns the segment bytes with a torn tail of the given kind.
// cut is an absolute file offset; everything at or after it is damaged.
func (s *tornSetup) tornBytes(kind int, cut int64) []byte {
	if cut <= s.syncedSize {
		cut = s.syncedSize + 1
	}
	if cut >= int64(len(s.full)) {
		cut = int64(len(s.full)) - 1
	}
	switch kind {
	case 0: // whole pages survived, nothing after
		end := cut / 4096 * 4096
		if end < s.syncedSize {
			end = s.syncedSize
		}
		return append([]byte{}, s.full[:end]...)
	case 1: // zero-filled extent
		return append(append([]byte{}, s.full[:cut]...), make([]byte, int64(len(s.full))-cut)...)
	default: // stale-sector junk
		out := append([]byte{}, s.full[:cut]...)
		junk := make([]byte, int64(len(s.full))-cut)
		rand.New(rand.NewSource(cut*31 + int64(kind))).Read(junk)
		return append(out, junk...)
	}
}

// materialize rewrites the active segment with a torn tail of the given kind.
func (s *tornSetup) materialize(t *testing.T, kind int, cut int64) {
	t.Helper()
	if err := os.WriteFile(s.segPath, s.tornBytes(kind, cut), 0644); err != nil {
		t.Fatalf("write torn: %v", err)
	}
}

func openAndReplay(t *testing.T, dir string) ([][]byte, []*ChunkPosition, error) {
	t.Helper()
	w, err := Open(Options{DirPath: dir, SegmentFileExt: ".SEG", SegmentSize: 4 * MB})
	if err != nil {
		return nil, nil, err
	}
	defer w.Close()
	w.SetIsStartupTraversal(true)
	rd := w.NewReader()
	var records [][]byte
	var positions []*ChunkPosition
	for {
		v, pos, e := rd.Next()
		if e == io.EOF {
			break
		}
		if e != nil {
			return records, positions, e
		}
		records = append(records, v)
		positions = append(positions, pos)
	}
	w.SetIsStartupTraversal(false)
	return records, positions, nil
}

// TestTornTail_Recovery hits every structural boundary (block edges, chunk
// headers, payloads and the multi-block record) for all three crash shapes.
func TestTornTail_Recovery(t *testing.T) {
	for kind := 0; kind < 3; kind++ {
		s := buildTornSetup(t, 1, 2000, 0)
		// offsets relative to the synced boundary, biased to boundaries.
		var cuts []int64
		for _, b := range []int64{1, 6, 7, 8, 100, 4095, 4096, 4097, blockSize - 1, blockSize, blockSize + 1} {
			cuts = append(cuts, b)
		}
		for b := int64(0); b < 120*KB; b += 333 {
			cuts = append(cuts, b)
		}
		for _, rel := range cuts {
			s.materialize(t, kind, s.syncedSize+rel)
			got, positions, err := openAndReplay(t, s.dir)
			if err != nil {
				t.Fatalf("kind=%d rel=%d: reopen error %v", kind, rel, err)
			}
			if len(got) < len(s.acked) {
				t.Fatalf("kind=%d rel=%d: got %d records, want >= %d synced", kind, rel, len(got), len(s.acked))
			}
			for i := 0; i < len(s.acked); i++ {
				if !bytes.Equal(got[i], s.acked[i]) {
					t.Fatalf("kind=%d rel=%d: synced record %d altered", kind, rel, i)
				}
			}
			// every returned record must be re-readable by its position.
			w, _ := Open(Options{DirPath: s.dir, SegmentFileExt: ".SEG", SegmentSize: 4 * MB})
			for i, pos := range positions {
				rv, rerr := w.Read(pos)
				if rerr != nil || !bytes.Equal(rv, got[i]) {
					t.Fatalf("kind=%d rel=%d idx=%d: positional read failed err=%v", kind, rel, i, rerr)
				}
			}
			w.Close()
		}
		s.cleanup()
	}
}

// scanWithTailScan feeds whole blocks to the pure tail state machine, mirroring
// scanValidData without its read buffer and file I/O.
func scanWithTailScan(data []byte) int64 {
	state := &tailScan{}
	for off := 0; off < len(data); {
		bl := blockSize
		if len(data)-off < bl {
			bl = len(data) - off
		}
		if state.block(data[off:off+bl], int64(off)) {
			return state.validSize
		}
		off += bl
	}
	if state.assembling {
		return state.recordStart
	}
	return state.validSize
}

// TestTornTail_ExhaustiveByteCuts damages every single byte offset of the
// in-flight tail (which contains a multi-block record). The pure tail scanner
// must never drop a synced record, never point past end of file, and produce a
// prefix that is itself clean (idempotent). A sampled subset is also exercised
// end-to-end through real Open/truncate/replay.
func TestTornTail_ExhaustiveByteCuts(t *testing.T) {
	s := buildTornSetup(t, 11, 60, blockSize+128)
	defer s.cleanup()
	tailLen := int64(len(s.full)) - s.syncedSize
	if tailLen <= 0 {
		t.Fatalf("unexpected tail length %d", tailLen)
	}

	// One reusable, corrupted image per crash shape. Cuts move monotonically,
	// so each iteration only has to restore the newly exposed prefix region;
	// the bytes past the cut stay damaged from the previous iteration.
	images := make([][]byte, 3)
	for kind := range images {
		img := append([]byte{}, s.full...)
		switch kind {
		case 0:
			// page-aligned truncation: scanning a shorter sub-slice needs no
			// corrupted image, handled specially below.
		case 1: // zero-filled extent past the synced boundary
			for i := s.syncedSize; i < int64(len(img)); i++ {
				img[i] = 0
			}
		default: // stale-sector junk past the synced boundary
			rand.New(rand.NewSource(99)).Read(img[s.syncedSize:])
		}
		images[kind] = img
	}

	for kind := 0; kind < 3; kind++ {
		var fileChecks []int64
		prevCut := s.syncedSize
		for rel := int64(1); rel < tailLen; rel++ {
			cut := s.syncedSize + rel
			var torn []byte
			if kind == 0 {
				// only whole pages survived
				pageEnd := cut / 4096 * 4096
				if pageEnd < s.syncedSize {
					pageEnd = s.syncedSize
				}
				torn = s.full[:pageEnd]
			} else {
				img := images[kind]
				copy(img[prevCut:cut], s.full[prevCut:cut])
				torn = img
			}
			vs := scanWithTailScan(torn)
			if vs < s.syncedSize {
				t.Fatalf("kind=%d rel=%d: scanner dropped synced data (%d < %d)", kind, rel, vs, s.syncedSize)
			}
			if vs > int64(len(torn)) {
				t.Fatalf("kind=%d rel=%d: valid size past EOF (%d > %d)", kind, rel, vs, len(torn))
			}
			// Truncating at vs must leave a clean prefix: re-scanning it
			// returns the same size, so reopen never loops or mis-reads.
			if stable := scanWithTailScan(torn[:vs]); stable != vs {
				t.Fatalf("kind=%d rel=%d: truncation not stable vs=%d rescan=%d", kind, rel, vs, stable)
			}
			prevCut = cut
			if rel == 1 || rel == tailLen-1 || rel%4096 == 0 {
				fileChecks = append(fileChecks, rel)
			}
		}
		for _, rel := range fileChecks {
			s.materialize(t, kind, s.syncedSize+rel)
			got, _, err := openAndReplay(t, s.dir)
			if err != nil {
				t.Fatalf("kind=%d rel=%d: reopen error %v", kind, rel, err)
			}
			if len(got) < len(s.acked) {
				t.Fatalf("kind=%d rel=%d: lost synced records (%d < %d)", kind, rel, len(got), len(s.acked))
			}
			for i := 0; i < len(s.acked); i++ {
				if !bytes.Equal(got[i], s.acked[i]) {
					t.Fatalf("kind=%d rel=%d: synced record %d altered", kind, rel, i)
				}
			}
		}
	}
}

// TestTornTail_AppendAfterRecovery verifies that, after a torn tail is
// repaired, new writes survive subsequent opens and read back by position.
func TestTornTail_AppendAfterRecovery(t *testing.T) {
	for kind := 0; kind < 3; kind++ {
		s := buildTornSetup(t, 7, 500, 0)
		s.materialize(t, kind, s.syncedSize+123457)

		w, err := Open(Options{DirPath: s.dir, SegmentFileExt: ".SEG", SegmentSize: 4 * MB})
		if err != nil {
			t.Fatalf("kind=%d open: %v", kind, err)
		}
		var fresh [][]byte
		var freshPos []*ChunkPosition
		for i := 0; i < 50; i++ {
			b := []byte(fmt.Sprintf("fresh-%04d-%s", i, bytes.Repeat([]byte{'z'}, 50+i)))
			pos, werr := w.Write(b)
			if werr != nil {
				t.Fatalf("kind=%d write: %v", kind, werr)
			}
			fresh = append(fresh, b)
			freshPos = append(freshPos, pos)
		}
		if err := w.Sync(); err != nil {
			t.Fatalf("sync: %v", err)
		}
		for i, pos := range freshPos {
			rv, rerr := w.Read(pos)
			if rerr != nil || !bytes.Equal(rv, fresh[i]) {
				t.Fatalf("kind=%d: position read mismatch i=%d err=%v", kind, i, rerr)
			}
		}
		if err := w.Close(); err != nil {
			t.Fatalf("close: %v", err)
		}

		got, _, err := openAndReplay(t, s.dir)
		if err != nil {
			t.Fatalf("kind=%d reopen: %v", kind, err)
		}
		for _, want := range fresh {
			found := false
			for _, g := range got {
				if bytes.Equal(g, want) {
					found = true
					break
				}
			}
			if !found {
				t.Fatalf("kind=%d: fresh record lost after reopen", kind)
			}
		}
		s.cleanup()
	}
}

// TestCorruptedLength_NoPanic writes a torn length field that points far beyond
// the block; reading must return an error instead of panicking, and reopening
// must safely truncate the garbage.
func TestCorruptedLength_NoPanic(t *testing.T) {
	dir, _ := os.MkdirTemp("", "wal-badlen-")
	defer os.RemoveAll(dir)
	seg, err := openSegmentFile(dir, ".SEG", 1)
	if err != nil {
		t.Fatalf("open seg: %v", err)
	}
	if _, err := seg.Write([]byte("hello-world")); err != nil {
		t.Fatalf("write: %v", err)
	}
	if err := seg.Sync(); err != nil {
		t.Fatalf("sync: %v", err)
	}
	// Corrupt the length (bytes 4..6) of the first chunk to a huge value.
	name := seg.fd.Name()
	seg.Close()
	data, _ := os.ReadFile(name)
	data[4] = 0xFF
	data[5] = 0xFF
	if err := os.WriteFile(name, data, 0644); err != nil {
		t.Fatalf("rewrite: %v", err)
	}

	// Direct read of the corrupted chunk must error, not panic.
	seg2, err := openSegmentFile(dir, ".SEG", 1)
	if err != nil {
		t.Fatalf("reopen seg: %v", err)
	}
	if _, err := seg2.Read(0, 0); err == nil {
		t.Fatalf("expected error reading corrupted chunk, got nil")
	}
	seg2.Close()

	// WAL open must truncate the invalid tail and come up healthy and empty.
	w, err := Open(Options{DirPath: dir, SegmentFileExt: ".SEG", SegmentSize: 4 * MB})
	if err != nil {
		t.Fatalf("wal open: %v", err)
	}
	if !w.IsEmpty() {
		t.Fatalf("expected empty WAL after truncating corrupted tail")
	}
	pos, err := w.Write([]byte("after-repair"))
	if err != nil {
		t.Fatalf("write after repair: %v", err)
	}
	rv, err := w.Read(pos)
	if err != nil || string(rv) != "after-repair" {
		t.Fatalf("read after repair failed: %v %q", err, rv)
	}
	w.Close()
}

// TestCleanLog_OpenFastAndUnchanged makes sure a clean log is not truncated and
// that open plus a full startup traversal stays cheap (single sequential scan).
func TestCleanLog_OpenFastAndUnchanged(t *testing.T) {
	dir, _ := os.MkdirTemp("", "wal-clean-")
	defer os.RemoveAll(dir)
	opts := Options{DirPath: dir, SegmentFileExt: ".SEG", SegmentSize: 4 * MB}
	w, err := Open(opts)
	if err != nil {
		t.Fatalf("open: %v", err)
	}
	val := bytes.Repeat([]byte("clean-record-"), 4)
	const count = 20000
	for i := 0; i < count; i++ {
		if _, err := w.Write(val); err != nil {
			t.Fatalf("write: %v", err)
		}
	}
	if err := w.Sync(); err != nil {
		t.Fatalf("sync: %v", err)
	}
	if err := w.Close(); err != nil {
		t.Fatalf("close: %v", err)
	}

	names, _ := filepath.Glob(filepath.Join(dir, "*.SEG"))
	sort.Strings(names)
	before, _ := os.Stat(names[len(names)-1])

	start := time.Now()
	got, _, err := openAndReplay(t, dir)
	elapsed := time.Since(start)
	if err != nil {
		t.Fatalf("reopen: %v", err)
	}
	if len(got) != count {
		t.Fatalf("record count %d, want %d", len(got), count)
	}
	after, _ := os.Stat(names[len(names)-1])
	if after.Size() != before.Size() {
		t.Fatalf("clean log was truncated: %d -> %d", before.Size(), after.Size())
	}
	// 20k records over several MB should open and replay in well under a second;
	// the old per-chunk ReadAt path took roughly an order of magnitude longer.
	if elapsed > 500*time.Millisecond {
		t.Fatalf("open+traversal too slow: %v", elapsed)
	}
}

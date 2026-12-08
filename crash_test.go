package wal

import (
	"bytes"
	"encoding/binary"
	"fmt"
	"io/ioutil"
	"math/rand"
	"os"
	"path/filepath"
	"testing"
)

// powerCut damage helpers.
func cutFile(t *testing.T, path string, cut int64) {
	t.Helper()
	if err := os.Truncate(path, cut); err != nil {
		t.Fatal(err)
	}
}

func zeroTail(t *testing.T, path string, n int) {
	t.Helper()
	f, err := os.OpenFile(path, os.O_WRONLY|os.O_APPEND, 0)
	if err != nil {
		t.Fatal(err)
	}
	defer f.Close()
	if _, err := f.Write(make([]byte, n)); err != nil {
		t.Fatal(err)
	}
}

func tailSegment(t *testing.T, dir string) string {
	t.Helper()
	segs := sortedSegments(t, dir)
	if len(segs) == 0 {
		t.Fatal("no segments")
	}
	return segs[len(segs)-1]
}

func sortedSegments(t *testing.T, dir string) []string {
	t.Helper()
	fis, err := os.ReadDir(dir)
	if err != nil {
		t.Fatal(err)
	}
	var out []string
	for _, fi := range fis {
		if len(fi.Name()) == 20 {
			out = append(out, filepath.Join(dir, fi.Name()))
		}
	}
	return out
}

func checkLog(t *testing.T, l *Log, first, last uint64, data [][]byte) {
	t.Helper()
	fi, err := l.FirstIndex()
	if err != nil {
		t.Fatal(err)
	}
	li, err := l.LastIndex()
	if err != nil {
		t.Fatal(err)
	}
	if fi != first || li != last {
		t.Fatalf("expected %d/%d, got %d/%d", first, last, fi, li)
	}
	for i := first; i <= last; i++ {
		got, err := l.Read(i)
		if err != nil {
			t.Fatalf("read %d: %v", i, err)
		}
		if !bytes.Equal(got, data[i-1]) {
			t.Fatalf("read %d: got %q, want %q", i, got, data[i-1])
		}
	}
}

// TestCrashAfterTruncate damages the tail of a log whose front or back has
// been truncated, in every combination, and checks that recovery keeps exactly
// the acknowledged entries.
func TestCrashAfterTruncate(t *testing.T) {
	dir, err := os.MkdirTemp("", "wal-crash-trunc")
	if err != nil {
		t.Fatal(err)
	}
	defer os.RemoveAll(dir)
	opts := *DefaultOptions
	opts.NoSync = true
	opts.SegmentSize = 200
	l, err := Open(dir, &opts)
	if err != nil {
		t.Fatal(err)
	}
	rng := rand.New(rand.NewSource(9))
	var data [][]byte
	writeN := func(n int) {
		for i := 0; i < n; i++ {
			var e []byte
			if rng.Intn(6) == 0 {
				e = []byte{}
			} else {
				e = make([]byte, 1+rng.Intn(40))
				rng.Read(e)
			}
			data = append(data, e)
			if err := l.Write(uint64(len(data)), e); err != nil {
				t.Fatal(err)
			}
		}
	}
	writeN(120)
	if err := l.Sync(); err != nil {
		t.Fatal(err)
	}
	// Keep indexes 1..120 acknowledged, truncate both ends and then add
	// unacknowledged entries.
	if err := l.TruncateFront(30); err != nil {
		t.Fatal(err)
	}
	if err := l.TruncateBack(100); err != nil {
		t.Fatal(err)
	}
	data = data[:100]
	first := uint64(30)
	writeN(10)
	if err := l.Close(); err != nil {
		t.Fatal(err)
	}
	tail := tailSegment(t, dir)

	l2, err := Open(dir, &opts)
	if err != nil {
		t.Fatal(err)
	}
	acked := int64(l2.segments[len(l2.segments)-1].dataStart +
		endOfLast(l2.segments[len(l2.segments)-1].epos))
	l2.Close()

	for _, mode := range []string{"cut", "zero", "both"} {
		// Restore a clean copy for each mode. The clean state is the one after
		// the truncations, so unacknowledged entries can be lost.
		clean, err := ioutil.ReadFile(tail)
		if err != nil {
			t.Fatal(err)
		}
		ioutil.WriteFile(tail, clean, 0644)
		size := int64(len(clean))
		if mode == "cut" || mode == "both" {
			if size > acked {
				cutFile(t, tail, acked+rng.Int63n(size-acked))
			}
		}
		if mode == "zero" || mode == "both" {
			zeroTail(t, tail, 1+rng.Intn(500))
		}
		l, err = Open(dir, &opts)
		if err != nil {
			t.Fatalf("%s: %v", mode, err)
		}
		last, err := l.LastIndex()
		if err != nil {
			t.Fatal(err)
		}
		if last < 110 || last > uint64(len(data)) {
			t.Fatalf("%s: last=%d", mode, last)
		}
		checkLog(t, l, first, last, data)
		// Append from the recovered point, close, and reopen.
		e := []byte("after-recovery")
		data = data[:last]
		data = append(data, e)
		if err := l.Write(uint64(len(data)), e); err != nil {
			t.Fatalf("%s: append: %v", mode, err)
		}
		if err := l.Close(); err != nil {
			t.Fatal(err)
		}
		l, err = Open(dir, &opts)
		if err != nil {
			t.Fatalf("%s: reopen: %v", mode, err)
		}
		checkLog(t, l, first, uint64(len(data)), data)
		l.Close()
	}
}

// legacyRecord encodes an entry in the historical binary format: a bare
// uvarint size followed by the data.
func legacyRecord(data []byte) []byte {
	var buf [10]byte
	n := binary.PutUvarint(buf[:], uint64(len(data)))
	out := append([]byte{}, buf[:n]...)
	return append(out, data...)
}

func writeLegacyLog(t *testing.T, dir string, entries [][]byte, cut int) {
	t.Helper()
	// One or more segments, matching the old cycling behavior.
	if err := os.MkdirAll(dir, 0750); err != nil {
		t.Fatal(err)
	}
	start := 0
	for seg := 0; ; seg++ {
		end := len(entries)
		if cut > 0 && start+cut < end {
			end = start + cut
		}
		var buf []byte
		for _, e := range entries[start:end] {
			buf = append(buf, legacyRecord(e)...)
		}
		if err := ioutil.WriteFile(filepath.Join(dir,
			segmentName(uint64(start+1))), buf, 0640); err != nil {
			t.Fatal(err)
		}
		if end == len(entries) {
			break
		}
		start = end
	}
}

// TestLegacyDirectory opens a directory written by an older version (no
// checksums, no segment header), appends to it, truncates it both ways, and
// reopens each step.
func TestLegacyDirectory(t *testing.T) {
	dir, err := os.MkdirTemp("", "wal-legacy")
	if err != nil {
		t.Fatal(err)
	}
	defer os.RemoveAll(dir)
	rng := rand.New(rand.NewSource(4))
	var data [][]byte
	for i := 0; i < 150; i++ {
		var e []byte
		if i%17 == 0 {
			e = []byte{}
		} else {
			e = make([]byte, 1+rng.Intn(60))
			rng.Read(e)
		}
		data = append(data, e)
	}
	writeLegacyLog(t, dir, data, 40)

	opts := *DefaultOptions
	opts.NoSync = true
	l, err := Open(dir, &opts)
	if err != nil {
		t.Fatal(err)
	}
	checkLog(t, l, 1, 150, data)
	// The tail was upgraded to the checksummed format.
	raw, err := ioutil.ReadFile(filepath.Join(dir, segmentName(121)))
	if err != nil {
		t.Fatal(err)
	}
	if !isSegmentHeader(raw) {
		t.Fatal("tail segment was not upgraded")
	}
	// Append and reopen.
	for i := 0; i < 5; i++ {
		e := []byte(fmt.Sprintf("extra-%d", i))
		data = append(data, e)
		if err := l.Write(uint64(len(data)), e); err != nil {
			t.Fatal(err)
		}
	}
	if err := l.Sync(); err != nil {
		t.Fatal(err)
	}
	if err := l.Close(); err != nil {
		t.Fatal(err)
	}
	l, err = Open(dir, &opts)
	if err != nil {
		t.Fatal(err)
	}
	checkLog(t, l, 1, 155, data)
	// Truncate front/back, append and reopen.
	if err := l.TruncateFront(20); err != nil {
		t.Fatal(err)
	}
	if err := l.TruncateBack(140); err != nil {
		t.Fatal(err)
	}
	e := []byte("after-truncate")
	data = data[:140]
	data = append(data, e)
	if err := l.Write(141, e); err != nil {
		t.Fatal(err)
	}
	if err := l.Close(); err != nil {
		t.Fatal(err)
	}
	l, err = Open(dir, &opts)
	if err != nil {
		t.Fatal(err)
	}
	checkLog(t, l, 20, 141, data)
	l.Close()
}

// TestLegacyTornTail truncates the tail segment of an old-format log in the
// middle of an entry. Opening must keep the intact entries.
func TestLegacyTornTail(t *testing.T) {
	dir, err := os.MkdirTemp("", "wal-legacy-torn")
	if err != nil {
		t.Fatal(err)
	}
	defer os.RemoveAll(dir)
	rng := rand.New(rand.NewSource(5))
	var data [][]byte
	for i := 0; i < 100; i++ {
		e := make([]byte, 1+rng.Intn(50))
		rng.Read(e)
		data = append(data, e)
	}
	writeLegacyLog(t, dir, data, 0)
	tail := tailSegment(t, dir)
	fi, err := os.Stat(tail)
	if err != nil {
		t.Fatal(err)
	}
	// Cut one byte off the last entry.
	cutFile(t, tail, fi.Size()-1)

	opts := *DefaultOptions
	opts.NoSync = true
	l, err := Open(dir, &opts)
	if err != nil {
		t.Fatal(err)
	}
	checkLog(t, l, 1, 99, data)
	// Append the recovered entry back and reopen.
	if err := l.Write(100, data[99]); err != nil {
		t.Fatal(err)
	}
	if err := l.Close(); err != nil {
		t.Fatal(err)
	}
	l, err = Open(dir, &opts)
	if err != nil {
		t.Fatal(err)
	}
	checkLog(t, l, 1, 100, data)
	l.Close()
}

// TestLegacyTornTailPositions cuts the tail of an old-format log at several
// points inside its last entry and checks that opening keeps every record that
// survived.
func TestLegacyTornTailPositions(t *testing.T) {
	rng := rand.New(rand.NewSource(8))
	var data [][]byte
	for i := 0; i < 120; i++ {
		e := make([]byte, 1+rng.Intn(120))
		rng.Read(e)
		data = append(data, e)
	}
	opts := *DefaultOptions
	opts.NoSync = true
	// The last entry is larger than 1 byte, so cutting anywhere in it works.
	lastSize := len(data[len(data)-1]) + 2
	for cut := 1; cut < lastSize; cut++ {
		dir, err := os.MkdirTemp("", "wal-legacy-torn-pos")
		if err != nil {
			t.Fatal(err)
		}
		writeLegacyLog(t, dir, data, 0)
		tail := tailSegment(t, dir)
		fi, err := os.Stat(tail)
		if err != nil {
			t.Fatal(err)
		}
		cutFile(t, tail, fi.Size()-int64(cut))
		l, err := Open(dir, &opts)
		if err != nil {
			os.RemoveAll(dir)
			t.Fatalf("cut=%d: %v", cut, err)
		}
		last, err := l.LastIndex()
		if err != nil {
			t.Fatal(err)
		}
		if last != 119 {
			t.Fatalf("cut=%d: last index %d, want 119", cut, last)
		}
		checkLog(t, l, 1, last, data)
		l.Close()
		os.RemoveAll(dir)
	}
}

// TestLegacyTruncateFrontCrash truncates a legacy log from the front, then
// damages the new tail, and checks both reopening and appending.
func TestLegacyTruncateFrontCrash(t *testing.T) {
	dir, err := os.MkdirTemp("", "wal-legacy-tf-crash")
	if err != nil {
		t.Fatal(err)
	}
	defer os.RemoveAll(dir)
	rng := rand.New(rand.NewSource(10))
	var data [][]byte
	for i := 0; i < 180; i++ {
		e := make([]byte, 1+rng.Intn(40))
		rng.Read(e)
		data = append(data, e)
	}
	writeLegacyLog(t, dir, data, 45)
	opts := *DefaultOptions
	opts.NoSync = true
	l, err := Open(dir, &opts)
	if err != nil {
		t.Fatal(err)
	}
	if err := l.TruncateFront(77); err != nil {
		t.Fatal(err)
	}
	checkLog(t, l, 77, 180, data)
	if err := l.Close(); err != nil {
		t.Fatal(err)
	}
	// Unacknowledged data past the acknowledged point.
	l, err = Open(dir, &opts)
	if err != nil {
		t.Fatal(err)
	}
	for i := 0; i < 6; i++ {
		e := []byte(fmt.Sprintf("unacked-%d", i))
		data = append(data, e)
		if err := l.Write(uint64(len(data)), e); err != nil {
			t.Fatal(err)
		}
	}
	if err := l.Close(); err != nil {
		t.Fatal(err)
	}
	tail := tailSegment(t, dir)
	fi, err := os.Stat(tail)
	if err != nil {
		t.Fatal(err)
	}
	cutFile(t, tail, fi.Size()-3)
	l, err = Open(dir, &opts)
	if err != nil {
		t.Fatal(err)
	}
	last, err := l.LastIndex()
	if err != nil {
		t.Fatal(err)
	}
	if last < 180 || last > uint64(len(data)) {
		t.Fatalf("last=%d, want 180..%d", last, len(data))
	}
	checkLog(t, l, 77, last, data)
	data = data[:last]
	if err := l.TruncateBack(150); err != nil {
		t.Fatal(err)
	}
	data = data[:150]
	checkLog(t, l, 77, 150, data)
	if err := l.Close(); err != nil {
		t.Fatal(err)
	}
	l, err = Open(dir, &opts)
	if err != nil {
		t.Fatal(err)
	}
	checkLog(t, l, 77, 150, data)
	l.Close()
}

// TestLegacyTruncateBackTail checks the path where TruncateBack makes a
// middle legacy segment the new tail: the truncated segment is rewritten in
// the new format so a later open treats it correctly.
func TestLegacyTruncateBackTail(t *testing.T) {
	dir, err := os.MkdirTemp("", "wal-legacy-tb")
	if err != nil {
		t.Fatal(err)
	}
	defer os.RemoveAll(dir)
	rng := rand.New(rand.NewSource(6))
	var data [][]byte
	for i := 0; i < 200; i++ {
		e := make([]byte, 1+rng.Intn(30))
		rng.Read(e)
		data = append(data, e)
	}
	for i := 60; i < len(data); i += 60 {
		data[i] = []byte{}
	}
	writeLegacyLog(t, dir, data, 50)
	opts := *DefaultOptions
	opts.NoSync = true
	l, err := Open(dir, &opts)
	if err != nil {
		t.Fatal(err)
	}
	checkLog(t, l, 1, 200, data)
	// Cut inside the third segment, which becomes the tail.
	if err := l.TruncateBack(105); err != nil {
		t.Fatal(err)
	}
	data = data[:105]
	if err := l.Close(); err != nil {
		t.Fatal(err)
	}
	l, err = Open(dir, &opts)
	if err != nil {
		t.Fatal(err)
	}
	checkLog(t, l, 1, 105, data)
	if err := l.Write(106, []byte("x")); err != nil {
		t.Fatal(err)
	}
	data = append(data, []byte("x"))
	if err := l.Close(); err != nil {
		t.Fatal(err)
	}
	l, err = Open(dir, &opts)
	if err != nil {
		t.Fatal(err)
	}
	checkLog(t, l, 1, 106, data)
	l.Close()
}

// TestZeroLengthAndZeroBytes checks that empty entries and entries that
// contain zero bytes survive a torn tail recovery.
func TestZeroLengthAndZeroBytes(t *testing.T) {
	dir, err := os.MkdirTemp("", "wal-zeros")
	if err != nil {
		t.Fatal(err)
	}
	defer os.RemoveAll(dir)
	opts := *DefaultOptions
	opts.NoSync = true
	opts.SegmentSize = 4096
	l, err := Open(dir, &opts)
	if err != nil {
		t.Fatal(err)
	}
	entries := [][]byte{
		{},
		{0},
		{0, 0, 0},
		{0x5a},
		[]byte("text"),
		{},
		{0x5a, 0, 0, 0, 0, 0},
	}
	for i, e := range entries {
		if err := l.Write(uint64(i+1), e); err != nil {
			t.Fatal(err)
		}
	}
	if err := l.Sync(); err != nil {
		t.Fatal(err)
	}
	// Unacknowledged entries and damage.
	for i := 0; i < 3; i++ {
		entries = append(entries, []byte{0, 0, 0})
		if err := l.Write(uint64(len(entries)), entries[len(entries)-1]); err != nil {
			t.Fatal(err)
		}
	}
	if err := l.Close(); err != nil {
		t.Fatal(err)
	}
	tail := tailSegment(t, dir)
	zeroTail(t, tail, 40)
	l, err = Open(dir, &opts)
	if err != nil {
		t.Fatal(err)
	}
	last, err := l.LastIndex()
	if err != nil {
		t.Fatal(err)
	}
	if last != 10 {
		t.Fatalf("expected last index 10, got %d", last)
	}
	checkLog(t, l, 1, last, entries)
	l.Close()
}

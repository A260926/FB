package wal

import (
	"bytes"
	"math/rand"
	"os"
	"path/filepath"
	"sort"
	"testing"
)

// recoveryOpts returns small-segment binary options so that tests exercise
// segment cycling and the empty-tail-segment edge case.
func recoveryOpts() *Options {
	opts := *DefaultOptions
	opts.NoSync = true
	opts.SegmentSize = 256
	return &opts
}

// recoveryOptsLarge keeps a few hundred small entries in a single segment so
// that exact recovery-index expectations are not affected by segment
// cycling artifacts. Cycling itself is covered by recoveryOpts-based tests
// and the cmd/crashsim sweeps.
func recoveryOptsLarge() *Options {
	opts := *DefaultOptions
	opts.NoSync = true
	opts.SegmentSize = 1 << 20
	return &opts
}

func recoverySegments(dir string) []string {
	fis, err := os.ReadDir(dir)
	if err != nil {
		return nil
	}
	var out []string
	for _, fi := range fis {
		if len(fi.Name()) == 20 {
			out = append(out, filepath.Join(dir, fi.Name()))
		}
	}
	sort.Strings(out)
	return out
}

func recoveryTail(t *testing.T, dir string) string {
	t.Helper()
	segs := recoverySegments(dir)
	if len(segs) == 0 {
		t.Fatal("no segment files")
	}
	return segs[len(segs)-1]
}

// appendZeroDamage appends n zero bytes to the newest segment.
func appendZeroDamage(t *testing.T, dir string, n int) {
	t.Helper()
	tail := recoveryTail(t, dir)
	f, err := os.OpenFile(tail, os.O_WRONLY|os.O_APPEND, 0)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := f.Write(make([]byte, n)); err != nil {
		t.Fatal(err)
	}
	if err := f.Close(); err != nil {
		t.Fatal(err)
	}
}

// tearLastByte cuts one byte off the newest segment, which always tears the
// final frame (the last entry was fully written).
func tearLastByte(t *testing.T, dir string) {
	t.Helper()
	tail := recoveryTail(t, dir)
	fi, err := os.Stat(tail)
	if err != nil {
		t.Fatal(err)
	}
	if fi.Size() == 0 {
		t.Fatalf("tail %s is empty; cannot tear its last frame", tail)
	}
	if err := os.Truncate(tail, fi.Size()-1); err != nil {
		t.Fatal(err)
	}
}

// damageRecoveryTail applies a broad random power-loss shape to the newest
// segment, mirroring cmd/crashsim. It is used by the repeated-crash test,
// which only checks the content contract rather than an exact index.
func damageRecoveryTail(t *testing.T, dir, mode string, rng *rand.Rand) {
	t.Helper()
	tail := recoveryTail(t, dir)
	fi, err := os.Stat(tail)
	if err != nil {
		t.Fatal(err)
	}
	size := fi.Size()
	if mode == "cut" || mode == "cutzero" {
		cut := size
		if size > 0 {
			cut = rng.Int63n(size)
		}
		if err := os.Truncate(tail, cut); err != nil {
			t.Fatal(err)
		}
	}
	if mode == "zero" || mode == "cutzero" {
		appendZeroDamage(t, dir, 1+rng.Intn(2048))
	}
}

func mustReadAll(t *testing.T, l *Log, first, last uint64, want [][]byte) {
	t.Helper()
	for i := first; i <= last; i++ {
		got, err := l.Read(i)
		if err != nil {
			t.Fatalf("Read(%d): %v", i, err)
		}
		if int(i)-1 >= len(want) || !bytes.Equal(got, want[i-1]) {
			t.Fatalf("entry %d mismatch: got %q", i, got)
		}
	}
}

func recoveryEntry(i int) []byte {
	return []byte("recovery-entry-" + recoveryItoa(i))
}

func recoveryItoa(i int) string {
	if i == 0 {
		return "0"
	}
	var buf [20]byte
	pos := len(buf)
	for i > 0 {
		pos--
		buf[pos] = byte('0' + i%10)
		i /= 10
	}
	return string(buf[pos:])
}

// TestCrashRecoveryTornTail covers the three damage shapes on logs written
// by the current code (which carries the commit anchor), followed by append
// and reopen.
func TestCrashRecoveryTornTail(t *testing.T) {
	for _, mode := range []string{"cut", "zero", "cutzero"} {
		t.Run(mode, func(t *testing.T) {
			dir := t.TempDir()
			opts := recoveryOptsLarge()
			l, err := Open(dir, opts)
			if err != nil {
				t.Fatal(err)
			}
			var data [][]byte
			for i := 1; i <= 260; i++ {
				var e []byte
				if i%11 == 0 {
					e = []byte{} // legal zero-length entry
				} else {
					e = recoveryEntry(i)
				}
				data = append(data, e)
				if err := l.Write(uint64(i), e); err != nil {
					t.Fatal(err)
				}
			}
			if err := l.Sync(); err != nil {
				t.Fatal(err)
			}
			acked := len(data)
			// A few post-ack writes.
			for i := 261; i <= 275; i++ {
				e := recoveryEntry(i)
				data = append(data, e)
				if err := l.Write(uint64(i), e); err != nil {
					t.Fatal(err)
				}
			}
			if err := l.Close(); err != nil {
				t.Fatal(err)
			}

			// The deterministic damage only touches the final frame or adds
			// padding after the committed end.
			switch mode {
			case "cut":
				tearLastByte(t, dir)
			case "zero":
				appendZeroDamage(t, dir, 333)
			case "cutzero":
				tearLastByte(t, dir)
				appendZeroDamage(t, dir, 333)
			}

			l, err = Open(dir, opts)
			if err != nil {
				t.Fatalf("Open after %s damage: %v", mode, err)
			}
			last, err := l.LastIndex()
			if err != nil {
				t.Fatal(err)
			}
			wantLast := uint64(275)
			if mode != "zero" {
				// The torn final frame (entry 275) is discarded.
				wantLast = 274
			}
			if last != wantLast {
				t.Fatalf("%s: last=%d want %d", mode, last, wantLast)
			}
			if last < uint64(acked) {
				t.Fatalf("%s: recovered last=%d < acked=%d", mode, last, acked)
			}
			mustReadAll(t, l, 1, last, data)

			// Append after recovery, close and reopen.
			var extra [][]byte
			for k := 0; k < 5; k++ {
				idx := last + 1 + uint64(k)
				e := append(append([]byte{}, recoveryEntry(int(idx))...), "-recovered"...)
				extra = append(extra, e)
				if err := l.Write(idx, e); err != nil {
					t.Fatal(err)
				}
			}
			if err := l.Close(); err != nil {
				t.Fatal(err)
			}
			l, err = Open(dir, opts)
			if err != nil {
				t.Fatalf("reopen after append: %v", err)
			}
			defer l.Close()
			gotLast, _ := l.LastIndex()
			wantFinal := wantLast + 5
			if gotLast != wantFinal {
				t.Fatalf("after reopen last=%d want=%d", gotLast, wantFinal)
			}
			mustReadAll(t, l, 1, wantLast, data)
			for k, e := range extra {
				got, err := l.Read(wantLast + 1 + uint64(k))
				if err != nil {
					t.Fatal(err)
				}
				if !bytes.Equal(got, e) {
					t.Fatalf("appended entry %d mismatch", wantLast+1+uint64(k))
				}
			}
		})
	}
}

// TestCrashRecoveryRepeatedPowerLoss damages, recovers and appends repeatedly,
// ensuring the repaired file stays consistent across multiple crashes.
func TestCrashRecoveryRepeatedPowerLoss(t *testing.T) {
	dir := t.TempDir()
	opts := recoveryOpts()
	l, err := Open(dir, opts)
	if err != nil {
		t.Fatal(err)
	}
	var data [][]byte
	for i := 1; i <= 200; i++ {
		e := recoveryEntry(i)
		data = append(data, e)
		if err := l.Write(uint64(i), e); err != nil {
			t.Fatal(err)
		}
	}
	if err := l.Close(); err != nil {
		t.Fatal(err)
	}
	rng := rand.New(rand.NewSource(77))
	for round := 0; round < 3; round++ {
		mode := []string{"cut", "zero", "cutzero"}[round%3]
		damageRecoveryTail(t, dir, mode, rng)
		l, err = Open(dir, opts)
		if err != nil {
			t.Fatalf("round %d Open: %v", round, err)
		}
		last, _ := l.LastIndex()
		if last > uint64(len(data)) {
			t.Fatalf("round %d phantom last=%d written=%d", round, last, len(data))
		}
		mustReadAll(t, l, 1, last, data)
		data = data[:last]
		for k := 0; k < 10; k++ {
			idx := uint64(len(data) + 1)
			e := append(append([]byte{}, recoveryEntry(int(idx))...), "-r"...)
			data = append(data, e)
			if err := l.Write(idx, e); err != nil {
				t.Fatal(err)
			}
		}
		if err := l.Close(); err != nil {
			t.Fatal(err)
		}
	}
	l, err = Open(dir, opts)
	if err != nil {
		t.Fatal(err)
	}
	defer l.Close()
	last, _ := l.LastIndex()
	if last != uint64(len(data)) {
		t.Fatalf("final last=%d want=%d", last, len(data))
	}
	mustReadAll(t, l, 1, last, data)
}

// TestCrashRecoveryAfterTruncate verifies the damage recovery contract after
// TruncateFront and TruncateBack, including continuation and another reopen.
func TestCrashRecoveryAfterTruncate(t *testing.T) {
	t.Run("front", func(t *testing.T) {
		dir := t.TempDir()
		opts := recoveryOptsLarge()
		l, err := Open(dir, opts)
		if err != nil {
			t.Fatal(err)
		}
		var data [][]byte
		for i := 1; i <= 300; i++ {
			e := recoveryEntry(i)
			data = append(data, e)
			if err := l.Write(uint64(i), e); err != nil {
				t.Fatal(err)
			}
		}
		if err := l.TruncateFront(120); err != nil {
			t.Fatal(err)
		}
		if err := l.Close(); err != nil {
			t.Fatal(err)
		}

		// Tear the final frame (entry 300) and zero-fill it.
		tearLastByte(t, dir)
		appendZeroDamage(t, dir, 256)

		l, err = Open(dir, opts)
		if err != nil {
			t.Fatal(err)
		}
		first, _ := l.FirstIndex()
		if first != 120 {
			t.Fatalf("first=%d want 120", first)
		}
		recoveredLast, _ := l.LastIndex()
		if recoveredLast != 299 {
			t.Fatalf("last=%d want 299 (torn entry 300 dropped)", recoveredLast)
		}
		mustReadAll(t, l, 120, recoveredLast, data)

		// Continue writing from 300.
		var extra [][]byte
		for k := 0; k < 4; k++ {
			idx := recoveredLast + 1 + uint64(k)
			e := []byte("after-front-" + recoveryItoa(int(idx)))
			extra = append(extra, e)
			if err := l.Write(idx, e); err != nil {
				t.Fatal(err)
			}
		}
		if err := l.Close(); err != nil {
			t.Fatal(err)
		}
		l, err = Open(dir, opts)
		if err != nil {
			t.Fatal(err)
		}
		defer l.Close()
		first, _ = l.FirstIndex()
		if first != 120 {
			t.Fatalf("reopen first=%d want 120", first)
		}
		wantLast := recoveredLast + 4
		if gotLast, _ := l.LastIndex(); gotLast != wantLast {
			t.Fatalf("reopen last=%d want %d", gotLast, wantLast)
		}
		mustReadAll(t, l, 120, recoveredLast, data)
		for k, e := range extra {
			got, err := l.Read(recoveredLast + 1 + uint64(k))
			if err != nil {
				t.Fatal(err)
			}
			if !bytes.Equal(got, e) {
				t.Fatalf("post-front entry %d mismatch", recoveredLast+1+uint64(k))
			}
		}
	})

	t.Run("back", func(t *testing.T) {
		dir := t.TempDir()
		opts := recoveryOptsLarge()
		l, err := Open(dir, opts)
		if err != nil {
			t.Fatal(err)
		}
		var data [][]byte
		for i := 1; i <= 300; i++ {
			e := recoveryEntry(i)
			data = append(data, e)
			if err := l.Write(uint64(i), e); err != nil {
				t.Fatal(err)
			}
		}
		if err := l.TruncateBack(210); err != nil {
			t.Fatal(err)
		}
		if err := l.Close(); err != nil {
			t.Fatal(err)
		}

		// Zero padding after the truncated tail: the anchor keeps all 210.
		appendZeroDamage(t, dir, 512)
		l, err = Open(dir, opts)
		if err != nil {
			t.Fatal(err)
		}
		defer l.Close()
		last, _ := l.LastIndex()
		if last != 210 {
			t.Fatalf("last=%d want 210", last)
		}
		mustReadAll(t, l, 1, last, data)

		if err := l.Write(last+1, []byte("after-back-truncate")); err != nil {
			t.Fatal(err)
		}
		if err := l.Close(); err != nil {
			t.Fatal(err)
		}
		l, err = Open(dir, opts)
		if err != nil {
			t.Fatal(err)
		}
		defer l.Close()
		if li, _ := l.LastIndex(); li != last+1 {
			t.Fatalf("last=%d want %d", li, last+1)
		}
		got, err := l.Read(last + 1)
		if err != nil || string(got) != "after-back-truncate" {
			t.Fatalf("append after back truncate: got %q err=%v", got, err)
		}
	})
}

// TestRecoveryZeroLengthEntries ensures empty payloads survive normal
// reopen and zero-tail damage when the commit anchor is available.
func TestRecoveryZeroLengthEntries(t *testing.T) {
	dir := t.TempDir()
	opts := recoveryOptsLarge()
	l, err := Open(dir, opts)
	if err != nil {
		t.Fatal(err)
	}
	entries := map[uint64][]byte{
		1: []byte("first"),
		2: {},
		3: []byte("third"),
		4: {},
		5: {}, // trailing empty entry
	}
	for i := uint64(1); i <= 5; i++ {
		if err := l.Write(i, entries[i]); err != nil {
			t.Fatal(err)
		}
	}
	if err := l.Close(); err != nil {
		t.Fatal(err)
	}

	// Clean reopen must preserve every empty entry exactly.
	l, err = Open(dir, opts)
	if err != nil {
		t.Fatal(err)
	}
	for i := uint64(1); i <= 5; i++ {
		got, err := l.Read(i)
		if err != nil {
			t.Fatal(err)
		}
		if !bytes.Equal(got, entries[i]) {
			t.Fatalf("clean reopen entry %d: got %q want %q", i, got, entries[i])
		}
	}
	if err := l.Close(); err != nil {
		t.Fatal(err)
	}

	// Append a zero padding run (the incident shape). The anchor records the
	// exact committed end, so all five entries including the trailing empty
	// one must survive and no phantom may appear.
	appendZeroDamage(t, dir, 777)
	l, err = Open(dir, opts)
	if err != nil {
		t.Fatal(err)
	}
	defer l.Close()
	last, _ := l.LastIndex()
	if last != 5 {
		t.Fatalf("last=%d want 5 (zero padding must not become entries)", last)
	}
	for i := uint64(1); i <= 5; i++ {
		got, err := l.Read(i)
		if err != nil {
			t.Fatal(err)
		}
		if !bytes.Equal(got, entries[i]) {
			t.Fatalf("after zero damage entry %d: got %q want %q", i, got, entries[i])
		}
	}
}

// TestRecoveryLegacyAnchorless simulates a directory written by the old
// version: binary segment bytes but no commit anchor. The cut shape is
// recovered exactly; zero padding is removed by the anchor-less policy.
func TestRecoveryLegacyAnchorless(t *testing.T) {
	build := func(t *testing.T, mode string) (string, [][]byte) {
		t.Helper()
		dir := t.TempDir()
		opts := recoveryOpts()
		l, err := Open(dir, opts)
		if err != nil {
			t.Fatal(err)
		}
		var data [][]byte
		for i := 1; i <= 40; i++ {
			// Deterministic payloads ending in a non-zero byte.
			e := []byte("legacy-entry-" + recoveryItoa(i))
			data = append(data, e)
			if err := l.Write(uint64(i), e); err != nil {
				t.Fatal(err)
			}
		}
		if err := l.Close(); err != nil {
			t.Fatal(err)
		}
		// Remove the anchor, as an upgrade would see an old directory.
		if err := os.Remove(filepath.Join(dir, commitFileName)); err != nil {
			t.Fatal(err)
		}
		tail := recoveryTail(t, dir)
		fi, err := os.Stat(tail)
		if err != nil {
			t.Fatal(err)
		}
		size := fi.Size()
		switch mode {
		case "cut":
			if err := os.Truncate(tail, size-1); err != nil {
				t.Fatal(err)
			}
		case "zero":
			f, err := os.OpenFile(tail, os.O_WRONLY|os.O_APPEND, 0)
			if err != nil {
				t.Fatal(err)
			}
			if _, err := f.Write(make([]byte, 300)); err != nil {
				t.Fatal(err)
			}
			f.Close()
		case "cutzero":
			if err := os.Truncate(tail, size-1); err != nil {
				t.Fatal(err)
			}
			f, err := os.OpenFile(tail, os.O_WRONLY|os.O_APPEND, 0)
			if err != nil {
				t.Fatal(err)
			}
			if _, err := f.Write(make([]byte, 300)); err != nil {
				t.Fatal(err)
			}
			f.Close()
		}
		return dir, data
	}

	for _, mode := range []string{"cut", "zero", "cutzero"} {
		t.Run(mode, func(t *testing.T) {
			dir, data := build(t, mode)
			opts := recoveryOpts()
			l, err := Open(dir, opts)
			if err != nil {
				t.Fatalf("legacy Open %s: %v", mode, err)
			}
			defer l.Close()
			last, _ := l.LastIndex()
			wantLast := uint64(40)
			if mode != "zero" {
				// The torn final frame is dropped.
				wantLast = 39
			}
			if last != wantLast {
				t.Fatalf("%s: last=%d want %d", mode, last, wantLast)
			}
			mustReadAll(t, l, 1, last, data)
			// The repaired file must allow contiguous appends.
			if err := l.Write(last+1, []byte("legacy-continue")); err != nil {
				t.Fatal(err)
			}
		})
	}
}

// TestCrashRecoveryDefaultOptions runs the recovery contract with the
// production default Options (sync after every write, 20 MB segments).
func TestCrashRecoveryDefaultOptions(t *testing.T) {
	for _, mode := range []string{"cut", "zero", "cutzero"} {
		t.Run(mode, func(t *testing.T) {
			dir := t.TempDir()
			l, err := Open(dir, nil)
			if err != nil {
				t.Fatal(err)
			}
			var data [][]byte
			rng := rand.New(rand.NewSource(31337))
			for i := 1; i <= 300; i++ {
				var e []byte
				if rng.Intn(10) == 0 {
					e = []byte{}
				} else {
					e = make([]byte, 1+rng.Intn(200))
					rng.Read(e)
				}
				data = append(data, e)
				if err := l.Write(uint64(i), e); err != nil {
					t.Fatal(err)
				}
			}
			if err := l.Close(); err != nil {
				t.Fatal(err)
			}
			switch mode {
			case "cut":
				tearLastByte(t, dir)
			case "zero":
				appendZeroDamage(t, dir, 1024)
			case "cutzero":
				tearLastByte(t, dir)
				appendZeroDamage(t, dir, 1024)
			}
			l, err = Open(dir, nil)
			if err != nil {
				t.Fatalf("default Open %s: %v", mode, err)
			}
			defer l.Close()
			last, _ := l.LastIndex()
			wantLast := uint64(300)
			if mode != "zero" {
				wantLast = 299
			}
			if last != wantLast {
				t.Fatalf("%s: last=%d want %d", mode, last, wantLast)
			}
			for i := uint64(1); i <= last; i++ {
				got, err := l.Read(i)
				if err != nil {
					t.Fatalf("%s Read(%d): %v", mode, i, err)
				}
				if !bytes.Equal(got, data[i-1]) {
					t.Fatalf("%s entry %d byte mismatch", mode, i)
				}
			}
		})
	}
}

// TestScanBinaryFrames checks the frame scanner on clean and malformed tails.
func TestScanBinaryFrames(t *testing.T) {
	// Two frames: empty entry (0x00) and a 3-byte payload.
	data := []byte{0x00, 0x03, 'a', 'b', 'c'}
	epos, validLen, clean := scanBinaryFrames(data)
	if !clean || validLen != len(data) || len(epos) != 2 {
		t.Fatalf("clean scan failed: clean=%v valid=%d epos=%#v", clean, validLen, epos)
	}
	if epos[0] != (bpos{0, 1}) || epos[1] != (bpos{1, 5}) {
		t.Fatalf("unexpected positions: %#v", epos)
	}

	// Truncated size varint (continuation byte without terminator).
	if _, _, clean := scanBinaryFrames([]byte{0x80}); clean {
		t.Fatal("expected dirty scan for truncated varint")
	}
	// Header complete but payload short.
	_, validLen, clean = scanBinaryFrames([]byte{0x05, 'a', 'b'})
	if clean || validLen != 0 {
		t.Fatalf("expected bad frame at 0, got clean=%v validLen=%d", clean, validLen)
	}
	// Valid prefix followed by a torn frame: recovery boundary is at pos 5.
	d := append([]byte{0x00, 0x03, 'a', 'b', 'c'}, 0x05, 'x')
	epos, validLen, clean = scanBinaryFrames(d)
	if clean || validLen != 5 || len(epos) != 2 {
		t.Fatalf("torn tail scan wrong: clean=%v valid=%d n=%d", clean, validLen, len(epos))
	}
}

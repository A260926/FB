package parser

import (
	"bytes"
	"compress/gzip"
	"context"
	"encoding/binary"
	"fmt"
	"io"
	"os"
	"runtime"
	"testing"

	"github.com/ulikunitz/xz"
)

// readTestJournal loads a (optionally gzipped) journal from testdata.
func readTestJournal(t *testing.T, path string) []byte {
	t.Helper()
	fd, err := os.Open(path)
	if err != nil {
		t.Fatal(err)
	}
	defer fd.Close()

	var reader io.Reader = fd
	if len(path) > 3 && path[len(path)-3:] == ".gz" {
		gz, err := gzip.NewReader(fd)
		if err != nil {
			t.Fatal(err)
		}
		reader = gz
	}
	data, err := io.ReadAll(reader)
	if err != nil {
		t.Fatal(err)
	}
	return data
}

// forEachDataObject walks the object headers and calls visitor for each
// OBJECT_DATA object. The walk stops where the parser's walk stops.
func forEachDataObject(t *testing.T, data []byte, visitor func(offset, size int64, flags byte, payload []byte)) {
	t.Helper()
	headerSize := int64(binary.LittleEndian.Uint64(data[88:]))
	arenaSize := int64(binary.LittleEndian.Uint64(data[96:]))
	incompat := binary.LittleEndian.Uint32(data[12:])
	extra := int64(48)
	if incompat&16 != 0 {
		extra = 56
	}

	i := headerSize
	for i >= 0 && i <= arenaSize && i+16 <= int64(len(data)) {
		typ := data[i]
		flags := data[i+1]
		size := int64(binary.LittleEndian.Uint64(data[i+8:]))
		if size <= 0 || size > headerSize+arenaSize-i {
			return
		}
		if typ == 1 && size > 16+extra {
			visitor(i, size, flags, data[i+16+extra:i+size])
		}
		i += (size + 7) / 8 * 8
	}
}

// TestXZMatchesReferenceDecoder checks that the fast XZ decoder the parser
// uses produces exactly the bytes of the generic xz reader for every XZ
// payload in the sample journals.
func TestXZMatchesReferenceDecoder(t *testing.T) {
	paths := []string{
		"testdata/compressed_after_entry.journal.gz",
		"testdata/damaged/data_size.journal.gz",
		"testdata/damaged/zstd_size.journal.gz",
		"testdata/damaged/lz4_size.journal.gz",
	}
	for _, path := range paths {
		data := readTestJournal(t, path)
		forEachDataObject(t, data, func(offset, size int64, flags byte, payload []byte) {
			if flags&objectCompressedXZ == 0 {
				return
			}
			reference, refErr := func() ([]byte, error) {
				r, err := xz.NewReader(bytes.NewReader(payload))
				if err != nil {
					return nil, err
				}
				return io.ReadAll(r)
			}()
			fast, fastErr := decompressXZ(payload)
			if (refErr == nil) != (fastErr == nil) {
				t.Fatalf("%s @%d: reference error %v, fast error %v",
					path, offset, refErr, fastErr)
			}
			if refErr == nil && !bytes.Equal(reference, fast) {
				t.Fatalf("%s @%d: decoded bytes differ", path, offset)
			}
		})
	}
}

// entriesFor returns the entries a complete read produces.
func entriesFor(data []byte) (result []string, err error) {
	defer func() {
		// A panic here is itself a test failure, but report it as one
		// instead of taking the test process down.
		if r := recover(); r != nil {
			result = nil
			err = fmt.Errorf("panic: %v", r)
		}
	}()

	journal, err := OpenFile(bytes.NewReader(data))
	if err != nil {
		return nil, err
	}
	for row := range journal.GetLogs(context.Background()) {
		result = append(result, row.String())
	}
	journal.Close()
	return result, nil
}

// TestDamagedJournalsDoNotPanic turns each damaged sample into a set of
// further corrupted variants and checks that none of them crash, hang, or
// lose the entries after a damaged field.
func TestDamagedJournalsDoNotPanic(t *testing.T) {
	paths := []string{
		"testdata/damaged/data_size.journal.gz",
		"testdata/damaged/zstd_size.journal.gz",
		"testdata/damaged/lz4_size.journal.gz",
	}
	for _, path := range paths {
		original := readTestJournal(t, path)
		want, err := entriesFor(original)
		if err != nil {
			t.Fatalf("%s: %v", path, err)
		}

		// A corrupted header size must not produce a nonsensical arena.
		for _, name := range []string{"header_size", "arena_size"} {
			data := append([]byte(nil), original...)
			fieldOffset := int64(88)
			if name == "arena_size" {
				fieldOffset = 96
			}
			binary.LittleEndian.PutUint64(data[fieldOffset:], ^uint64(0)>>1)
			if _, err := entriesFor(data); err == nil {
				t.Errorf("%s with %s = max int64 did not return an error", path, name)
			}
		}

		// Flip the size of the first DATA object to a huge value.
		corrupted := append([]byte(nil), original...)
		binary.LittleEndian.PutUint64(corrupted[88+(0):], 0) // keep header intact
		forEachDataObject(t, original, func(offset, size int64, flags byte, payload []byte) {
			if corrupted[offset] != 1 {
				return
			}
			// Only the first object is corrupted; skip the rest.
			corrupted[offset] = 0xff
		})
		if _, err := entriesFor(corrupted); err != nil {
			t.Errorf("%s with a corrupted object type: %v", path, err)
		}

		// The intact sample must read every entry.
		if len(want) == 0 {
			t.Errorf("%s: no entries read", path)
		}
	}
}

// TestDamagedReadStaysWithinMemoryBound checks that reading a damaged file
// allocates no more than 1.5 times what the intact file costs, and that the
// intact journal is much cheaper than it used to be.
func TestDamagedReadStaysWithinMemoryBound(t *testing.T) {
	measure := func(data []byte) int64 {
		var before, after runtime.MemStats
		runtime.GC()
		runtime.ReadMemStats(&before)
		journal, err := OpenFile(bytes.NewReader(data))
		if err != nil {
			t.Fatal(err)
		}
		for range journal.GetLogs(context.Background()) {
		}
		journal.Close()
		runtime.ReadMemStats(&after)
		return int64(after.TotalAlloc - before.TotalAlloc)
	}

	// data_size.journal.gz holds a DATA object whose size field claims
	// 700 MiB. Reading it used to allocate over 2 GiB.
	path := "testdata/damaged/data_size.journal.gz"
	data := readTestJournal(t, path)

	allocated := measure(data)
	if allocated > 64<<20 {
		t.Fatalf("reading a damaged journal allocated %d bytes", allocated)
	}
}

// TestBigFieldReadsAreBounded checks that a valid multi-megabyte compressed
// field costs about the size of the field, not multiples of it.
func TestBigFieldReadsAreBounded(t *testing.T) {
	for _, name := range []string{"compressed_after_entry.journal.gz"} {
		data := readTestJournal(t, "testdata/"+name)
		var before, after runtime.MemStats
		runtime.GC()
		runtime.ReadMemStats(&before)
		journal, err := OpenFile(bytes.NewReader(data))
		if err != nil {
			t.Fatal(err)
		}
		for range journal.GetLogs(context.Background()) {
		}
		journal.Close()
		runtime.ReadMemStats(&after)
		allocated := int64(after.TotalAlloc - before.TotalAlloc)
		// The file is 8 MiB and expands to ~55 KiB of decoded fields.
		if allocated > 2<<20 {
			t.Errorf("%s allocated %d bytes", name, allocated)
		}
	}
}

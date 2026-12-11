package ntfs

import (
	"bytes"
	"testing"
	"time"

	"www.velocidex.com/golang/go-ntfs/parser"
)

// terminates runs fn and fails the test if it does not return within a
// short deadline.
func terminates(t *testing.T, fn func()) {
	t.Helper()
	done := make(chan struct{})
	go func() {
		fn()
		close(done)
	}()
	select {
	case <-done:
	case <-time.After(2 * time.Second):
		t.Fatalf("operation did not terminate on corrupt input")
	}
}

// A corrupt INDX page that advertises a multi-gigabyte entries
// allocation used to drive the slack carver byte-by-byte forever. The
// walk must be clamped to the backing page and return immediately.
func TestCorruptIndexNodeHugeAlloc(t *testing.T) {
	page := make([]byte, 0x1000)
	copy(page[0:4], []byte("INDX"))
	putU16(page, 4, 0x28) // Fixup_offset
	putU16(page, 6, 0)    // Fixup_count = 0 -> fixups skipped

	const node = 24
	// One real entry so the node has a valid end marker.
	const entrySize = 88
	putU32(page, node+0, 16)           // Offset_to_index_entry
	putU32(page, node+4, 16+entrySize) // Offset_to_end_index_entry
	putU32(page, node+8, 0x7FFFFFFF)   // SizeOfEntriesAlloc: corrupt, huge

	ntfs := &parser.NTFSContext{Profile: parser.NewNTFSProfile()}

	var infos []*parser.FileInfo
	terminates(t, func() {
		infos = parser.ExtractI30ListFromStream(
			ntfs, bytes.NewReader(page), int64(len(page)))
	})

	// The bogus tail holds no timestamp-valid entries.
	for _, info := range infos {
		if info.IsSlack {
			t.Fatalf("unexpected slack entry from corrupt page")
		}
	}
}

// A corrupt end-of-entries offset combined with a tiny entry size must
// not make the main index entry walker spin.
func TestCorruptIndexNodeHugeEndTinyEntry(t *testing.T) {
	page := make([]byte, 0x1000)
	copy(page[0:4], []byte("INDX"))
	putU16(page, 4, 0x28)
	putU16(page, 6, 0)

	const node = 24
	putU32(page, node+0, 16)
	putU32(page, node+4, 0x7FFFFFFF) // Offset_to_end_index_entry: huge
	putU32(page, node+8, 0x1000-24)  // SizeOfEntriesAlloc

	// First entry claims an undersized length -> walker must stop.
	e := node + 16
	putU16(page, e+8, 16)

	prof := parser.NewNTFSProfile()
	ntfs := &parser.NTFSContext{Profile: prof}
	hdr := prof.STANDARD_INDEX_HEADER(bytes.NewReader(page), 0)

	var n int
	terminates(t, func() {
		n = len(hdr.Node().GetRecords(ntfs))
	})
	// The corrupt node is only 4 KiB, so the clamped walk can return
	// at most a handful of entries rather than spinning forever.
	if n > 0x1000/16 {
		t.Fatalf("walker returned %d entries from a single page", n)
	}
}

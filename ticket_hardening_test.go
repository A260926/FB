package sevenzip_test

import (
	"crypto/sha256"
	"encoding/hex"
	"hash/crc32"
	"io"
	"path/filepath"
	"runtime"
	"testing"

	"github.com/bodgit/sevenzip"
	"github.com/stretchr/testify/assert"
	"github.com/stretchr/testify/require"
)

// Budgets agreed with the customer for the two classes of hostile archives.
const (
	// Inflated directory declarations must fail while the whole open-to-error
	// process has accumulated at most 1 MiB of allocations.
	ticketInflatedDirectoryBudget = uint64(1 << 20)
	// Small archives declaring hundreds of MiB / GiB dictionaries must be
	// processed (decoded or rejected) with at most 8 MiB cumulative allocations.
	ticketHugeDictionaryBudget = uint64(8 << 20)
)

// totalAllocDuring runs fn and returns the monotonic runtime.MemStats
// TotalAlloc delta, i.e. the cumulative bytes allocated during the call
// (including bytes since freed), which is how the worker budget is measured.
//
// The ticket tests are intentionally serial: TotalAlloc is process-global and
// a parallel neighbour would inflate the measured delta.
func totalAllocDuring(t *testing.T, fn func()) uint64 {
	t.Helper()

	runtime.GC()

	var before, after runtime.MemStats
	runtime.ReadMemStats(&before)

	fn()

	runtime.ReadMemStats(&after)

	return after.TotalAlloc - before.TotalAlloc
}

// processTicketArchive opens the archive and fully reads every regular file,
// returning the extracted contents keyed by name together with any error and
// the cumulative allocation across the whole process.
func processTicketArchive(t *testing.T, path string) (map[string][]byte, error, uint64) {
	t.Helper()

	runtime.GC()

	var before runtime.MemStats
	runtime.ReadMemStats(&before)

	rc, openErr := sevenzip.OpenReader(path)
	if openErr != nil {
		var after runtime.MemStats
		runtime.ReadMemStats(&after)

		return nil, openErr, after.TotalAlloc - before.TotalAlloc
	}

	contents := make(map[string][]byte)

	for _, f := range rc.File {
		fr, err := f.Open()
		if err != nil {
			_ = rc.Close()

			var after runtime.MemStats
			runtime.ReadMemStats(&after)

			return contents, err, after.TotalAlloc - before.TotalAlloc
		}

		b, err := io.ReadAll(fr)
		_ = fr.Close()
		if err != nil {
			_ = rc.Close()

			var after runtime.MemStats
			runtime.ReadMemStats(&after)

			return contents, err, after.TotalAlloc - before.TotalAlloc
		}

		contents[f.Name] = b
	}

	closeErr := rc.Close()

	var after runtime.MemStats
	runtime.ReadMemStats(&after)

	if closeErr != nil {
		return contents, closeErr, after.TotalAlloc - before.TotalAlloc
	}

	return contents, nil, after.TotalAlloc - before.TotalAlloc
}

// TestTicketInflatedDirectory samples the 38-byte upload that declares
// 1,800,000 files while its header block is only a handful of bytes. It must
// return an error (never panic, never succeed) and stay inside the 1 MiB
// cumulative allocation budget.
func TestTicketInflatedDirectory(t *testing.T) {
	path := filepath.Join("testdata", "tickets", "upload-0193.7z")

	var (
		rc  *sevenzip.ReadCloser
		err error
	)

	delta := totalAllocDuring(t, func() {
		rc, err = sevenzip.OpenReader(path)
	})

	require.Error(t, err)
	assert.Nil(t, rc)
	assert.Less(t, delta, ticketInflatedDirectoryBudget,
		"upload-0193.7z cumulative allocations = %d bytes, budget %d",
		delta, ticketInflatedDirectoryBudget)
}

// TestTicketHugeDictionarySmallContent covers the two partner/sample archives
// whose few-kilobyte payloads declare LZMA2 dictionaries of 384 MiB and 4 GiB.
// Both are valid archives that 7-Zip can open and must decode byte-for-byte
// identically, within the 8 MiB cumulative allocation budget.
func TestTicketHugeDictionarySmallContent(t *testing.T) {
	cases := []struct {
		file   string
		name   string
		size   uint64
		crc32  uint32
		sha256 string
	}{
		{
			file:   "dict-from-partner.7z",
			name:   "notes.txt",
			size:   2500,
			crc32:  0x7870d889,
			sha256: "4d0a6021a169c03c8ba31668c89b22526b0f52ef05611af5195119153a015048",
		},
		{
			file:   "nightly-export.7z",
			name:   "export/2026-11-30.csv",
			size:   4000,
			crc32:  0x02b94afd,
			sha256: "06b7564aff7e46a747764cef275f49f213d953e70c166b019be0b1d09a35d1b4",
		},
	}

	for _, tc := range cases {
		t.Run(tc.file, func(t *testing.T) {
			path := filepath.Join("testdata", "tickets", tc.file)

			contents, err, delta := processTicketArchive(t, path)
			require.NoError(t, err)

			assert.Less(t, delta, ticketHugeDictionaryBudget,
				"%s cumulative allocations = %d bytes, budget %d",
				tc.file, delta, ticketHugeDictionaryBudget)

			b, ok := contents[tc.name]
			require.True(t, ok, "expected member %q", tc.name)
			assert.Len(t, b, int(tc.size))
			assert.Equal(t, tc.crc32, crc32.ChecksumIEEE(b), "CRC32 mismatch for %s", tc.name)

			sum := sha256.Sum256(b)
			assert.Equal(t, tc.sha256, hex.EncodeToString(sum[:]), "SHA-256 mismatch for %s", tc.name)
		})
	}
}

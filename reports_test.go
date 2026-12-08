package lz4_test

import (
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"io"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/pierrec/lz4/v4"
)

// TestReports replays the files attached to user reports in testdata/reports.
// A file with a .sha256 next to it must decode to that content; the others
// are damaged uploads and must be refused with an error.
func TestReports(t *testing.T) {
	files, _ := filepath.Glob("testdata/reports/*.lz4")
	for _, name := range files {
		t.Run(filepath.Base(name), func(t *testing.T) {
			in, err := os.ReadFile(name)
			if err != nil {
				t.Fatal(err)
			}
			out, err := io.ReadAll(lz4.NewReader(bytes.NewReader(in)))
			want, werr := os.ReadFile(strings.TrimSuffix(name, ".lz4") + ".sha256")
			if werr != nil {
				if err == nil {
					t.Fatalf("damaged upload decoded to %d bytes without an error", len(out))
				}
				t.Logf("refused: %v", err)
				return
			}
			sum := sha256.Sum256(out)
			if err != nil || hex.EncodeToString(sum[:]) != strings.TrimSpace(string(want)) {
				t.Fatalf("decoded %d bytes, sha256 %x, error %v", len(out), sum, err)
			}
		})
	}
}

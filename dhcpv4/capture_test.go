package dhcpv4

import (
	"encoding/hex"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// Packets captured from PXE boot servers and relay agents in the field.
// Files named bad-* were sent by broken firmware and must be rejected.
func loadCaptures(tb testing.TB) map[string][]byte {
	files, err := filepath.Glob(filepath.Join("testdata", "captures", "*.hex"))
	if err != nil || len(files) == 0 {
		tb.Fatalf("no captures found: %v", err)
	}
	out := make(map[string][]byte, len(files))
	for _, f := range files {
		raw, err := os.ReadFile(f)
		if err != nil {
			tb.Fatal(err)
		}
		b, err := hex.DecodeString(strings.Join(strings.Fields(string(raw)), ""))
		if err != nil {
			tb.Fatalf("%s: %v", f, err)
		}
		out[filepath.Base(f)] = b
	}
	return out
}

func TestCaptures(t *testing.T) {
	for name, b := range loadCaptures(t) {
		t.Run(name, func(t *testing.T) {
			d, err := FromBytes(b)
			if strings.HasPrefix(name, "bad-") {
				if err == nil {
					t.Errorf("malformed capture accepted:\n%s", d.Summary())
				}
				return
			}
			if err != nil {
				t.Fatalf("FromBytes: %v", err)
			}
			allocs := testing.AllocsPerRun(100, func() { _, _ = FromBytes(b) })
			t.Logf("%d bytes, %.0f allocations per parse\n%s", len(b), allocs, d.Summary())
		})
	}
}

func BenchmarkFromBytesCaptures(b *testing.B) {
	var good [][]byte
	for name, p := range loadCaptures(b) {
		if !strings.HasPrefix(name, "bad-") {
			good = append(good, p)
		}
	}
	b.ReportAllocs()
	b.ResetTimer()
	for i := 0; i < b.N; i++ {
		_, _ = FromBytes(good[i%len(good)])
	}
}

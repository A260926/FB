package rardecode

import (
	"bytes"
	"errors"
	"io"
	"math/rand"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"testing"
	"time"
)

// taskCraftedOffsetArchive is the same crafted RAR5 stream used by
// TestCopyBytesNegativeOffsetNoPanic: its encoded LZ offset is out of range
// for the table/ window and must surface as an error, never a panic.
var taskCraftedOffsetArchive = []byte{82, 97, 114, 33, 26, 7, 1, 0, 243, 225, 130, 235, 11, 1, 5, 7, 0, 6, 1, 1, 128, 128, 128, 0, 102, 220, 119, 193, 35, 2, 3, 11, 158, 0, 4, 164, 0, 180, 131, 2, 105, 46, 107, 110, 128, 5, 1, 5, 97, 46, 116, 120, 116, 10, 3, 19, 24, 30, 132, 106, 141, 65, 52, 36, 198, 135, 27, 52, 67, 47, 179, 45, 196, 85, 92, 97, 32, 121, 37, 48, 48, 127, 33, 170, 243, 95, 1, 33, 88, 42, 42, 48, 48, 65}

// taskAllowedError reports whether err is one of the two error classes the
// caller contract allows for a malformed or truncated archive: an existing
// rardecode error (message prefixed "rardecode:") or a standard-library
// EOF-class error from truncation.
func taskAllowedError(err error) bool {
	if err == nil {
		return true
	}
	if errors.Is(err, io.EOF) || errors.Is(err, io.ErrUnexpectedEOF) {
		return true
	}
	return strings.HasPrefix(err.Error(), "rardecode:")
}

func taskDrainWhole(data []byte) error {
	r, err := NewReader(bytes.NewReader(data))
	if err != nil {
		return err
	}
	for {
		if _, err := r.Next(); err != nil {
			return err
		}
		if _, err := io.Copy(io.Discard, r); err != nil {
			return err
		}
	}
}

func taskDrainBytewise(data []byte) error {
	r, err := NewReader(bytes.NewReader(data))
	if err != nil {
		return err
	}
	for {
		if _, err := r.Next(); err != nil {
			return err
		}
		for {
			_, err := r.ReadByte()
			if err != nil {
				if errors.Is(err, io.EOF) {
					break
				}
				return err
			}
		}
	}
}

// TestTaskMalformedContract runs a corpus of truncated and mutated archives
// through both the bulk (io.Copy/WriteTo) and byte-at-a-time read paths and
// verifies that every failure is a classified rardecode/EOF error and that
// decoding returns promptly. The Reader methods convert any unexpected
// runtime panic into an rardecode-prefixed error as a last-resort boundary.
func TestTaskMalformedContract(t *testing.T) {
	var corpus [][]byte
	corpus = append(corpus, taskCraftedOffsetArchive)

	files, _ := filepath.Glob(filepath.Join("testdata", "*.rar"))
	sort.Strings(files)
	rng := rand.New(rand.NewSource(42))
	for _, name := range files {
		b, err := os.ReadFile(name)
		if err != nil {
			t.Fatal(err)
		}
		// Every prefix length around the header and at coarse steps through
		// the body covers truncation at every structural boundary.
		for n := 0; n <= len(b); n++ {
			if n <= 256 || n%4096 == 0 || n == len(b) {
				corpus = append(corpus, append([]byte(nil), b[:n]...))
			}
		}
		// A fixed set of single-byte corruptions in the header region and
		// random mutations deeper in the file.
		for i := 0; i < len(b) && i < 512; i += 7 {
			d := append([]byte(nil), b...)
			d[i] ^= 0xFF
			corpus = append(corpus, d)
		}
		for k := 0; k < 40; k++ {
			d := append([]byte(nil), b...)
			for op := 0; op < 3; op++ {
				switch rng.Intn(3) {
				case 0:
					d[rng.Intn(len(d))] = byte(rng.Intn(256))
				case 1:
					i := rng.Intn(len(d))
					d = append(d[:i], append([]byte{byte(rng.Intn(256))}, d[i:]...)...)
				case 2:
					if len(d) > 1 {
						i := rng.Intn(len(d))
						d = append(d[:i], d[i+1:]...)
					}
				}
			}
			corpus = append(corpus, d)
		}
	}

	start := time.Now()
	for i, data := range corpus {
		for _, path := range []string{"whole", "byte"} {
			done := make(chan error, 1)
			go func() {
				if path == "whole" {
					done <- taskDrainWhole(data)
				} else {
					done <- taskDrainBytewise(data)
				}
			}()
			select {
			case err := <-done:
				if !taskAllowedError(err) {
					t.Fatalf("case %d (%s, len=%d): unclassified error %T: %v", i, path, len(data), err, err)
				}
			case <-time.After(5 * time.Second):
				t.Fatalf("case %d (%s, len=%d) did not return within 5s", i, path, len(data))
			}
		}
	}
	t.Logf("malformed contract: %d inputs x2 paths in %s", len(corpus), time.Since(start))
}

// taskPanicFile is an archiveFile whose Read panics, simulating an
// unexpected runtime fault in the decoder chain. The Reader boundary must
// convert it into an rardecode-prefixed error instead of crashing the
// caller's process.
type taskPanicFile struct {
	archiveFile
}

func (f *taskPanicFile) Read([]byte) (int, error) { panic("simulated decoder fault") }

func TestTaskReaderPanicBoundary(t *testing.T) {
	r := &Reader{f: &taskPanicFile{}}
	if _, err := r.Read(make([]byte, 1)); err == nil || !strings.HasPrefix(err.Error(), "rardecode:") {
		t.Fatalf("Read panic boundary returned err=%v", err)
	}
	if _, err := r.ReadByte(); err == nil || !strings.HasPrefix(err.Error(), "rardecode:") {
		t.Fatalf("ReadByte panic boundary returned err=%v", err)
	}
	if _, err := r.WriteTo(io.Discard); err == nil || !strings.HasPrefix(err.Error(), "rardecode:") {
		t.Fatalf("WriteTo panic boundary returned err=%v", err)
	}
	if _, err := r.Next(); err == nil || !strings.HasPrefix(err.Error(), "rardecode:") {
		t.Fatalf("Next panic boundary returned err=%v", err)
	}
}

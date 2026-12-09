// Copyright 2026. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE.md file.

// The gofuzz build intentionally disables checksum verification, so these
// release-behavior tests only run against ordinary and debug builds.
//go:build !gofuzz

package bzip2_test

import (
	"bufio"
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"io"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/dsnet/compress/bzip2"
)

// loadExpected parses the EXPECTED file shipped with the corpus. Each line is
// either "<name> ok <sha256>" or "<name> reject".
func loadExpected(t *testing.T, dir string) map[string][]string {
	t.Helper()
	want := map[string][]string{}
	f, err := os.Open(filepath.Join(dir, "EXPECTED"))
	if err != nil {
		t.Skipf("no EXPECTED file in %s", dir)
	}
	defer f.Close()
	sc := bufio.NewScanner(f)
	for sc.Scan() {
		if fs := strings.Fields(sc.Text()); len(fs) >= 2 {
			want[fs[0]] = fs[1:]
		}
	}
	return want
}

// decodeAll fully drains a reader and fails the test on an unexpected panic.
func decodeAll(t *testing.T, data []byte) ([]byte, error) {
	t.Helper()
	zr, err := bzip2.NewReader(bytes.NewReader(data), nil)
	if err != nil {
		return nil, err
	}
	out, err := io.ReadAll(zr)
	return out, err
}

// TestCorpus matches this package's verdict against the reference bzip2 1.0.x
// judgments recorded in testdata/uploads/EXPECTED, and checks byte-exact output
// for every file the reference accepts.
func TestCorpus(t *testing.T) {
	dir := filepath.Join("..", "testdata", "uploads")
	want := loadExpected(t, dir)
	matches, err := filepath.Glob(filepath.Join(dir, "*.bz2"))
	if err != nil {
		t.Fatal(err)
	}
	for _, path := range matches {
		name := filepath.Base(path)
		exp, known := want[name]
		if !known {
			continue
		}
		data, err := os.ReadFile(path)
		if err != nil {
			t.Fatal(err)
		}
		t.Run(name, func(t *testing.T) {
			out, err := decodeAll(t, data)
			switch exp[0] {
			case "reject":
				if err == nil {
					t.Fatalf("reference rejects %s but decoder returned %d bytes and no error", name, len(out))
				}
			case "ok":
				if err != nil {
					t.Fatalf("reference accepts %s but decoder errored: %v", name, err)
				}
				sum := sha256.Sum256(out)
				if got := hex.EncodeToString(sum[:]); got != exp[1] {
					t.Fatalf("output mismatch for %s: got %s want %s", name, got, exp[1])
				}
			}
		})
	}
}

// TestErrorClassification ensures every failure is either io.ErrUnexpectedEOF
// or a package error flagged as corrupted/deprecated, never a bare panic.
func TestErrorClassification(t *testing.T) {
	dir := filepath.Join("..", "testdata", "uploads")
	matches, _ := filepath.Glob(filepath.Join(dir, "*.bz2"))
	for _, path := range matches {
		data, err := os.ReadFile(path)
		if err != nil {
			t.Fatal(err)
		}
		out, err := decodeAll(t, data)
		if err == nil || err == io.EOF {
			continue
		}
		if err == io.ErrUnexpectedEOF {
			continue
		}
		type classified interface {
			IsCorrupted() bool
			IsDeprecated() bool
		}
		c, ok := err.(classified)
		if !ok || (!c.IsCorrupted() && !c.IsDeprecated()) {
			t.Fatalf("%s: error %T (%v) is neither io.ErrUnexpectedEOF nor a corrupted/deprecated package error",
				filepath.Base(path), err, err)
		}
		_ = out
	}
}

// TestSmallInputsNeverPanic hammers the decoder with tiny and truncated inputs.
func TestSmallInputsNeverPanic(t *testing.T) {
	inputs := [][]byte{
		nil, {}, {'B'}, {'B', 'Z'}, []byte("BZ0"), []byte("BZh"), []byte("BZh0"),
		[]byte("BZh9"), []byte("BZh9\x00"), make([]byte, 64), make([]byte, 500),
	}
	for i := range inputs[9:] {
		for j := range inputs[9+i] {
			inputs[9+i][j] = byte((i*7 + j*13) % 256)
		}
	}
	for i, in := range inputs {
		func() {
			defer func() {
				if x := recover(); x != nil {
					t.Fatalf("input %d (%d bytes) panicked: %v", i, len(in), x)
				}
			}()
			zr, _ := bzip2.NewReader(bytes.NewReader(in), nil)
			io.Copy(io.Discard, zr)
		}()
	}
}

// TestTrailingGarbage mirrors the reference behavior where bytes that cannot
// begin another valid bzip2 stream after a complete stream are ignored.
func TestTrailingGarbage(t *testing.T) {
	raw := bytes.Repeat([]byte("trailing-garbage-check "), 100)
	var buf bytes.Buffer
	zw, err := bzip2.NewWriter(&buf, &bzip2.WriterConfig{Level: 6})
	if err != nil {
		t.Fatal(err)
	}
	zw.Write(raw)
	if err := zw.Close(); err != nil {
		t.Fatal(err)
	}
	valid := buf.Bytes()

	cases := map[string][]byte{
		"plain junk":   append(append([]byte{}, valid...), 0, 1, 2, 3),
		"BZ bad level": append(append([]byte{}, valid...), 'B', 'Z', 'h', 'X'),
		"bzip1 header": append(append([]byte{}, valid...), 'B', 'Z', '0'),
		"BZ bad ver":   append(append([]byte{}, valid...), 'B', 'Z', 0x92),
	}
	for name, in := range cases {
		zr, err := bzip2.NewReader(bytes.NewReader(in), nil)
		if err != nil {
			t.Fatalf("%s: NewReader: %v", name, err)
		}
		got, err := io.ReadAll(zr)
		if err != nil && err != io.EOF {
			t.Fatalf("%s: expected clean EOF on trailing garbage, got %v", name, err)
		}
		if !bytes.Equal(got, raw) {
			t.Fatalf("%s: decoded payload changed", name)
		}
	}

	// A partial header (missing version or level byte) is a truncated stream,
	// not trailing garbage, and the reference rejects it even after a complete
	// preceding stream.
	for _, extra := range [][]byte{{'B'}, {'B', 'Z'}, {'B', 'Z', 'h'}} {
		in := append(append([]byte{}, valid...), extra...)
		zr, _ := bzip2.NewReader(bytes.NewReader(in), nil)
		if _, err := io.ReadAll(zr); err == nil {
			t.Fatalf("trailer %q: expected error on truncated header", string(extra))
		}
	}
}

// TestTruncatedSecondStream ensures a valid "BZh" header whose body is cut off
// is reported as an error rather than silently accepted.
func TestTruncatedSecondStream(t *testing.T) {
	raw := bytes.Repeat([]byte("xy"), 500)
	var buf bytes.Buffer
	zw, _ := bzip2.NewWriter(&buf, &bzip2.WriterConfig{Level: 9})
	zw.Write(raw)
	zw.Close()
	truncated := append(append([]byte{}, buf.Bytes()...), 'B', 'Z', 'h', '9')
	zr, _ := bzip2.NewReader(bytes.NewReader(truncated), nil)
	if _, err := io.ReadAll(zr); err == nil {
		t.Fatal("expected error on truncated second stream, got nil")
	}
}

// TestBZip1Deprecated checks the unsupported bzip1 format is classified with
// IsDeprecated rather than rejected as corrupted.
func TestBZip1Deprecated(t *testing.T) {
	zr, _ := bzip2.NewReader(bytes.NewReader([]byte("BZ0h9junk")), nil)
	_, err := io.ReadAll(zr)
	if err == nil {
		t.Fatal("expected error on bzip1 input")
	}
	type deprecated interface{ IsDeprecated() bool }
	c, ok := err.(deprecated)
	if !ok || !c.IsDeprecated() {
		t.Fatalf("expected deprecated error, got %T %v", err, err)
	}
}

// TestResetReuse verifies a Reader can be Reset onto a new input and that the
// reusable scratch buffers still produce byte-exact output.
func TestResetReuse(t *testing.T) {
	zr, _ := bzip2.NewReader(bytes.NewReader([]byte("BZh")), nil)
	for trial := 0; trial < 5; trial++ {
		raw := bytes.Repeat([]byte{byte(trial), byte(trial + 1)}, 5000)
		var buf bytes.Buffer
		zw, _ := bzip2.NewWriter(&buf, &bzip2.WriterConfig{Level: 1 + trial%9})
		zw.Write(raw)
		zw.Close()
		if err := zr.Reset(bytes.NewReader(buf.Bytes())); err != nil {
			t.Fatal(err)
		}
		got, err := io.ReadAll(zr)
		if err != nil || !bytes.Equal(got, raw) {
			t.Fatalf("trial %d: reset reuse mismatch err=%v", trial, err)
		}
	}
}

// TestRoundTrip exercises the writer/reader pair, including concatenated
// streams and a block whose generated code-length table is not fully populated.
func TestRoundTrip(t *testing.T) {
	sizes := []int{0, 1, 4, 255, 4096, 100000, 250000}
	for _, level := range []int{bzip2.BestSpeed, bzip2.DefaultCompression, bzip2.BestCompression} {
		for _, size := range sizes {
			raw := make([]byte, size)
			for i := range raw {
				raw[i] = byte(i*31 + 17)
			}
			var buf bytes.Buffer
			zw, err := bzip2.NewWriter(&buf, &bzip2.WriterConfig{Level: level})
			if err != nil {
				t.Fatal(err)
			}
			if _, err := zw.Write(raw); err != nil {
				t.Fatal(err)
			}
			if err := zw.Close(); err != nil {
				t.Fatal(err)
			}
			// Concatenate the stream with itself to test multi-stream handling.
			dup := append(append([]byte(nil), buf.Bytes()...), buf.Bytes()...)
			zr, err := bzip2.NewReader(bytes.NewReader(dup), nil)
			if err != nil {
				t.Fatal(err)
			}
			got, err := io.ReadAll(zr)
			if err != nil {
				t.Fatalf("level=%d size=%d: %v", level, size, err)
			}
			want := append(append([]byte(nil), raw...), raw...)
			if !bytes.Equal(got, want) {
				t.Fatalf("level=%d size=%d: round-trip mismatch", level, size)
			}
		}
	}
}

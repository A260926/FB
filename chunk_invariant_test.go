package jstream

import (
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"math/rand"
	"testing"
	"time"
)

// chunkedReader delivers data in chunks of n bytes (or random sizes in
// [lo,hi] when hi > lo)
type chunkedReader struct {
	data   []byte
	lo, hi int
	rng    *rand.Rand
}

func (r *chunkedReader) Read(p []byte) (int, error) {
	if len(r.data) == 0 {
		return 0, io.EOF
	}
	n := r.lo
	if r.hi > r.lo {
		n += r.rng.Intn(r.hi - r.lo + 1)
	}
	if n > len(p) {
		n = len(p)
	}
	if n > len(r.data) {
		n = len(r.data)
	}
	copy(p, r.data[:n])
	r.data = r.data[n:]
	return n, nil
}

type streamResult struct {
	vals []string
	err  string
}

func decodeChunked(t *testing.T, data []byte, depth int, lo, hi int, seed int64) streamResult {
	t.Helper()
	var res streamResult
	r := &chunkedReader{data: data, lo: lo, hi: hi, rng: rand.New(rand.NewSource(seed))}
	d := NewDecoder(r, depth)
	for mv := range d.Stream() {
		b, err := json.Marshal(mv.Value)
		if err != nil {
			t.Fatalf("marshal value: %s", err)
		}
		res.vals = append(res.vals, fmt.Sprintf("%d:%d:%d:%d:%s", mv.Offset, mv.Length, mv.Depth, mv.ValueType, b))
	}
	if err := d.Err(); err != nil {
		res.err = err.Error()
	}
	return res
}

func checkChunkInvariant(t *testing.T, name string, data []byte, depth int) {
	t.Helper()
	whole := decodeChunked(t, data, depth, 1<<20, 1<<20, 0)
	chunkings := [][2]int{{1, 1}, {2, 2}, {3, 3}, {7, 7}, {64, 64}, {1460, 1460}, {4095, 4095}, {4096, 4096}, {1, 8}, {1, 3}, {5, 5000}}
	for _, c := range chunkings {
		for seed := int64(1); seed <= 3; seed++ {
			got := decodeChunked(t, data, depth, c[0], c[1], seed)
			if got.err != whole.err {
				t.Fatalf("%s chunk %d-%d seed %d: err mismatch:\n whole: %q\n   got: %q", name, c[0], c[1], seed, whole.err, got.err)
			}
			if len(got.vals) != len(whole.vals) {
				t.Fatalf("%s chunk %d-%d seed %d: %d values, whole had %d", name, c[0], c[1], seed, len(got.vals), len(whole.vals))
			}
			for i := range got.vals {
				if got.vals[i] != whole.vals[i] {
					t.Fatalf("%s chunk %d-%d seed %d: value %d mismatch:\n whole: %s\n   got: %s", name, c[0], c[1], seed, i, whole.vals[i], got.vals[i])
				}
			}
		}
	}
}

func TestChunkInvariantInputs(t *testing.T) {
	pretty := "{\n" +
		"  \"menu\": {\n" +
		"    \"id\": \"file\",\n" +
		"    \"enabled\": true,\n" +
		"    \"fallback\": null,\n" +
		"    \"ratio\": 1.5e3,\n" +
		"    \"tags\": [\"a\", \"b\\n\", \"\\u00e9\", false],\n" +
		"    \"popup\": {\"items\": [{\"v\": 1}, {\"v\": 2}]}\n" +
		"  }\n" +
		"}\n"

	// long document with an error deep inside (missing comma)
	bad := bytes.Repeat([]byte("{\n  \"k\": \"v\",\n  \"n\": 123,\n  \"f\": false,\n  \"t\": true,\n  \"z\": null,\n  \"a\": [1, 2.5, \"x\"]\n},\n"), 300)
	bad = append(bad, []byte("{\n  \"k\": \"v\"\n  \"n\": 1\n}\n")...)

	inputs := []struct {
		name  string
		data  []byte
		depth int
	}{
		{"pretty-valid", []byte(pretty), 0},
		{"pretty-valid-recursive", []byte(pretty), -1},
		{"pretty-valid-deep", []byte(pretty), 2},
		{"deep-error", bad, 0},
		{"deep-error-recursive", bad, -1},
		{"truncated-literal", []byte(`{"a": tru`), 0},
		{"truncated-literal-eof", []byte(`{"a": "x", "b": fals`), 0},
		{"literal-then-eof", []byte(`true`), 0},
		{"unterminated-string", []byte("{\"a\": \"abc\ndef"), 0},
		{"bad-escape", []byte(`{"a": "x\q"}`), 0},
		{"bad-unicode", []byte(`{"a": "\u12xz"}`), 0},
		{"bad-number", []byte(`[1.2.3]`), 0},
		{"bad-exponent", []byte(`[1e+]`), 0},
		{"array-missing-comma", []byte("[1 2]"), 0},
		{"object-missing-colon", []byte("{\n\"a\" 1}"), 0},
		{"object-bad-key", []byte("{\na: 1}"), 0},
		{"error-at-start", []byte(`x`), 0},
		{"error-first-line", []byte("{\n@bad\n}"), 0},
		{"empty", []byte(""), 0},
		{"spaces-only", []byte("  \n\t "), 0},
		{"multidoc-jsonl", []byte("{\"a\":1}\n{\"b\":[2,3]}\n\"str\"\n42\nnull\n"), 0},
		{"multidoc-jsonl-kv", []byte("{\"a\":1}\n{\"b\":[2,3]}\n"), 1},
		{"surrogates", []byte(`["𐌲","é","x"]`), 1},
		{"deep-nesting", []byte(`[[[[[[[[[[1]]]]]]]]]]`), 0},
		{"crlf", []byte("{\r\n\"a\": 1,\r\n\"b\" 2\r\n}"), 0},
	}
	for _, in := range inputs {
		t.Run(in.name, func(t *testing.T) {
			checkChunkInvariant(t, in.name, in.data, in.depth)
		})
	}
}

// blockingReader delivers data one chunk at a time, blocking until
// signaled before each Read
type blockingReader struct {
	chunks [][]byte
	gate   chan struct{}
}

func (r *blockingReader) Read(p []byte) (int, error) {
	if len(r.chunks) == 0 {
		return 0, io.EOF
	}
	<-r.gate
	n := copy(p, r.chunks[0])
	r.chunks = r.chunks[1:]
	return n, nil
}

// values must be emitted as they are parsed, without waiting for EOF
func TestStreamingEmission(t *testing.T) {
	r := &blockingReader{
		chunks: [][]byte{[]byte("{\"a\": 1}\n"), []byte("{\"b\": 2}\n")},
		gate:   make(chan struct{}, 1),
	}
	d := NewDecoder(r, 0)
	stream := d.Stream()

	// allow the first chunk to be read; the first value must arrive
	// without any further input being delivered
	r.gate <- struct{}{}
	select {
	case mv, ok := <-stream:
		if !ok {
			t.Fatal("stream closed before first value")
		}
		if mv.Value.(map[string]interface{})["a"] != 1.0 {
			t.Fatalf("unexpected first value: %v", mv.Value)
		}
	case <-time.After(5 * time.Second):
		t.Fatal("timed out waiting for first value; decoder is not streaming")
	}

	r.gate <- struct{}{}
	for range stream {
	}
	if err := d.Err(); err != nil {
		t.Fatalf("decoder error: %s", err)
	}
}

// error positions must point at the expected 1-based line/col
func TestErrorPositions(t *testing.T) {
	cases := []struct {
		body string
		want string
	}{
		{"{\n\"a\": 1\n\"b\": 2\n}", "invalid character after object key:value pair: '\"' [3,1]"},
		{"[1,\n2,\n3\n4]", "invalid character after array element: '4' [4,1]"},
		{"{\"a\": tru", "unexpected end of JSON input : 't' [1,7]"},
		{"x", "invalid character looking for beginning of value: 'x' [1,1]"},
	}
	for _, c := range cases {
		for _, n := range []int{1 << 20, 1, 2, 3} {
			r := &chunkedReader{data: []byte(c.body), lo: n, hi: n, rng: rand.New(rand.NewSource(1))}
			d := NewDecoder(r, 0)
			for range d.Stream() {
			}
			if d.Err() == nil {
				t.Fatalf("body %q chunk %d: expected error %q, got nil", c.body, n, c.want)
			}
			if d.Err().Error() != c.want {
				t.Fatalf("body %q chunk %d:\n want %q\n  got %q", c.body, n, c.want, d.Err().Error())
			}
		}
	}
}

package json_test

import (
	"bytes"
	"fmt"
	"io"
	"math/rand"
	"runtime"
	"strings"
	"testing"

	"github.com/pkg/json"
)

// chunkReader hands the stream over in pieces the way the gateway's
// framing connection does: at most max bytes per Read, occasionally
// (0, nil), with a fully deterministic pattern.
type chunkReader struct {
	data  []byte
	rnd   *rand.Rand
	max   int
	empty float64
	// delivered is the total number of stream bytes handed over so far.
	delivered int
}

func (p *chunkReader) Read(buf []byte) (int, error) {
	if len(p.data) == 0 {
		return 0, io.EOF
	}
	if p.empty > 0 && p.rnd != nil && p.rnd.Float64() < p.empty {
		return 0, nil
	}
	n := 1
	if p.rnd != nil && p.max > 1 {
		n += p.rnd.Intn(p.max)
	} else {
		n = p.max
	}
	if n > len(buf) {
		n = len(buf)
	}
	if n > len(p.data) {
		n = len(p.data)
	}
	copy(buf, p.data[:n])
	p.delivered += n
	p.data = p.data[n:]
	return n, nil
}

type rawTokens struct {
	tokens [][]byte
	err    error
}

func scanAll(r io.Reader) rawTokens {
	var out rawTokens
	sc := json.NewScanner(r)
	for {
		tok := sc.Next()
		if len(tok) == 0 {
			out.err = sc.Error()
			return out
		}
		cp := append([]byte(nil), tok...)
		out.tokens = append(out.tokens, cp)
	}
}

func decodeAll(t *testing.T, r io.Reader, initialBuf []byte) rawTokens {
	t.Helper()
	var dec *json.Decoder
	if initialBuf != nil {
		dec = json.NewDecoderBuffer(r, initialBuf)
	} else {
		dec = json.NewDecoder(r)
	}
	var out rawTokens
	for {
		tok, err := dec.NextToken()
		if err != nil {
			out.err = err
			return out
		}
		cp := append([]byte(nil), tok...)
		out.tokens = append(out.tokens, cp)
	}
}

func equalRaw(a, b rawTokens) bool {
	if len(a.tokens) != len(b.tokens) {
		return false
	}
	for i := range a.tokens {
		if !bytes.Equal(a.tokens[i], b.tokens[i]) {
			return false
		}
	}
	return fmt.Sprint(a.err) == fmt.Sprint(b.err)
}

func diffPoint(a, b rawTokens) int {
	n := len(a.tokens)
	if len(b.tokens) < n {
		n = len(b.tokens)
	}
	for i := 0; i < n; i++ {
		if !bytes.Equal(a.tokens[i], b.tokens[i]) {
			return i
		}
	}
	if len(a.tokens) != len(b.tokens) {
		return n
	}
	return -1
}

// everySplitReader returns one byte per Read, preceded by empties empty
// reads, exercising every possible split and empty-read position.
type everySplitReader struct {
	data    []byte
	empties int
	toggle  int
}

func (r *everySplitReader) Read(buf []byte) (int, error) {
	if len(r.data) == 0 {
		return 0, io.EOF
	}
	if r.toggle < r.empties {
		r.toggle++
		return 0, nil
	}
	r.toggle = 0
	buf[0] = r.data[0]
	r.data = r.data[1:]
	return 1, nil
}

func TestChunkEquivalenceValid(t *testing.T) {
	inputs := buildValidInputs(t)
	chunks := []int{1, 2, 3, 7, 8, 16, 64}
	empties := []float64{0, 0.05, 0.3, 0.8}
	buffers := [][]byte{nil, make([]byte, 0), make([]byte, 1), make([]byte, 2), make([]byte, 7)}

	for name, in := range inputs {
		whole := decodeAll(t, bytes.NewReader(in), nil)
		wholeScan := scanAll(bytes.NewReader(in))
		for _, ch := range chunks {
			for _, em := range empties {
				seed := int64(ch)*1000 + int64(em*100)
				r := &chunkReader{
					data:  append([]byte(nil), in...),
					rnd:   rand.New(rand.NewSource(seed)),
					max:   ch,
					empty: em,
				}
				got := decodeAll(t, r, nil)
				if !equalRaw(whole, got) {
					t.Fatalf("%s chunk=1..%d empty=%.2f: mismatch at %d, whole err=%v got err=%v",
						name, ch, em, diffPoint(whole, got), whole.err, got.err)
				}
			}
		}
		// One byte at a time with empty reads between every byte, and tiny
		// initial buffers. These issue a Read per byte, so only the small
		// cases run them; the large streams are covered by the chunk loops.
		if len(in) <= 4096 {
			for _, em := range []int{0, 1, 3} {
				got := decodeAll(t, &everySplitReader{data: append([]byte(nil), in...), empties: em}, nil)
				if !equalRaw(whole, got) {
					t.Fatalf("%s split empties=%d: mismatch at %d, %v vs %v",
						name, em, diffPoint(whole, got), whole.err, got.err)
				}
			}
			for bi, buf := range buffers {
				r := &chunkReader{data: append([]byte(nil), in...), max: 1}
				got := decodeAll(t, r, buf)
				if !equalRaw(whole, got) {
					t.Fatalf("%s tinybuf#%d: mismatch at %d, %v vs %v",
						name, bi, diffPoint(whole, got), whole.err, got.err)
				}
			}
		}
		// Scanner directly, all chunk sizes.
		for _, ch := range chunks {
			r := &chunkReader{
				data:  append([]byte(nil), in...),
				rnd:   rand.New(rand.NewSource(int64(ch))),
				max:   ch,
				empty: 0.1,
			}
			got := scanAll(r)
			if !equalRaw(wholeScan, got) {
				t.Fatalf("%s scanner chunk=1..%d: mismatch at %d", name, ch, diffPoint(wholeScan, got))
			}
		}
	}
}

func TestChunkEquivalenceInvalid(t *testing.T) {
	// Hand-written malformed cases plus fuzzed byte strings: whole and
	// chunked runs must agree on every token byte and on the final error.
	cases := []string{
		`[`, `{"":2`, `[[[[]]]`, `{"`, `{"":` + "\n" + `}`, `{{"key": 1}: 2}}`,
		`{1: 1}`, `+`, `,`, `1.e1`, `{"a":"b":"c"}`, `{"test"::"input"}`,
		`e1`, `-.1e-1`, `123.`, `--123`, `.1`, `0.1e`, `00`, `1a`, `tru`,
		`nul`, `falsx`, `"unterminated`, `"bad \q escape"`, `12.3.4`, `-`,
		`[1,2,,3]`, `{"a" 1}`, `   `, ``, `"\u`,
	}
	rnd := rand.New(rand.NewSource(42))
	alpha := []byte(`{}[]:,"truefalsnulo0123456789.eE+- \\\n\tABCDabcdefg_`)
	for i := 0; i < 3000; i++ {
		n := rnd.Intn(120)
		b := make([]byte, n)
		for j := range b {
			b[j] = alpha[rnd.Intn(len(alpha))]
		}
		cases = append(cases, string(b))
	}

	for idx, in := range cases {
		wholeD := decodeAll(t, bytes.NewReader([]byte(in)), nil)
		wholeS := scanAll(bytes.NewReader([]byte(in)))
		for _, ch := range []int{1, 2, 5, 16} {
			r := &chunkReader{
				data:  []byte(in),
				rnd:   rand.New(rand.NewSource(int64(idx)*7 + int64(ch))),
				max:   ch,
				empty: 0.2,
			}
			got := decodeAll(t, r, nil)
			if !equalRaw(wholeD, got) {
				t.Fatalf("case %d %q chunk=1..%d: mismatch at %d, whole err=%q got err=%q",
					idx, in, ch, diffPoint(wholeD, got), wholeD.err, got.err)
			}
			sr := &chunkReader{
				data:  []byte(in),
				rnd:   rand.New(rand.NewSource(int64(idx)*11 + int64(ch))),
				max:   ch,
				empty: 0.2,
			}
			sgot := scanAll(sr)
			if !equalRaw(wholeS, sgot) {
				t.Fatalf("case %d %q scanner chunk=1..%d: mismatch at %d",
					idx, in, ch, diffPoint(wholeS, sgot))
			}
		}
		// Deterministic one-byte split with double empty reads.
		got := decodeAll(t, &everySplitReader{data: []byte(in), empties: 2}, nil)
		if !equalRaw(wholeD, got) {
			t.Fatalf("case %d %q split: mismatch at %d, %q vs %q",
				idx, in, diffPoint(wholeD, got), wholeD.err, got.err)
		}
	}
}

// TestReadAheadBound verifies requirement 2: when a token is returned, the
// reader has handed over no more than the token's final byte plus one
// Read's worth of bytes. Nothing may buffer the whole stream first.
func TestReadAheadBound(t *testing.T) {
	in := buildBlobStream(2, 96<<10)
	for _, ch := range []int{1, 8, 16, 64} {
		r := &chunkReader{
			data:  append([]byte(nil), in...),
			rnd:   rand.New(rand.NewSource(int64(ch))),
			max:   ch,
			empty: 0.1,
		}
		dec := json.NewDecoder(r)
		cursor := 0
		for {
			tok, err := dec.NextToken()
			if err != nil {
				if err != io.EOF {
					t.Fatalf("unexpected err: %v", err)
				}
				return
			}
			// Locate this token in the stream after the previous one; the
			// Decoder elides commas/colons and whitespace sits between.
			idx := bytes.Index(in[cursor:], tok)
			if idx < 0 {
				t.Fatalf("token %q not found after offset %d", tok, cursor)
			}
			idx += cursor
			tokEnd := idx + len(tok) // first unconsumed position after the token
			cursor = tokEnd
			// One Read may cross the token boundary. The bound is therefore
			// tokEnd plus at most one maximum-sized Read.
			if r.delivered > tokEnd+ch {
				t.Fatalf("chunk=1..%d token %q at %d: delivered %d > tokEnd %d + one Read %d",
					ch, tok, idx, r.delivered, tokEnd, ch)
			}
		}
	}
}

// TestTinyInitialBufferLargeStreams pushes a 1-byte initial buffer through
// NewDecoderBuffer on the large streams, forcing frequent grow/compact.
func TestTinyInitialBufferLargeStreams(t *testing.T) {
	for name, in := range map[string][]byte{
		"dense": buildDenseStream(600 << 10),
		"blobs": buildBlobStream(2, 96<<10),
	} {
		whole := decodeAll(t, bytes.NewReader(in), nil)
		for _, ch := range []int{1, 8, 16} {
			r := &chunkReader{
				data:  append([]byte(nil), in...),
				rnd:   rand.New(rand.NewSource(int64(ch) + 5)),
				max:   ch,
				empty: 0.15,
			}
			got := decodeAll(t, r, make([]byte, 1))
			if !equalRaw(whole, got) {
				t.Fatalf("%s chunk=1..%d tinybuf: mismatch at %d, %v vs %v",
					name, ch, diffPoint(whole, got), whole.err, got.err)
			}
		}
	}
}

func TestAllocationBudget(t *testing.T) {
	cases := map[string][]byte{
		"dense": buildDenseStream(600 << 10),
		"blobs": buildBlobStream(2, 96<<10),
	}
	for name, in := range cases {
		for _, ch := range []int{8, 16, 64} {
			r := &chunkReader{
				data: append([]byte(nil), in...),
				rnd:  rand.New(rand.NewSource(int64(ch))),
				max:  ch,
			}
			allocs, tokens := measureAllocs(r)
			rate := float64(allocs) / float64(len(in))
			if rate > 0.0005 {
				t.Fatalf("%s chunk=1..%d: %d allocs / %d bytes = %.6f/byte (> 0.0005), tokens=%d",
					name, ch, allocs, len(in), rate, tokens)
			}
			t.Logf("%s chunk=1..%d: %d allocs / %d bytes = %.6f/byte, tokens=%d",
				name, ch, allocs, len(in), rate, tokens)
		}
	}
}

func measureAllocs(r io.Reader) (uint64, int) {
	dec := json.NewDecoder(r)
	var before, after runtime.MemStats
	runtime.GC()
	runtime.ReadMemStats(&before)
	tokens := 0
	for {
		_, err := dec.NextToken()
		if err != nil {
			break
		}
		tokens++
	}
	runtime.ReadMemStats(&after)
	return after.Mallocs - before.Mallocs, tokens
}

// buildDenseStream builds an array of small tool-call objects of at least
// target bytes.
func buildDenseStream(target int) []byte {
	var b bytes.Buffer
	b.WriteString("[\n")
	rnd := rand.New(rand.NewSource(7))
	words := []string{"search", "fetch_url", "run_sql", "read_file", "summarise"}
	for i := 0; b.Len() < target; i++ {
		if i > 0 {
			b.WriteString(",\n")
		}
		name := words[rnd.Intn(len(words))]
		fmt.Fprintf(&b, `  {"id": "call_%05d", "index": %d, "type": "function", "function": {"name": %q, "arguments": "{\"q\": \"line %d\\nwith \\\"quotes\\\" and a tab\\t\", \"k\": %d}"}, "score": %.4e, "partial": %t, "meta": null}`,
			i, rnd.Intn(16), name, rnd.Intn(1000), rnd.Intn(50), (rnd.Float64()-0.5)*1e-3, i%3 == 0)
	}
	b.WriteString("\n]\n")
	return b.Bytes()
}

// buildBlobStream builds an array containing n objects with a blob-sized
// base64-ish string argument each.
func buildBlobStream(n, blobSize int) []byte {
	rnd := rand.New(rand.NewSource(99))
	const alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+"
	var b bytes.Buffer
	b.WriteString("[\n")
	for i := 0; i < n; i++ {
		if i > 0 {
			b.WriteString(",\n")
		}
		var s strings.Builder
		for s.Len() < blobSize {
			if rnd.Intn(64) == 0 {
				s.WriteString(`\/`)
				continue
			}
			s.WriteByte(alphabet[rnd.Intn(len(alphabet))])
		}
		fmt.Fprintf(&b, `  {"id": "call_attach_%d", "function": {"name": "upload", "arguments": "%s"}, "size": %d}`, i, s.String(), blobSize)
	}
	b.WriteString("\n]\n")
	return b.Bytes()
}

func buildValidInputs(t *testing.T) map[string][]byte {
	t.Helper()
	small := []string{
		`""`, `"a"`, ` "a" `, `"\""`, `1`, `-1234567.8e+90`, `{}`, `[]`,
		`[{}, {}]`, `{"a": 0}`, `{"a": []}`, `[10]`,
		`[{"a": 1,"b": 123.456, "c": null, "d": [1, -2, "three", true, false, ""]}]`,
		`{"x": "va\\ue", "y": "value y"}`, `0`, `0.0`, `-0`, `1e100`,
		`"\\\\\\"`, `[true, false, null]`, `{"k":[{"v":1}]}`,
	}
	out := map[string][]byte{}
	for i, s := range small {
		out[fmt.Sprintf("small%d", i)] = []byte(s)
	}
	out["dense"] = buildDenseStream(600 << 10)
	out["blobs"] = buildBlobStream(2, 96<<10)
	return out
}

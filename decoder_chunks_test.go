package jstream

import (
	"bytes"
	"io"
	"math/rand"
	"os"
	"reflect"
	"strings"
	"testing"
)

// chunkReader delivers its data in fixed or randomly-sized Read calls
type chunkReader struct {
	data   []byte
	lo, hi int
	rng    *rand.Rand
}

func (r *chunkReader) Read(p []byte) (int, error) {
	if len(r.data) == 0 {
		return 0, io.EOF
	}
	n := len(r.data) // whole input in one Read
	if r.hi > 0 {
		n = r.lo
		if r.hi > r.lo {
			n += r.rng.Intn(r.hi - r.lo + 1)
		}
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

type snapshot struct {
	offset, length, depth int
	valueType             ValueType
	value                 interface{}
}

func drain(t *testing.T, data []byte, lo, hi int, seed int64, depth int) ([]snapshot, string) {
	t.Helper()
	d := NewDecoder(&chunkReader{data: append([]byte(nil), data...), lo: lo, hi: hi, rng: rand.New(rand.NewSource(seed))}, depth)
	var got []snapshot
	for mv := range d.Stream() {
		got = append(got, snapshot{mv.Offset, mv.Length, mv.Depth, mv.ValueType, mv.Value})
	}
	var errText string
	if err := d.Err(); err != nil {
		errText = err.Error()
	}
	return got, errText
}

// TestChunkIndependence asserts that how the underlying reader slices the
// bytes has no effect on the emitted values (offset/length/depth/value)
// or on the final error text.
func TestChunkIndependence(t *testing.T) {
	data, err := os.ReadFile("testdata/ingest-capture.jsonl")
	if err != nil {
		t.Fatal(err)
	}

	chunkings := []struct{ lo, hi int }{
		{0, 0}, // whole input in one Read
		{1, 1}, // byte at a time
		{2, 2},
		{3, 3},
		{1, 4},
		{7, 13},
		{64, 64},
		{500, 1500},
		{4095, 4095}, // exactly one internal buffer
		{4096, 4096}, // straddling internal buffer boundaries
		{10000, 10000},
	}

	for _, depth := range []int{0, 1, -1} {
		wantVals, wantErr := drain(t, data, 0, 0, 0, depth)
		for _, ch := range chunkings {
			for _, seed := range []int64{1, 7, 42} {
				gotVals, gotErr := drain(t, data, ch.lo, ch.hi, seed, depth)
				if gotErr != wantErr {
					t.Fatalf("depth=%d chunk=%d-%d seed=%d error mismatch:\n want=%q\n got =%q", depth, ch.lo, ch.hi, seed, wantErr, gotErr)
				}
				if len(gotVals) != len(wantVals) {
					t.Fatalf("depth=%d chunk=%d-%d seed=%d value count want=%d got=%d", depth, ch.lo, ch.hi, seed, len(wantVals), len(gotVals))
				}
				for i := range wantVals {
					w, g := wantVals[i], gotVals[i]
					if w.offset != g.offset || w.length != g.length || w.depth != g.depth ||
						w.valueType != g.valueType || !reflect.DeepEqual(w.value, g.value) {
						t.Fatalf("depth=%d chunk=%d-%d seed=%d value %d mismatch:\n want=%+v\n got =%+v", depth, ch.lo, ch.hi, seed, i, w, g)
					}
				}
			}
		}
	}
}

// TestErrorPosition pins the reported location of the deliberately broken
// record (line 1530, missing comma) to the offending quote itself, with
// 1-based line and column regardless of how the bytes are delivered.
func TestErrorPosition(t *testing.T) {
	data, err := os.ReadFile("testdata/ingest-capture.jsonl")
	if err != nil {
		t.Fatal(err)
	}
	want := "invalid character after object key:value pair: '\"' [1530,47]"
	for _, ch := range []struct{ lo, hi int }{{0, 0}, {1, 1}, {2, 2}, {1, 4}, {1400, 1400}, {4096, 4096}} {
		_, gotErr := drain(t, data, ch.lo, ch.hi, 1, 0)
		if gotErr != want {
			t.Fatalf("chunk=%d-%d error position mismatch:\n want=%q\n got =%q", ch.lo, ch.hi, want, gotErr)
		}
	}
}

// TestLineColumnOnNewline verifies 1-based line/column accounting across
// newlines for small synthetic inputs, independent of chunk boundaries.
func TestLineColumnOnNewline(t *testing.T) {
	cases := []struct {
		in   string
		want string
	}{
		{"\n{x}", "invalid character looking for beginning of object key string: 'x' [2,2]"},
		{"a\nb", "invalid character looking for beginning of value: 'a' [1,1]"},
		{"\n\n1x", "invalid character looking for beginning of value: 'x' [3,2]"},
	}
	for _, tc := range cases {
		for _, step := range []int{1, 2, 3, 100} {
			d := NewDecoder(&chunkReader{data: []byte(tc.in), lo: step, hi: step, rng: rand.New(rand.NewSource(1))}, 0)
			for range d.Stream() {
			}
			got := ""
			if err := d.Err(); err != nil {
				got = err.Error()
			}
			if got != tc.want {
				t.Fatalf("input=%q step=%d position mismatch:\n want=%q\n got =%q", tc.in, step, tc.want, got)
			}
		}
	}
}

// TestAllocationRate guards the streaming allocation budget: draining a
// roughly 1 MiB gateway JSON Lines stream delivered one byte at a time
// must stay under 0.115 heap allocations per input byte when the stream
// is only drained.
func TestAllocationRate(t *testing.T) {
	capture, err := os.ReadFile("testdata/ingest-capture.jsonl")
	if err != nil {
		t.Fatal(err)
	}
	// use the valid prefix (everything before the deliberately broken
	// line 1530) so the whole 1 MiB is actually decoded, not aborted early
	newlines := 0
	cut := len(capture)
	for i, b := range capture {
		if b == '\n' {
			newlines++
			if newlines == 1529 {
				cut = i + 1
				break
			}
		}
	}
	record := capture[:cut]
	var data bytes.Buffer
	for data.Len() < 1024*1024 {
		data.Write(record)
	}
	payload := data.Bytes()

	allocs := testing.AllocsPerRun(3, func() {
		d := NewDecoder(&chunkReader{data: append([]byte(nil), payload...), lo: 1, hi: 1, rng: rand.New(rand.NewSource(1))}, 0)
		for range d.Stream() {
		}
		if err := d.Err(); err != nil {
			t.Fatalf("unexpected error: %v", err)
		}
	})
	rate := allocs / float64(len(payload))
	if rate >= 0.115 {
		t.Fatalf("allocation rate %.4f/byte exceeds 0.115 budget (%.0f allocs for %d bytes)", rate, allocs, len(payload))
	}
	t.Logf("allocation rate %.4f/byte (%.0f allocs, %d bytes)", rate, allocs, len(payload))
}

// TestNumberAtEOF guards a regression where a numeric value ending
// exactly at reader EOF left the scanner without a valid back() slot,
// causing a "back buffer exhausted" panic for small chunk sizes.
func TestNumberAtEOF(t *testing.T) {
	inputs := [][]byte{
		[]byte(`12`),
		[]byte(` 12`),
		[]byte(`[-2]`),
		[]byte(`{"a":[1,2,3`),
		[]byte(`[12]`),
	}
	for _, in := range inputs {
		for _, step := range []int{1, 2, 3, 100} {
			func() {
				defer func() {
					if r := recover(); r != nil {
						t.Fatalf("input=%q step=%d panicked: %v", in, step, r)
					}
				}()
				wholeVals, wholeErr := drain(t, in, 0, 0, 0, -1)
				vals, errText := drain(t, in, step, step, 1, -1)
				if errText != wholeErr {
					t.Fatalf("input=%q step=%d error mismatch whole=%q got=%q", in, step, wholeErr, errText)
				}
				if !reflect.DeepEqual(vals, wholeVals) {
					t.Fatalf("input=%q step=%d value mismatch", in, step)
				}
			}()
		}
	}
}

// TestLargeTokensAcrossBuffers exercises values that span many internal
// 4095-byte refill cycles within a single token, including back() inside
// number parsing. Results must match a whole-read regardless of chunking.
func TestLargeTokensAcrossBuffers(t *testing.T) {
	bigStr := strings.Repeat("abc123", 2000) // 12000 chars
	bigEsc := strings.Repeat("a\\nb", 1500)  // escaped, 6000 source chars
	doc := `{"s":"` + bigStr + `","e":"` + bigEsc +
		`","arr":[` + strings.Repeat("7,", 3000) + `99]}`

	wholeVals, wholeErr := drain(t, []byte(doc), 0, 0, 0, 0)
	for _, ch := range []struct{ lo, hi int }{{1, 1}, {2, 2}, {1, 4}, {4095, 4095}, {4096, 4096}, {5000, 5000}} {
		vals, errText := drain(t, []byte(doc), ch.lo, ch.hi, 1, 0)
		if errText != wholeErr {
			t.Fatalf("chunk=%d-%d error mismatch: whole=%q got=%q", ch.lo, ch.hi, wholeErr, errText)
		}
		if !reflect.DeepEqual(vals, wholeVals) {
			t.Fatalf("chunk=%d-%d value mismatch", ch.lo, ch.hi)
		}
	}

	got := wholeVals[0].value.(map[string]interface{})
	if got["s"] != bigStr {
		t.Fatal("large plain string mismatch")
	}
	if got["e"] != strings.Repeat("a\nb", 1500) {
		t.Fatal("large escaped string mismatch")
	}
	arr := got["arr"].([]interface{})
	if len(arr) != 3001 || arr[3000] != 99.0 {
		t.Fatalf("large array mismatch len=%d", len(arr))
	}
}

package sse_test

import (
	"bytes"
	"io"
	"math/rand/v2"
	"os"
	"reflect"
	"runtime"
	"runtime/debug"
	"strconv"
	"testing"
	"time"

	"github.com/tmaxmax/go-sse"
)

// fixedChunkReader hands out exactly size bytes per Read (the final Read may
// be shorter), regardless of the caller's buffer size.
type fixedChunkReader struct {
	data []byte
	size int
	pos  int
}

func (r *fixedChunkReader) Read(p []byte) (int, error) {
	if r.pos >= len(r.data) {
		return 0, io.EOF
	}
	n := r.size
	if n > len(p) {
		n = len(p)
	}
	if rem := len(r.data) - r.pos; n > rem {
		n = rem
	}
	copy(p, r.data[r.pos:r.pos+n])
	r.pos += n
	return n, nil
}

// cutChunkReader returns the bytes between successive cut offsets. The cuts
// are exclusive end positions of each chunk.
type cutChunkReader struct {
	data []byte
	cuts []int
	pos  int
	ci   int
}

func (r *cutChunkReader) Read(p []byte) (int, error) {
	for r.ci < len(r.cuts) && r.cuts[r.ci] <= r.pos {
		r.ci++
	}
	if r.pos >= len(r.data) || r.ci >= len(r.cuts) {
		return 0, io.EOF
	}
	end := r.cuts[r.ci]
	if end > len(r.data) {
		end = len(r.data)
	}
	n := copy(p, r.data[r.pos:end])
	r.pos += n
	if r.pos >= end {
		r.ci++
	}
	return n, nil
}

func randomCuts(n int, rng *rand.Rand, maxChunk int) []int {
	var cuts []int
	for off := 0; off < n; {
		off += 1 + rng.IntN(maxChunk)
		if off > n {
			off = n
		}
		cuts = append(cuts, off)
	}
	return cuts
}

func collectEvents(t *testing.T, r io.Reader, cfg *sse.ReadConfig) []sse.Event {
	t.Helper()
	var got []sse.Event
	for ev, err := range sse.Read(r, cfg) {
		if err != nil {
			t.Fatalf("sse.Read returned unexpected error: %v", err)
		}
		got = append(got, ev)
	}
	return got
}

// chatStreamPath is the captured CRLF chat stream shipped with the repository.
const chatStreamPath = "cmd/splitreplay/testdata/chat_crlf.sse"

// TestRead_ChunkedMatchesWholeCapture verifies that cutting the captured stream
// into arbitrarily small reads (down to one byte) yields exactly the same
// event sequence as reading it in one piece, for every cut rhythm.
func TestRead_ChunkedMatchesWholeCapture(t *testing.T) {
	data, err := os.ReadFile(chatStreamPath)
	if err != nil {
		t.Fatal(err)
	}

	want := collectEvents(t, bytes.NewReader(data), nil)
	if len(want) != 701 {
		t.Fatalf("reference read produced %d events, want 701", len(want))
	}

	for _, size := range []int{1, 2, 3, 4, 5, 7, 8, 13, 16, 31, 32, 33, 64, 128, 4096} {
		got := collectEvents(t, &fixedChunkReader{data: data, size: size}, nil)
		if !reflect.DeepEqual(got, want) {
			t.Fatalf("fixed chunk size %d produced %d events; sequence differs from whole read", size, len(got))
		}
	}

	for seed := uint64(1); seed <= 30; seed++ {
		for _, maxChunk := range []int{2, 8, 32, 64, 128} {
			rng := rand.New(rand.NewPCG(seed, uint64(maxChunk)))
			r := &cutChunkReader{data: data, cuts: randomCuts(len(data), rng, maxChunk)}
			got := collectEvents(t, r, nil)
			if !reflect.DeepEqual(got, want) {
				t.Fatalf("random cuts seed=%d max=%d produced %d events; sequence differs", seed, maxChunk, len(got))
			}
		}
	}
}

// mixedEndingStream exercises LF, CRLF and bare CR line endings, mixed within
// the same stream and within individual events, plus a BOM, extra blank
// lines and a final incomplete event that must be discarded at EOF.
const mixedEndingStream = "\xEF\xBB\xBF" +
	"id: 1\n" +
	"event: alpha\n" +
	"data: hello\n" +
	"data: world\n" +
	"\n" +
	"\n" + // an extra blank line dispatches an empty event, which Read ignores
	"id: 2\r\n" +
	"event: beta\r\n" +
	"data: crlf field\r\n" +
	"\r\n" +
	"id: 3\r" +
	"event: gamma\r" +
	"data: bare cr\r" +
	"\r" +
	"data: mix1\r\n" +
	"data: mix2\n" +
	"data: mix3\r" +
	"\r\n" +
	"id: 9\n" +
	"data: incomplete"

var mixedEndingExpected = []sse.Event{
	{LastEventID: "1", Type: "alpha", Data: "hello\nworld"},
	{LastEventID: "2", Type: "beta", Data: "crlf field"},
	{LastEventID: "3", Type: "gamma", Data: "bare cr"},
	{LastEventID: "3", Data: "mix1\nmix2\nmix3"},
}

func TestRead_MixedLineEndingsAndCuts(t *testing.T) {
	want := collectEvents(t, bytes.NewReader([]byte(mixedEndingStream)), nil)
	if !reflect.DeepEqual(want, mixedEndingExpected) {
		t.Fatalf("whole read mismatch:\n got: %#v\nwant: %#v", want, mixedEndingExpected)
	}

	// Every fixed chunk size, including byte-by-byte, must be equivalent.
	for size := 1; size <= 24; size++ {
		got := collectEvents(t, &fixedChunkReader{data: []byte(mixedEndingStream), size: size}, nil)
		if !reflect.DeepEqual(got, mixedEndingExpected) {
			t.Fatalf("chunk size %d mismatch:\n got: %#v\nwant: %#v", size, got, mixedEndingExpected)
		}
	}

	// Random cuts, including cuts that land exactly inside CRLF sequences.
	for seed := uint64(0); seed < 50; seed++ {
		rng := rand.New(rand.NewPCG(seed, 0xdead))
		r := &cutChunkReader{data: []byte(mixedEndingStream), cuts: randomCuts(len(mixedEndingStream), rng, 5)}
		got := collectEvents(t, r, nil)
		if !reflect.DeepEqual(got, mixedEndingExpected) {
			t.Fatalf("random cuts seed=%d mismatch:\n got: %#v\nwant: %#v", seed, got, mixedEndingExpected)
		}
	}
}

// TestRead_DeliveryTiming verifies that an event is yielded exactly when its
// terminating blank line becomes available: not after a field line alone,
// not after only the CR half of a split CRLF blank line, and immediately once
// the newline sequence is complete – without waiting for EOF or the next batch.
func TestRead_DeliveryTiming(t *testing.T) {
	r, w := io.Pipe()
	t.Cleanup(func() { _ = r.Close() })

	events := make(chan sse.Event, 8)
	done := make(chan struct{})
	var readErr error

	go func() {
		defer close(done)
		for ev, err := range sse.Read(r, nil) {
			if err != nil {
				readErr = err
				return
			}
			events <- ev
		}
	}()

	if _, err := w.Write([]byte("data: hello\r\n")); err != nil {
		t.Fatal(err)
	}
	assertNoEventYet(t, events, 50*time.Millisecond, "event dispatched after a field line without a blank line")

	// The blank line is a CRLF split across writes. Its CR alone is an
	// ambiguous prefix: the parser must hold it until the LF resolves it.
	if _, err := w.Write([]byte("\r")); err != nil {
		t.Fatal(err)
	}
	assertNoEventYet(t, events, 50*time.Millisecond, "event dispatched from the CR half of a split CRLF terminator")

	if _, err := w.Write([]byte("\n")); err != nil {
		t.Fatal(err)
	}
	select {
	case ev := <-events:
		if ev != (sse.Event{Data: "hello"}) {
			t.Fatalf("unexpected event delivered: %+v", ev)
		}
	case <-time.After(2 * time.Second):
		t.Fatal("event was not delivered as soon as the blank line completed")
	}

	// The pipe stays open (the 15s keep-alive case): delivery did not require EOF.
	if _, err := w.Write([]byte("data: trailing incomplete")); err != nil {
		t.Fatal(err)
	}
	if err := w.Close(); err != nil {
		t.Fatal(err)
	}

	select {
	case <-done:
	case <-time.After(2 * time.Second):
		t.Fatal("Read iterator did not return after EOF")
	}
	if readErr != nil {
		t.Fatalf("Read reported an error for a clean EOF with a discarded final event: %v", readErr)
	}
	assertNoEventYet(t, events, 50*time.Millisecond, "an incomplete final event was dispatched at EOF")
}

// TestRead_DeliveryImmediateOnCompleteBlankLine checks the common case where
// the whole event including its blank line arrives in a single write.
func TestRead_DeliveryImmediateOnCompleteBlankLine(t *testing.T) {
	r, w := io.Pipe()
	t.Cleanup(func() { _ = r.Close() })

	events := make(chan sse.Event, 1)
	go func() {
		for ev, err := range sse.Read(r, nil) {
			if err != nil {
				return
			}
			events <- ev
		}
	}()

	if _, err := w.Write([]byte("id: 7\ndata: fast\n\n")); err != nil {
		t.Fatal(err)
	}

	select {
	case ev := <-events:
		if ev != (sse.Event{LastEventID: "7", Data: "fast"}) {
			t.Fatalf("unexpected event: %+v", ev)
		}
	case <-time.After(2 * time.Second):
		t.Fatal("event not delivered promptly when the blank line arrived in one write")
	}

	_ = w.Close()
}

// TestRead_EOFDoesNotDispatchIncompleteEvent locks the documented behaviour:
// only a blank line dispatches; a trailing partial event is dropped at EOF
// and Read succeeds.
func TestRead_EOFDoesNotDispatchIncompleteEvent(t *testing.T) {
	cases := map[string]string{
		"no newline at all":        "data: partial",
		"field line no blank line": "data: one\ndata: two\n",
		"complete then partial":    "data: done\n\ndata: partial",
		"only a comment-like tail": ": comment\n",
	}

	for name, stream := range cases {
		t.Run(name, func(t *testing.T) {
			got := collectEvents(t, bytes.NewReader([]byte(stream)), nil)
			if len(got) != 0 && name != "complete then partial" {
				t.Fatalf("expected no events for incomplete stream, got %#v", got)
			}
			if name == "complete then partial" {
				want := []sse.Event{{Data: "done"}}
				if !reflect.DeepEqual(got, want) {
					t.Fatalf("expected only the complete event, got %#v", got)
				}
			}
		})
	}
}

// TestRead_TerminalBareCRBlankLine verifies that a stream ending with a bare
// CR blank line (no following LF, no more bytes) dispatches the last event at
// EOF, and that byte-at-a-time reading is equivalent to a whole read.
func TestRead_TerminalBareCRBlankLine(t *testing.T) {
	stream := []byte("id: 1\nevent: cr\ndata: terminal\r\r")
	want := []sse.Event{{LastEventID: "1", Type: "cr", Data: "terminal"}}

	got := collectEvents(t, bytes.NewReader(stream), nil)
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("whole read = %#v, want %#v", got, want)
	}

	for size := 1; size <= 8; size++ {
		got := collectEvents(t, &fixedChunkReader{data: stream, size: size}, nil)
		if !reflect.DeepEqual(got, want) {
			t.Fatalf("chunk size %d = %#v, want %#v", size, got, want)
		}
	}
}

// TestRead_AllocationBudget guards the streaming allocation target for the
// captured chat stream read in small network-sized chunks: fewer than 0.0115
// heap allocations per input byte.
func TestRead_AllocationBudget(t *testing.T) {
	if raceBuild {
		t.Skip("allocation budget is measured for the normal (non-race) build")
	}

	data, err := os.ReadFile(chatStreamPath)
	if err != nil {
		t.Fatal(err)
	}

	debug.SetGCPercent(-1)
	t.Cleanup(func() { debug.SetGCPercent(100) })

	const runs = 10
	var totalMallocs uint64
	var totalBytes int64

	for i := 0; i < runs; i++ {
		rng := rand.New(rand.NewPCG(uint64(i+1), 0))
		r := &cutChunkReader{data: data, cuts: randomCuts(len(data), rng, 64)}

		var before, after runtime.MemStats
		runtime.ReadMemStats(&before)
		count := 0
		for ev, err := range sse.Read(r, nil) {
			if err != nil {
				t.Fatalf("run %d: %v", i, err)
			}
			_ = ev
			count++
		}
		runtime.ReadMemStats(&after)

		if count != 701 {
			t.Fatalf("run %d: parsed %d events, want 701", i, count)
		}
		totalMallocs += after.Mallocs - before.Mallocs
		totalBytes += int64(len(data))
	}

	ratio := float64(totalMallocs) / float64(totalBytes)
	t.Logf("heap allocations per input byte: %.4f (budget 0.0115)", ratio)
	if ratio >= 0.0115 {
		t.Fatalf("allocation ratio %.4f is above the 0.0115 budget", ratio)
	}
}

// BenchmarkReadChatCRLFChunked measures the parse of the captured stream with
// network-sized reads; ReportAllocs exposes allocations per parse (the target
// is roughly 800 allocs for 118KB, i.e. well under 0.0115/byte).
func BenchmarkReadChatCRLFChunked(b *testing.B) {
	data, err := os.ReadFile(chatStreamPath)
	if err != nil {
		b.Fatal(err)
	}

	for _, size := range []int{1, 4, 16, 32, 64} {
		b.Run("chunk-"+strconv.Itoa(size), func(b *testing.B) {
			b.SetBytes(int64(len(data)))
			b.ReportAllocs()
			b.ResetTimer()
			for n := 0; n < b.N; n++ {
				r := &fixedChunkReader{data: data, size: size}
				count := 0
				for ev, err := range sse.Read(r, nil) {
					if err != nil {
						b.Fatal(err)
					}
					_ = ev
					count++
				}
				if count != 701 {
					b.Fatalf("got %d events", count)
				}
			}
		})
	}
}

func assertNoEventYet(t *testing.T, ch <-chan sse.Event, wait time.Duration, msg string) {
	t.Helper()
	select {
	case ev := <-ch:
		t.Fatalf("%s: unexpected event %+v", msg, ev)
	case <-time.After(wait):
	}
}

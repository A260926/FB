package sse_test

import (
	"errors"
	"io"
	"math/rand/v2"
	"os"
	"strings"
	"testing"
	"time"

	"github.com/tmaxmax/go-sse"
	"github.com/tmaxmax/go-sse/internal/tests"
)

// oneByteReader returns the reader's data one byte at a time.
type oneByteReader struct {
	r io.Reader
}

func (o *oneByteReader) Read(p []byte) (int, error) {
	if len(p) > 1 {
		p = p[:1]
	}
	return o.r.Read(p)
}

// fixedChunkReader hands out at most n bytes per Read.
type fixedChunkReader struct {
	data []byte
	n    int
}

func (f *fixedChunkReader) Read(p []byte) (int, error) {
	if len(f.data) == 0 {
		return 0, io.EOF
	}
	n := min(f.n, len(f.data), len(p))
	copy(p, f.data[:n])
	f.data = f.data[n:]
	return n, nil
}

func readAll(t *testing.T, r io.Reader) ([]sse.Event, error) {
	t.Helper()

	var events []sse.Event
	var err error
	sse.Read(r, nil)(func(e sse.Event, e2 error) bool {
		if e2 != nil {
			err = e2
			return false
		}
		events = append(events, e)
		return true
	})
	return events, err
}

func TestRead_chunking(t *testing.T) {
	t.Parallel()

	// Every allowed line ending, mixed within a single stream.
	input := "event: first\nid: 1\ndata: hello\n\n" +
		"event: second\r\nid: 2\r\ndata: world\r\ndata: again\r\n\r\n" +
		": a comment\rid: 3\rdata: lone\r\r" +
		"data: final\n\n"

	want := []sse.Event{
		{LastEventID: "1", Type: "first", Data: "hello"},
		{LastEventID: "2", Type: "second", Data: "world\nagain"},
		{LastEventID: "3", Data: "lone"},
		{LastEventID: "3", Data: "final"},
	}

	t.Run("Whole", func(t *testing.T) {
		t.Parallel()

		got, err := readAll(t, strings.NewReader(input))
		tests.Equal(t, err, nil, "unexpected error")
		tests.DeepEqual(t, got, want, "whole read produced wrong events")
	})

	t.Run("Byte by byte", func(t *testing.T) {
		t.Parallel()

		got, err := readAll(t, &oneByteReader{strings.NewReader(input)})
		tests.Equal(t, err, nil, "unexpected error")
		tests.DeepEqual(t, got, want, "byte-by-byte read produced wrong events")
	})

	t.Run("Every chunk size", func(t *testing.T) {
		t.Parallel()

		for n := 1; n <= len(input); n++ {
			got, err := readAll(t, &fixedChunkReader{data: []byte(input), n: n})
			tests.Equal(t, err, nil, "unexpected error at chunk size %d", n)
			tests.DeepEqual(t, got, want, "wrong events at chunk size %d", n)
		}
	})
}

func TestRead_dispatchesOnBlankLineOnly(t *testing.T) {
	t.Parallel()

	// An event must be yielded as soon as its blank line is received, and not
	// before that. Use a pipe so reads can be synchronised with the test.
	r, w := io.Pipe()
	t.Cleanup(func() { r.Close() })

	type result struct {
		event sse.Event
		err   error
	}
	got := make(chan result, 4)
	go func() {
		defer close(got)
		sse.Read(r, nil)(func(e sse.Event, err error) bool {
			got <- result{e, err}
			return err == nil
		})
	}()

	write := func(s string) {
		t.Helper()
		if _, err := io.WriteString(w, s); err != nil {
			t.Fatalf("write failed: %v", err)
		}
	}

	// The event's fields arrive, but without the blank line: nothing must be
	// dispatched yet.
	write("data: hello\n")
	select {
	case res := <-got:
		t.Fatalf("event dispatched before the blank line: %v", res)
	case <-time.After(10 * time.Millisecond):
	}

	// The blank line arrives: the event must be dispatched immediately, even
	// though no further bytes will be written until the stream is closed.
	write("\n")
	select {
	case res := <-got:
		tests.Equal(t, res.err, nil, "unexpected error")
		tests.DeepEqual(t, res.event, sse.Event{Data: "hello"}, "wrong event")
	case <-time.After(10 * time.Millisecond):
		t.Fatal("event was not dispatched when its blank line arrived")
	}

	// A second event split across writes, with the blank line and the next
	// event's data arriving in the same write.
	write("data: world\n\n")
	select {
	case res := <-got:
		tests.Equal(t, res.err, nil, "unexpected error")
		tests.DeepEqual(t, res.event, sse.Event{Data: "world"}, "wrong event")
	case <-time.After(10 * time.Millisecond):
		t.Fatal("event was not dispatched when its blank line arrived")
	}
}

func TestRead_discardsIncompleteFinalEvent(t *testing.T) {
	t.Parallel()

	// No blank line before EOF: the event must be discarded.
	got, err := readAll(t, strings.NewReader("data: complete\n\ndata: incomplete\n"))
	tests.Equal(t, err, nil, "unexpected error")
	tests.DeepEqual(t, got, []sse.Event{{Data: "complete"}}, "incomplete final event must be discarded")

	// A final line without a newline is also discarded.
	got, err = readAll(t, strings.NewReader("data: complete\n\ndata: no newline"))
	tests.Equal(t, err, nil, "unexpected error")
	tests.DeepEqual(t, got, []sse.Event{{Data: "complete"}}, "unterminated final event must be discarded")
}

func TestRead_crlfNeverMergedOrSplit(t *testing.T) {
	t.Parallel()

	// A CRLF split across reads must terminate exactly one line: not two
	// (which would dispatch early), and not zero (which would merge events).
	for n := 1; n <= 20; n++ {
		input := "data: a\r\n\r\ndata: b\r\n\r\ndata: c\r\n\r\n"
		got, err := readAll(t, &fixedChunkReader{data: []byte(input), n: n})
		tests.Equal(t, err, nil, "unexpected error at chunk size %d", n)
		tests.DeepEqual(t, got, []sse.Event{{Data: "a"}, {Data: "b"}, {Data: "c"}}, "wrong events at chunk size %d", n)
	}
}

func TestRead_stopsOnError(t *testing.T) {
	t.Parallel()

	readErr := errors.New("boom")
	r := io.MultiReader(strings.NewReader("data: fine\n\n"), &errReader{readErr})

	var got []sse.Event
	var gotErr error
	sse.Read(r, nil)(func(e sse.Event, err error) bool {
		if err != nil {
			gotErr = err
			return false
		}
		got = append(got, e)
		return true
	})

	tests.DeepEqual(t, got, []sse.Event{{Data: "fine"}}, "wrong events before error")
	if !errors.Is(gotErr, readErr) {
		t.Fatalf("wrong error: %v", gotErr)
	}
}

type errReader struct{ err error }

func (e *errReader) Read([]byte) (int, error) { return 0, e.err }

// cutsReader hands out data up to each of the given cut offsets, emulating a
// stream received in irregular chunks.
type cutsReader struct {
	data []byte
	cuts []int
	pos  int
}

func (c *cutsReader) Read(p []byte) (int, error) {
	for len(c.cuts) > 0 && c.cuts[0] <= c.pos {
		c.cuts = c.cuts[1:]
	}
	if c.pos >= len(c.data) || len(c.cuts) == 0 {
		return 0, io.EOF
	}
	n := copy(p, c.data[c.pos:c.cuts[0]])
	c.pos += n
	return n, nil
}

// TestRead_allocations locks in the allocation budget for a chat stream
// dominated by single-line data fields, read in 1–64 byte chunks.
func TestRead_allocations(t *testing.T) {
	data, err := os.ReadFile("cmd/splitreplay/testdata/chat_crlf.sse")
	if err != nil {
		t.Fatal(err)
	}

	want, err := readAll(t, strings.NewReader(string(data)))
	if err != nil {
		t.Fatal(err)
	}

	// Deterministic 1–64 byte cuts, different on every run.
	rng := rand.New(rand.NewPCG(1, 0))
	var cuts []int
	for off := 0; off < len(data); {
		off += 1 + rng.IntN(64)
		cuts = append(cuts, min(off, len(data)))
	}

	got := 0
	allocs := testing.AllocsPerRun(5, func() {
		got = 0
		sse.Read(&cutsReader{data: data, cuts: cuts}, nil)(func(e sse.Event, err error) bool {
			if err != nil {
				return false
			}
			got++
			return true
		})
	})

	tests.Equal(t, got, len(want), "wrong number of events")

	const budgetPerByte = 0.0115
	perByte := allocs / float64(len(data))
	if perByte >= budgetPerByte {
		t.Fatalf("too many allocations: %.4f per input byte, budget %.4f", perByte, budgetPerByte)
	}
	t.Logf("heap allocations per input byte: %.4f", perByte)
}

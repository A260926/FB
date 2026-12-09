package eventsource

import (
	"bytes"
	"errors"
	"io"
	"math/rand"
	"strings"
	"testing"
)

// fragReader serves a fixed sequence of byte fragments. A fragment larger than
// the caller's buffer is spread across several Reads without losing bytes.
type fragReader struct {
	frags [][]byte
	i     int
	off   int
}

func (f *fragReader) Read(p []byte) (int, error) {
	if f.i >= len(f.frags) {
		return 0, io.EOF
	}
	n := copy(p, f.frags[f.i][f.off:])
	f.off += n
	if f.off == len(f.frags[f.i]) {
		f.i++
		f.off = 0
	}
	return n, nil
}

// sizedReader divides whole into Reads whose sizes are given by size, falling
// back to the whole remaining buffer when size returns 0.
type sizedReader struct {
	whole []byte
	pos   int
	size  func() int
}

func (s *sizedReader) Read(p []byte) (int, error) {
	if s.pos >= len(s.whole) {
		return 0, io.EOF
	}
	n := len(p)
	if s.size != nil {
		if k := s.size(); k > 0 {
			n = k
		}
	}
	if n > len(p) {
		n = len(p)
	}
	if n > len(s.whole)-s.pos {
		n = len(s.whole) - s.pos
	}
	copy(p, s.whole[s.pos:s.pos+n])
	s.pos += n
	return n, nil
}

func collectLines(t *testing.T, r io.Reader) ([]string, error) {
	t.Helper()
	lr := newLineReader(r)
	var out []string
	for {
		line, err := lr.ReadLine()
		if err != nil {
			return out, err
		}
		out = append(out, line)
	}
}

func TestLineReaderTerminators(t *testing.T) {
	tests := []struct {
		name  string
		input string
		want  []string
	}{
		{"lf", "a\nb\n", []string{"a", "b"}},
		{"cr", "a\rb\r", []string{"a", "b"}},
		{"crlf", "a\r\nb\r\n", []string{"a", "b"}},
		{"mixed", "a\nb\rc\r\nd\n", []string{"a", "b", "c", "d"}},
		{"blank lines", "\n\nx\n\n", []string{"", "", "x", ""}},
		{"empty", "", nil},
		{"no terminator is dropped", "abc", nil},
		{"cr then lf split conceptually", "abc\r\ndef\r\n", []string{"abc", "def"}},
	}
	for _, tt := range tests {
		t.Run(tt.name, func(t *testing.T) {
			got, err := collectLines(t, strings.NewReader(tt.input))
			if err != io.EOF {
				t.Fatalf("want io.EOF, got %v", err)
			}
			if !eqStrings(got, tt.want) {
				t.Fatalf("got %q want %q", got, tt.want)
			}
		})
	}
}

// Regression test for the original defect: when a line ended exactly at the
// end of the internal buffer and the buffer was reset for reuse, the scan
// offset was not reset and every subsequently read byte became invisible,
// dropping the remainder of the stream and losing events.
func TestLineReaderBufferBoundaryReset(t *testing.T) {
	cases := []struct {
		name   string
		first  string
		second string
	}{
		{"lf at boundary", strings.Repeat("x", lineReaderReadSize-1) + "\n", "a\r\nb\r\n"},
		{"cr at boundary", strings.Repeat("y", lineReaderReadSize-1) + "\r", "\na\r\nb\r\n"},
	}
	for _, tt := range cases {
		t.Run(tt.name, func(t *testing.T) {
			got, err := collectLines(t, &fragReader{frags: [][]byte{
				[]byte(tt.first),
				[]byte(tt.second),
			}})
			if err != io.EOF {
				t.Fatalf("want io.EOF, got %v", err)
			}
			want := []string{
				strings.Repeat(tt.first[:1], lineReaderReadSize-1),
				"a", "b",
			}
			if !eqStrings(got, want) {
				t.Fatalf("got %d lines %q..., want %q", len(got), got[:min(2, len(got))], want)
			}
		})
	}
}

// A line longer than a single read must be reassembled across fills.
func TestLineReaderLongLine(t *testing.T) {
	long := strings.Repeat("z", lineReaderReadSize*3+7)
	input := long + "\nnext\n"
	got, err := collectLines(t, &sizedReader{
		whole: []byte(input),
		size:  func() int { return 137 },
	})
	if err != io.EOF {
		t.Fatalf("want io.EOF, got %v", err)
	}
	if want := []string{long, "next"}; !eqStrings(got, want) {
		t.Fatalf("long line reassembled incorrectly: got lengths %d,%d want %d,%d",
			len(got[0]), len(got[1]), len(want[0]), len(want[1]))
	}
}

// Fragmentation must never change the sequence of lines. Every possible single
// cut position is exercised, plus random chunking, against the whole-buffer
// reference.
func TestLineReaderFragmentation(t *testing.T) {
	boundaryDoc := strings.Repeat("q", lineReaderReadSize-1) + "\r\n" +
		strings.Repeat("r", lineReaderReadSize) + "\nend\r\n"
	docs := map[string]string{
		"crlf":       "event: a\r\ndata: x\r\n\r\nid: 1\ndata: y\n\n:comment\rdata: z\r\n\r\n",
		"boundary":   boundaryDoc,
		"blankheavy": "\n\r\n\r\n\nx\ry\r\n",
	}
	for name, doc := range docs {
		t.Run(name, func(t *testing.T) {
			raw := []byte(doc)
			want, werr := collectLines(t, bytes.NewReader(raw))

			// Every single cut position: the first Read ends there, the rest follows.
			for cut := 1; cut < len(raw); cut++ {
				got, gerr := collectLines(t, &fragReader{frags: [][]byte{
					raw[:cut], raw[cut:],
				}})
				if gerr != werr || !eqStrings(got, want) {
					t.Fatalf("cut at %d diverged: got %q (%v), want %q (%v)", cut, got, gerr, want, werr)
				}
			}

			// Random multi-fragment framings.
			for seed := int64(0); seed < 25; seed++ {
				rng := rand.New(rand.NewSource(seed))
				got, gerr := collectLines(t, &sizedReader{
					whole: raw,
					size:  func() int { return 1 + rng.Intn(lineReaderReadSize) },
				})
				if gerr != werr || !eqStrings(got, want) {
					t.Fatalf("random framing seed %d diverged", seed)
				}
			}
		})
	}
}

// Lines handed out must be independent copies: reading on must not alter a
// line that the caller is still holding.
func TestLineReaderReturnedLinesAreCopies(t *testing.T) {
	lr := newLineReader(&sizedReader{
		whole: []byte("first\nsecond\nthird\n"),
		size:  func() int { return 3 },
	})
	first, err := lr.ReadLine()
	if err != nil || first != "first" {
		t.Fatalf("first line: %q %v", first, err)
	}
	held := first
	for {
		if _, err := lr.ReadLine(); err != nil {
			break
		}
	}
	if held != "first" {
		t.Fatalf("held line changed to %q", held)
	}
}

var errBoom = errors.New("boom")

type scriptedReader struct {
	steps []readStep
	i     int
}

type readStep struct {
	data []byte
	err  error
}

func (s *scriptedReader) Read(p []byte) (int, error) {
	if s.i >= len(s.steps) {
		return 0, io.EOF
	}
	st := s.steps[s.i]
	s.i++
	return copy(p, st.data), st.err
}

func TestLineReaderReadErrors(t *testing.T) {
	t.Run("complete lines precede mid-stream error", func(t *testing.T) {
		lr := newLineReader(&scriptedReader{steps: []readStep{
			{[]byte("a\r\nb\r\n"), nil},
			{nil, errBoom},
		}})
		l1, err := lr.ReadLine()
		if err != nil || l1 != "a" {
			t.Fatalf("line a: %q %v", l1, err)
		}
		l2, err := lr.ReadLine()
		if err != nil || l2 != "b" {
			t.Fatalf("line b: %q %v", l2, err)
		}
		if _, err = lr.ReadLine(); !errors.Is(err, errBoom) {
			t.Fatalf("want boom, got %v", err)
		}
	})

	t.Run("data and error in the same Read", func(t *testing.T) {
		lr := newLineReader(&scriptedReader{steps: []readStep{
			{[]byte("x\r\ny\r\n"), errBoom},
		}})
		var got []string
		for {
			line, err := lr.ReadLine()
			if err != nil {
				if !errors.Is(err, errBoom) {
					t.Fatalf("want boom, got %v", err)
				}
				break
			}
			got = append(got, line)
		}
		if !eqStrings(got, []string{"x", "y"}) {
			t.Fatalf("got %q", got)
		}
	})

	t.Run("unterminated trailing fragment is dropped", func(t *testing.T) {
		got, err := collectLines(t, &scriptedReader{steps: []readStep{
			{[]byte("done\npartial"), io.EOF},
		}})
		if !errors.Is(err, io.EOF) {
			t.Fatalf("want EOF, got %v", err)
		}
		if !eqStrings(got, []string{"done"}) {
			t.Fatalf("got %q", got)
		}
	})

	t.Run("zero-nil reads are retried", func(t *testing.T) {
		lr := newLineReader(&zeroThenReader{})
		line, err := lr.ReadLine()
		if err != nil || line != "ok" {
			t.Fatalf("got %q %v", line, err)
		}
	})

	t.Run("cr at end of stream terminates the line", func(t *testing.T) {
		lr := newLineReader(&scriptedReader{steps: []readStep{
			{[]byte("tail\r"), io.EOF},
		}})
		line, err := lr.ReadLine()
		if err != nil || line != "tail" {
			t.Fatalf("got %q %v", line, err)
		}
		if _, err = lr.ReadLine(); !errors.Is(err, io.EOF) {
			t.Fatalf("want EOF, got %v", err)
		}
	})
}

type zeroThenReader struct {
	calls int
}

func (z *zeroThenReader) Read(p []byte) (int, error) {
	z.calls++
	if z.calls <= 2 {
		return 0, nil
	}
	return copy(p, []byte("ok\n")), io.EOF
}

func eqStrings(a, b []string) bool {
	if len(a) != len(b) {
		return false
	}
	for i := range a {
		if a[i] != b[i] {
			return false
		}
	}
	return true
}

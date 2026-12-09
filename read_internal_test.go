package sse

import (
	"errors"
	"io"
	"strings"
	"testing"

	"github.com/tmaxmax/go-sse/internal/parser"
)

// TestReadConnectionSemantics exercises the same read loop the Connection
// uses (ignoreEOF=false): a clean EOF is reported to the caller so the
// reconnection policy can act on it, an incomplete final event surfaces
// parser.ErrUnexpectedEOF, and the assembled multi-data payload is unchanged.
func TestReadConnectionSemantics(t *testing.T) {
	t.Run("clean EOF after complete event", func(t *testing.T) {
		var events []Event
		var readErr error

		pf := func() *parser.Parser {
			return parser.New(strings.NewReader("data: a\ndata: b\n\n"))
		}
		read(pf, "", nil, false)(func(e Event, err error) bool {
			if err != nil {
				readErr = err
				return false
			}
			events = append(events, e)
			return true
		})

		if len(events) != 1 {
			t.Fatalf("want 1 event, got %#v", events)
		}
		if events[0].Data != "a\nb" {
			t.Fatalf("multi-data payload = %q, want %q", events[0].Data, "a\nb")
		}
		if !errors.Is(readErr, io.EOF) {
			t.Fatalf("want io.EOF at clean end, got %v", readErr)
		}
	})

	t.Run("incomplete final event reports ErrUnexpectedEOF after dispatching", func(t *testing.T) {
		var events []Event
		var readErr error

		pf := func() *parser.Parser {
			return parser.New(strings.NewReader("data: complete\n\ndata: partial"))
		}
		read(pf, "", nil, false)(func(e Event, err error) bool {
			if err != nil {
				readErr = err
				return false
			}
			events = append(events, e)
			return true
		})

		if len(events) != 1 || events[0].Data != "complete" {
			t.Fatalf("want only the complete event, got %#v", events)
		}
		if !errors.Is(readErr, parser.ErrUnexpectedEOF) {
			t.Fatalf("want parser.ErrUnexpectedEOF, got %v", readErr)
		}
	})

	t.Run("reader error propagates", func(t *testing.T) {
		sentinel := errors.New("read failed")
		pf := func() *parser.Parser {
			return parser.New(errReaderFunc(func([]byte) (int, error) { return 0, sentinel }))
		}

		var readErr error
		read(pf, "", nil, false)(func(_ Event, err error) bool {
			readErr = err
			return false
		})
		if !errors.Is(readErr, sentinel) {
			t.Fatalf("want sentinel error, got %v", readErr)
		}
	})

	t.Run("retry callback and persistent LastEventID", func(t *testing.T) {
		var retries []int64
		var events []Event
		var readErr error

		pf := func() *parser.Parser {
			return parser.New(strings.NewReader("id: 5\nretry: 250\nevent: t\ndata: x\n\n"))
		}
		read(pf, "", func(ms int64) { retries = append(retries, ms) }, false)(func(e Event, err error) bool {
			if err != nil {
				readErr = err
				return false
			}
			events = append(events, e)
			return true
		})

		if len(retries) != 1 || retries[0] != 250 {
			t.Fatalf("retry callback = %v, want [250]", retries)
		}
		if len(events) != 1 {
			t.Fatalf("want 1 event, got %#v", events)
		}
		want := Event{LastEventID: "5", Type: "t", Data: "x"}
		if events[0] != want {
			t.Fatalf("event = %#v, want %#v", events[0], want)
		}
		if !errors.Is(readErr, io.EOF) {
			t.Fatalf("terminal error = %v, want io.EOF", readErr)
		}
	})
}

type errReaderFunc func([]byte) (int, error)

func (f errReaderFunc) Read(p []byte) (int, error) { return f(p) }

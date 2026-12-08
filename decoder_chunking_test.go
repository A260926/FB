package eventsource_test

// Regression tests for the Decoder framing/retention/memory fixes:
//   - every byte slicing of a stream must decode the same events and terminal
//     error as one whole-body read;
//   - events retained until the end of the stream keep their payloads;
//   - a long stream framed at ~1460-byte reads keeps post-GC live heap
//     bounded (the internal line reader is a compacting sliding window and
//     each event owns its data string).
//
// These tests use only the public API and the standard library.

import (
	"bytes"
	"crypto/sha256"
	"fmt"
	"io"
	"math/rand"
	"os"
	"path/filepath"
	"reflect"
	"runtime"
	"testing"

	"github.com/launchdarkly/eventsource"
)

// sseFixChunkReader feeds src back to the decoder in pieces whose size is
// chosen by size (returning 0 means "fill the caller's buffer", i.e. whole
// reads). When repeat > 1 the capture is concatenated with itself, like the
// cmd/sse-replay harness.
type sseFixChunkReader struct {
	src    []byte
	repeat int
	off    int
	size   func() int
}

func (c *sseFixChunkReader) Read(p []byte) (int, error) {
	if c.repeat == 0 {
		return 0, io.EOF
	}
	n := c.size()
	if n <= 0 || n > len(p) {
		n = len(p)
	}
	if rest := len(c.src) - c.off; n > rest {
		n = rest
	}
	copy(p, c.src[c.off:c.off+n])
	c.off += n
	if c.off == len(c.src) {
		c.off = 0
		c.repeat--
	}
	return n, nil
}

type sseFixSnapshot struct {
	event       string
	id          string
	data        string
	lastEventID string
	retry       int64
}

type sseFixRetryer interface {
	Retry() int64
}

func sseFixSnapshotOf(ev eventsource.Event) sseFixSnapshot {
	s := sseFixSnapshot{
		event:       ev.Event(),
		id:          ev.Id(),
		data:        ev.Data(),
		lastEventID: ev.(eventsource.EventWithLastID).LastEventID(),
	}
	if r, ok := ev.(sseFixRetryer); ok {
		s.retry = r.Retry()
	}
	return s
}

func sseFixDrain(t *testing.T, r io.Reader, hold bool) ([]sseFixSnapshot, []eventsource.Event, error) {
	t.Helper()
	dec := eventsource.NewDecoder(r)
	var snaps []sseFixSnapshot
	var held []eventsource.Event
	var endErr error
	for {
		ev, err := dec.Decode()
		if err != nil {
			endErr = err
			break
		}
		snaps = append(snaps, sseFixSnapshotOf(ev))
		if hold {
			held = append(held, ev)
		}
	}
	return snaps, held, endErr
}

func sseFixErrorKey(err error) string {
	switch err {
	case nil:
		return "<nil>"
	case io.EOF:
		return "EOF"
	case io.ErrUnexpectedEOF:
		return "ErrUnexpectedEOF"
	default:
		return err.Error()
	}
}

// sseFixDigest mirrors cmd/sse-replay's 8-byte truncated SHA-256 over the
// event/event/id/data tuples it prints.
func sseFixDigest(snaps []sseFixSnapshot) string {
	h := sha256.New()
	for _, s := range snaps {
		fmt.Fprintf(h, "%q|%q|%q\n", s.event, s.id, s.data)
	}
	return fmt.Sprintf("%x", h.Sum(nil)[:8])
}

func sseFixLoadCapture(t *testing.T) []byte {
	t.Helper()
	b, err := os.ReadFile(filepath.Join("testdata", "gateway-capture.sse"))
	if err != nil {
		t.Fatal(err)
	}
	return b
}

// TestSSEFixChunkingInvariance feeds the captured stream through the Decoder
// with every kind of framing the gateway/proxy can produce and requires the
// exact same event tuples and terminal error as a single whole-body read.
func TestSSEFixChunkingInvariance(t *testing.T) {
	src := sseFixLoadCapture(t)
	const repeat = 20

	ref, _, refErr := sseFixDrain(t, &sseFixChunkReader{src: src, repeat: repeat, size: func() int { return 0 }}, false)
	if len(ref) != 960 {
		t.Fatalf("whole read decoded %d events, want 960", len(ref))
	}
	if got := sseFixDigest(ref); got != "6e2ac8972cec0e5e" {
		t.Fatalf("whole-read digest = %s, want 6e2ac8972cec0e5e", got)
	}
	if key := sseFixErrorKey(refErr); key != "EOF" {
		t.Fatalf("whole-read terminal error = %q, want EOF", key)
	}

	cases := []struct {
		name string
		size func() int
	}{
		{"byte-at-a-time", func() int { return 1 }},
		{"chunk-2", func() int { return 2 }},
		{"chunk-3", func() int { return 3 }},
		{"chunk-5", func() int { return 5 }},
		{"chunk-7", func() int { return 7 }},
		{"chunk-13", func() int { return 13 }},
		{"chunk-16", func() int { return 16 }},
		{"chunk-64", func() int { return 64 }},
		{"chunk-127", func() int { return 127 }},
		{"chunk-128", func() int { return 128 }},
		{"chunk-1460", func() int { return 1460 }},
		{"chunk-4096", func() int { return 4096 }},
	}
	for _, seed := range []int64{2, 3, 7, 42, 12345} {
		rng := rand.New(rand.NewSource(seed))
		cases = append(cases, struct {
			name string
			size func() int
		}{fmt.Sprintf("rand-1-1500-seed-%d", seed), func() int { return 1 + rng.Intn(1500) }})
	}
	for _, seed := range []int64{1, 2, 3, 4, 5} {
		rng := rand.New(rand.NewSource(seed))
		cases = append(cases, struct {
			name string
			size func() int
		}{fmt.Sprintf("rand-1-64-seed-%d", seed), func() int { return 1 + rng.Intn(64) }})
	}
	rng := rand.New(rand.NewSource(3))
	cases = append(cases, struct {
		name string
		size func() int
	}{"rand-1400-1500-seed-3", func() int { return 1400 + rng.Intn(101) }})

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			got, held, gotErr := sseFixDrain(t, &sseFixChunkReader{src: src, repeat: repeat, size: tc.size}, true)
			if key := sseFixErrorKey(gotErr); key != sseFixErrorKey(refErr) {
				t.Fatalf("terminal error = %q, want %q", key, sseFixErrorKey(refErr))
			}
			if !reflect.DeepEqual(got, ref) {
				if len(got) != len(ref) {
					t.Fatalf("decoded %d events, want %d", len(got), len(ref))
				}
				for i := range ref {
					if !reflect.DeepEqual(got[i], ref[i]) {
						t.Fatalf("event %d differs:\n got  %+v\n want %+v", i, got[i], ref[i])
					}
				}
			}
			if digest := sseFixDigest(got); digest != "6e2ac8972cec0e5e" {
				t.Fatalf("digest = %s, want 6e2ac8972cec0e5e", digest)
			}
			// The caller keeps every Event until the stream is fully read; the
			// retained values must still match the snapshots taken at decode time.
			if len(held) != len(got) {
				t.Fatalf("held %d events, decoded %d", len(held), len(got))
			}
			for i, ev := range held {
				if s := sseFixSnapshotOf(ev); !reflect.DeepEqual(s, got[i]) {
					t.Fatalf("retained event %d changed after stream end:\n got  %+v\n want %+v", i, s, got[i])
				}
			}
		})
	}
}

// TestSSEFixChunkBoundariesOnSyntheticStreams splits small hand-built streams
// at every fixed chunk size (which places boundaries at every line position)
// and checks parity with a whole-body decode, including truncated streams and
// mixed CR/CRLF/LF terminators.
func TestSSEFixChunkBoundariesOnSyntheticStreams(t *testing.T) {
	inputs := map[string]string{
		"lf-basic":            "event: e1\nid: a\ndata: one\n\ndata: two\n\n",
		"crlf-basic":          "event: e1\r\nid: a\r\ndata: one\r\n\r\ndata: two\r\n\r\n",
		"cr-only":             "event: e1\rid: a\rdata: one\r\rdata: two\r\r",
		"mixed-endings":       "id: 1\ndata: lf\n\r\nid: 2\rdata: cr\r\n\r\n: comment\r\nid: 3\ndata: tail\n\n",
		"comment-ping":        ": ping\n\nid: x\ndata: y\n\n",
		"id-with-nul":         "id: a\x00b\ndata: d\n\n",
		"retry":               "retry: 1234\ndata: d\n\n",
		"no-blank-terminator": "id: a\ndata: finished-line\n",
		"truncated-data":      "id: a\ndata: partial",
		"truncated-after-cr":  "id: a\ndata: partial\r",
		"crlf-split-at-end":   "id: a\r\ndata: d\r\n\r",
		"utf8-multibyte":      "data: 函数 résumé \"q\"\n\n",
		"many-blank-lines":    "\n\n\ndata: x\n\n\n\n",
	}
	for name, input := range inputs {
		t.Run(name, func(t *testing.T) {
			ref, _, refErr := sseFixDrain(t, bytes.NewReader([]byte(input)), false)
			for chunk := 1; chunk <= len(input); chunk++ {
				chunk := chunk
				t.Run(fmt.Sprintf("chunk-%d", chunk), func(t *testing.T) {
					r := &sseFixChunkReader{src: []byte(input), repeat: 1, size: func() int { return chunk }}
					got, _, gotErr := sseFixDrain(t, r, false)
					if key := sseFixErrorKey(gotErr); key != sseFixErrorKey(refErr) {
						t.Fatalf("chunk %d: terminal error = %q, whole read = %q", chunk, key, sseFixErrorKey(refErr))
					}
					if !reflect.DeepEqual(got, ref) {
						t.Fatalf("chunk %d: events differ from whole read\n got  %#v\n want %#v", chunk, got, ref)
					}
				})
			}
		})
	}
}

// TestSSEFixRetainedEventsAreIndependentOfReuse exercises the gateway pattern
// of accumulating events until the whole stream has been read before touching
// their payloads again.
func TestSSEFixRetainedEventsAreIndependentOfReuse(t *testing.T) {
	src := sseFixLoadCapture(t)
	dec := eventsource.NewDecoder(&sseFixChunkReader{src: src, repeat: 20, size: func() int { return 64 }})
	var retained []eventsource.Event
	var snapshots []sseFixSnapshot
	for {
		ev, err := dec.Decode()
		if err != nil {
			if key := sseFixErrorKey(err); key != "EOF" {
				t.Fatalf("unexpected terminal error: %v", err)
			}
			break
		}
		snapshots = append(snapshots, sseFixSnapshotOf(ev))
		retained = append(retained, ev)
	}
	if len(retained) != 960 {
		t.Fatalf("retained %d events, want 960", len(retained))
	}
	for i, ev := range retained {
		if s := sseFixSnapshotOf(ev); !reflect.DeepEqual(s, snapshots[i]) {
			t.Fatalf("event %d payload mutated after later Decode calls:\n got  %+v\n want %+v", i, s, snapshots[i])
		}
	}
}

// TestSSEFixLongStreamHeapBounded replays roughly 64 MiB of capture through
// 1460-byte framing while draining events, forcing GC at intervals the way
// the sse-replay harness does. The live heap after GC must stay under 4 MiB
// and the event count must be exact.
func TestSSEFixLongStreamHeapBounded(t *testing.T) {
	src := sseFixLoadCapture(t)
	const repeats = 3000 // 21644 * 3000 = 64,932,000 bytes (~62 MiB)
	dec := eventsource.NewDecoder(&sseFixChunkReader{src: src, repeat: repeats, size: func() int { return 1460 }})

	var peak uint64
	var ms runtime.MemStats
	count := 0
	sample := func() {
		runtime.GC()
		runtime.ReadMemStats(&ms)
		if ms.HeapAlloc > peak {
			peak = ms.HeapAlloc
		}
	}
	for {
		ev, err := dec.Decode()
		if err != nil {
			if key := sseFixErrorKey(err); key != "EOF" {
				t.Fatalf("terminal error = %v, want EOF", err)
			}
			break
		}
		_ = ev
		count++
		if count%1000 == 0 {
			sample()
		}
	}
	sample()
	runtime.KeepAlive(dec)

	if want := 48 * repeats; count != want {
		t.Fatalf("decoded %d events, want %d", count, want)
	}
	t.Logf("post-GC live heap peak = %.2f MiB over %d events / %.1f MiB input",
		float64(peak)/(1<<20), count, float64(len(src)*repeats)/(1<<20))
	if peak > 4<<20 {
		t.Fatalf("post-GC live heap peak %d bytes (%.2f MiB) exceeds 4 MiB", peak, float64(peak)/(1<<20))
	}
}

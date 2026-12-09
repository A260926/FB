package eventsource

import (
	"errors"
	"io"
	"math/rand"
	"os"
	"runtime"
	"strings"
	"testing"
)

// chunkedInput serves whole through Reads sized by size (a size of 0 means
// "as much as the caller asks for"), modelling a connection that reframes an
// upstream byte stream.
type chunkedInput struct {
	whole []byte
	pos   int
	size  func() int
}

func (c *chunkedInput) Read(p []byte) (int, error) {
	if c.pos >= len(c.whole) {
		return 0, io.EOF
	}
	n := len(p)
	if c.size != nil {
		if k := c.size(); k > 0 {
			n = k
		}
	}
	if n > len(p) {
		n = len(p)
	}
	if n > len(c.whole)-c.pos {
		n = len(c.whole) - c.pos
	}
	copy(p, c.whole[c.pos:c.pos+n])
	c.pos += n
	return n, nil
}

type eventSnap struct {
	event, id, data, lastEventID string
	retry                        int64
}

func snapshotDecoder(t *testing.T, r io.Reader) ([]eventSnap, error) {
	t.Helper()
	dec := NewDecoder(r)
	var out []eventSnap
	for {
		ev, err := dec.Decode()
		if err != nil {
			return out, err
		}
		out = append(out, eventSnap{
			event:       ev.Event(),
			id:          ev.Id(),
			data:        ev.Data(),
			lastEventID: ev.(EventWithLastID).LastEventID(),
			retry:       ev.(*publication).Retry(),
		})
	}
}

func sameError(a, b error) bool {
	if a == nil || b == nil {
		return a == b
	}
	return (errors.Is(a, io.EOF) == errors.Is(b, io.EOF)) &&
		(errors.Is(a, io.ErrUnexpectedEOF) == errors.Is(b, io.ErrUnexpectedEOF)) &&
		a.Error() == b.Error()
}

func sameEvents(a, b []eventSnap) bool {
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

// Decoding must be independent of how the upstream byte stream is framed:
// every chunking strategy must yield exactly the whole-input reference,
// including the terminal error.
func TestDecoderFramingIndependence(t *testing.T) {
	src, err := os.ReadFile("testdata/gateway-capture.sse")
	if err != nil {
		t.Fatal(err)
	}
	want, wantErr := snapshotDecoder(t, &chunkedInput{whole: src})

	strategies := []struct {
		name string
		size func() int
	}{
		{"whole", nil},
		{"byte", func() int { return 1 }},
		{"1460", func() int { return 1460 }},
	}
	for n := 2; n <= 64; n++ {
		n := n
		strategies = append(strategies, struct {
			name string
			size func() int
		}{"fixed", func() int { return n }})
	}
	for seed := int64(0); seed < 25; seed++ {
		seed := seed
		strategies = append(strategies, struct {
			name string
			size func() int
		}{"random", func() int {
			rng := rand.New(rand.NewSource(seed))
			return 1 + rng.Intn(1500)
		}})
	}

	for _, s := range strategies {
		got, gotErr := snapshotDecoder(t, &chunkedInput{whole: src, size: s.size})
		if !sameError(gotErr, wantErr) || !sameEvents(got, want) {
			t.Fatalf("strategy %s diverged: %d events err=%v, want %d events err=%v",
				s.name, len(got), gotErr, len(want), wantErr)
		}
	}
}

// A truncated stream must surface the same EOF/UnexpectedEOF no matter where
// the chunk boundaries fall.
func TestDecoderTruncationErrorParity(t *testing.T) {
	src, err := os.ReadFile("testdata/gateway-capture.sse")
	if err != nil {
		t.Fatal(err)
	}
	for _, cut := range []int{1, 2, 3, 7, 50, 100, 1000, 4095, 4096, 4097, len(src) - 1} {
		body := src[:cut]
		_, wholeErr := snapshotDecoder(t, &chunkedInput{whole: body})
		for n := 1; n <= 8; n++ {
			n := n
			_, chunkErr := snapshotDecoder(t, &chunkedInput{
				whole: body,
				size:  func() int { return n },
			})
			if !sameError(chunkErr, wholeErr) {
				t.Fatalf("cut=%d chunk=%d: whole err=%v chunk err=%v", cut, n, wholeErr, chunkErr)
			}
		}
	}
}

// Events the caller keeps until the whole stream has been consumed (the
// gateway batches and holds them) must retain their original content. This is
// the regression test for data strings that aliased the decoder's reused
// buffer and were overwritten by later events.
func TestDecoderHeldEventsKeepContent(t *testing.T) {
	// Deterministic case: the second event is shorter, so the decoder appends
	// into the same backing array and overwrites the first event's bytes.
	firstPayload := strings.Repeat("A", 128)
	input := "data: " + firstPayload + "\n\ndata: BBBB\n\n"
	dec := NewDecoder(&chunkedInput{whole: []byte(input), size: func() int { return 7 }})

	first, err := dec.Decode()
	if err != nil {
		t.Fatalf("first event: %v", err)
	}
	held := first.Data()
	if held != firstPayload {
		t.Fatalf("first payload mismatch: %q", held)
	}
	if _, err := dec.Decode(); err != nil {
		t.Fatalf("second event: %v", err)
	}
	if held != firstPayload {
		t.Fatalf("held event's data was overwritten: got %q", held)
	}

	// Whole-capture case, mirroring how the gateway holds a batch of events.
	src, err := os.ReadFile("testdata/gateway-capture.sse")
	if err != nil {
		t.Fatal(err)
	}
	want, _ := snapshotDecoder(t, &chunkedInput{whole: src})

	dec = NewDecoder(&chunkedInput{whole: src, size: func() int { return 1460 }})
	var heldEvents []Event
	for {
		ev, err := dec.Decode()
		if err != nil {
			break
		}
		heldEvents = append(heldEvents, ev)
	}
	if len(heldEvents) != len(want) {
		t.Fatalf("held %d events, want %d", len(heldEvents), len(want))
	}
	for i, ev := range heldEvents {
		got := eventSnap{
			event:       ev.Event(),
			id:          ev.Id(),
			data:        ev.Data(),
			lastEventID: ev.(EventWithLastID).LastEventID(),
			retry:       ev.(*publication).Retry(),
		}
		if got != want[i] {
			t.Fatalf("held event %d changed after more decoding: got %+v want %+v", i, got, want[i])
		}
	}
}

// A hand-built stream exercising every field type must also decode
// identically regardless of framing. This covers retry (absent from the
// capture), multi-line data, comments, CRLF and the null-in-id rule.
func TestDecoderSyntheticFieldsFraming(t *testing.T) {
	doc := "" +
		": a comment\r\n" +
		"event: add\r\n" +
		"id: e1\r\n" +
		"retry: 2500\r\n" +
		"data: line one\r\n" +
		"data: line two\r\n" +
		"\r\n" +
		"id: bad\x00id\n" + // id is ignored, lastEventID stays e1
		"data: second\n" +
		"\n" +
		"id: e3\rdata: cr-only-terminated\r\r\n" +
		"event:\ndata:\n\n" + // empty event and empty data
		"data: trailing, no terminator"
	raw := []byte(doc)
	want, wantErr := snapshotDecoder(t, &chunkedInput{whole: raw})

	for n := 1; n <= 64; n++ {
		n := n
		got, gotErr := snapshotDecoder(t, &chunkedInput{whole: raw, size: func() int { return n }})
		if !sameError(gotErr, wantErr) || !sameEvents(got, want) {
			t.Fatalf("fixed chunk %d diverged: got %v (%v), want %v (%v)", n, got, gotErr, want, wantErr)
		}
	}
	for seed := int64(0); seed < 20; seed++ {
		seed := seed
		rng := rand.New(rand.NewSource(seed))
		got, gotErr := snapshotDecoder(t, &chunkedInput{
			whole: raw,
			size:  func() int { return 1 + rng.Intn(20) },
		})
		if !sameError(gotErr, wantErr) || !sameEvents(got, want) {
			t.Fatalf("random framing seed %d diverged", seed)
		}
	}
}

// frameReader replays the capture repeat times in frames of roughly 1460
// bytes, reusing no per-stream buffer, like a network connection.
type frameReader struct {
	src    []byte
	off    int
	repeat int
	rng    *rand.Rand
}

func (f *frameReader) Read(p []byte) (int, error) {
	if f.repeat == 0 {
		return 0, io.EOF
	}
	n := 1400 + f.rng.Intn(121) // ~1460 bytes per frame
	if n > len(p) {
		n = len(p)
	}
	if rest := len(f.src) - f.off; n > rest {
		n = rest
	}
	copy(p, f.src[f.off:f.off+n])
	f.off += n
	if f.off == len(f.src) {
		f.off = 0
		f.repeat--
	}
	return n, nil
}

// On a long stream delivered in ~1460-byte frames, retained heap must stay
// bounded by the longest line, not grow with stream length.
func TestDecoderRetainedHeapIsBounded(t *testing.T) {
	src, err := os.ReadFile("testdata/gateway-capture.sse")
	if err != nil {
		t.Fatal(err)
	}
	measure := func(repeat int) (int, uint64) {
		dec := NewDecoder(&frameReader{src: src, repeat: repeat, rng: rand.New(rand.NewSource(1))})
		var ms runtime.MemStats
		var peak uint64
		count := 0
		for {
			if _, err := dec.Decode(); err != nil {
				break
			}
			count++
			if count%4000 == 0 {
				runtime.GC()
				runtime.ReadMemStats(&ms)
				if ms.HeapAlloc > peak {
					peak = ms.HeapAlloc
				}
			}
		}
		runtime.GC()
		runtime.ReadMemStats(&ms)
		if ms.HeapAlloc > peak {
			peak = ms.HeapAlloc
		}
		return count, peak
	}

	shortEvents, shortPeak := measure(100)
	// 3106 repetitions of the 21,644-byte capture is roughly 64 MiB.
	longEvents, longPeak := measure(3106)

	if want := 100 * 48; shortEvents != want {
		t.Fatalf("short stream decoded %d events, want %d", shortEvents, want)
	}
	if want := 3106 * 48; longEvents != want {
		t.Fatalf("long stream decoded %d events, want %d", longEvents, want)
	}
	const limit = 4 << 20
	if longPeak > limit {
		t.Fatalf("long-stream retained heap %.2f MiB exceeds %.0f MiB",
			float64(longPeak)/(1<<20), float64(limit)/(1<<20))
	}
	// Decoding ten-times-as-much input must not grow the live heap.
	if longPeak > shortPeak*2 {
		t.Fatalf("heap grew with stream length: short %.3f MiB, long %.3f MiB",
			float64(shortPeak)/(1<<20), float64(longPeak)/(1<<20))
	}
	t.Logf("retained heap peak: short %.3f MiB, long %.3f MiB",
		float64(shortPeak)/(1<<20), float64(longPeak)/(1<<20))
}

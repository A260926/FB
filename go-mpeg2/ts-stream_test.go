package mpeg2

import (
	"bytes"
	"io"
	"os"
	"testing"
)

// oneByteReader returns at most one byte per Read, exercising every partial
// read and buffering branch.
type oneByteReader struct{ b []byte }

func (r *oneByteReader) Read(p []byte) (int, error) {
	if len(r.b) == 0 {
		return 0, io.EOF
	}
	if len(p) == 0 {
		return 0, nil
	}
	p[0] = r.b[0]
	r.b = r.b[1:]
	return 1, nil
}

// flakyReader returns short, variably sized reads and occasional empty results.
type flakyReader struct {
	b   []byte
	pos int
	n   int
}

func (r *flakyReader) Read(p []byte) (int, error) {
	if r.pos >= len(r.b) {
		return 0, io.EOF
	}
	r.n++
	chunk := (r.n % 7) + 1 // 1..7 bytes per call
	if chunk > len(p) {
		chunk = len(p)
	}
	if r.pos+chunk > len(r.b) {
		chunk = len(r.b) - r.pos
	}
	copy(p, r.b[r.pos:r.pos+chunk])
	r.pos += chunk
	return chunk, nil
}

func TestInputStreamingAndResync(t *testing.T) {
	raw, err := os.ReadFile("../testdata/field_capture.ts")
	if err != nil {
		t.Fatal(err)
	}
	// prepend non sync junk and truncate mid-packet at the end
	junk := []byte{0x00, 0x01, 0x02, 0xff, 0xaa, 0x55, 0x10}
	stream := append(append([]byte{}, junk...), raw...)
	stream = append(stream, 0x47, 0x10, 0x00) // partial trailing packet

	readers := map[string]io.Reader{
		"bytes":   bytes.NewReader(stream),
		"onebyte": &oneByteReader{b: stream},
		"flaky":   &flakyReader{b: stream},
	}
	for name, r := range readers {
		d := NewTSDemuxer()
		video, audio := 0, 0
		d.OnFrame = func(cid TS_STREAM_TYPE, _ []byte, _, _ uint64) {
			switch cid {
			case TS_STREAM_H264, TS_STREAM_H265:
				video++
			case TS_STREAM_AAC:
				audio++
			}
		}
		if err := d.Input(r); err != nil {
			t.Fatalf("%s: Input returned error on compliant stream: %v", name, err)
		}
		if video != 202 || audio != 349 {
			t.Fatalf("%s: counts video=%d audio=%d, want 202/349", name, video, audio)
		}
	}
}

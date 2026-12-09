// Copyright 2026 The Go Authors. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package webp

import (
	"bytes"
	"errors"
	"image"
	"io"
	"os"
	"runtime"
	"testing"
)

// riffVP8L wraps a VP8L payload (beginning at the 0x2f magic byte) in a
// self-consistent RIFF/WEBP container.
func riffVP8L(payload []byte) []byte {
	chunk := make([]byte, 0, 8+len(payload)+1)
	chunk = append(chunk, 'V', 'P', '8', 'L')
	chunk = append(chunk,
		byte(len(payload)), byte(len(payload)>>8),
		byte(len(payload)>>16), byte(len(payload)>>24))
	chunk = append(chunk, payload...)
	if len(payload)&1 == 1 {
		chunk = append(chunk, 0)
	}
	body := append([]byte("WEBP"), chunk...)
	out := make([]byte, 0, 8+len(body))
	out = append(out, 'R', 'I', 'F', 'F')
	out = append(out, byte(len(body)), byte(len(body)>>8),
		byte(len(body)>>16), byte(len(body)>>24))
	return append(out, body...)
}

// A download cut off mid-stream must surface as io.ErrUnexpectedEOF so the
// cache layer knows re-fetching may complete the image.
func TestTruncationReportsUnexpectedEOF(t *testing.T) {
	valid, err := os.ReadFile("../testdata/gopher-doc.8bpp.lossless.webp")
	if err != nil {
		t.Fatal(err)
	}
	for _, cut := range []int{12, 20, 21, 25, len(valid) / 2, len(valid) - 1} {
		if cut >= len(valid) {
			continue
		}
		if _, err := Decode(bytes.NewReader(valid[:cut])); !errors.Is(err, io.ErrUnexpectedEOF) {
			t.Errorf("cut=%d: got %v, want an error wrapping io.ErrUnexpectedEOF", cut, err)
		}
	}
}

// A complete container whose VP8L bitstream is simply too short to form the
// image is malformed content: it must fail with a non-nil error that is not
// io.ErrUnexpectedEOF, rather than be decoded or treated as re-fetchable.
func TestCompleteShortBitstreamIsNotUnexpectedEOF(t *testing.T) {
	// Valid 5-byte VP8L header claiming 16383x16383, followed by no data.
	payload := []byte{0x2f}
	const w1, h1 = uint32(16382), uint32(16382)
	bits := uint32(0x2f) | w1<<8 | (h1&0x3f)<<22
	payload = append(payload,
		byte(bits>>8), byte(bits>>16), byte(bits>>24)|byte(h1>>6), byte(h1>>14))
	data := riffVP8L(payload)

	if _, err := Decode(bytes.NewReader(data)); err == nil {
		t.Fatal("got nil error, want non-nil")
	} else if errors.Is(err, io.ErrUnexpectedEOF) {
		t.Fatalf("got io.ErrUnexpectedEOF for a complete container; want a structural error: %v", err)
	}
}

// A dimension-only header with almost no data must be rejected without
// allocating the claimed pixel buffer (the original OOM allocated ~252 MiB).
func TestHugeDimensionsAreBounded(t *testing.T) {
	payload := make([]byte, 102)
	payload[0] = 0x2f
	const w1, h1 = uint32(8999), uint32(6999)
	bits := uint32(0x2f) | w1<<8 | (h1&0x3f)<<22
	payload[1] = byte(bits >> 8)
	payload[2] = byte(bits >> 16)
	payload[3] = byte(bits>>24) | byte(h1>>6)
	payload[4] = byte(h1 >> 14)
	data := riffVP8L(payload)

	runtime.GC()
	var before, after runtime.MemStats
	runtime.ReadMemStats(&before)
	img, err := Decode(bytes.NewReader(data))
	runtime.ReadMemStats(&after)
	if err == nil {
		t.Fatalf("decoded a %v image from a header-only file", img.Bounds())
	}
	if errors.Is(err, io.ErrUnexpectedEOF) {
		t.Fatalf("got io.ErrUnexpectedEOF for a complete container; want a structural error: %v", err)
	}
	// The limiter keeps this far below the 4 MiB + 64*size policy cap; leave
	// generous headroom for unrelated runtime allocations in the measurement.
	const hardCap = 8 << 20
	if got := after.TotalAlloc - before.TotalAlloc; got > hardCap {
		t.Fatalf("allocated %d bytes, want at most %d", got, hardCap)
	}
}

// Random garbage must never panic, in either Decode or DecodeConfig.
func TestGarbageDoesNotPanic(t *testing.T) {
	inputs := [][]byte{
		nil,
		{},
		[]byte("RIFF"),
		[]byte("RIFF\x00\x00\x00\x00WEBP"),
		[]byte("not a webp"),
		bytes.Repeat([]byte{0xff}, 512),
	}
	for i := range inputs {
		func() {
			defer func() {
				if r := recover(); r != nil {
					t.Errorf("input %d panicked: %v", i, r)
				}
			}()
			Decode(bytes.NewReader(inputs[i]))
			DecodeConfig(bytes.NewReader(inputs[i]))
		}()
	}
}

// DecodeConfig on a truncated file must still report io.ErrUnexpectedEOF.
func TestDecodeConfigTruncation(t *testing.T) {
	valid, err := os.ReadFile("../testdata/gopher-doc.8bpp.lossless.webp")
	if err != nil {
		t.Fatal(err)
	}
	if _, err := DecodeConfig(bytes.NewReader(valid[:21])); !errors.Is(err, io.ErrUnexpectedEOF) {
		t.Errorf("got %v, want io.ErrUnexpectedEOF", err)
	}
}

// Sanity check that the test helper produces a decodable container.
func TestRiffVP8LHelper(t *testing.T) {
	valid, err := os.ReadFile("../testdata/gopher-doc.1bpp.lossless.webp")
	if err != nil {
		t.Fatal(err)
	}
	img, err := Decode(bytes.NewReader(riffVP8L(valid[20:])))
	if err != nil {
		t.Fatalf("re-wrapped image failed to decode: %v", err)
	}
	if got := img.Bounds(); got != image.Rect(0, 0, 75, 100) {
		t.Fatalf("bounds=%v, want 75x100", got)
	}
}

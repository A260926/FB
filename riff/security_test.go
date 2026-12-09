// Copyright 2026 The Go Authors. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package riff

import (
	"bytes"
	"errors"
	"io"
	"testing"
)

// A truncated stream's sentinel errors must wrap io.ErrUnexpectedEOF so that
// callers can distinguish a cut-off download (re-fetchable) from malformed
// content using errors.Is.
func TestSentinelErrorsWrapUnexpectedEOF(t *testing.T) {
	for _, err := range []error{
		errMissingPaddingByte,
		errMissingRIFFChunkHeader,
		errShortChunkData,
		errShortChunkHeader,
	} {
		if !errors.Is(err, io.ErrUnexpectedEOF) {
			t.Errorf("%v does not wrap io.ErrUnexpectedEOF", err)
		}
	}
}

// A non-RIFF signature is structurally invalid, not a truncation.
func TestBadSignatureIsNotUnexpectedEOF(t *testing.T) {
	// Eight bytes (a full header) with a non-RIFF signature.
	_, _, err := NewReader(bytes.NewReader([]byte("JPEG\xff\xd8\xff\xff")))
	if err == nil {
		t.Fatal("got nil error, want non-nil")
	}
	if errors.Is(err, io.ErrUnexpectedEOF) {
		t.Fatalf("bad signature wrapped io.ErrUnexpectedEOF: %v", err)
	}
}

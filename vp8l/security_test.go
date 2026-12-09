// Copyright 2026 The Go Authors. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package vp8l

import (
	"errors"
	"testing"
)

func TestCheckCompleteCode(t *testing.T) {
	cases := []struct {
		name string
		cl   []uint32
		ok   bool
	}{
		// A single code length of zero is the special one-symbol case and is
		// not expected to pass the multi-symbol completeness check.
		{"two length-1 symbols", []uint32{1, 1}, true},
		{"four length-2 symbols", []uint32{2, 2, 2, 2}, true},
		{"canonical mixed lengths", []uint32{1, 2, 3, 3}, true},
		{"over-subscribed three length-1", []uint32{1, 1, 1}, false},
		{"under-complete one length-2", []uint32{2}, false},
		{"under-complete three length-2", []uint32{2, 2, 2}, false},
		{"all zero", []uint32{0, 0, 0}, false},
		{"code too long", []uint32{16, 16}, false},
	}
	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			err := checkCompleteCode(tc.cl)
			if tc.ok && err != nil {
				t.Fatalf("got %v, want nil", err)
			}
			if !tc.ok && err == nil {
				t.Fatal("got nil, want an error")
			}
		})
	}
}

// Building a real tree from malformed lengths must fail, while the trivial
// one-symbol tree that the format uses for solid images still succeeds.
func TestBuildRejectsIncompleteCode(t *testing.T) {
	limit := &allocLimit{remaining: 1 << 20}
	if err := (&hTree{}).build(limit, []uint32{1, 1, 1}); err == nil {
		t.Fatal("over-subscribed code was accepted")
	}
	if err := (&hTree{}).build(limit, []uint32{2, 2, 2}); err == nil {
		t.Fatal("under-complete code was accepted")
	}
	// One symbol with code length zero remains valid.
	if err := (&hTree{}).build(limit, []uint32{0, 0, 5, 0}); err != nil {
		t.Fatalf("trivial one-symbol tree rejected: %v", err)
	}
}

// The limiter must reject an allocation beyond its budget without panicking.
func TestAllocLimit(t *testing.T) {
	l := &allocLimit{remaining: 64}
	if err := l.take(64); err != nil {
		t.Fatalf("take(64) on budget of 64: %v", err)
	}
	if err := l.take(1); !errors.Is(err, errTooLarge) {
		t.Fatalf("got %v, want errTooLarge", err)
	}
	if _, err := l.makeBytes(10, 10); !errors.Is(err, errTooLarge) {
		t.Fatalf("got %v, want errTooLarge", err)
	}
	// Negative sizes are always rejected.
	if err := l.take(-1); !errors.Is(err, errTooLarge) {
		t.Fatalf("got %v, want errTooLarge", err)
	}
}

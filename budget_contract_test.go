// Copyright 2026 Ulrich Kunitz. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package xz_test

import (
	"bytes"
	"errors"
	"io"
	"math"
	"os"
	"testing"

	"github.com/ulikunitz/xz"
	"github.com/ulikunitz/xz/devcheck/fixture"
	"github.com/ulikunitz/xz/lzma"
	"github.com/ulikunitz/xz/task_support/taskcheck"
)

// asBudget extracts a *lzma.BudgetError through errors.As and records
// whether the extraction worked.
func asBudget(c *taskcheck.C, err error) *lzma.BudgetError {
	var b *lzma.BudgetError
	c.Check(errors.As(err, &b), "errors.As(%v, *lzma.BudgetError)", err)
	return b
}

// checkBudget asserts the full contents of a budget error.
func checkBudget(c *taskcheck.C, err error, resource string, limit, used, requested uint64) {
	b := asBudget(c, err)
	if b == nil {
		return
	}
	c.Check(b.Resource == resource, "Resource = %q, want %q", b.Resource, resource)
	c.Check(b.Limit == limit, "Limit = %d, want %d", b.Limit, limit)
	c.Check(b.Used == used, "Used = %d, want %d", b.Used, used)
	c.Check(b.Requested == requested, "Requested = %d, want %d", b.Requested, requested)
	c.Check(b.Error() != "", "BudgetError.Error() returned an empty string")
}

// readAllSized drains r through a buffer of the given size, returning
// the decoded prefix and the terminal error (io.EOF becomes nil).
func readAllSized(r io.Reader, size int) (out []byte, err error) {
	var buf bytes.Buffer
	p := make([]byte, size)
	for {
		n, e := r.Read(p)
		buf.Write(p[:n])
		if e != nil {
			if e == io.EOF {
				return buf.Bytes(), nil
			}
			return buf.Bytes(), e
		}
	}
}

// stickyReads repeats Reads after the terminal error and checks that
// the same error object and zero bytes come back without consuming any
// further underlying input.
func stickyReads(c *taskcheck.C, r io.Reader, src *fixture.CountingReader, err error) {
	before := src.Bytes
	for i := 0; i < 3; i++ {
		n, e := r.Read(make([]byte, 7))
		c.Check(n == 0, "sticky Read %d returned %d bytes, want 0", i, n)
		c.Check(e == err, "sticky Read %d returned %v, want the same error object %v", i, e, err)
		c.Check(src.Bytes == before, "sticky Read %d consumed input: %d -> %d", i, before, src.Bytes)
	}
}

// TestAdmissionRaw covers chunk admission on bare LZMA2 streams:
// exact inclusive limits, output and chunk rejections, compressed and
// uncompressed chunks, dictionary resets, short input reads, sticky
// rejections, independent ledgers and unlimited compatibility.
func TestAdmissionRaw(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		raw := fixture.PlainRaw("ABCDEFGH", "IJKLMNOP")

		// Output budget: the second 8-byte chunk is rejected whole,
		// the accepted prefix is preserved even with 1-byte reads.
		src := &fixture.CountingReader{Reader: fixture.ShortReader{Reader: bytes.NewReader(raw), Max: 1}}
		r, err := (lzma.Reader2Config{DictCap: 4096, MaxOutputSize: 8}).NewReader2(src)
		c.Check(err == nil, "raw output-budget constructor error: %v", err)
		p, err := readAllSized(r, 1)
		c.Check(string(p) == "ABCDEFGH", "raw output prefix = %q, want ABCDEFGH", p)
		checkBudget(c, err, "output", 8, 8, 8)
		// Only the two 3-byte uncompressed headers precede the
		// rejected payload; no payload byte was consumed.
		c.Check(src.Bytes == 14, "input consumed = %d, want 14 (headers only)", src.Bytes)
		stickyReads(c, r, src, err)

		// Chunk budget: one slot used, the second chunk requests 1.
		src = &fixture.CountingReader{Reader: bytes.NewReader(raw)}
		r, err = (lzma.Reader2Config{DictCap: 4096, MaxChunks: 1}).NewReader2(src)
		c.Check(err == nil, "raw chunk-budget constructor error: %v", err)
		p, err = io.ReadAll(r)
		c.Check(string(p) == "ABCDEFGH", "raw chunk prefix = %q, want ABCDEFGH", p)
		checkBudget(c, err, "chunks", 1, 1, 1)
		stickyReads(c, r, src, err)

		// Exact, inclusive limits; the EOS chunk is not billed, so
		// MaxChunks of 2 covers the two data chunks.
		r, err = (lzma.Reader2Config{DictCap: 4096, MaxOutputSize: 16, MaxChunks: 2}.NewReader2(bytes.NewReader(raw)))
		c.Check(err == nil, "raw exact constructor error: %v", err)
		p, err = io.ReadAll(r)
		c.Check(err == nil, "raw exact decode error: %v", err)
		c.Check(string(p) == "ABCDEFGHIJKLMNOP", "raw exact output = %q", p)
		c.Check(r.EOS(), "raw exact stream did not reach EOS")

		// A single chunk may use its limit exactly.
		single := fixture.PlainRaw("ABCDEFGH")
		r, err = (lzma.Reader2Config{DictCap: 4096, MaxOutputSize: 8, MaxChunks: 1}.NewReader2(bytes.NewReader(single)))
		c.Check(err == nil, "single-chunk constructor error: %v", err)
		p, err = io.ReadAll(r)
		c.Check(err == nil && string(p) == "ABCDEFGH", "exact-limit chunk rejected: %q, %v", p, err)

		// When both dimensions overflow, output is reported first.
		r, err = (lzma.Reader2Config{DictCap: 4096, MaxOutputSize: 8, MaxChunks: 1}.NewReader2(bytes.NewReader(raw)))
		c.Check(err == nil, "dual-limit constructor error: %v", err)
		p, err = io.ReadAll(r)
		c.Check(string(p) == "ABCDEFGH", "dual-limit prefix = %q", p)
		checkBudget(c, err, "output", 8, 8, 8)

		// The output dimension still has room (both chunks would use
		// the 16-byte limit exactly) but the chunk dimension is
		// exhausted: the chunks error must win, proving the output
		// preference only applies when output actually overflows.
		r, err = (lzma.Reader2Config{DictCap: 4096, MaxOutputSize: 16, MaxChunks: 1}.NewReader2(bytes.NewReader(raw)))
		c.Check(err == nil, "chunks-wins constructor error: %v", err)
		p, err = io.ReadAll(r)
		c.Check(string(p) == "ABCDEFGH", "chunks-wins prefix = %q", p)
		checkBudget(c, err, "chunks", 1, 1, 1)

		// A highly compressed first chunk is rejected at the first
		// Read: no decoder payload consumption and no leaked bytes.
		compressed := fixture.CompressedRaw(bytes.Repeat([]byte("Q"), 262144))
		header, declared := fixture.FirstDeclaration(compressed)
		c.Check(declared == 262144, "declared size = %d, want 262144", declared)
		src = &fixture.CountingReader{Reader: bytes.NewReader(compressed)}
		limited, err := (lzma.Reader2Config{DictCap: 4096, MaxOutputSize: 1024}.NewReader2(src))
		c.Check(err == nil && limited != nil, "compressed constructor must defer rejection to Read")
		p, err = io.ReadAll(limited)
		c.Check(len(p) == 0, "rejected compressed chunk leaked %d bytes", len(p))
		checkBudget(c, err, "output", 1024, 0, uint64(declared))
		c.Check(src.Bytes == header, "compressed payload consumed: %d bytes, want header %d", src.Bytes, header)
		stickyReads(c, limited, src, err)

		// A later dictionary reset (cLRND) does not refresh the
		// allowance: mixed compressed chunks share one ledger.
		one := fixture.CompressedRaw(bytes.Repeat([]byte("A"), 1024))
		two := fixture.CompressedRaw(bytes.Repeat([]byte("B"), 1024))
		mixed := append(append([]byte{}, one[:len(one)-1]...), two...)
		reset, err := (lzma.Reader2Config{DictCap: 4096, MaxOutputSize: 1024}.NewReader2(bytes.NewReader(mixed)))
		c.Check(err == nil, "reset-stream constructor error: %v", err)
		p, err = io.ReadAll(reset)
		c.Check(bytes.Equal(p, bytes.Repeat([]byte("A"), 1024)), "reset prefix = %d A bytes, want 1024", len(p))
		checkBudget(c, err, "output", 1024, 1024, 1024)

		// Readers built from the same configuration keep independent
		// ledgers: each reaches the same rejection on its own.
		cfg := lzma.Reader2Config{DictCap: 4096, MaxOutputSize: 8}
		for i := 0; i < 2; i++ {
			ind, ierr := cfg.NewReader2(bytes.NewReader(raw))
			c.Check(ierr == nil, "independent constructor %d error: %v", i, ierr)
			ip, ierr := io.ReadAll(ind)
			c.Check(string(ip) == "ABCDEFGH", "independent reader %d prefix = %q", i, ip)
			checkBudget(c, ierr, "output", 8, 8, 8)
		}

		// Without a budget the historical behavior is unchanged.
		plain, err := (lzma.Reader2Config{DictCap: 4096}.NewReader2(bytes.NewReader(raw)))
		c.Check(err == nil, "unlimited constructor error: %v", err)
		p, err = io.ReadAll(plain)
		c.Check(err == nil && string(p) == "ABCDEFGHIJKLMNOP", "unlimited decode = %q, %v", p, err)
	})
}

// TestAdmissionContainers covers the xz container: one ledger shared
// across blocks, padded streams and Check/Index/footer framing, exact
// inclusive limits, sticky rejections, independent readers and
// SingleStream compatibility.
func TestAdmissionContainers(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		a, b := []byte("ABCDEFGH"), []byte("IJKLMNOP")
		blocked := fixture.Container(append(append([]byte{}, a...), b...), 8)
		joined := fixture.JoinStreams(fixture.Container(a, 0), fixture.Container(b, 0))

		for _, data := range [][]byte{blocked, joined} {
			// Exact limits decode the full content and still verify
			// Check, Index and footer through 1-byte reads.
			exact, err := (xz.ReaderConfig{DictCap: 4096, MaxOutputSize: 16, MaxChunks: 2}.NewReader(
				fixture.ShortReader{Reader: bytes.NewReader(data), Max: 1}))
			c.Check(err == nil, "exact xz constructor error: %v", err)
			p, err := readAllSized(exact, 1)
			c.Check(err == nil, "exact xz integrity error: %v", err)
			c.Check(string(p) == "ABCDEFGHIJKLMNOP", "exact xz output = %q", p)

			// Output limit: blocks, streams and padding share the
			// ledger, so the second 8-byte chunk is refused.
			src := &fixture.CountingReader{Reader: bytes.NewReader(data)}
			r, err := (xz.ReaderConfig{DictCap: 4096, MaxOutputSize: 8}.NewReader(src))
			c.Check(err == nil, "xz output constructor error: %v", err)
			p, err = io.ReadAll(r)
			c.Check(string(p) == "ABCDEFGH", "xz output prefix = %q, want ABCDEFGH", p)
			checkBudget(c, err, "output", 8, 8, 8)
			stickyReads(c, r, src, err)

			// Chunk limit across the same container shapes.
			src = &fixture.CountingReader{Reader: fixture.ShortReader{Reader: bytes.NewReader(data), Max: 1}}
			r, err = (xz.ReaderConfig{DictCap: 4096, MaxChunks: 1}.NewReader(src))
			c.Check(err == nil, "xz chunk constructor error: %v", err)
			p, err = readAllSized(r, 3)
			c.Check(string(p) == "ABCDEFGH", "xz chunk prefix = %q, want ABCDEFGH", p)
			checkBudget(c, err, "chunks", 1, 1, 1)
			stickyReads(c, r, src, err)
		}

		// Three padded streams share one ledger: the third stream is
		// refused mid-way with the cumulative usage intact.
		third := []byte("QRSTUVWX")
		triple := fixture.JoinStreams(
			fixture.Container(a, 0),
			fixture.Container(b, 0),
			fixture.Container(third, 0))
		r, err := (xz.ReaderConfig{DictCap: 4096, MaxOutputSize: 20}.NewReader(bytes.NewReader(triple)))
		c.Check(err == nil, "three-stream constructor error: %v", err)
		p, err := io.ReadAll(r)
		c.Check(string(p) == "ABCDEFGHIJKLMNOP", "three-stream prefix = %q", p)
		checkBudget(c, err, "output", 20, 16, 8)

		// Reusing one configuration creates independent readers.
		cfg := xz.ReaderConfig{DictCap: 4096, MaxOutputSize: 8, MaxChunks: 1}
		valid := fixture.Container(a, 0)
		for i := 0; i < 2; i++ {
			ind, ierr := cfg.NewReader(bytes.NewReader(valid))
			c.Check(ierr == nil, "independent xz constructor %d error: %v", i, ierr)
			ip, ierr := io.ReadAll(ind)
			c.Check(ierr == nil && bytes.Equal(ip, a), "independent xz reader %d = %q, %v", i, ip, ierr)
		}

		// SingleStream keeps its meaning with a budget set.
		single, err := (xz.ReaderConfig{DictCap: 4096, MaxOutputSize: 16, MaxChunks: 2, SingleStream: true}.NewReader(
			bytes.NewReader(valid)))
		c.Check(err == nil, "single-stream constructor error: %v", err)
		p, err = io.ReadAll(single)
		c.Check(err == nil && bytes.Equal(p, a), "single-stream decode = %q, %v", p, err)

		// No budget: historical multi-stream compatibility.
		plain, err := (xz.ReaderConfig{DictCap: 4096}.NewReader(bytes.NewReader(joined)))
		c.Check(err == nil, "unlimited xz constructor error: %v", err)
		p, err = io.ReadAll(plain)
		c.Check(err == nil && string(p) == "ABCDEFGHIJKLMNOP", "unlimited xz decode = %q, %v", p, err)

		// A budget error from the xz entry is extractable via
		// errors.As exactly like the raw entry.
		src := &fixture.CountingReader{Reader: bytes.NewReader(joined)}
		r, err = (xz.ReaderConfig{DictCap: 4096, MaxOutputSize: 8}.NewReader(src))
		c.Check(err == nil, "errors.As xz constructor error: %v", err)
		_, err = io.ReadAll(r)
		asBudget(c, err)
		stickyReads(c, r, src, err)
	})
}

// TestAdmissionFailures combines the budget with the existing validity
// and integrity checks: illegal headers and states win over the budget,
// truncation and checksum failures keep their original errors, the
// constructor staging is preserved, failed reservations debit nothing
// and rejections stay sticky through 1-byte reads and short inputs.
func TestAdmissionFailures(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		notBudget := func(err error, label string) {
			c.Check(err != nil, "%s: expected an error, got nil", label)
			var b *lzma.BudgetError
			c.Check(!errors.As(err, &b), "%s: error %v must not be a BudgetError", label, err)
		}

		// Illegal first chunk state (cU in the start state) is
		// reported before any budget comparison.
		invalid := fixture.PlainRaw("ABCDEFGH")
		invalid[0] = 2
		bad, err := (lzma.Reader2Config{DictCap: 4096, MaxOutputSize: 1}.NewReader2(bytes.NewReader(invalid)))
		c.Check(err == nil, "illegal-state constructor error: %v", err)
		_, err = io.ReadAll(bad)
		notBudget(err, "illegal initial chunk state")

		// An unsupported chunk header byte precedes the budget too.
		bad, err = (lzma.Reader2Config{DictCap: 4096, MaxOutputSize: 1}.NewReader2(bytes.NewReader([]byte{3})))
		c.Check(err == nil, "bad-header constructor error: %v", err)
		_, err = io.ReadAll(bad)
		notBudget(err, "unsupported chunk header byte")

		// Truncated chunk payload: short read, not a budget result.
		full := fixture.PlainRaw("ABCDEFGH", "IJKLMNOP")
		cut := full[:3+4]
		bad, err = (lzma.Reader2Config{DictCap: 4096, MaxOutputSize: 1024, MaxChunks: 10}.NewReader2(bytes.NewReader(cut)))
		c.Check(err == nil, "truncated-payload constructor error: %v", err)
		p, err := io.ReadAll(bad)
		c.Check(string(p) == "ABCD", "truncated prefix = %q, want ABCD", p)
		notBudget(err, "truncated chunk payload")

		// A header cut mid-byte is an unexpected EOF.
		bad, err = (lzma.Reader2Config{DictCap: 4096, MaxOutputSize: 1024}.NewReader2(bytes.NewReader(full[:2])))
		c.Check(err == nil, "truncated-header constructor error: %v", err)
		_, err = io.ReadAll(bad)
		notBudget(err, "truncated chunk header")

		// The historical LC+LP failure still wins with a huge budget.
		f, ferr := os.Open("testdata/bad_lc_lp.lzma2")
		c.Check(ferr == nil, "open bad_lc_lp.lzma2: %v", ferr)
		if ferr == nil {
			lr, lerr := (lzma.Reader2Config{DictCap: 4096, MaxOutputSize: 1 << 30, MaxChunks: 1 << 20}.NewReader2(f))
			c.Check(lerr == nil, "bad-lclp constructor error: %v", lerr)
			_, lerr = io.ReadAll(lr)
			notBudget(lerr, "invalid LC+LP properties")
			c.Check(f.Close() == nil, "close bad_lc_lp fixture")
		}

		// Checksum/footer corruption with a sufficient budget keeps
		// its integrity error instead of masquerading as a budget
		// error.
		valid := fixture.Container([]byte("ABCDEFGH"), 0)
		broken := append([]byte{}, valid...)
		broken[len(broken)-1] ^= 1
		xr, err := (xz.ReaderConfig{DictCap: 4096, MaxOutputSize: 16, MaxChunks: 2}.NewReader(bytes.NewReader(broken)))
		c.Check(err == nil, "corrupt-container constructor error: %v", err)
		_, err = io.ReadAll(xr)
		notBudget(err, "corrupted xz checksum/footer")

		// A truncated container is an integrity/short-read failure.
		xr, err = (xz.ReaderConfig{DictCap: 4096, MaxOutputSize: 16, MaxChunks: 2}.NewReader(
			bytes.NewReader(valid[:len(valid)-6])))
		c.Check(err == nil, "truncated-container constructor error: %v", err)
		_, err = io.ReadAll(xr)
		notBudget(err, "truncated xz container")

		// Raw staging: the constructor succeeds, the first Read
		// rejects the oversized compressed chunk.
		compressed := fixture.CompressedRaw(bytes.Repeat([]byte("Q"), 262144))
		_, declared := fixture.FirstDeclaration(compressed)
		limited, err := (lzma.Reader2Config{DictCap: 4096, MaxOutputSize: 1024}.NewReader2(bytes.NewReader(compressed)))
		c.Check(err == nil, "raw staging constructor must not fail: %v", err)
		n, err := limited.Read(make([]byte, 1))
		c.Check(n == 0, "first raw Read returned %d bytes, want 0", n)
		checkBudget(c, err, "output", 1024, 0, uint64(declared))

		// xz staging: the outer stream header is still read first.
		joined := fixture.JoinStreams(fixture.Container([]byte("ABCDEFGH"), 0),
			fixture.Container([]byte("IJKLMNOP"), 0))
		src := &fixture.CountingReader{Reader: bytes.NewReader(joined)}
		xr, err = (xz.ReaderConfig{DictCap: 4096, MaxOutputSize: 8}.NewReader(src))
		c.Check(err == nil, "xz staging constructor must read the outer header only: %v", err)
		c.Check(src.Bytes >= xz.HeaderLen, "xz constructor did not consume the %d-byte stream header (%d)",
			xz.HeaderLen, src.Bytes)
		p, err = readAllSized(xr, 1)
		c.Check(string(p) == "ABCDEFGH", "xz staging prefix = %q", p)
		checkBudget(c, err, "output", 8, 8, 8)
		stickyReads(c, xr, src, err)

		// A failed reservation debits nothing: a fresh reader with
		// the same dual-limit configuration fails identically, while
		// a chunks-only configuration still shows the slot was free.
		raw := fixture.PlainRaw("ABCDEFGH", "IJKLMNOP")
		cfg := lzma.Reader2Config{DictCap: 4096, MaxOutputSize: 8, MaxChunks: 1}
		for i := 0; i < 2; i++ {
			r, rerr := cfg.NewReader2(bytes.NewReader(raw))
			c.Check(rerr == nil, "dual-limit constructor %d error: %v", i, rerr)
			rp, rerr := io.ReadAll(r)
			c.Check(string(rp) == "ABCDEFGH", "dual-limit reader %d prefix = %q", i, rp)
			checkBudget(c, rerr, "output", 8, 8, 8)
		}
		chunkOnly, err := (lzma.Reader2Config{DictCap: 4096, MaxChunks: 1}.NewReader2(bytes.NewReader(raw)))
		c.Check(err == nil, "chunks-only constructor error: %v", err)
		p, err = io.ReadAll(chunkOnly)
		c.Check(string(p) == "ABCDEFGH", "chunks-only prefix = %q", p)
		checkBudget(c, err, "chunks", 1, 1, 1)

		// Maxuint64 limits must not trip overflow arithmetic.
		huge, err := (lzma.Reader2Config{DictCap: 4096, MaxOutputSize: math.MaxUint64, MaxChunks: math.MaxUint64}.NewReader2(
			bytes.NewReader(raw)))
		c.Check(err == nil, "maxuint64 constructor error: %v", err)
		p, err = io.ReadAll(huge)
		c.Check(err == nil && string(p) == "ABCDEFGHIJKLMNOP", "maxuint64 decode = %q, %v", p, err)

		// 1-byte output buffer and 1-byte input reads: the rejection
		// position and accepted content do not move.
		src2 := &fixture.CountingReader{Reader: fixture.ShortReader{Reader: bytes.NewReader(raw), Max: 1}}
		tiny, err := (lzma.Reader2Config{DictCap: 4096, MaxOutputSize: 8}.NewReader2(src2))
		c.Check(err == nil, "tiny-buffer constructor error: %v", err)
		p, err = readAllSized(tiny, 1)
		c.Check(string(p) == "ABCDEFGH", "tiny-buffer prefix = %q, want ABCDEFGH", p)
		checkBudget(c, err, "output", 8, 8, 8)
		stickyReads(c, tiny, src2, err)
	})
}

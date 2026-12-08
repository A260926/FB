package lz4block

import (
	"bytes"
	"fmt"
	"math/rand"
	"testing"
)

// The tests in this file check boundary conditions and hostile inputs. Every
// decode runs against both decodeBlock (assembly where available) and
// decodeBlockGo, which must agree.

var testDecoders = []struct {
	name string
	fn   func(dst, src, dict []byte) int
}{
	{"decodeBlock", decodeBlock},
	{"decodeBlockGo", decodeBlockGo},
}

const guardByte = 0xA5

// guardedDecode decodes src into a buffer of dstLen bytes followed by guard
// bytes, and fails if the decoder writes past dstLen or returns more than it.
func guardedDecode(t testing.TB, fn func(dst, src, dict []byte) int, src, dict []byte, dstLen int) ([]byte, int) {
	t.Helper()
	const guard = 64
	buf := make([]byte, dstLen+guard)
	for i := range buf {
		buf[i] = guardByte
	}
	n := fn(buf[:dstLen], src, dict)
	if n > dstLen {
		t.Fatalf("decoder returned %d for a %d byte destination", n, dstLen)
	}
	for i := dstLen; i < len(buf); i++ {
		if buf[i] != guardByte {
			t.Fatalf("guard byte %d overwritten (n=%d)", i-dstLen, n)
		}
	}
	if n < 0 {
		return nil, n
	}
	return buf[:n], n
}

// appendLenExt appends the LSIC extension bytes for a length whose 4-bit
// token field is saturated at 15.
func appendLenExt(b []byte, n int) []byte {
	for ; n >= 255; n -= 255 {
		b = append(b, 255)
	}
	return append(b, byte(n))
}

// appendSeq appends one LZ4 sequence. mlen == 0 means a final, literals only
// sequence.
func appendSeq(b, lits []byte, off, mlen int) []byte {
	var tok byte
	ln := len(lits)
	if ln >= 15 {
		tok = 0xF0
	} else {
		tok = byte(ln) << 4
	}
	ml := mlen - minMatch
	if mlen > 0 {
		if ml >= 15 {
			tok |= 0x0F
		} else {
			tok |= byte(ml)
		}
	}
	b = append(b, tok)
	if ln >= 15 {
		b = appendLenExt(b, ln-15)
	}
	b = append(b, lits...)
	if mlen == 0 {
		return b
	}
	b = append(b, byte(off), byte(off>>8))
	if ml >= 15 {
		b = appendLenExt(b, ml-15)
	}
	return b
}

// refDecodeSeq is what appendSeq's sequence decodes to, given the output so far
// and the dictionary; ok is false if the offset is out of range.
func refDecodeSeq(out, dict, lits []byte, off, mlen int) (_ []byte, ok bool) {
	out = append(out, lits...)
	if mlen == 0 {
		return out, true
	}
	if off == 0 || off > len(out)+len(dict) {
		return nil, false
	}
	for range mlen {
		pos := len(dict) + len(out) - off
		if pos < len(dict) {
			out = append(out, dict[pos])
		} else {
			out = append(out, out[pos-len(dict)])
		}
	}
	return out, true
}

func testPattern(n int, seed byte) []byte {
	b := make([]byte, n)
	for i := range b {
		b[i] = byte(i*7) ^ seed
	}
	return b
}

func compressionInputs() map[string][]byte {
	rnd := rand.New(rand.NewSource(1))
	random := func(n int) []byte {
		b := make([]byte, n)
		rnd.Read(b)
		return b
	}
	text := bytes.Repeat([]byte("the quick brown fox jumps over the lazy dog. "), 2000)
	in := map[string][]byte{
		"empty":        {},
		"text64K":      text[:1<<16],
		"text64K+1":    text[:1<<16+1],
		"random1K":     random(1024),
		"random64K":    random(1 << 16),
		"zeros64K":     make([]byte, 1<<16),
		"zeros64K+100": make([]byte, 1<<16+100),
		"mixed":        append(append(random(3000), make([]byte, 3000)...), random(3000)...),
	}
	// Sizes around mfLimit and minMatch, where the compressors switch to
	// emitting only literals.
	for _, n := range []int{1, 2, 3, 4, 5, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20} {
		in[fmt.Sprint("zeros", n)] = make([]byte, n)
		in[fmt.Sprint("random", n)] = random(n)
	}
	return in
}

// Compressors must not panic or overrun dst whatever its size, must always
// succeed with CompressBlockBound, and must produce decodable output.
func TestCompressBlockDstBoundaries(t *testing.T) {
	dict := []byte("the quick brown fox jumps over the lazy dog 0123456789")
	compressors := []struct {
		name string
		fn   func(src, dst []byte) (int, error)
		dict []byte
	}{
		{"fast", CompressBlock, nil},
		{"fast+dict", func(src, dst []byte) (int, error) { return CompressBlockWithDict(src, dst, dict) }, dict},
		{"hc1", func(src, dst []byte) (int, error) { return CompressBlockHC(src, dst, 1<<9) }, nil},
		{"hc9", func(src, dst []byte) (int, error) { return CompressBlockHC(src, dst, 1<<17) }, nil},
		{"hc0", func(src, dst []byte) (int, error) { return CompressBlockHC(src, dst, 0) }, nil},
	}
	for name, src := range compressionInputs() {
		for _, c := range compressors {
			bound := CompressBlockBound(len(src))
			full := make([]byte, bound)
			fn, err := c.fn(src, full)
			if err != nil || fn <= 0 {
				t.Fatalf("%s %s: with CompressBlockBound got n=%d err=%v", c.name, name, fn, err)
			}
			for _, dstLen := range []int{0, 1, fn - 1, fn, fn + 1, len(src) - 1, len(src), len(src) + 1, bound - 1, bound} {
				if dstLen < 0 || dstLen > bound {
					continue
				}
				buf := make([]byte, dstLen+64)
				for i := range buf {
					buf[i] = guardByte
				}
				n, err := c.fn(src, buf[:dstLen])
				for i := dstLen; i < len(buf); i++ {
					if buf[i] != guardByte {
						t.Fatalf("%s %s dst=%d: wrote past dst", c.name, name, dstLen)
					}
				}
				if n < 0 || n > dstLen {
					t.Fatalf("%s %s dst=%d: n=%d out of range", c.name, name, dstLen, n)
				}
				if dstLen == bound && (err != nil || n == 0) {
					t.Fatalf("%s %s dst=bound: n=%d err=%v", c.name, name, n, err)
				}
				if err != nil || n == 0 {
					continue
				}
				dec := make([]byte, len(src))
				dn, err := UncompressBlock(buf[:n], dec, c.dict)
				if err != nil || !bytes.Equal(dec[:dn], src) {
					t.Fatalf("%s %s dst=%d: round trip failed: %v", c.name, name, dstLen, err)
				}
			}
		}
	}
}

// CompressorHC.CompressBlockWithDict keeps its copy of the dictionary and the
// block for 64 KiB blocks only, so that pooled compressors stay small.
func TestCompressorHCDictBuffer(t *testing.T) {
	dict := bytes.Repeat([]byte("dictionary "), 10000)
	for _, tc := range []struct {
		size int
		kept bool
	}{
		{1 << 10, true},
		{64 << 10, true},
		{64<<10 + 1, false},
		{4 << 20, false},
	} {
		var c CompressorHC
		src := bytes.Repeat([]byte("source text "), tc.size/12+1)[:tc.size]
		dst := make([]byte, CompressBlockBound(len(src)))
		if n, err := c.CompressBlockWithDict(src, dst, dict, 9); n == 0 || err != nil {
			t.Fatalf("%d bytes: n=%d err=%v", tc.size, n, err)
		}
		if kept := c.dict.buf != nil; kept != tc.kept {
			t.Errorf("%d bytes: buffer kept=%v, want %v", tc.size, kept, tc.kept)
		}
	}
}

// CompressBlockWithDict reports incompressible input to a short dst the way
// CompressBlock does: (0, nil) rather than an error.
func TestCompressBlockWithDictIncompressible(t *testing.T) {
	src := make([]byte, 1000)
	rand.New(rand.NewSource(4)).Read(src)
	copy(src, "abcdefghabcdefgh") // one early match
	dict := []byte("zzzzzzzzzzzzzzzzzzzz")
	for _, dstLen := range []int{len(src) - 1, len(src), len(src) + 1, len(src) + 5} {
		var c Compressor
		n0, err0 := c.CompressBlock(src, make([]byte, dstLen))
		n1, err1 := c.CompressBlockWithDict(src, make([]byte, dstLen), dict)
		if (err0 == nil) != (err1 == nil) || (n0 == 0) != (n1 == 0) {
			t.Errorf("dst=%d: CompressBlock n=%d err=%v, CompressBlockWithDict n=%d err=%v", dstLen, n0, err0, n1, err1)
		}
	}
}

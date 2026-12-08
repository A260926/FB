package lz4_test

import (
	"bytes"
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"math/rand"
	"slices"
	"sync"
	"testing"

	"github.com/pierrec/lz4/v4"
	"github.com/pierrec/lz4/v4/internal/xxh32"
)

// The tests in this file check that the frame reader handles boundary
// conditions and hostile input: it must never panic or hang, must report
// truncated or corrupted frames as errors, and every way of reading a frame
// must give the same result.

// decodeMode is one way of reading a frame.
type decodeMode struct {
	name    string
	conc    int
	bufSize int // 0 means WriteTo
}

var decodeModes = []decodeMode{
	{"Read/small", 1, 7},
	{"Read/direct", 1, 4<<20 + 1}, // at least a block: decompresses straight into the caller's buffer
	{"Read/conc", 4, 7},
	{"WriteTo", 1, 0},
	{"WriteTo/conc", 4, 0},
}

var errNoProgress = errors.New("Read made no progress")

// readBufs recycles the read buffers: a fresh 4MB one per decode dominates
// the run time, particularly with the race detector.
var readBufs sync.Pool

func decodeWith(m decodeMode, in []byte, opts ...lz4.Option) ([]byte, error) {
	zr := lz4.NewReader(bytes.NewReader(in))
	if err := zr.Apply(append(opts, lz4.ConcurrencyOption(m.conc))...); err != nil {
		return nil, err
	}
	var out bytes.Buffer
	if m.bufSize == 0 {
		_, err := zr.WriteTo(&out)
		return out.Bytes(), err
	}
	bp, _ := readBufs.Get().(*[]byte)
	if bp == nil || len(*bp) < m.bufSize {
		b := make([]byte, 4<<20+1)
		bp = &b
	}
	defer readBufs.Put(bp)
	buf := (*bp)[:m.bufSize]
	for stalls := 0; stalls < 100; {
		n, err := zr.Read(buf)
		out.Write(buf[:n])
		if err == io.EOF {
			return out.Bytes(), nil
		}
		if err != nil {
			return out.Bytes(), err
		}
		if n == 0 {
			stalls++
		} else {
			stalls = 0
		}
	}
	return out.Bytes(), errNoProgress
}

// decodeAllModes reads in every way, with opts, and checks that they agree on
// success, and on output when successful. It returns the result of the first
// mode.
func decodeAllModes(t testing.TB, in []byte, opts ...lz4.Option) ([]byte, error) {
	t.Helper()
	var first []byte
	var firstErr error
	for i, m := range decodeModes {
		out, err := decodeWith(m, in, opts...)
		if errors.Is(err, errNoProgress) {
			t.Fatalf("%s: %v", m.name, err)
		}
		if i == 0 {
			first, firstErr = out, err
			continue
		}
		if (err == nil) != (firstErr == nil) {
			t.Fatalf("%s: err=%v, but %s: err=%v", m.name, err, decodeModes[0].name, firstErr)
		}
		if err == nil && !bytes.Equal(out, first) {
			t.Fatalf("%s: output differs from %s (%d vs %d bytes)", m.name, decodeModes[0].name, len(out), len(first))
		}
	}
	return first, firstErr
}

func encode(t testing.TB, data []byte, opts ...lz4.Option) []byte {
	t.Helper()
	var buf bytes.Buffer
	zw := lz4.NewWriter(&buf)
	if err := zw.Apply(opts...); err != nil {
		t.Fatal(err)
	}
	if _, err := zw.Write(data); err != nil {
		t.Fatal(err)
	}
	if err := zw.Close(); err != nil {
		t.Fatal(err)
	}
	return buf.Bytes()
}

// testData returns n bytes that are compressible, or not.
func testData(n int, compressible bool, seed int64) []byte {
	rnd := rand.New(rand.NewSource(seed))
	b := make([]byte, n)
	if !compressible {
		rnd.Read(b)
		return b
	}
	words := []string{"lz4 ", "frame ", "block ", "boundary ", "\n", "0123456789", "honeycomb "}
	for i := 0; i < n; {
		i += copy(b[i:], words[rnd.Intn(len(words))])
	}
	return b
}

func TestFrameRoundTripBoundaries(t *testing.T) {
	blockSizes := []lz4.BlockSize{lz4.Block64Kb, lz4.Block256Kb, lz4.Block1Mb, lz4.Block4Mb}
	if !thorough() {
		blockSizes = blockSizes[:2]
	}
	for _, bs := range blockSizes {
		B := int(bs)
		for _, n := range []int{0, 1, 15, 16, 17, B - 1, B, B + 1, 2*B + 7} {
			for _, compressible := range []bool{true, false} {
				data := testData(n, compressible, int64(n))
				configs := map[string][]lz4.Option{
					"default":    nil,
					"checksums":  {lz4.BlockChecksumOption(true), lz4.ChecksumOption(true)},
					"nochecksum": {lz4.ChecksumOption(false)},
					"size":       {lz4.SizeOption(uint64(n))},
					"conc":       {lz4.ConcurrencyOption(4)},
					"legacy":     {lz4.LegacyOption(true)},
				}
				if bs == lz4.Block64Kb {
					configs["hc"] = []lz4.Option{lz4.CompressionLevelOption(lz4.Level1)}
					configs["hc/conc"] = []lz4.Option{lz4.CompressionLevelOption(lz4.Level1), lz4.ConcurrencyOption(4)}
				}
				for cname, opts := range configs {
					t.Run(fmt.Sprintf("%s/%d/compressible=%v/%s", bs, n, compressible, cname), func(t *testing.T) {
						frame := encode(t, data, append([]lz4.Option{lz4.BlockSizeOption(bs)}, opts...)...)
						out, err := decodeAllModes(t, frame)
						if err != nil {
							t.Fatal(err)
						}
						if !bytes.Equal(out, data) {
							t.Fatalf("round trip mismatch: got %d bytes, want %d", len(out), len(data))
						}
					})
				}
			}
		}
	}
}

// thorough reports whether to run the slow exhaustive cases. The race
// detector runs are there for the concurrent paths, and are much slower.
func thorough() bool { return !testing.Short() && !raceEnabled }

// Helpers to build frames by hand.

const (
	flgV1    = 0x40 // version 01
	flgIndep = 0x20
	flgBlkCk = 0x10
	flgSize  = 0x08
	flgCntCk = 0x04
	flgDict  = 0x01
	bd64K    = 4 << 4
	bd4M     = 7 << 4
)

func le32(x uint32) []byte { return binary.LittleEndian.AppendUint32(nil, x) }

func le64(x uint64) []byte { return binary.LittleEndian.AppendUint64(nil, x) }

func cat(parts ...[]byte) []byte {
	var b []byte
	for _, p := range parts {
		b = append(b, p...)
	}
	return b
}

var (
	magic       = le32(0x184D2204)
	magicLegacy = le32(0x184C2102)
	endMark     = le32(0)
)

func skippable(n byte, data []byte) []byte {
	return cat(le32(0x184D2A50+uint32(n)), le32(uint32(len(data))), data)
}

// desc returns a frame descriptor with a valid checksum.
func desc(flg, bd byte, extra ...byte) []byte {
	b := append([]byte{flg, bd}, extra...)
	return append(b, byte(xxh32.ChecksumZero(b)>>8))
}

func rawBlock(data []byte) []byte { return cat(le32(uint32(len(data))|1<<31), data) }

func compBlock(comp []byte) []byte { return cat(le32(uint32(len(comp))), comp) }

func xxh(b []byte) []byte { return le32(xxh32.ChecksumZero(b)) }

func compressBlock(t testing.TB, data []byte) []byte {
	t.Helper()
	comp := make([]byte, lz4.CompressBlockBound(len(data)))
	var c lz4.Compressor
	n, err := c.CompressBlock(data, comp)
	if err != nil || n == 0 {
		t.Fatalf("CompressBlock: n=%d err=%v", n, err)
	}
	return comp[:n]
}

// linkedFrame returns a frame of data in dependent blocks of the given sizes,
// repeated in turn, each compressed against the 64 KiB before it. dict, if
// set, comes before the first block.
func linkedFrame(t testing.TB, bd byte, dict, data []byte, sizes ...int) []byte {
	t.Helper()
	frame := cat(magic, desc(flgV1, bd))
	hist := append(bytes.Clone(dict), data...)
	comp := make([]byte, lz4.CompressBlockBound(slices.Max(sizes)))
	for i, off := 0, len(dict); off < len(hist); i++ {
		end := min(off+sizes[i%len(sizes)], len(hist))
		n, err := lz4.CompressBlockWithDict(hist[off:end], comp, hist[max(off-64<<10, 0):off])
		if err != nil || n == 0 {
			t.Fatalf("CompressBlockWithDict: n=%d err=%v", n, err)
		}
		frame = append(frame, compBlock(comp[:n])...)
		off = end
	}
	return append(frame, endMark...)
}

// linkedData repeats 60000 random bytes, so that it only compresses with
// matches that reach almost 64 KiB back, into the blocks before.
func linkedData(n int) (period, data []byte) {
	period = testData(60000, false, 3)
	for len(data) < n {
		data = append(data, period...)
	}
	return period, data[:n]
}

// TestReaderDictID checks that a Reader with a dictionary decodes frames whose
// descriptor holds a dictionary ID, as the C library writes when asked to, and
// that one without a dictionary refuses them.
func TestReaderDictID(t *testing.T) {
	dict := []byte("hello dictionary, hello world")
	data := []byte("hello world, hello dictionary, hello world")
	comp := make([]byte, lz4.CompressBlockBound(len(data)))
	n, err := lz4.CompressBlockWithDict(data, comp, dict)
	if err != nil || n == 0 {
		t.Fatalf("CompressBlockWithDict: n=%d err=%v", n, err)
	}
	block := compBlock(comp[:n])
	id := le32(0xDEADBEEF)
	frames := []struct {
		name  string
		frame []byte
	}{
		{"independent", cat(magic, desc(flgV1|flgIndep|flgDict, bd64K, id...), block, endMark)},
		{"linked", cat(magic, desc(flgV1|flgDict, bd64K, id...), block, endMark)},
		{"withSize", cat(magic, desc(flgV1|flgIndep|flgSize|flgDict, bd64K, cat(le64(uint64(len(data))), id)...), block, endMark)},
	}
	for _, f := range frames {
		t.Run(f.name, func(t *testing.T) {
			if ok, err := lz4.ValidFrameHeader(f.frame); !ok || err != nil {
				t.Fatalf("ValidFrameHeader: %v, %v", ok, err)
			}
			got, err := decodeAllModes(t, f.frame, lz4.DictionaryOption(dict))
			if err != nil || !bytes.Equal(got, data) {
				t.Fatalf("with the dictionary: %q, %v", got, err)
			}
			if _, err := decodeAllModes(t, f.frame); !errors.Is(err, lz4.ErrInvalidFrameDescriptor) {
				t.Fatalf("without a dictionary: got %v, want ErrInvalidFrameDescriptor", err)
			}
		})
	}
}

// TestDictionaryID checks that Writer and CompressingReader write the ID from
// DictionaryIDOption in the frame descriptor, and that a Reader refuses a
// frame with another ID, or with one but no dictionary.
func TestDictionaryID(t *testing.T) {
	dict := []byte("hello dictionary, hello world")
	data := []byte("hello world, hello dictionary, hello world")
	write := func(t *testing.T, id uint32, viaReader bool) []byte {
		t.Helper()
		opts := []lz4.Option{lz4.DictionaryOption(dict), lz4.DictionaryIDOption(id)}
		if viaReader {
			// With a content size, which precedes the ID.
			zc := lz4.NewCompressingReader(io.NopCloser(bytes.NewReader(data)))
			if err := zc.Apply(append(opts, lz4.SizeOption(uint64(len(data))))...); err != nil {
				t.Fatal(err)
			}
			frame, err := io.ReadAll(zc)
			if err != nil {
				t.Fatal(err)
			}
			return frame
		}
		var buf bytes.Buffer
		zw := lz4.NewWriter(io.Discard)
		if err := zw.Apply(opts...); err != nil {
			t.Fatal(err)
		}
		// The second frame after Reset keeps the ID.
		for range 2 {
			buf.Reset()
			zw.Reset(&buf)
			if _, err := zw.Write(data); err != nil {
				t.Fatal(err)
			}
			if err := zw.Close(); err != nil {
				t.Fatal(err)
			}
		}
		return buf.Bytes()
	}
	for _, viaReader := range []bool{false, true} {
		for _, tc := range []struct {
			name      string
			writeID   uint32
			readOpts  []lz4.Option
			wantError bool
		}{
			{"matching ID", 7, []lz4.Option{lz4.DictionaryOption(dict), lz4.DictionaryIDOption(7)}, false},
			{"no ID expected", 7, []lz4.Option{lz4.DictionaryOption(dict)}, false},
			{"other ID", 7, []lz4.Option{lz4.DictionaryOption(dict), lz4.DictionaryIDOption(8)}, true},
			{"no dictionary", 7, nil, true},
			{"ID 0 writes none", 0, []lz4.Option{lz4.DictionaryOption(dict), lz4.DictionaryIDOption(8)}, false},
		} {
			t.Run(fmt.Sprintf("CompressingReader=%v/%s", viaReader, tc.name), func(t *testing.T) {
				frame := write(t, tc.writeID, viaReader)
				flg := frame[4]
				if (flg&flgDict != 0) != (tc.writeID != 0) {
					t.Fatalf("FLG %#x: dictionary ID flag should be %v", flg, tc.writeID != 0)
				}
				if tc.writeID != 0 {
					at := 4 + 2 // after the magic number, FLG and BD
					if flg&flgSize != 0 {
						at += 8
					}
					if got := binary.LittleEndian.Uint32(frame[at:]); got != tc.writeID {
						t.Fatalf("dictionary ID %d, want %d", got, tc.writeID)
					}
				}
				got, err := decodeAllModes(t, frame, tc.readOpts...)
				if tc.wantError {
					if !errors.Is(err, lz4.ErrInvalidFrameDescriptor) {
						t.Fatalf("got %v, want ErrInvalidFrameDescriptor", err)
					}
					return
				}
				if err != nil || !bytes.Equal(got, data) {
					t.Fatalf("%q, %v", got, err)
				}
			})
		}
	}
}

// TestDictionaryIDNeedsDictionary checks that Writer and CompressingReader
// refuse to write a dictionary ID without a dictionary, whatever the order of
// the options, as a Reader without a dictionary refuses such frames.
func TestDictionaryIDNeedsDictionary(t *testing.T) {
	dict := []byte("hello dictionary, hello world")
	data := []byte("hello world, hello dictionary, hello world")
	for _, tc := range []struct {
		name    string
		opts    []lz4.Option
		wantErr bool
	}{
		{"ID only", []lz4.Option{lz4.DictionaryIDOption(7)}, true},
		{"dictionary cleared", []lz4.Option{lz4.DictionaryOption(dict), lz4.DictionaryIDOption(7), lz4.DictionaryOption(nil)}, true},
		{"legacy", []lz4.Option{lz4.LegacyOption(true), lz4.DictionaryIDOption(7)}, true},
		{"ID before dictionary", []lz4.Option{lz4.DictionaryIDOption(7), lz4.DictionaryOption(dict)}, false},
		{"both cleared", []lz4.Option{lz4.DictionaryOption(dict), lz4.DictionaryIDOption(7), lz4.DictionaryOption(nil), lz4.DictionaryIDOption(0)}, false},
	} {
		check := func(t *testing.T, err error) {
			t.Helper()
			if tc.wantErr != errors.Is(err, lz4.ErrOptionNotApplicable) || !tc.wantErr && err != nil {
				t.Fatalf("got %v, want ErrOptionNotApplicable: %v", err, tc.wantErr)
			}
		}
		for _, write := range []bool{true, false} {
			t.Run(fmt.Sprintf("Writer/write=%v/%s", write, tc.name), func(t *testing.T) {
				var buf bytes.Buffer
				zw := lz4.NewWriter(&buf)
				if err := zw.Apply(tc.opts...); err != nil {
					t.Fatal(err)
				}
				var err error
				if write {
					_, err = zw.Write(data)
				}
				if err == nil {
					err = zw.Close()
				}
				check(t, err)
				if !tc.wantErr {
					zr := lz4.NewReader(&buf)
					if err := zr.Apply(lz4.DictionaryOption(dict)); err != nil {
						t.Fatal(err)
					}
					got, err := io.ReadAll(zr)
					if err != nil || write && !bytes.Equal(got, data) {
						t.Fatalf("%q, %v", got, err)
					}
				}
			})
		}
		t.Run("CompressingReader/"+tc.name, func(t *testing.T) {
			if tc.name == "legacy" {
				t.Skip("CompressingReader has no legacy frames")
			}
			zc := lz4.NewCompressingReader(io.NopCloser(bytes.NewReader(data)))
			if err := zc.Apply(tc.opts...); err != nil {
				t.Fatal(err)
			}
			_, err := io.ReadAll(zc)
			check(t, err)
		})
	}
}

func TestOptionErrors(t *testing.T) {
	for _, tc := range []struct {
		name string
		opt  lz4.Option
		want error
	}{
		{"blockSize0", lz4.BlockSizeOption(0), lz4.ErrOptionInvalidBlockSize},
		{"blockSize123", lz4.BlockSizeOption(123), lz4.ErrOptionInvalidBlockSize},
		{"level13", lz4.CompressionLevelOption(13), lz4.ErrOptionInvalidCompressionLevel},
		{"level1<<18", lz4.CompressionLevelOption(1 << 18), lz4.ErrOptionInvalidCompressionLevel},
	} {
		t.Run(tc.name, func(t *testing.T) {
			zw := lz4.NewWriter(io.Discard)
			if err := zw.Apply(tc.opt); !errors.Is(err, tc.want) {
				t.Fatalf("got %v, want %v", err, tc.want)
			}
		})
	}
	// 8Mb blocks are only valid in legacy frames. Options can be applied in
	// any order, so the Writer checks when it starts.
	t.Run("blockSize8Mb", func(t *testing.T) {
		zw := lz4.NewWriter(io.Discard)
		if err := zw.Apply(lz4.BlockSizeOption(8 << 20)); err != nil {
			t.Fatal(err)
		}
		if _, err := zw.Write([]byte("x")); !errors.Is(err, lz4.ErrOptionInvalidBlockSize) {
			t.Fatalf("Write: got %v", err)
		}
		if err := zw.Close(); !errors.Is(err, lz4.ErrOptionInvalidBlockSize) {
			t.Fatalf("Close: got %v", err)
		}
		var buf bytes.Buffer
		zw = lz4.NewWriter(&buf)
		if err := zw.Apply(lz4.BlockSizeOption(8<<20), lz4.LegacyOption(true)); err != nil {
			t.Fatal(err)
		}
		if _, err := zw.Write([]byte("x")); err != nil {
			t.Fatal(err)
		}
		if err := zw.Close(); err != nil {
			t.Fatal(err)
		}
		if out, err := decodeAllModes(t, buf.Bytes()); err != nil || string(out) != "x" {
			t.Fatalf("legacy: %q, %v", out, err)
		}
		zc := lz4.NewCompressingReader(io.NopCloser(bytes.NewReader(nil)))
		if err := zc.Apply(lz4.BlockSizeOption(8 << 20)); !errors.Is(err, lz4.ErrOptionInvalidBlockSize) {
			t.Fatalf("CompressingReader: got %v", err)
		}
	})
	t.Run("readerNotApplicable", func(t *testing.T) {
		zr := lz4.NewReader(bytes.NewReader(nil))
		if err := zr.Apply(lz4.BlockSizeOption(lz4.Block64Kb)); !errors.Is(err, lz4.ErrOptionNotApplicable) {
			t.Fatalf("got %v", err)
		}
	})
	t.Run("writerAfterWrite", func(t *testing.T) {
		zw := lz4.NewWriter(io.Discard)
		if _, err := zw.Write([]byte("x")); err != nil {
			t.Fatal(err)
		}
		if err := zw.Apply(lz4.ChecksumOption(false)); !errors.Is(err, lz4.ErrOptionClosedOrError) {
			t.Fatalf("got %v", err)
		}
	})
	t.Run("readerAfterRead", func(t *testing.T) {
		zr := lz4.NewReader(bytes.NewReader(encode(t, []byte("abc"))))
		if _, err := zr.Read(make([]byte, 1)); err != nil {
			t.Fatal(err)
		}
		if err := zr.Apply(lz4.ConcurrencyOption(2)); !errors.Is(err, lz4.ErrOptionClosedOrError) {
			t.Fatalf("got %v", err)
		}
	})
}

// Zero length writes, and a Close with nothing written, must produce valid
// empty frames.
func TestWriterEmpty(t *testing.T) {
	for _, conc := range []int{1, 4} {
		for _, legacy := range []bool{false, true} {
			var buf bytes.Buffer
			zw := lz4.NewWriter(&buf)
			if err := zw.Apply(lz4.ConcurrencyOption(conc), lz4.LegacyOption(legacy)); err != nil {
				t.Fatal(err)
			}
			for range 3 {
				if n, err := zw.Write(nil); n != 0 || err != nil {
					t.Fatalf("Write(nil) = %d, %v", n, err)
				}
			}
			if err := zw.Flush(); err != nil {
				t.Fatal(err)
			}
			if err := zw.Close(); err != nil {
				t.Fatal(err)
			}
			out, err := decodeAllModes(t, buf.Bytes())
			if err != nil || len(out) != 0 {
				t.Fatalf("conc=%d legacy=%v: %q, %v", conc, legacy, out, err)
			}
		}
	}
}

// A frame whose data differs from SizeOption cannot be read back, so writing
// one must fail too.
func TestWriterSizeOption(t *testing.T) {
	data := testData(100000, true, 9)
	withWriter := func(opts ...lz4.Option) func([]byte, uint64, bool) ([]byte, error) {
		return func(data []byte, size uint64, readFrom bool) ([]byte, error) {
			var buf bytes.Buffer
			zw := lz4.NewWriter(&buf)
			if err := zw.Apply(append(opts, lz4.SizeOption(size), lz4.BlockSizeOption(lz4.Block64Kb))...); err != nil {
				return nil, err
			}
			var err error
			if readFrom {
				_, err = zw.ReadFrom(bytes.NewReader(data))
			} else {
				_, err = zw.Write(data)
			}
			if err != nil {
				return nil, err
			}
			err = zw.Close()
			return buf.Bytes(), err
		}
	}
	writers := []struct {
		name     string
		write    func([]byte, uint64, bool) ([]byte, error)
		readFrom bool
	}{
		{"Write", withWriter(), false},
		{"Write/conc", withWriter(lz4.ConcurrencyOption(4)), false},
		{"ReadFrom", withWriter(), true},
		{"ReadFrom/conc", withWriter(lz4.ConcurrencyOption(4)), true},
		{"CompressingReader", func(data []byte, size uint64, _ bool) ([]byte, error) {
			zc := lz4.NewCompressingReader(io.NopCloser(bytes.NewReader(data)))
			if err := zc.Apply(lz4.SizeOption(size), lz4.BlockSizeOption(lz4.Block64Kb)); err != nil {
				return nil, err
			}
			return io.ReadAll(zc)
		}, false},
		// Apply resets before applying, so a later Apply must keep the
		// size from an earlier one.
		{"Apply/twice", func(data []byte, size uint64, _ bool) ([]byte, error) {
			var buf bytes.Buffer
			zw := lz4.NewWriter(&buf)
			if err := zw.Apply(lz4.SizeOption(size)); err != nil {
				return nil, err
			}
			if err := zw.Apply(lz4.BlockSizeOption(lz4.Block64Kb)); err != nil {
				return nil, err
			}
			if _, err := zw.Write(data); err != nil {
				return nil, err
			}
			err := zw.Close()
			return buf.Bytes(), err
		}, false},
		{"CompressingReader/Apply/twice", func(data []byte, size uint64, _ bool) ([]byte, error) {
			zc := lz4.NewCompressingReader(io.NopCloser(bytes.NewReader(data)))
			if err := zc.Apply(lz4.SizeOption(size)); err != nil {
				return nil, err
			}
			if err := zc.Apply(lz4.BlockSizeOption(lz4.Block64Kb)); err != nil {
				return nil, err
			}
			return io.ReadAll(zc)
		}, false},
		// Reset keeps the options, the size included: before the first
		// frame, as after NewWriter(nil), and between frames.
		{"Reset", func(data []byte, size uint64, _ bool) ([]byte, error) {
			zw := lz4.NewWriter(nil)
			if err := zw.Apply(lz4.SizeOption(size), lz4.BlockSizeOption(lz4.Block64Kb)); err != nil {
				return nil, err
			}
			var buf bytes.Buffer
			zw.Reset(&buf)
			if _, err := zw.Write(data); err != nil {
				return nil, err
			}
			err := zw.Close()
			return buf.Bytes(), err
		}, false},
		{"Reset/secondFrame", func(data []byte, size uint64, _ bool) ([]byte, error) {
			zw := lz4.NewWriter(io.Discard)
			if err := zw.Apply(lz4.SizeOption(size), lz4.BlockSizeOption(lz4.Block64Kb)); err != nil {
				return nil, err
			}
			var buf bytes.Buffer
			for range 2 {
				buf.Reset()
				zw.Reset(&buf)
				if _, err := zw.Write(data); err != nil {
					return nil, err
				}
				if err := zw.Close(); err != nil {
					return nil, err
				}
			}
			return buf.Bytes(), nil
		}, false},
		{"CompressingReader/Reset", func(data []byte, size uint64, _ bool) ([]byte, error) {
			zc := lz4.NewCompressingReader(io.NopCloser(nil))
			if err := zc.Apply(lz4.SizeOption(size), lz4.BlockSizeOption(lz4.Block64Kb)); err != nil {
				return nil, err
			}
			zc.Reset(io.NopCloser(bytes.NewReader(data)))
			return io.ReadAll(zc)
		}, false},
	}
	for _, w := range writers {
		for _, tc := range []struct {
			name    string
			n       int
			size    uint64
			wantErr error
		}{
			{"exact", len(data), uint64(len(data)), nil},
			{"exactOneByte", 1, 1, nil},
			{"short", len(data) - 1, uint64(len(data)), lz4.ErrInvalidContentSize},
			{"long", len(data), uint64(len(data)) - 1, lz4.ErrInvalidContentSize},
			{"empty", 0, 1, lz4.ErrInvalidContentSize},
			{"zeroMeansUnset", len(data), 0, nil},
		} {
			t.Run(w.name+"/"+tc.name, func(t *testing.T) {
				frame, err := w.write(data[:tc.n], tc.size, w.readFrom)
				if !errors.Is(err, tc.wantErr) {
					t.Fatalf("got error %v, want %v", err, tc.wantErr)
				}
				if err != nil {
					return
				}
				out, err := decodeAllModes(t, frame)
				if err != nil || !bytes.Equal(out, data[:tc.n]) {
					t.Fatalf("read back %d bytes, err %v", len(out), err)
				}
			})
		}
	}

	// A Reader reset for a frame without a size does not report the size
	// of the frame before.
	sized, err := withWriter()(data, uint64(len(data)), false)
	if err != nil {
		t.Fatal(err)
	}
	unsized, err := withWriter()(data, 0, false)
	if err != nil {
		t.Fatal(err)
	}
	zr := lz4.NewReader(bytes.NewReader(sized))
	for i, frame := range [][]byte{sized, unsized} {
		zr.Reset(bytes.NewReader(frame))
		// Size reports once the descriptor has been read.
		if _, err := zr.Read(make([]byte, 1)); err != nil {
			t.Fatal(err)
		}
		if want := []int{len(data), 0}[i]; zr.Size() != want {
			t.Fatalf("frame %d: Size() = %d, want %d", i, zr.Size(), want)
		}
	}
}
func writeFrame(tb testing.TB, data []byte, opts ...lz4.Option) []byte {
	tb.Helper()
	var buf bytes.Buffer
	w := lz4.NewWriter(&buf)
	if err := w.Apply(opts...); err != nil {
		tb.Fatal(err)
	}
	if _, err := w.Write(data); err != nil {
		tb.Fatal(err)
	}
	if err := w.Close(); err != nil {
		tb.Fatal(err)
	}
	return buf.Bytes()
}

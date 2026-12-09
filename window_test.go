package rardecode

import (
	"bytes"
	"io"
	"testing"
)

// longRefFakeDecoder emits a deterministic byte stream made of an early
// literal pattern followed by many overlapping copies whose offsets span
// far beyond the initial window. It drives decodeReader's demand-driven
// window growth and copyBytes splitting/replay, mirroring a solid archive
// whose later files reference the early contents of earlier files.
type longRefFakeDecoder struct {
	pat     []byte
	target  int
	emitted int
	copies  int
	nextCop int
}

func (d *longRefFakeDecoder) version() int { return 9999 }
func (d *longRefFakeDecoder) init(f archiveFile, reset bool, size int64, ver int) {
	d.pat = make([]byte, 4096)
	for i := range d.pat {
		d.pat[i] = byte(i*7 + 1)
	}
}

func (d *longRefFakeDecoder) fill(dr *decodeReader) error {
	for dr.notFull() {
		if d.emitted < len(d.pat) {
			dr.writeByte(d.pat[d.emitted])
			d.emitted++
			continue
		}
		if d.emitted >= d.target {
			return io.EOF
		}
		// Deterministic modest-length copies; offset always points at an
		// already emitted byte (distances grow with the stream).
		remaining := d.target - d.emitted
		clen := 1 + (d.copies*37)%200
		if clen > remaining {
			clen = remaining
		}
		maxOff := d.emitted
		coff := 1 + (d.nextCop*997)%maxOff
		d.nextCop++
		d.copies++
		if err := dr.copyBytes(clen, coff); err != nil {
			return err
		}
		d.emitted += clen
	}
	return nil
}

// expandLongRefScript builds the expected stream with an independent
// byte-by-byte LZ copy model of the same operation script.
func expandLongRefScript(t *testing.T, target int) []byte {
	t.Helper()
	pat := make([]byte, 4096)
	for i := range pat {
		pat[i] = byte(i*7 + 1)
	}
	want := append([]byte(nil), pat...)
	copies, nextCop := 0, 0
	for len(want) < target {
		clen := 1 + (copies*37)%200
		if len(want)+clen > target {
			clen = target - len(want)
		}
		maxOff := len(want)
		coff := 1 + (nextCop*997)%maxOff
		nextCop++
		copies++
		for k := 0; k < clen; k++ {
			want = append(want, want[len(want)-coff])
		}
	}
	return want
}

func TestDynamicWindowLongReferences(t *testing.T) {
	const target = 1_500_000

	d := new(decodeReader)
	d.win = make([]byte, initialWindowSize)
	d.size = initialWindowSize
	d.maxWin = 4 << 20 // large enough to retain the whole 1.5 MiB stream
	dec := &longRefFakeDecoder{target: target}
	dec.init(nil, true, 0, decode50Ver)
	d.dec = dec

	var got bytes.Buffer
	buf := make([]byte, 8192)
	for {
		n, err := d.Read(buf)
		got.Write(buf[:n])
		if err == io.EOF {
			break
		}
		if err != nil {
			t.Fatalf("decodeReader.Read: %v", err)
		}
	}
	want := expandLongRefScript(t, target)
	if got.Len() != len(want) {
		t.Fatalf("output length %d, want %d", got.Len(), len(want))
	}
	if !bytes.Equal(got.Bytes(), want) {
		for i := 0; i < len(want); i++ {
			if got.Bytes()[i] != want[i] {
				t.Fatalf("first mismatch at %d: got %02x want %02x (window size=%d w=%d)", i, got.Bytes()[i], want[i], d.size, d.w)
			}
		}
	}
	if d.size > d.maxWin {
		t.Fatalf("window grew past cap: size=%d max=%d", d.size, d.maxWin)
	}
}

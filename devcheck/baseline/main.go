// This baseline documents current behavior, not the requested budget behavior.
package main

import (
	"bytes"
	"fmt"
	"github.com/ulikunitz/xz"
	"github.com/ulikunitz/xz/devcheck/fixture"
	"github.com/ulikunitz/xz/lzma"
	"io"
)

func require(ok bool, msg string) {
	if !ok {
		panic(msg)
	}
}
func main() {
	raw := fixture.PlainRaw("ABCDEFGH", "IJKLMNOP")
	r, e := (lzma.Reader2Config{DictCap: 4096}).NewReader2(bytes.NewReader(raw))
	require(e == nil, "raw ctor")
	p, e := io.ReadAll(r)
	require(e == nil && string(p) == "ABCDEFGHIJKLMNOP", "raw two chunk output")
	large := bytes.Repeat([]byte("Q"), 256*1024)
	encoded := fixture.CompressedRaw(large)
	header, declared := fixture.FirstDeclaration(encoded)
	cr := &fixture.CountingReader{Reader: bytes.NewReader(encoded)}
	rr, e := (lzma.Reader2Config{DictCap: 4096}).NewReader2(cr)
	require(e == nil, "compressed ctor")
	consumedAtCtor := cr.Bytes
	p, e = io.ReadAll(rr)
	require(e == nil && bytes.Equal(p, large), "compressed roundtrip")
	require(declared == len(large) && len(encoded) < len(large)/100, "bounded expansion witness")
	a, b := []byte("ABCDEFGH"), []byte("IJKLMNOP")
	multi := fixture.Container(append(append([]byte{}, a...), b...), 8)
	mr, e := (xz.ReaderConfig{DictCap: 4096}).NewReader(bytes.NewReader(multi))
	require(e == nil, "blocks ctor")
	p, e = io.ReadAll(mr)
	require(e == nil && string(p) == "ABCDEFGHIJKLMNOP", "multi block roundtrip")
	concat := fixture.JoinStreams(fixture.Container(a, 0), fixture.Container(b, 0))
	sr, e := (xz.ReaderConfig{DictCap: 4096}).NewReader(fixture.ShortReader{Reader: bytes.NewReader(concat), Max: 1})
	require(e == nil, "streams ctor")
	p, e = io.ReadAll(sr)
	require(e == nil && string(p) == "ABCDEFGHIJKLMNOP", "concatenated stream roundtrip")
	broken := append([]byte{}, multi...)
	broken[len(broken)-1] ^= 1
	bad, e := xz.NewReader(bytes.NewReader(broken))
	require(e == nil, "broken outer header")
	_, e = io.ReadAll(bad)
	require(e != nil, "footer corruption detected")
	fmt.Printf("XZ_BASELINE_OK raw=16 blocks=16 streams=16 checksum=reject dict=4096\n")
	fmt.Printf("XZ_BOUNDED_GAP compressed=%d declared=%d decoded=%d constructorInput=%d header=%d\n", len(encoded), declared, len(large), consumedAtCtor, header)
}

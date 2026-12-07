// Local bounded fixtures and input accounting; no budget enforcement here.
package fixture

import (
	"bytes"
	"fmt"
	"github.com/ulikunitz/xz"
	"github.com/ulikunitz/xz/lzma"
	"io"
)

type CountingReader struct {
	Reader io.Reader
	Bytes  int
}

func (r *CountingReader) Read(p []byte) (int, error) {
	n, e := r.Reader.Read(p)
	r.Bytes += n
	return n, e
}

type ShortReader struct {
	Reader io.Reader
	Max    int
}

func (r ShortReader) Read(p []byte) (int, error) {
	if len(p) > r.Max {
		p = p[:r.Max]
	}
	return r.Reader.Read(p)
}

// PlainRaw emits one uncompressed chunk per string, with a reset on the first.
func PlainRaw(parts ...string) []byte {
	var out []byte
	for i, p := range parts {
		if len(p) < 1 || len(p) > 65536 {
			panic("bounded chunk size")
		}
		kind := byte(2)
		if i == 0 {
			kind = 1
		}
		n := len(p) - 1
		out = append(out, kind, byte(n>>8), byte(n))
		out = append(out, []byte(p)...)
	}
	return append(out, 0)
}

func CompressedRaw(p []byte) []byte {
	if len(p) > 1<<19 {
		panic("bounded fixture")
	}
	var out bytes.Buffer
	w, e := (lzma.Writer2Config{DictCap: 4096}).NewWriter2(&out)
	must(e)
	_, e = w.Write(p)
	must(e)
	must(w.Close())
	return out.Bytes()
}

func Container(p []byte, block int64) []byte {
	if len(p) > 1<<19 {
		panic("bounded fixture")
	}
	var out bytes.Buffer
	w, e := (xz.WriterConfig{DictCap: 4096, BlockSize: block}).NewWriter(&out)
	must(e)
	_, e = w.Write(p)
	must(e)
	must(w.Close())
	return out.Bytes()
}

func JoinStreams(parts ...[]byte) []byte {
	var out []byte
	for i, p := range parts {
		if i > 0 {
			out = append(out, 0, 0, 0, 0)
		}
		out = append(out, p...)
	}
	return out
}

// Compressed declaration before its payload, from the public LZMA2 format.
func FirstDeclaration(raw []byte) (header int, output int) {
	if len(raw) < 6 || raw[0] < 0xe0 {
		panic(fmt.Sprintf("expected initial compressed chunk: %x", raw[:1]))
	}
	return 6, (int(raw[0]&31)<<16 | int(raw[1])<<8 | int(raw[2])) + 1
}
func must(e error) {
	if e != nil {
		panic(e)
	}
}

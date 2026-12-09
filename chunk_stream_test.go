package xml_test

// Regression tests for chunk-independent decoding.
//
// A Decoder fed by a reader that only implements io.Reader (the way a
// socket delivers XMPP, in 1..a few dozen byte reads) wraps it in a
// bufio.Reader. The parser must produce exactly the same token stream,
// offsets, positions and errors as decoding the whole buffer with
// bytes.NewReader, no matter how the input is cut into reads.
//
// These tests pin that property across fixed sizes, random cuttings,
// every two-way split of small adversarial inputs and a deterministic
// byte fuzz, and additionally lock the allocation budget for the
// fragmented presence stream.

import (
	"bytes"
	"errors"
	"fmt"
	"io"
	"math/rand"
	"os"
	"path/filepath"
	"reflect"
	"testing"

	"github.com/nbio/xml"
)

// ciEntry is a fully snapshotted Token() result plus the decoder
// position observed immediately after the call that produced it.
type ciEntry struct {
	Kind     string
	Space    string
	Local    string
	Attrs    []ciAttr
	Data     string
	Offset   int64
	Line     int
	Col      int
	EOF      bool
	Syntax   bool
	ErrMsg   string
	ErrLine  int
	ErrOther string
}

type ciAttr struct {
	Space string
	Local string
	Value string
}

func ciSnapshot(t *testing.T, r io.Reader, raw bool) []ciEntry {
	t.Helper()
	d := xml.NewDecoder(r)
	var out []ciEntry
	for {
		var tok xml.Token
		var err error
		if raw {
			tok, err = d.RawToken()
		} else {
			tok, err = d.Token()
		}
		line, col := d.InputPos()
		e := ciEntry{Offset: d.InputOffset(), Line: line, Col: col}
		if err != nil {
			var se *xml.SyntaxError
			if errors.As(err, &se) {
				e.Syntax = true
				e.ErrMsg = se.Msg
				e.ErrLine = se.Line
			} else if errors.Is(err, io.EOF) {
				e.EOF = true
			} else {
				e.ErrOther = err.Error()
			}
			out = append(out, e)
			return out
		}
		switch v := tok.(type) {
		case xml.StartElement:
			e.Kind = "start"
			e.Space = v.Name.Space
			e.Local = v.Name.Local
			e.Attrs = make([]ciAttr, len(v.Attr))
			for i, a := range v.Attr {
				e.Attrs[i] = ciAttr{a.Name.Space, a.Name.Local, a.Value}
			}
		case xml.EndElement:
			e.Kind = "end"
			e.Space = v.Name.Space
			e.Local = v.Name.Local
		case xml.CharData:
			e.Kind = "text"
			e.Data = string(v)
		case xml.Comment:
			e.Kind = "comment"
			e.Data = string(v)
		case xml.Directive:
			e.Kind = "directive"
			e.Data = string(v)
		case xml.ProcInst:
			e.Kind = "pi"
			e.Space = v.Target
			e.Data = string(v.Inst)
		default:
			e.Kind = fmt.Sprintf("%T", tok)
		}
		out = append(out, e)
	}
}

// ciFixedReader serves data in fixed-size reads and deliberately does
// not implement io.ByteReader, so NewDecoder owns a bufio.Reader.
type ciFixedReader struct {
	data []byte
	pos  int
	n    int
}

func (r *ciFixedReader) Read(p []byte) (int, error) {
	if r.pos >= len(r.data) {
		return 0, io.EOF
	}
	n := r.n
	if n > len(p) {
		n = len(p)
	}
	if rem := len(r.data) - r.pos; n > rem {
		n = rem
	}
	copy(p, r.data[r.pos:r.pos+n])
	r.pos += n
	return n, nil
}

// ciRandReader serves reads of min..max bytes from a deterministic RNG.
type ciRandReader struct {
	data []byte
	pos  int
	rng  *rand.Rand
	min  int
	max  int
}

func (r *ciRandReader) Read(p []byte) (int, error) {
	if r.pos >= len(r.data) {
		return 0, io.EOF
	}
	n := r.min + r.rng.Intn(r.max-r.min+1)
	if n > len(p) {
		n = len(p)
	}
	if rem := len(r.data) - r.pos; n > rem {
		n = rem
	}
	copy(p, r.data[r.pos:r.pos+n])
	r.pos += n
	return n, nil
}

// ciSplitReader delivers exactly two chunks: data[:cut] then data[cut:].
type ciSplitReader struct {
	data []byte
	cut  int
	step int // 0 = first chunk pending
}

func (r *ciSplitReader) Read(p []byte) (int, error) {
	if r.step == 0 {
		r.step = 1
		n := r.cut
		if n > len(p) {
			n = len(p)
		}
		copy(p, r.data[:n])
		return n, nil
	}
	if r.step == 1 {
		r.step = 2
		n := len(r.data) - r.cut
		if n > len(p) {
			n = len(p)
		}
		copy(p, r.data[r.cut:])
		return n, nil
	}
	return 0, io.EOF
}

func ciAssertSame(t *testing.T, want, got []ciEntry, label string) {
	t.Helper()
	if !reflect.DeepEqual(want, got) {
		for i := 0; i < len(want) || i < len(got); i++ {
			var w, g ciEntry
			if i < len(want) {
				w = want[i]
			}
			if i < len(got) {
				g = got[i]
			}
			if !reflect.DeepEqual(w, g) {
				t.Fatalf("%s: first trace difference at entry %d\n  memory: %#v\n  chunked: %#v", label, i, w, g)
			}
		}
		t.Fatalf("%s: trace length differs (memory %d, chunked %d)", label, len(want), len(got))
	}
}

// ciCorpus holds small streams that exercise every state machine and
// every boundary-sensitive sequence. Valid and invalid inputs are both
// included: chunking must neither invent nor hide an error.
var ciCorpus = []string{
	// The exact complaint from the field: ]] followed by a space and >.
	`<message><body>stuck a[b[i]] &gt; 0</body></message>`,
	`<a>stuck a[b[i]] > 0 => rollback</a>`,
	// True ]]> in ordinary text must be reported at the same place.
	`<a>x]]>y</a>`,
	`<a>x]]&gt;y</a>`, // escaped, fine
	`<a>] ]>x</a>`,    // not a contiguous ]]>
	`<a>]]</a>`,
	`<a>]></a>`,
	// CDATA terminator split across every kind of boundary.
	`<a><![CDATA[abc]]>def</a>`,
	`<a><![CDATA[unterminated`,
	`<a><![CDATA[]]></a>`,
	// Line endings, including CRLF split between reads.
	"<a>line1\nline2\r\nline3\rline4</a>",
	"<a>\r\n</a>",
	// Multi-byte UTF-8 split mid-rune by byte-at-a-time reads.
	`<a>café 😀 αβγ</a>`,
	`<a attr="é😀"/>`,
	// Entities of every shape.
	`<a attr="v&amp;w&quot;x&apos;y&lt;z&gt;"/>`,
	`<a attr="v&#65;w&#x42;"/>`,
	`<a>&amp;&lt;&gt;&quot;&apos;</a>`,
	`<a attr="v&bad;w"/>`,
	`<a>&no-semicolon</a>`,
	// Markup errors.
	`<a><b></a></b>`,
	`<a></b>`,
	`<a>`,
	`<a attr=1>`,
	`<a attr="x"`,
	`<a/`,
	`<a/b>`,
	`<a::b/>`,
	`<a:/>`,
	`<:a/>`,
	// Comments, PIs, directives.
	`<?xml version="1.0" encoding="UTF-8"?>
<root xmlns="urn:example"><a/></root>`,
	`<!-- hello --><a/>`,
	`<!-- a--b --><a/>`,
	`<?pi target inst data ?><a/>`,
	`<!DOCTYPE root [<!ELEMENT root ANY>]><root/>`,
	`<!DOCTYPE html><html><head><title>t</title></head></html>`,
	// Namespaces with prefixes (this fork's strict colon handling).
	`<domain:check xmlns:domain="urn:d"><domain:name>x</domain:name></domain:check>`,
	`<epp xmlns="urn:epp"><command><check/></command></epp>`,
	// Whitespace and control characters.
	"<a>\t \n  </a>",
	"<a>x\x01y</a>",
	`<a attr="a	b"/>`,
	// Empty and tiny inputs.
	``,
	`<`,
	`<>`,
	`<a/>`,
	`<a></a>`,
	`text only`,
	`   `,
}

func ciCutters(data []byte) []struct {
	name string
	read func() io.Reader
} {
	var cutters []struct {
		name string
		read func() io.Reader
	}
	for n := 1; n <= 24; n++ {
		n := n
		cutters = append(cutters, struct {
			name string
			read func() io.Reader
		}{fmt.Sprintf("fixed-%d", n), func() io.Reader { return &ciFixedReader{data: data, n: n} }})
	}
	for seed := int64(1); seed <= 30; seed++ {
		seed := seed
		cutters = append(cutters, struct {
			name string
			read func() io.Reader
		}{fmt.Sprintf("rand-1-16-seed%d", seed), func() io.Reader {
			return &ciRandReader{data: data, rng: rand.New(rand.NewSource(seed)), min: 1, max: 16}
		}})
		cutters = append(cutters, struct {
			name string
			read func() io.Reader
		}{fmt.Sprintf("rand-1-64-seed%d", seed), func() io.Reader {
			return &ciRandReader{data: data, rng: rand.New(rand.NewSource(seed + 1000)), min: 1, max: 64}
		}})
	}
	// Every two-way split point for small inputs: this places a chunk
	// boundary at every byte, not just at periodic intervals. The
	// endpoints are equivalent to a single read and are covered by the
	// fixed-size cutters.
	if len(data) <= 400 {
		for cut := 1; cut < len(data); cut++ {
			cut := cut
			cutters = append(cutters, struct {
				name string
				read func() io.Reader
			}{fmt.Sprintf("split-%d", cut), func() io.Reader { return &ciSplitReader{data: data, cut: cut} }})
		}
	}
	return cutters
}

func TestChunkInvarianceCorpus(t *testing.T) {
	for _, raw := range ciCorpus {
		data := []byte(raw)
		for _, rawMode := range []bool{false, true} {
			mode := "Token"
			if rawMode {
				mode = "RawToken"
			}
			want := ciSnapshot(t, bytes.NewReader(data), rawMode)
			for _, c := range ciCutters(data) {
				got := ciSnapshot(t, c.read(), rawMode)
				ciAssertSame(t, want, got, fmt.Sprintf("%s/%s/%s input=%q", mode, c.name, mode, truncateForLog(raw, 80)))
			}
		}
	}
}

func truncateForLog(s string, n int) string {
	if len(s) <= n {
		return s
	}
	return s[:n] + "..."
}

// TestChunkInvarianceSamples runs the same comparison on the repository's
// XMPP capture samples with the xmppreplay cutting strategies plus
// exhaustive fixed sizes.
func TestChunkInvarianceSamples(t *testing.T) {
	for _, rel := range []string{
		filepath.Join("examples", "xmppreplay", "testdata", "room.xml"),
		filepath.Join("examples", "xmppreplay", "testdata", "presence.xml"),
	} {
		data, err := os.ReadFile(rel)
		if err != nil {
			t.Skipf("sample %s not available: %v", rel, err)
		}
		want := ciSnapshot(t, bytes.NewReader(data), false)
		for n := 1; n <= 32; n++ {
			n := n
			got := ciSnapshot(t, &ciFixedReader{data: data, n: n}, false)
			ciAssertSame(t, want, got, fmt.Sprintf("%s fixed-%d", rel, n))
		}
		for seed := int64(1); seed <= 40; seed++ {
			got := ciSnapshot(t, &ciRandReader{data: data, rng: rand.New(rand.NewSource(seed)), min: 1, max: 16}, false)
			ciAssertSame(t, want, got, fmt.Sprintf("%s rand-seed%d", rel, seed))
		}
		// A few large-read cuttings (bigger than the parser's usual
		// name windows but still fragmented relative to the file).
		for _, n := range []int{64, 100, 256, 1024, 4096} {
			got := ciSnapshot(t, &ciFixedReader{data: data, n: n}, false)
			ciAssertSame(t, want, got, fmt.Sprintf("%s fixed-%d", rel, n))
		}
	}
}

// TestChunkInvarianceFuzz feeds deterministic pseudo-random byte streams
// (biased toward markup-significant bytes) and checks memory vs byte-at-a
// -time and random chunking. This covers malformed inputs that the
// hand-written corpus misses.
func TestChunkInvarianceFuzz(t *testing.T) {
	alphabet := []byte("<>&/?![]=:;\"' \r\n\t-abcxyzABC012é😀")
	rng := rand.New(rand.NewSource(20261209))
	for iter := 0; iter < 1500; iter++ {
		n := rng.Intn(180)
		data := make([]byte, n)
		for i := range data {
			if rng.Intn(3) == 0 {
				data[i] = alphabet[rng.Intn(len(alphabet))]
			} else {
				data[i] = byte(rng.Intn(256))
			}
		}
		want := ciSnapshot(t, bytes.NewReader(data), false)
		gotByte := ciSnapshot(t, &ciFixedReader{data: data, n: 1}, false)
		ciAssertSame(t, want, gotByte, fmt.Sprintf("fuzz-%d byte", iter))
		gotRand := ciSnapshot(t, &ciRandReader{data: data, rng: rand.New(rand.NewSource(int64(iter + 7))), min: 1, max: rng.Intn(20) + 1}, false)
		ciAssertSame(t, want, gotRand, fmt.Sprintf("fuzz-%d rand", iter))
		if iter < 300 {
			wantRaw := ciSnapshot(t, bytes.NewReader(data), true)
			gotRaw := ciSnapshot(t, &ciFixedReader{data: data, n: rng.Intn(7) + 1}, true)
			ciAssertSame(t, wantRaw, gotRaw, fmt.Sprintf("fuzz-%d raw", iter))
		}
	}
}

// TestChunkAllocBudget guards the allocation reduction required for the
// fragmented presence path: fewer than 0.108 heap allocations per input
// byte (the pre-fix code measured ~0.149).
func TestChunkAllocBudget(t *testing.T) {
	data, err := os.ReadFile(filepath.Join("examples", "xmppreplay", "testdata", "presence.xml"))
	if err != nil {
		t.Skipf("presence sample not available: %v", err)
	}
	allocs := testing.AllocsPerRun(10, func() {
		d := xml.NewDecoder(&ciRandReader{data: data, rng: rand.New(rand.NewSource(99)), min: 1, max: 16})
		for {
			_, err := d.Token()
			if err != nil {
				return
			}
		}
	})
	perByte := allocs / float64(len(data))
	t.Logf("fragmented presence: %.0f allocs/decode, %.4f allocs/byte", allocs, perByte)
	if perByte >= 0.108 {
		t.Fatalf("allocation rate %.4f/byte is not below 0.108", perByte)
	}
}

// Command xmppreplay decodes a captured XMPP stream twice: once from
// memory and once the way it arrives from a socket, in small reads,
// and reports where the two disagree.
//
//	go run ./examples/xmppreplay [-min 1] [-max 16] [-n 20] [-alloc file] [file]
package main

import (
	"bytes"
	"errors"
	"flag"
	"fmt"
	"io"
	"math/rand"
	"os"
	"runtime"

	"github.com/nbio/xml"
)

type packets struct {
	data     []byte
	rng      *rand.Rand
	min, max int
}

func (p *packets) Read(b []byte) (int, error) {
	if len(p.data) == 0 {
		return 0, io.EOF
	}
	n := p.min + p.rng.Intn(p.max-p.min+1)
	n = min(n, len(p.data), len(b))
	copy(b, p.data[:n])
	p.data = p.data[n:]
	return n, nil
}

func describe(d *xml.Decoder, t xml.Token, err error) string {
	line, col := d.InputPos()
	at := fmt.Sprintf(" (offset %d, line %d col %d)", d.InputOffset(), line, col)
	if err != nil {
		var se *xml.SyntaxError
		if errors.As(err, &se) {
			return fmt.Sprintf("error on line %d: %s", se.Line, se.Msg) + at
		}
		return err.Error() + at
	}
	switch t := t.(type) {
	case xml.StartElement:
		return fmt.Sprintf("<%s> %d attrs", t.Name.Local, len(t.Attr)) + at
	case xml.EndElement:
		return fmt.Sprintf("</%s>", t.Name.Local) + at
	case xml.CharData:
		return fmt.Sprintf("text %q", string(t)) + at
	default:
		return fmt.Sprintf("%T", t) + at
	}
}

func decode(r io.Reader) []string {
	d := xml.NewDecoder(r)
	var out []string
	for {
		t, err := d.Token()
		out = append(out, describe(d, t, err))
		if err != nil {
			return out
		}
	}
}

func main() {
	lo := flag.Int("min", 1, "smallest read size")
	hi := flag.Int("max", 16, "largest read size")
	n := flag.Int("n", 20, "number of random cuttings")
	alloc := flag.String("alloc", "examples/xmppreplay/testdata/presence.xml", "stream used for the allocation count")
	flag.Parse()
	name := "examples/xmppreplay/testdata/room.xml"
	if flag.NArg() > 0 {
		name = flag.Arg(0)
	}
	data, err := os.ReadFile(name)
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	want := decode(bytes.NewReader(data))
	fmt.Printf("input: %d bytes, %d tokens from memory, last: %s\n", len(data), len(want)-1, want[len(want)-1])

	differ := 0
	var first string
	for i := 0; i < *n; i++ {
		got := decode(&packets{data: data, rng: rand.New(rand.NewSource(int64(i + 1))), min: *lo, max: *hi})
		for k := 0; k < len(want) || k < len(got); k++ {
			var w, g string
			if k < len(want) {
				w = want[k]
			}
			if k < len(got) {
				g = got[k]
			}
			if w != g {
				differ++
				if first == "" {
					first = fmt.Sprintf("cutting %d, token %d:\n  memory: %s\n  socket: %s", i+1, k, w, g)
				}
				break
			}
		}
	}
	fmt.Printf("socket reads of %d..%d bytes: %d/%d cuttings disagree with memory\n", *lo, *hi, differ, *n)
	if first != "" {
		fmt.Println(first)
	}

	adata, err := os.ReadFile(*alloc)
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	var before, after runtime.MemStats
	runtime.GC()
	runtime.ReadMemStats(&before)
	d := xml.NewDecoder(&packets{data: adata, rng: rand.New(rand.NewSource(99)), min: *lo, max: *hi})
	var derr error
	for {
		if _, derr = d.Token(); derr != nil {
			break
		}
	}
	runtime.ReadMemStats(&after)
	if derr != io.EOF {
		fmt.Printf("%s: decode stopped early: %v\n", *alloc, derr)
	}
	fmt.Printf("%s: %d bytes, heap allocations per input byte (socket reads): %.4f\n", *alloc, len(adata), float64(after.Mallocs-before.Mallocs)/float64(len(adata)))
}

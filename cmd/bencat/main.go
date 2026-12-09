// Command bencat inspects bencoded files: .torrent metainfo files are
// unmarshaled (keeping the raw "info" dictionary for the info-hash), any
// other file is treated as a captured stream of consecutive messages
// (for example DHT/KRPC traffic) and decoded message by message.
//
// For every file it prints what was decoded, how the input ended, and how
// many heap bytes the decoder requested while processing it.
//
//	go run ./cmd/bencat cmd/bencat/testdata/*
package main

import (
	"bytes"
	"crypto/sha1"
	"errors"
	"fmt"
	"io"
	"os"
	"runtime"
	"sort"
	"strings"

	bencode "github.com/jackpal/bencode-go"
)

type metainfo struct {
	Announce string             `bencode:"announce"`
	Created  int64              `bencode:"creation date"`
	Info     bencode.RawMessage `bencode:"info"`
}

// conn hands out data in packet-sized pieces, like a socket would.
type conn struct{ b []byte }

func (c *conn) Read(p []byte) (int, error) {
	if len(c.b) == 0 {
		return 0, io.EOF
	}
	n := copy(p[:min(len(p), 1400)], c.b)
	c.b = c.b[n:]
	return n, nil
}

func describe(v any) string {
	m, ok := v.(map[string]any)
	if !ok {
		return fmt.Sprintf("%T", v)
	}
	keys := make([]string, 0, len(m))
	for k := range m {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	s := "dict{" + strings.Join(keys, ",") + "}"
	if y, ok := m["y"].(string); ok {
		s += " y=" + y
	}
	if q, ok := m["q"].(string); ok {
		s += " q=" + q
	}
	return s
}

func ending(err error) string {
	switch {
	case err == io.EOF:
		return "end of input"
	case errors.Is(err, io.ErrUnexpectedEOF):
		return "truncated message: " + err.Error()
	default:
		return "error: " + err.Error()
	}
}

func inspect(name string, data []byte) {
	var before, after runtime.MemStats
	runtime.GC()
	runtime.ReadMemStats(&before)
	var lines []string
	if strings.HasSuffix(name, ".torrent") {
		var mi metainfo
		err := bencode.Unmarshal(&conn{data}, &mi)
		if err != nil {
			lines = append(lines, ending(err))
		} else {
			lines = append(lines, fmt.Sprintf("announce %s, info %d bytes, info-hash %x",
				mi.Announce, len(mi.Info), sha1.Sum(mi.Info)))
		}
	} else {
		dec := bencode.NewDecoder(&conn{data})
		for n := 1; ; n++ {
			v, err := dec.Decode()
			if err != nil {
				lines = append(lines, fmt.Sprintf("%d message(s), then %s", n-1, ending(err)))
				break
			}
			lines = append(lines, fmt.Sprintf("message %d: %s", n, describe(v)))
		}
	}
	runtime.ReadMemStats(&after)
	fmt.Printf("== %s\n", name)
	for _, l := range lines {
		fmt.Println("  " + l)
	}
	fmt.Printf("  input %d B, decoder heap requested %d B\n", len(data), after.TotalAlloc-before.TotalAlloc)
}

func main() {
	if len(os.Args) < 2 {
		fmt.Fprintln(os.Stderr, "usage: bencat FILE...")
		os.Exit(2)
	}
	for _, name := range os.Args[1:] {
		data, err := os.ReadFile(name)
		if err != nil {
			fmt.Fprintln(os.Stderr, err)
			os.Exit(1)
		}
		inspect(name, bytes.Clone(data))
	}
}

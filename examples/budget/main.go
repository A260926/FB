// Package main implements the budgeted decompression example.
//
// It builds two small, fully local xz streams, concatenates them with
// the padding allowed between xz streams and then drives the real
// chunk-admission API twice: once with a budget that fits both streams
// exactly, and once with an output budget covering only the first
// stream. The outcome is written as JSON to the file given on the
// command line.
package main

import (
	"bytes"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"os"

	"github.com/ulikunitz/xz"
	"github.com/ulikunitz/xz/lzma"
)

type result struct {
	Accepted  string `json:"accepted"`
	Limited   string `json:"limited"`
	Resource  string `json:"resource"`
	Used      uint64 `json:"used"`
	Requested uint64 `json:"requested"`
}

// encodeStream compresses data into one complete, self-contained xz
// stream.
func encodeStream(data []byte) ([]byte, error) {
	var buf bytes.Buffer
	w, err := (xz.WriterConfig{DictCap: 4096}).NewWriter(&buf)
	if err != nil {
		return nil, err
	}
	if _, err = w.Write(data); err != nil {
		return nil, err
	}
	if err = w.Close(); err != nil {
		return nil, err
	}
	return buf.Bytes(), nil
}

// joinStreams concatenates xz streams with the four zero padding bytes
// that the xz format permits between consecutive streams.
func joinStreams(parts ...[]byte) []byte {
	var out bytes.Buffer
	for i, p := range parts {
		if i > 0 {
			out.Write([]byte{0, 0, 0, 0})
		}
		out.Write(p)
	}
	return out.Bytes()
}

// drain reads r until it ends or stops it. A deliberately small buffer
// exercises the streaming path: admission happens per chunk, before the
// chunk payload is decoded, without an outer LimitReader and without
// buffering the whole attachment. The decoded prefix is returned
// together with the terminal error (io.EOF is reported as nil).
func drain(r io.Reader) ([]byte, error) {
	var out bytes.Buffer
	buf := make([]byte, 3)
	for {
		n, err := r.Read(buf)
		out.Write(buf[:n])
		if err != nil {
			if err == io.EOF {
				return out.Bytes(), nil
			}
			return out.Bytes(), err
		}
	}
}

func fatal(err error) {
	if err != nil {
		panic(err)
	}
}

func main() {
	if len(os.Args) != 2 {
		fmt.Fprintln(os.Stderr, "usage: budget <output-file>")
		os.Exit(2)
	}

	first, err := encodeStream([]byte("ABCDEFGH"))
	fatal(err)
	second, err := encodeStream([]byte("IJKLMNOP"))
	fatal(err)
	combined := joinStreams(first, second)

	// Exact budget: two streams, one chunk and eight output bytes
	// each. Both limits are inclusive, so both streams decode fully
	// while the Check, Index and footer of each stream are verified.
	exact, err := (xz.ReaderConfig{
		DictCap:       4096,
		MaxOutputSize: 16,
		MaxChunks:     2,
	}).NewReader(bytes.NewReader(combined))
	fatal(err)
	accepted, err := drain(exact)
	fatal(err)

	// Output budget of eight: the first stream is admitted and
	// verified as a whole, while the first chunk of the second stream
	// is rejected before any of its payload is consumed. The already
	// accepted prefix stays intact and the rejection is sticky.
	limitedReader, err := (xz.ReaderConfig{
		DictCap:       4096,
		MaxOutputSize: 8,
	}).NewReader(bytes.NewReader(combined))
	fatal(err)
	limited, err := drain(limitedReader)
	var budgetErr *lzma.BudgetError
	if !errors.As(err, &budgetErr) {
		panic(fmt.Sprintf("want *lzma.BudgetError, got %v", err))
	}
	if budgetErr.Resource != "output" || budgetErr.Used != 8 ||
		budgetErr.Requested != 8 || budgetErr.Limit != 8 {
		panic(fmt.Sprintf("unexpected budget details %+v", budgetErr))
	}
	if n, e := limitedReader.Read(make([]byte, 4)); n != 0 || e != err {
		panic("budget rejection must be sticky and return the same error")
	}

	payload, err := json.Marshal(result{
		Accepted:  string(accepted),
		Limited:   string(limited),
		Resource:  budgetErr.Resource,
		Used:      budgetErr.Used,
		Requested: budgetErr.Requested,
	})
	fatal(err)
	if err = os.WriteFile(os.Args[1], payload, 0o644); err != nil {
		panic(err)
	}
}

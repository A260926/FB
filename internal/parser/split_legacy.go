package parser

import (
	"bytes"
	"io"
)

// splitFunc is a split function for a bufio.Scanner that splits a sequence of
// bytes into SSE events. Each event ends with two consecutive newlines.
// The input must have its line endings normalized to "\n" (see lfReader).
//
// It is retained for the package's own split-function tests; the streaming
// Parser uses splitSSE, which handles all line endings (including sequences
// split across reads) directly.
func splitFunc(data []byte, atEOF bool) (advance int, token []byte, err error) {
	if len(data) == 0 {
		return 0, nil, nil
	}

	var start int
	for {
		index := bytes.IndexByte(data[advance:], '\n')
		if index == -1 {
			advance = len(data)
			break
		}
		advance += index + 1
		if index == 0 {
			// If it was a blank line, skip it.
			start++
		}
		// We've reached the end of data or a second newline follows and the line isn't blank.
		// The latter means we have an event.
		if advance == len(data) || (data[advance] == '\n' && index > 0) {
			break
		}
	}

	if l := len(data); advance == l && !atEOF {
		// We have reached the end of the buffer but have not yet seen two consecutive
		// newlines, so we request more data.
		return 0, nil, nil
	} else if advance < l {
		// We have found the blank line. Consume it.
		advance++
	}

	token = data[start:advance]

	return advance, token, nil
}

var (
	crlf = []byte("\r\n")
	cr   = []byte("\r")
	lf   = []byte("\n")
)

// lfReader converts the "\r\n" and "\r" line endings allowed by the
// Event Stream standard to "\n", so that the scanner only has to look
// for a single byte.
//
// NOTE: this per-Read replacement does not keep a CRLF sequence together
// when it is cut across two Read calls. It is only used by the legacy
// split-function tests; production parsing goes through splitSSE.
type lfReader struct {
	r io.Reader
}

func (l *lfReader) Read(p []byte) (int, error) {
	n, err := l.r.Read(p)
	if n == 0 {
		return n, err
	}

	b := bytes.ReplaceAll(p[:n], crlf, lf)
	b = bytes.ReplaceAll(b, cr, lf)

	return copy(p, b), err
}

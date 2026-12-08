package eventsource

import (
	"io"
)

const lineReaderMinRead = 512

// lineReader splits an event stream into lines. As required by the SSE
// specification, any of "\r\n", "\r" or "\n" terminates a line. Lines are
// returned without their terminator.
type lineReader struct {
	r      io.Reader
	buf    []byte
	start  int   // offset in buf of the first byte of the line being assembled
	scan   int   // offset up to which buf has already been searched for a terminator
	skipLF bool  // the previous line ended with CR, so an LF right after it is part of that terminator
	err    error // sticky error from r
}

func newLineReader(r io.Reader) *lineReader {
	return &lineReader{r: r, buf: make([]byte, 0, 4096)}
}

// ReadLine returns the next complete line. A trailing fragment that is not
// terminated before the underlying reader fails is dropped, and the reader's
// error is returned instead.
func (lr *lineReader) ReadLine() (string, error) {
	for {
		if lr.skipLF && lr.scan < len(lr.buf) {
			// The CR that ended the previous line may have been the last byte of an
			// earlier read, so its LF can only be recognised once more input arrives.
			lr.skipLF = false
			if lr.buf[lr.scan] == '\n' {
				lr.scan++
				lr.start = lr.scan
			}
		}
		for i := lr.scan; i < len(lr.buf); i++ {
			c := lr.buf[i]
			if c != '\r' && c != '\n' {
				continue
			}
			line := string(lr.buf[lr.start:i])
			lr.start, lr.scan = i+1, i+1
			lr.skipLF = c == '\r'
			return line, nil
		}
		lr.scan = len(lr.buf)
		if lr.err != nil {
			return "", lr.err
		}
		lr.fill()
	}
}

func (lr *lineReader) fill() {
	if cap(lr.buf)-len(lr.buf) < lineReaderMinRead {
		if lr.start == len(lr.buf) {
			// Everything buffered has been handed out; reuse the buffer from the beginning.
			lr.buf = lr.buf[:0]
			lr.start = 0
		} else {
			grown := make([]byte, len(lr.buf), 2*cap(lr.buf)+lineReaderMinRead)
			copy(grown, lr.buf)
			lr.buf = grown
		}
	}
	n, err := lr.r.Read(lr.buf[len(lr.buf):cap(lr.buf)])
	lr.buf = lr.buf[:len(lr.buf)+n]
	if err != nil {
		lr.err = err
	}
}

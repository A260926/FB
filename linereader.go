package eventsource

import (
	"io"
)

const lineReaderReadSize = 4096

// lineReader splits an event stream into lines. As required by the SSE
// specification, any of "\r\n", "\r" or "\n" terminates a line. Lines are
// returned without their terminator.
//
// Only the single, currently unterminated line is retained between reads, so
// memory use is bounded by the longest line rather than by the length of the
// stream. Every returned line is a copy that is independent of the internal
// buffers, so it stays valid after subsequent reads.
type lineReader struct {
	r    io.Reader
	buf  []byte // scratch space for the latest Read from r
	line []byte // the unterminated line assembled so far
	pos  int    // offset in buf of the first byte not yet consumed
	end  int    // offset in buf one past the last valid byte
	err  error  // sticky error from r
	crLF bool   // the previous line ended with CR, so a following LF is part of that terminator
}

func newLineReader(r io.Reader) *lineReader {
	return &lineReader{r: r, buf: make([]byte, lineReaderReadSize)}
}

// ReadLine returns the next complete line. A trailing fragment that is not
// terminated before the underlying reader fails is dropped, and the reader's
// error is returned instead.
func (lr *lineReader) ReadLine() (string, error) {
	for {
		if lr.crLF {
			// The CR that ended the previous line may have been the last buffered
			// byte, so its LF can only be recognised once more input arrives.
			if lr.pos >= lr.end {
				if !lr.fill() {
					return "", lr.err
				}
				continue
			}
			lr.crLF = false
			if lr.buf[lr.pos] == '\n' {
				lr.pos++
			}
		}
		for i := lr.pos; i < lr.end; i++ {
			c := lr.buf[i]
			if c != '\r' && c != '\n' {
				continue
			}
			line := lr.emit(i)
			lr.pos = i + 1
			lr.crLF = c == '\r'
			return line, nil
		}
		// No terminator in the buffered bytes: keep the fragment and read more.
		lr.line = append(lr.line, lr.buf[lr.pos:lr.end]...)
		lr.pos = lr.end
		if !lr.fill() {
			// The unterminated trailing fragment is discarded, along with its buffer.
			lr.line = lr.line[:0]
			return "", lr.err
		}
	}
}

// emit materializes the line whose bytes run up to, but not including, the
// terminator at buf[i].
func (lr *lineReader) emit(i int) string {
	if len(lr.line) == 0 {
		// The whole line sat inside the read buffer; copy it so it outlives the next fill.
		return string(lr.buf[lr.pos:i])
	}
	lr.line = append(lr.line, lr.buf[lr.pos:i]...)
	line := string(lr.line)
	lr.line = lr.line[:0]
	return line
}

// fill reads the next chunk into the scratch buffer, overwriting whatever was
// there (all previously buffered bytes have been consumed or moved into line).
// It reports whether any new bytes were produced.
func (lr *lineReader) fill() bool {
	if lr.err != nil {
		return false
	}
	for {
		n, err := lr.r.Read(lr.buf)
		lr.pos, lr.end = 0, n
		if err != nil {
			lr.err = err
		}
		if n > 0 {
			return true
		}
		if err != nil {
			return false
		}
		// A Reader may return (0, nil); per the io.Reader contract, try again.
	}
}

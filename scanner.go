package jstream

import (
	"io"
)

const (
	chunk    = 4095 // ~4k
	maxUint  = ^uint(0)
	maxInt   = int64(maxUint >> 1)
	nullByte = byte(0)
)

type scanner struct {
	r         io.Reader
	pos       int64  // position in reader
	end       int64  // reader position at EOF, maxInt until known
	buf       []byte // sliding window: buf[0] is the lookback byte, buffered data follows
	ifill     int    // number of buffered bytes following the lookback slot
	ipos      int    // index in buf of the current byte
	readerErr error  // underlying reader error, if any

	// line bookkeeping for the current byte. line is 1-based and
	// lineStart is the reader offset of the first byte on the line.
	// The prev* fields restore state when back() re-crosses a newline;
	// only a single byte of lookback is guaranteed.
	line          int64
	lineStart     int64
	prevLine      int64
	prevLineStart int64
}

func newScanner(r io.Reader) *scanner {
	return &scanner{
		r:         r,
		end:       maxInt,
		buf:       make([]byte, chunk+1),
		line:      1,
		lineStart: 0,
	}
}

// remaining returns the number of unread bytes
// if EOF for the underlying reader has not yet been found,
// maximum possible integer value will be returned
func (s *scanner) remaining() int64 {
	if s.end == maxInt {
		return maxInt
	}
	return s.end - s.pos
}

// read byte at current position (without advancing)
func (s *scanner) cur() byte { return s.buf[s.ipos] }

// read next byte
func (s *scanner) next() byte {
	if s.pos >= s.end {
		return nullByte
	}
	if s.ipos >= s.ifill && !s.fill() {
		return nullByte
	}
	left := s.buf[s.ipos]
	s.ipos++
	s.pos++
	if left == '\n' {
		s.prevLine = s.line
		s.prevLineStart = s.lineStart
		s.line++
		// the new current byte starts the line; its reader offset is pos-1
		s.lineStart = s.pos - 1
	}
	return s.buf[s.ipos]
}

// back undoes a previous call to next(), moving backward one byte in the internal buffer.
// as we only guarantee a lookback buffer size of one, any subsequent calls to back()
// before calling next() may panic
func (s *scanner) back() {
	if s.ipos <= 0 {
		panic("back buffer exhausted")
	}
	s.ipos--
	s.pos--
	if s.buf[s.ipos] == '\n' {
		s.line = s.prevLine
		s.lineStart = s.prevLineStart
	}
}

// ensure reports whether at least n unread bytes follow the current
// position, reading ahead from the underlying reader if needed
func (s *scanner) ensure(n int64) bool {
	for int64(s.ifill-s.ipos) < n {
		// compact the current byte and unread suffix to the front,
		// reusing the fixed backing array
		copy(s.buf, s.buf[s.ipos:s.ifill+1])
		s.ifill -= s.ipos
		s.ipos = 0

		nn, _ := s.readInto(s.buf[s.ifill+1:])
		if nn < 0 {
			return false
		}
		s.ifill += nn
	}
	return true
}

// fill reads the next bytes into buf[1:], retaining the current byte
// as the buf[0] lookback. The current byte is captured before the read
// because the read overwrites its slot; scanner state is only updated
// on success, so a reader-exhausted fill leaves a valid back()
// position. It reuses the fixed backing array and never allocates.
func (s *scanner) fill() bool {
	cur := s.buf[s.ipos]
	nn, _ := s.readInto(s.buf[1:])
	if nn < 0 {
		return false
	}
	s.buf[0] = cur
	s.ifill = nn
	s.ipos = 0
	return true
}

// readInto reads the next non-empty chunk into p, returning the number
// of bytes read, or -1 after recording the end position if the reader
// is exhausted
func (s *scanner) readInto(p []byte) (int, error) {
	for {
		n, err := s.r.Read(p)
		if n > 0 {
			return n, nil
		}
		switch err {
		case nil: // no data and no error, retry
			continue
		case io.EOF: // reader is exhausted
		default: // unexpected reader error
			s.readerErr = err
		}
		s.end = s.pos
		return -1, err
	}
}

// linePos returns the 1-based line and column of the current byte
func (s *scanner) linePos() (int, int) {
	return int(s.line), int(s.pos - s.lineStart)
}

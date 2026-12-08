package jstream

import (
	"bytes"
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
	ipos      int64  // internal buffer position
	ifill     int64  // internal buffer fill
	end       int64  // reader position at EOF, maxInt until known
	buf       []byte // internal buffer; buf[0] holds the lookback byte
	readerErr error  // underlying reader error, if any

	// line bookkeeping for bytes already dropped from buf
	lines   int   // newlines dropped
	lineEnd int64 // reader position just past the last dropped newline
}

func newScanner(r io.Reader) *scanner {
	return &scanner{
		r:   r,
		end: maxInt,
		buf: make([]byte, 1, chunk+1),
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
	s.ipos++
	s.pos++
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
}

// ensure reports whether at least n unread bytes follow the current
// position, reading ahead from the underlying reader if needed
func (s *scanner) ensure(n int64) bool {
	for s.ifill-s.ipos < n {
		p := s.read()
		if p == nil {
			return false
		}
		s.buf = append(s.buf[s.ipos:s.ifill+1:s.ifill+1], p...)
		s.ifill -= s.ipos
		s.ifill += int64(len(p))
		s.ipos = 0
	}
	return true
}

// fill replaces the consumed contents of the internal buffer with the
// next chunk from the underlying reader, keeping the current byte as
// lookback. It returns false once the reader is exhausted.
func (s *scanner) fill() bool {
	p := s.read()
	if p == nil {
		return false
	}
	s.drop()
	s.buf = append(s.buf[s.ipos:s.ipos+1:s.ipos+1], p...)
	s.ipos = 0
	s.ifill = int64(len(p))
	return true
}

// read returns the next non-empty chunk from the underlying reader, or
// nil after recording the end position if the reader is exhausted
func (s *scanner) read() []byte {
	p := make([]byte, chunk)
	for {
		n, err := s.r.Read(p)
		if n > 0 {
			return p[:n]
		}
		switch err {
		case nil: // no data and no error, retry
			continue
		case io.EOF: // reader is exhausted
		default: // unexpected reader error
			s.readerErr = err
		}
		s.end = s.pos
		return nil
	}
}

// drop accounts for newlines in the consumed part of the internal
// buffer (up to and including the current byte) before it is discarded
func (s *scanner) drop() {
	seg := s.buf[1 : s.ipos+1]
	if n := bytes.Count(seg, newline); n > 0 {
		s.lines += n
		s.lineEnd = s.pos - s.ipos + int64(bytes.LastIndexByte(seg, '\n')) + 1
	}
}

// linePos returns the 1-based line and column of the current byte
func (s *scanner) linePos() (int, int) {
	var seg []byte
	if s.ipos > 1 {
		seg = s.buf[1:s.ipos]
	}
	line, start := s.lines, s.lineEnd
	if n := bytes.Count(seg, newline); n > 0 {
		line += n
		start = s.pos - s.ipos + int64(bytes.LastIndexByte(seg, '\n')) + 1
	}
	return line + 1, int(s.pos - start)
}

var newline = []byte{'\n'}

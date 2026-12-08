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
		s.drop()
		// compact the buffer in place, keeping the current byte and
		// any unread bytes
		keep := s.ifill - s.ipos + 1
		copy(s.buf, s.buf[s.ipos:s.ipos+keep])
		s.buf = s.buf[:keep]
		s.ipos = 0
		s.ifill = keep - 1
		// grow the buffer if it cannot hold another chunk
		if int64(cap(s.buf))-keep < n {
			nb := make([]byte, keep, 2*(keep+n))
			copy(nb, s.buf)
			s.buf = nb
		}
		if !s.read() {
			return false
		}
		s.ifill = int64(len(s.buf)) - 1
	}
	return true
}

// fill replaces the consumed contents of the internal buffer with the
// next chunk from the underlying reader, keeping the current byte as
// lookback. It returns false once the reader is exhausted.
func (s *scanner) fill() bool {
	s.drop()
	// compact the buffer in place, keeping only the current byte as
	// lookback, then read into the spare capacity
	s.buf[0] = s.buf[s.ipos]
	s.buf = s.buf[:1]
	s.ipos = 0
	s.ifill = 0
	if !s.read() {
		return false
	}
	s.ifill = int64(len(s.buf)) - 1
	return true
}

// read reads the next chunk from the underlying reader into the spare
// capacity of the internal buffer. It returns false once the reader is
// exhausted, after recording the end position.
func (s *scanner) read() bool {
	for {
		n, err := s.r.Read(s.buf[len(s.buf):cap(s.buf)])
		if n > 0 {
			s.buf = s.buf[:len(s.buf)+n]
			return true
		}
		switch err {
		case nil: // no data and no error, retry
			continue
		case io.EOF: // reader is exhausted
		default: // unexpected reader error
			s.readerErr = err
		}
		s.end = s.pos + (s.ifill - s.ipos)
		return false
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

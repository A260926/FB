// Copyright (c) quickfixengine.org  All rights reserved.
//
// This file may be distributed under the terms of the quickfixengine.org
// license as defined by quickfixengine.org and appearing in the file
// LICENSE included in the packaging of this file.
//
// This file is provided AS IS with NO WARRANTY OF ANY KIND, INCLUDING
// THE WARRANTY OF DESIGN, MERCHANTABILITY AND FITNESS FOR A
// PARTICULAR PURPOSE.
//
// See http://www.quickfixengine.org/LICENSE for licensing information.
//
// Contact ask@quickfixengine.org if any conditions of this licensing
// are not clear to you.

package quickfix

import (
	"bytes"
	"io"
	"time"
)

const (
	// defaultBufSize is the initial working buffer size and the minimum amount
	// of spare capacity requested from the reader.
	defaultBufSize = 4096

	// maxBodyLengthDigits is the largest number of digits accepted in a
	// BodyLength (9=) field.
	maxBodyLengthDigits = 9

	// maxFrameBodyLength caps the body length a single frame may declare. It
	// keeps unrelated noise that happens to look like a frame header from
	// forcing the parser to retain an unbounded amount of input. It sits above
	// the largest frames this reader is expected to carry (snapshots close to
	// a megabyte) with headroom, yet far below what a malformed 9-digit
	// declaration could otherwise reserve.
	maxFrameBodyLength = 2 << 20

	// checksumFieldLen is the length of a complete checksum field: "10=",
	// three digits and the trailing field delimiter.
	checksumFieldLen = 7

	// maxRetainedBuffer is the largest backing allocation kept around once a
	// buffer has been fully drained. Larger allocations are released so the
	// parser's footprint returns to its steady-state size after a big frame.
	maxRetainedBuffer = 64 * defaultBufSize
)

var (
	fieldDelim = byte('\001')

	// startMarker begins a FIX frame.
	startMarker = []byte("8=")

	// bodyLengthMarker begins the BodyLength field, which must immediately
	// follow the BeginString field.
	bodyLengthMarker = []byte("9=")

	// acceptedBeginStrings is the complete set of BeginString values the
	// reader accepts. Any other version is treated as noise and skipped.
	acceptedBeginStrings = [][]byte{
		[]byte(BeginStringFIX40),
		[]byte(BeginStringFIX41),
		[]byte(BeginStringFIX42),
		[]byte(BeginStringFIX43),
		[]byte(BeginStringFIX44),
		[]byte(BeginStringFIXT11),
	}
)

type parser struct {
	// bigBuffer backs buffer, which holds bytes read from the reader and not
	// yet consumed.
	bigBuffer, buffer []byte
	reader            io.Reader
	lastRead          time.Time

	// pending is set once a valid frame header has been found; the parser is
	// then waiting for bytes up to the declared end of that frame. While
	// pending, buffer starts at the frame's BeginString field.
	pending bool
	// candEnd is the offset just past the checksum field of the pending
	// frame, relative to the start of buffer.
	candEnd int

	// eof records that the reader has ended and readErr is the error it ended
	// with (io.EOF for a normal end of stream).
	eof     bool
	readErr error
}

func newParser(reader io.Reader) *parser {
	return &parser{reader: reader}
}

// readMore reads the next chunk of input. It allocates additional storage only
// when the current buffer is exhausted, and when a frame is pending it grows
// to at most the size that frame needs.
func (p *parser) readMore() (int, error) {
	if len(p.buffer) == cap(p.buffer) {
		newCap := 2 * cap(p.buffer)
		if newCap < defaultBufSize {
			newCap = defaultBufSize
		}
		if p.pending && newCap > p.candEnd {
			newCap = p.candEnd
		}
		if newCap < len(p.buffer)+1 {
			newCap = len(p.buffer) + 1
		}
		newBuffer := make([]byte, len(p.buffer), newCap)
		copy(newBuffer, p.buffer)
		p.bigBuffer = newBuffer
		p.buffer = newBuffer
	}

	n, e := p.reader.Read(p.buffer[len(p.buffer):cap(p.buffer)])
	p.lastRead = time.Now()
	p.buffer = p.buffer[:len(p.buffer)+n]
	if e != nil {
		p.eof = true
		p.readErr = e
	}
	return n, e
}

// discard drops n consumed bytes from the front of buffer.
func (p *parser) discard(n int) {
	if n <= 0 {
		return
	}
	oldCap := cap(p.buffer)
	p.buffer = p.buffer[n:]
	if len(p.buffer) == 0 {
		// The whole allocation was consumed. Release a large one immediately
		// so a big frame does not pin memory until the next read.
		if oldCap > maxRetainedBuffer {
			p.bigBuffer = nil
			p.buffer = nil
		}
		return
	}
	// Compact only once the remainder is a small fraction of a large buffer.
	// Waiting for that keeps the copy cost amortized over the bytes consumed
	// instead of recopying most of a buffer for every small discard.
	if oldCap > maxRetainedBuffer && oldCap > 4*len(p.buffer) {
		size := len(p.buffer)
		if size < defaultBufSize {
			size = defaultBufSize
		}
		compacted := make([]byte, len(p.buffer), size)
		copy(compacted, p.buffer)
		p.bigBuffer = compacted
		p.buffer = compacted
	}
}

// endError returns the error the parser reports when no more input can produce
// a message.
func (p *parser) endError() error {
	if p.readErr != nil && p.readErr != io.EOF {
		return p.readErr
	}
	return io.EOF
}

// matchesBeginString reports whether b begins with an accepted BeginString
// followed by the field delimiter. needMore is true when the bytes seen so
// far are still a prefix of an accepted BeginString and could yet match.
func matchesBeginString(b []byte) (matched bool, needMore bool) {
	for _, beginString := range acceptedBeginStrings {
		if len(b) < len(beginString) {
			if bytes.HasPrefix(beginString, b) {
				needMore = true
			}
			continue
		}
		if !bytes.Equal(b[:len(beginString)], beginString) {
			continue
		}
		if len(b) == len(beginString) {
			needMore = true
			continue
		}
		if b[len(beginString)] == fieldDelim {
			return true, false
		}
	}
	return false, needMore
}

// candidateHeader inspects the bytes at the front of buffer, which must start
// with "8=". When the header is valid it returns the offset of the first body
// byte and the declared body length. Otherwise it reports whether more bytes
// are needed to decide, or that the candidate is not a frame header.
func (p *parser) candidateHeader() (bodyStart, bodyLength int, needMore, ok bool) {
	b := p.buffer
	rest := b[2:]

	matched, more := matchesBeginString(rest)
	if !matched {
		return 0, 0, more, false
	}

	beginLen := 0
	for _, beginString := range acceptedBeginStrings {
		if len(rest) > len(beginString) &&
			rest[len(beginString)] == fieldDelim &&
			bytes.Equal(rest[:len(beginString)], beginString) {
			beginLen = len(beginString) + 1
			break
		}
	}
	i := 2 + beginLen

	if len(b) < i+len(bodyLengthMarker) {
		return 0, 0, true, false
	}
	if !bytes.Equal(b[i:i+len(bodyLengthMarker)], bodyLengthMarker) {
		return 0, 0, false, false
	}
	i += len(bodyLengthMarker)

	value, digits := 0, 0
	for {
		if i >= len(b) {
			return 0, 0, true, false
		}
		c := b[i]
		if c == fieldDelim {
			if digits == 0 || value == 0 {
				return 0, 0, false, false
			}
			return i + 1, value, false, true
		}
		if c < '0' || c > '9' {
			return 0, 0, false, false
		}
		digits++
		if digits > maxBodyLengthDigits {
			return 0, 0, false, false
		}
		value = value*10 + int(c-'0')
		i++
	}
}

// validChecksumField reports whether b is a complete checksum field. The
// checksum value is not verified, but the field must hold exactly three
// digits and end with the field delimiter.
func validChecksumField(b []byte) bool {
	return len(b) == checksumFieldLen &&
		b[0] == '1' && b[1] == '0' && b[2] == '=' &&
		b[3] >= '0' && b[3] <= '9' &&
		b[4] >= '0' && b[4] <= '9' &&
		b[5] >= '0' && b[5] <= '9' &&
		b[6] == fieldDelim
}

// ReadMessage returns the next complete, valid FIX frame. Bytes that cannot
// form part of a valid frame are silently skipped; they never abort the read
// and never swallow a valid frame that follows or is embedded within them. When
// the input ends, any frames already delivered have been returned and the
// error is io.EOF (or the reader's error after normal input is exhausted).
//
// Message bytes are returned verbatim and in the order they arrived.
func (p *parser) ReadMessage() (msgBytes *bytes.Buffer, err error) {
	for {
		if p.pending {
			if len(p.buffer) >= p.candEnd {
				checksumStart := p.candEnd - checksumFieldLen
				if checksumStart > 0 &&
					p.buffer[checksumStart-1] == fieldDelim &&
					validChecksumField(p.buffer[checksumStart:p.candEnd]) {
					frame := make([]byte, p.candEnd)
					copy(frame, p.buffer[:p.candEnd])
					p.discard(p.candEnd)
					p.pending = false
					return bytes.NewBuffer(frame), nil
				}

				// The declared length does not land on a checksum field.
				// Drop just the leading "8" so a valid frame that starts
				// inside these bytes can still be found.
				p.pending = false
				p.discard(1)
				continue
			}

			if p.eof {
				// The candidate can never be completed. Treat it as noise
				// and keep looking for valid frames in the remaining bytes.
				p.pending = false
				p.discard(1)
				continue
			}

			// Wait for the rest of the candidate. The amount read is whatever
			// the reader delivers; readMore records any end of input.
			p.readMore()
			continue
		}

		// Advance to the next possible frame start. Everything before it is
		// noise that cannot begin a valid frame.
		start := bytes.Index(p.buffer, startMarker)
		if start < 0 {
			if p.eof {
				p.buffer = nil
				p.bigBuffer = nil
				return nil, p.endError()
			}

			// Retain a trailing '8', which could become "8=" on the next read.
			keep := 0
			if len(p.buffer) > 0 && p.buffer[len(p.buffer)-1] == '8' {
				keep = 1
			}
			p.discard(len(p.buffer) - keep)

			p.readMore()
			continue
		}
		p.discard(start)

		bodyStart, bodyLength, needMore, headerOK := p.candidateHeader()
		switch {
		case headerOK && bodyLength <= maxFrameBodyLength:
			p.pending = true
			p.candEnd = bodyStart + bodyLength + checksumFieldLen
		case needMore && !p.eof:
			p.readMore()
		default:
			// Not a frame header (or an unusable declared length): drop the
			// "8" and resume scanning after it.
			p.discard(1)
		}
	}
}

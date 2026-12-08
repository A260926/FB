package parser

import (
	"bufio"
	"bytes"
	"io"
	"unsafe"
)

const defaultBufSize = 4096

// maxEmptyReads is the number of consecutive zero-byte reads tolerated
// before giving up with io.ErrNoProgress, like bufio.Scanner.
const maxEmptyReads = 100

// Parser extracts fields from a reader, one event at a time.
//
// The parser is streaming: an event is parsed and handed out as soon as the
// blank line that terminates it has been read. It never waits for input that
// arrives after the event, so the delivery latency does not depend on how the
// underlying reader chunks the stream.
//
// All the newline sequences allowed by the Event Stream standard are handled:
// "\n", "\r\n" and a lone "\r". They may be mixed freely in a stream, and a
// sequence may be split across any number of reads.
//
// The fields of an event are string views over an immutable copy of the event's
// bytes, so they remain valid after subsequent calls to Next – callers may
// retain them.
//
// The Parser removes the UTF-8 BOM if it is present at the start of the stream.
type Parser struct {
	r io.Reader

	// buf holds the bytes that have not been consumed yet: buf[pos:].
	buf []byte
	pos int
	// scanned is the length of buf already searched for a line terminator
	// without success. It avoids rescanning the beginning of a long line every
	// time more of it arrives.
	scanned int

	// maxSize is the maximum length of a single event, in bytes. Zero or
	// negative disables the limit.
	maxSize int

	// readErr is the error returned by the reader, if any. io.EOF included.
	readErr error
	// err is the sticky terminal error. Once set, Next yields nothing.
	err error

	// skipLF is set when a line was terminated by a "\r" that was the last
	// available byte. If the next byte turns out to be "\n", it belongs to
	// the same line terminator and must be swallowed, not treated as the
	// start of a new (empty) line.
	skipLF bool

	bomDone bool

	// evBuf accumulates the raw bytes of the event currently being read.
	evBuf []byte
	// evData is the immutable copy of the event handed to the field parser.
	evData string
	// fp parses the fields of evData.
	fp *FieldParser
	// hasEvent reports whether evData holds an event that hasn't been fully
	// consumed yet.
	hasEvent bool
	// firstEvent reports whether no event was parsed yet. It controls BOM
	// removal.
	firstEvent bool
	// emptyReads counts consecutive reads that returned no data and no error.
	emptyReads int
}

// New returns a Parser that extracts fields from a reader.
func New(r io.Reader) *Parser {
	return &Parser{
		r:          r,
		buf:        make([]byte, 0, defaultBufSize),
		maxSize:    bufio.MaxScanTokenSize,
		fp:         NewFieldParser(""),
		firstEvent: true,
	}
}

// Buffer sets the buffer used to read the input, along with the maximum
// event size. If buf is non-nil it is used as the initial storage. A
// maxSize <= 0 leaves the current limit unchanged.
//
// For more information on the size limit, see the documentation of
// bufio.Scanner.Buffer. Do not call this after parsing has started.
func (p *Parser) Buffer(buf []byte, maxSize int) {
	if buf != nil {
		p.buf = buf[:0]
		p.pos = 0
		p.scanned = 0
	}
	if maxSize > 0 {
		p.maxSize = maxSize
	}
}

// Next parses the next available field. It returns false when there are no
// more fields to parse.
func (p *Parser) Next(f *Field) bool {
	for {
		if p.hasEvent {
			if p.fp.Next(f) {
				return true
			}
			p.hasEvent = false
		}

		if p.err != nil {
			return false
		}

		if !p.loadEvent() {
			return false
		}
	}
}

// Err returns the last read error. At the end of input it will be equal to
// io.EOF, or to ErrUnexpectedEOF if the input ends in the middle of a line.
func (p *Parser) Err() error {
	if p.err != nil {
		return p.err
	}

	// The error from the last read is only exposed once the parser has seen
	// end of input; until then zero-length reads (err=nil) are legitimate.
	if p.pos < len(p.buf) {
		// An unterminated line is pending: it is either the incomplete last
		// line of the input or the line being accumulated while reading.
		// Only the former is an error; Next cannot return while more input
		// is expected, so this can only be true after EOF.
		if p.readErr != nil {
			return p.unexpectedEOF()
		}
		return nil
	}

	if p.readErr != nil {
		return p.readErr
	}
	return nil
}

// loadEvent reads the lines of the next event and prepares it for field
// parsing. It returns false when no more events are available; in that case
// p.err is set.
func (p *Parser) loadEvent() bool {
	p.evBuf = p.evBuf[:0]

	hasLine := false

	for {
		line, terminated, ok := p.nextLine()
		if !ok {
			if hasLine && p.err == io.EOF {
				// The input ended after an event's last line, without a
				// blank line. The complete fields read so far are still
				// parsed; Err reports io.EOF.
				break
			}
			// Any other error (a read error, or an oversized event) drops
			// the partial event.
			return false
		}

		if line == "" {
			if terminated {
				if hasLine {
					// Include the blank line in the event data: it is what
					// makes the field parser emit the event boundary.
					if p.maxSize > 0 && len(p.evBuf)+1 > p.maxSize {
						p.err = bufio.ErrTooLong
						return false
					}
					p.evBuf = append(p.evBuf, '\n')
					break
				}
				// Blank lines that don't terminate an event (at the start of
				// the stream or in a run of blanks) are ignored.
				continue
			}
			// An empty unterminated line carries no data: the input ended.
			break
		}

		if p.maxSize > 0 && len(p.evBuf)+len(line) > p.maxSize {
			p.err = bufio.ErrTooLong
			return false
		}

		hasLine = true
		p.evBuf = append(p.evBuf, line...)
		if terminated {
			p.evBuf = append(p.evBuf, '\n')
		} else {
			// The final line of the input has no terminator. Fields that
			// lack a newline are rejected by the field parser, and Err reports
			// ErrUnexpectedEOF.
			break
		}
	}

	if !hasLine {
		return false
	}

	// The event's fields are parsed from an immutable copy, so that callers
	// may retain them: the parser's read buffer is reused by the next event.
	// This is one allocation per event, regardless of how many reads it took
	// to receive it.
	p.evData = string(p.evBuf)
	p.hasEvent = true

	p.fp.RemoveBOM(p.firstEvent)
	p.fp.Reset(p.evData)
	p.firstEvent = false

	return true
}

// nextLine returns the contents of the next line, without its terminator.
// terminated reports whether the line ended with a newline sequence (it is
// false only for the last, unterminated line before EOF).
func (p *Parser) nextLine() (line string, terminated, ok bool) {
	p.removeBOM()

	// A CR was seen at the very end of the available data on the previous
	// line. If the next byte is an LF, it completes a CRLF and must not start
	// a new (blank) line. Don't decide until either a byte is available or the
	// input is known to be finished.
	for p.skipLF {
		if p.pos < len(p.buf) {
			if p.buf[p.pos] == '\n' {
				p.pos++
				p.scanned = max(p.scanned, p.pos)
			}
			p.skipLF = false
			break
		}
		if p.readErr != nil {
			p.skipLF = false
			break
		}
		if !p.fill() {
			p.skipLF = false
			if p.readErr == nil {
				p.err = bufio.ErrTooLong
				return "", false, false
			}
		}
	}

	for {
		rem := p.buf[p.pos:]
		var i int
		if p.scanned <= p.pos {
			i = bytes.IndexAny(rem, "\r\n")
		} else {
			// Bytes up to p.scanned were already checked on a previous call.
			from := min(p.scanned-p.pos, len(rem))
			if i = bytes.IndexAny(rem[from:], "\r\n"); i >= 0 {
				i += from
			}
		}

		if i >= 0 {
			line = unsafe.String(unsafe.SliceData(rem), i)

			termLen := 1
			crAtEnd := false
			if rem[i] == '\r' && i+1 < len(rem) {
				if rem[i+1] == '\n' {
					termLen = 2
				}
			} else if rem[i] == '\r' && i+1 == len(rem) && p.readErr == nil {
				// We cannot tell yet whether an LF follows the CR, so treat
				// the CR as a complete terminator and swallow a possible LF
				// on the next call. This makes a "\r\n" split across reads
				// equivalent to one received in a single piece, without ever
				// waiting for the LF to deliver the line.
				crAtEnd = true
			}

			p.pos += i + termLen
			p.scanned = p.pos
			if crAtEnd {
				p.skipLF = true
			}

			return line, true, true
		}

		p.scanned = len(p.buf)

		// No complete line is available. If the pending bytes cannot fit
		// inside the event limit, the event is too large.
		if p.maxSize > 0 && len(rem) > p.maxSize {
			p.err = bufio.ErrTooLong
			return "", false, false
		}

		if p.readErr != nil {
			if len(rem) > 0 {
				// The last line of the input has no terminator. Hand it
				// out so that its complete fields are parsed, then report
				// ErrUnexpectedEOF.
				p.err = p.unexpectedEOF()
				return unsafe.String(unsafe.SliceData(rem), len(rem)), false, true
			}
			p.finish()
			return "", false, false
		}

		if !p.fill() {
			if p.readErr != nil {
				continue
			}
			p.err = bufio.ErrTooLong
			return "", false, false
		}
	}
}

func (p *Parser) unexpectedEOF() error {
	if p.readErr != nil && p.readErr != io.EOF {
		return p.readErr
	}
	return ErrUnexpectedEOF
}

// removeBOM removes a UTF-8 BOM if the stream begins with one. It is a no-op
// after the first call.
func (p *Parser) removeBOM() {
	if p.bomDone {
		return
	}

	const bom = "\xEF\xBB\xBF"

	for {
		rem := p.buf[p.pos:]
		if len(rem) >= len(bom) {
			if rem[0] == bom[0] && rem[1] == bom[1] && rem[2] == bom[2] {
				p.pos += len(bom)
			}
			p.bomDone = true
			return
		}
		if len(rem) > 0 && rem[0] != bom[0] {
			p.bomDone = true
			return
		}
		if p.readErr != nil {
			p.bomDone = true
			return
		}
		if !p.fill() {
			if p.readErr != nil {
				continue
			}
			p.bomDone = true
			return
		}
	}
}

// fill compacts the unconsumed part of the buffer and reads more data into it.
// It returns whether the read succeeded without an error. End of input and read
// errors are recorded in readErr.
func (p *Parser) fill() bool {
	if p.readErr != nil {
		return false
	}

	if p.pos > 0 {
		rem := copy(p.buf, p.buf[p.pos:])
		p.buf = p.buf[:rem]
		p.scanned = max(0, p.scanned-p.pos)
		p.pos = 0
	}

	if len(p.buf) == cap(p.buf) {
		if p.maxSize > 0 && cap(p.buf) >= p.maxSize {
			return false
		}

		newCap := cap(p.buf) * 2
		if newCap == 0 {
			newCap = defaultBufSize
		}
		if p.maxSize > 0 && newCap > p.maxSize {
			newCap = p.maxSize
		}
		if newCap <= len(p.buf) {
			return false
		}

		buf := make([]byte, len(p.buf), newCap)
		copy(buf, p.buf)
		p.buf = buf
	}

	for {
		n, err := p.r.Read(p.buf[len(p.buf):cap(p.buf)])
		if n > 0 {
			p.buf = p.buf[:len(p.buf)+n]
			p.emptyReads = 0
		}
		if err != nil {
			p.readErr = err
			return n > 0
		}
		if n > 0 {
			return true
		}

		// The reader made no progress. Give it a few chances to do so, like
		// bufio.Scanner does, before declaring a no-progress loop.
		p.emptyReads++
		if p.emptyReads >= maxEmptyReads {
			p.readErr = io.ErrNoProgress
			return false
		}
	}
}

// finish sets the terminal error once the input is exhausted.
func (p *Parser) finish() {
	if p.readErr != nil && p.readErr != io.EOF {
		p.err = p.readErr
		return
	}
	p.err = io.EOF
}

package parser

import (
	"bufio"
	"io"
)

// nextNewlineSeq returns the start index of the next line ending in data at
// or after off, together with its length: 1 for a LF or a bare CR and 2 for
// a CRLF sequence.
//
// complete is false only when the scan ends on a trailing CR that might be
// the first byte of a CRLF sequence split across two Read calls and atEOF is
// false. In that case the caller must ask for more data instead of framing
// the CR as a line ending.
func nextNewlineSeq(data []byte, off int, atEOF bool) (start, length int, complete bool) {
	for i := off; i < len(data); i++ {
		switch data[i] {
		case '\n':
			return i, 1, true
		case '\r':
			if i+1 < len(data) {
				if data[i+1] == '\n' {
					return i, 2, true
				}
				return i, 1, true
			}
			if atEOF {
				return i, 1, true
			}
			return 0, 0, false
		}
	}
	return 0, 0, false
}

// splitSSE is a bufio.SplitFunc that frames a raw SSE byte stream into event
// tokens. Each token contains one event's fields and the blank line that
// dispatches it. Unlike splitFunc it does not require the input to be
// normalized to LF first: LF, CR and CRLF line endings are all understood,
// including when a CRLF sequence is cut across Read calls – a trailing CR is
// held back until the next byte resolves it, so an event is never framed
// before its terminating blank line is complete.
//
// The partitioning mirrors splitFunc's historical behaviour: blank lines
// preceding the first field of a buffered prefix are skipped, while the
// blank line following a non-empty line is consumed as the event delimiter
// and included in the returned token (the FieldParser turns it into the
// empty Field that marks the end of an event).
func splitSSE(data []byte, atEOF bool) (advance int, token []byte, err error) {
	if len(data) == 0 {
		return 0, nil, nil
	}

	var start int

	for {
		nl, eolLen, ok := nextNewlineSeq(data, advance, atEOF)
		if !ok {
			// No complete line ending ahead. At EOF the remaining bytes are
			// the final, possibly unterminated line; hand them to the caller
			// so the FieldParser can report the unexpected end of input.
			advance = len(data)
			break
		}

		lineLen := nl - advance
		advance = nl + eolLen

		if lineLen == 0 {
			// This ending terminates an empty line at the current scan
			// frontier. Leading empty lines carry no fields and are not part
			// of an event token.
			start = advance
		}

		// A non-empty line immediately followed by another line ending means
		// the following empty line is the event delimiter. The ending just
		// consumed belongs to the last field line; data[advance] starts the
		// blank line's own ending.
		if lineLen > 0 && advance < len(data) && isNewlineChar(data[advance]) {
			if data[advance] == '\r' && advance+1 == len(data) && !atEOF {
				// The blank line's CR may be the first half of a CRLF that
				// arrives with the next read. Wait for it before dispatching.
				return 0, nil, nil
			}

			_, blankLen, _ := nextNewlineSeq(data, advance, atEOF)
			advance += blankLen
			return advance, data[start:advance], nil
		}

		if advance == len(data) {
			break
		}
	}

	if advance == len(data) && !atEOF {
		// The buffer ended without an event delimiter: request more data.
		return 0, nil, nil
	}

	return advance, data[start:advance], nil
}

// Parser extracts fields from a reader. Reading is buffered using a bufio.Scanner.
// The Parser also removes the UTF-8 BOM if it exists.
type Parser struct {
	inputScanner *bufio.Scanner
	fieldScanner *FieldParser
}

// Next parses a single field from the reader. It returns false when there are no more fields to parse.
func (r *Parser) Next(f *Field) bool {
	if !r.fieldScanner.Next(f) {
		if !r.inputScanner.Scan() {
			// Do this to signal EOF, which bufio.Scanner suppresses.
			if r.inputScanner.Err() == nil {
				r.inputScanner = nil
			}
			return false
		}

		if r.fieldScanner.Started() {
			// If scanning was started, then an event was already processed at this point and the BOM was
			// already removed, if it existed. We don't need to remove it anymore, so disable the option.
			r.fieldScanner.RemoveBOM(false)
		}

		// The allocation made inside `Text` is not an issue and should even improve performance.
		// If the Field returned from `Next` wouldn't own its resources, then the caller would have
		// to allocate new memory and copy each field value. This way, not only the caller doesn't
		// have to worry about allocations and ownership, but also bigger and less frequent allocations
		// are made, compared to the previous usage – allocations are now made per event, not per field value.
		r.fieldScanner.Reset(r.inputScanner.Text())

		return r.fieldScanner.Next(f)
	}

	return true
}

// Err returns the last read error. At the end of input
// it will always be equal to io.EOF.
func (r *Parser) Err() error {
	// A partial final field must not hide the error that ended the read.
	if r.inputScanner != nil && r.inputScanner.Err() != nil {
		return r.inputScanner.Err()
	}
	if err := r.fieldScanner.Err(); err != nil {
		return err
	}
	if r.inputScanner == nil {
		// Recover the EOF suppressed by bufio.Scanner.
		// We need it inside the client, to know when to retry.
		return io.EOF
	}
	return r.inputScanner.Err()
}

// Buffer sets the buffer used to scan the input.
// For more information, see the documentation on bufio.Scanner.Buffer.
// Do not call this after parsing has started – the method will panic!
func (r *Parser) Buffer(buf []byte, maxSize int) {
	r.inputScanner.Buffer(buf, maxSize)
}

// New returns a Parser that extracts fields from a reader.
func New(r io.Reader) *Parser {
	sc := bufio.NewScanner(r)
	// splitSSE handles LF, CR and CRLF directly on the raw stream, so line
	// endings split across reads are framed correctly without any per-read
	// normalization allocations.
	sc.Split(splitSSE)

	fsc := NewFieldParser("")
	fsc.RemoveBOM(true)

	return &Parser{inputScanner: sc, fieldScanner: fsc}
}

package json

import (
	"io"
)

const (
	ObjectStart = '{' // {
	ObjectEnd   = '}' // }
	String      = '"' // "
	Colon       = ':' // :
	Comma       = ',' // ,
	ArrayStart  = '[' // [
	ArrayEnd    = ']' // ]
	True        = 't' // t
	False       = 'f' // f
	Null        = 'n' // n
)

// NewScanner returns a new Scanner for the io.Reader r.
// A Scanner reads from the supplied io.Reader and produces via Next a stream
// of tokens, expressed as []byte slices.
func NewScanner(r io.Reader) *Scanner {
	return &Scanner{
		br: byteReader{
			r: r,
		},
	}
}

// Scanner implements a JSON scanner as defined in RFC 7159.
type Scanner struct {
	br     byteReader
	offset int
}

var whitespace = [256]bool{
	' ':  true,
	'\r': true,
	'\n': true,
	'\t': true,
}

// Next returns a []byte referencing the the next lexical token in the stream.
// The []byte is valid until Next is called again.
// If the stream is at its end, or an error has occurred, Next returns a zero
// length []byte slice.
//
// A valid token begins with one of the following:
//
//	{ Object start
//	[ Array start
//	} Object end
//	] Array End
//	, Literal comma
//	: Literal colon
//	t JSON true
//	f JSON false
//	n JSON null
//	" A string, possibly containing backslash escaped entites.
//	-, 0-9 A number
func (s *Scanner) Next() []byte {
	// release the previous token.
	s.br.release(s.offset)
	s.offset = 0
	for {
		w := s.br.window()
		for pos, c := range w {
			// strip any leading whitespace.
			if whitespace[c] {
				continue
			}

			// simple case
			switch c {
			case ObjectStart, ObjectEnd, Colon, Comma, ArrayStart, ArrayEnd:
				s.offset = pos + 1
				return w[pos : pos+1]
			}

			// Slide the window so the token starts at position zero.
			// The token then stays at a stable offset across refills,
			// which lets the token parsers resume mid-token.
			s.br.release(pos)
			switch c {
			case True:
				s.offset = s.validateToken("true")
			case False:
				s.offset = s.validateToken("false")
			case Null:
				s.offset = s.validateToken("null")
			case String:
				s.offset = s.parseString()
				if s.offset < 2 {
					return nil
				}
			default:
				// ensure the number is correct.
				s.offset = s.parseNumber(c)
			}
			return s.br.window()[:s.offset]
		}

		// it's all whitespace, ignore it
		s.br.release(len(w))

		// refill buffer
		if s.br.extend() == 0 {
			// eof
			return nil
		}
	}
}

// validateToken returns the length of the literal expected at the start
// of the window, or 0 if the window does not contain the whole literal.
func (s *Scanner) validateToken(expected string) int {
	off := 0
	for off < len(expected) {
		w := s.br.window()
		for ; off < len(w) && off < len(expected); off++ {
			if w[off] != expected[off] {
				return 0
			}
		}
		if off == len(expected) {
			return off
		}
		// the literal spans a read boundary; keep the matched prefix
		// and ask for more bytes.
		if s.br.extend() == 0 {
			return 0
		}
	}
	return off
}

// parseString returns the length of the string token located at the start
// of the window, including both quote bytes, or 0 if there is no closing
// quote before the end of the stream.
func (s *Scanner) parseString() int {
	off := 1 // skip the opening quote
	escaped := false
	for {
		w := s.br.window()
		for ; off < len(w); off++ {
			c := w[off]
			switch {
			case escaped:
				escaped = false
			case c == '"':
				// finished
				return off + 1
			case c == '\\':
				escaped = true
			}
		}
		// need more data from the pipe. off and escaped carry over so a
		// backslash split across reads is handled correctly.
		if s.br.extend() == 0 {
			// EOF.
			return 0
		}
	}
}

func (s *Scanner) parseNumber(c byte) int {
	const (
		begin = iota
		leadingzero
		anydigit1
		decimal
		anydigit2
		exponent
		expsign
		anydigit3
	)

	// The number occupies the front of the window; w[0] is its first byte.
	// A leading minus is consumed here; any other first byte is fed
	// through the begin state so an invalid start such as '.' or '+' fails.
	var state uint8 = begin
	off := 0
	if c == '-' {
		off = 1
	}

	for {
		w := s.br.window()
		for ; off < len(w); off++ {
			elem := w[off]
			switch state {
			case begin:
				if elem >= '1' && elem <= '9' {
					state = anydigit1
				} else if elem == '0' {
					state = leadingzero
				} else {
					// error
					return 0
				}
			case anydigit1:
				if elem >= '0' && elem <= '9' {
					// stay in this state
					break
				}
				fallthrough
			case leadingzero:
				if elem == '.' {
					state = decimal
					break
				}
				if elem == 'e' || elem == 'E' {
					state = exponent
					break
				}
				return off // finished.
			case decimal:
				if elem >= '0' && elem <= '9' {
					state = anydigit2
				} else {
					// error
					return 0
				}
			case anydigit2:
				if elem >= '0' && elem <= '9' {
					break
				}
				if elem == 'e' || elem == 'E' {
					state = exponent
					break
				}
				return off // finished.
			case exponent:
				if elem == '+' || elem == '-' {
					state = expsign
					break
				}
				fallthrough
			case expsign:
				if elem >= '0' && elem <= '9' {
					state = anydigit3
					break
				}
				// error
				return 0
			case anydigit3:
				if elem < '0' || elem > '9' {
					return off
				}
			}
		}

		// need more data from the pipe. The state machine resumes at off
		// instead of restarting, so bytes already scanned are not
		// re-interpreted against the begin state.
		if s.br.extend() == 0 {
			// end of the item. However, not necessarily an error. Make
			// sure we are in a state that allows ending the number.
			switch state {
			case leadingzero, anydigit1, anydigit2, anydigit3:
				return off
			default:
				// error otherwise, the number isn't complete.
				return 0
			}
		}
	}
}

// Error returns the first error encountered.
// When underlying reader is exhausted, Error returns io.EOF.
func (s *Scanner) Error() error { return s.br.err }

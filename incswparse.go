package bencode

import (
	"bufio"
	"errors"
	"fmt"
	"strconv"
)

// A relatively fast unmarshaler.
// Adapted from https://github.com/IncSW/go-bencode/blob/master/unmarshaler.go
// License: https://github.com/IncSW/go-bencode/blob/master/LICENSE

func (s *decodeState) decode(data *bufio.Reader) (any, error) {
	return s.unmarshalTop(data)
}

// unmarshalTop decodes the next complete bencode value from a stream of
// consecutive messages. A clean EOF before the first byte means the stream
// ended exactly between two messages and is returned as io.EOF so callers
// can stop their decode loop. Any EOF after the message has started is
// truncation and is reported as io.ErrUnexpectedEOF.
func (s *decodeState) unmarshalTop(data *bufio.Reader) (any, error) {
	if err := s.incElement(); err != nil {
		return nil, err
	}
	ch, err := data.ReadByte()
	if err != nil {
		return nil, boundaryEOF(err)
	}
	return s.parseValue(data, ch)
}

// unmarshal decodes a nested value (a list element or a dictionary key or
// value). The enclosing container is already open, so an EOF on the first
// byte of a child is truncation of that container.
func (s *decodeState) unmarshal(data *bufio.Reader) (any, error) {
	if err := s.incElement(); err != nil {
		return nil, err
	}
	ch, err := data.ReadByte()
	if err != nil {
		return nil, unexpectedEOF(err)
	}
	return s.parseValue(data, ch)
}

func (s *decodeState) parseValue(data *bufio.Reader, ch byte) (any, error) {
	switch ch {
	case 'i':
		integerBuffer, err := readNumBytes(data, 'e')
		if err != nil {
			return nil, err
		}
		str := string(integerBuffer)
		if s.opts.Strict {
			if err := validateStrictInteger(integerBuffer); err != nil {
				return nil, err
			}
			integer, err := strconv.ParseInt(str, 10, 64)
			if err != nil {
				return nil, fmt.Errorf("bencode: invalid integer %q: %w", str, err)
			}
			return integer, nil
		}
		integer, err := strconv.ParseInt(str, 10, 64)
		if err == nil {
			return integer, nil
		}
		uinteger, uerr := strconv.ParseUint(str, 10, 64)
		if uerr == nil {
			return uinteger, nil
		}
		return nil, fmt.Errorf("bencode: invalid integer %q: %w", str, err)

	case 'l':
		if err := s.incDepth(); err != nil {
			return nil, err
		}
		defer s.decDepth()

		list := []any{}
		for {
			c, err2 := data.ReadByte()
			if err2 != nil {
				return nil, unexpectedEOF(err2)
			}
			if c == 'e' {
				return list, nil
			}
			data.UnreadByte()

			value, err := s.unmarshal(data)
			if err != nil {
				return nil, err
			}

			list = append(list, value)
		}

	case 'd':
		if err := s.incDepth(); err != nil {
			return nil, err
		}
		defer s.decDepth()

		dictionary := map[string]any{}
		var lastKey string
		var hasLastKey bool

		for {
			c, err2 := data.ReadByte()
			if err2 != nil {
				return nil, unexpectedEOF(err2)
			}
			if c == 'e' {
				return dictionary, nil
			}
			data.UnreadByte()

			keyVal, err := s.unmarshal(data)
			if err != nil {
				return nil, err
			}

			key, ok := keyVal.(string)
			if !ok {
				return nil, errors.New("bencode: non-string dictionary key")
			}

			if s.opts.Strict {
				if hasLastKey {
					if key == lastKey {
						return nil, fmt.Errorf("bencode: duplicate dictionary key %q", key)
					}
					if key < lastKey {
						return nil, fmt.Errorf("bencode: dictionary keys not in ascending order: %q followed by %q", lastKey, key)
					}
				}
				lastKey = key
				hasLastKey = true
			}

			value, err := s.unmarshal(data)
			if err != nil {
				return nil, err
			}

			dictionary[key] = value
		}

	default:
		if !s.opts.Strict && (ch < '0' || ch > '9') {
			return nil, fmt.Errorf("Unexpected character: '%v'", ch)
		}
		if err := data.UnreadByte(); err != nil {
			return nil, err
		}
		stringLength, err := readStringLength(data, s)
		if err != nil {
			return nil, err
		}
		return readStringAsString(data, stringLength)
	}
}

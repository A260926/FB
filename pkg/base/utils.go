package base

import (
	"bufio"
	"fmt"
)

func readByteEqual(rb *bufio.Reader, cmp byte) error {
	byt, err := rb.ReadByte()
	if err != nil {
		return err
	}

	if byt != cmp {
		return fmt.Errorf("expected '%c', got '%c'", cmp, byt)
	}

	return nil
}

// readUntilByte reads bytes up to and including one of the delimiters.
//
// The window is grown one byte at a time with Peek, so fragmented input
// (one byte or a few bytes per read, or a boundary split right before the
// delimiter) is waited for instead of being mistaken for an overlong field.
// The returned slice aliases the bufio.Reader buffer, includes the
// delimiter and has already been consumed; callers must convert it to a
// string or copy it before performing another read.
func readUntilByte(rb *bufio.Reader, limit int, delims ...byte) ([]byte, error) {
	for i := 1; i <= limit; i++ {
		byts, err := rb.Peek(i)

		// Peek may return a shorter prefix together with an error at EOF;
		// a delimiter sitting in that prefix is still a complete field.
		if len(byts) > 0 {
			last := byts[len(byts)-1]
			for _, delim := range delims {
				if last == delim {
					rb.Discard(len(byts)) //nolint:errcheck
					return byts, nil
				}
			}
		}

		if err != nil {
			return nil, err
		}
	}

	return nil, fmt.Errorf("buffer length exceeds %d", limit)
}

func readBytesLimited(rb *bufio.Reader, delim byte, n int) ([]byte, error) {
	return readUntilByte(rb, n, delim)
}

func readBytesLimitedUntilSpaceOrCarriage(rb *bufio.Reader, n int) ([]byte, error) {
	return readUntilByte(rb, n, ' ', '\r')
}

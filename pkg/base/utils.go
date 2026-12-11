package base

import (
	"bufio"
	"bytes"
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

func readBytesLimited(rb *bufio.Reader, delim byte, n int) ([]byte, error) {
	// make sure there is something to scan, then search the buffered bytes in one pass.
	_, err := rb.Peek(1)
	if err != nil {
		return nil, err
	}

	byts, _ := rb.Peek(rb.Buffered())
	if len(byts) > n {
		byts = byts[:n]
	}

	i := bytes.IndexByte(byts, delim)
	if i < 0 {
		return nil, fmt.Errorf("buffer length exceeds %d", n)
	}

	byts = byts[:i+1]
	rb.Discard(len(byts)) //nolint:errcheck
	return byts, nil
}

func readBytesLimitedUntilSpaceOrCarriage(rb *bufio.Reader, n int) ([]byte, error) {
	for i := 1; i <= n; i++ {
		byts, err := rb.Peek(i)
		if err != nil {
			return nil, err
		}

		last := byts[len(byts)-1]
		if last == ' ' || last == '\r' {
			rb.Discard(len(byts)) //nolint:errcheck
			return byts, nil
		}
	}
	return nil, fmt.Errorf("buffer length exceeds %d", n)
}

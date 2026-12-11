package base

import (
	"bufio"
	"fmt"
	"io"
	"strconv"
)

const (
	rtspMaxBodySize = 128 * 1024
)

type body []byte

func (b *body) unmarshal(header Header, rb *bufio.Reader) error {
	cls, ok := header["Content-Length"]
	if !ok || len(cls) != 1 {
		*b = nil
		return nil
	}

	cl, err := strconv.ParseUint(cls[0], 10, 64)
	if err != nil {
		return fmt.Errorf("invalid Content-Length")
	}

	if cl > rtspMaxBodySize {
		return fmt.Errorf("Content-Length exceeds %d (it's %d)",
			rtspMaxBodySize, cl)
	}

	*b = make([]byte, cl)

	// ReadFull is required: bufio.Reader.Read may return a prefix of the
	// body (for instance only the bytes currently buffered), and treating
	// that as a complete body would leave the remainder to be parsed as the
	// next message and desynchronize the whole connection.
	if _, err := io.ReadFull(rb, *b); err != nil {
		return err
	}

	return nil
}

func (b body) marshalSize() int {
	return len(b)
}

func (b body) marshalTo(buf []byte) int {
	return copy(buf, b)
}

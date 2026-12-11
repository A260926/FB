// Package conn contains a RTSP connection implementation.
package conn

import (
	"bufio"
	"fmt"
	"io"

	"github.com/bluenviron/gortsplib/v5/pkg/base"
)

// Conn is a RTSP connection.
type Conn struct {
	br *bufio.Reader
	w  io.Writer

	// reuse interleaved frames. they should never be passed to secondary routines
	fr base.InterleavedFrame

	// payloadArena backs the Payload slices handed out by
	// ReadInterleavedFrame. It gives every frame an independently owned
	// slice while amortizing heap allocations across many frames.
	payloadArena frameArena
}

// NewConn allocates a Conn.
func NewConn(br *bufio.Reader, w io.Writer) *Conn {
	return &Conn{
		br: br,
		w:  w,
	}
}

// Read reads a Request, a Response or an Interleaved frame.
func (c *Conn) Read() (any, error) {
	for {
		byts, err := c.br.Peek(2)
		if err != nil {
			return nil, err
		}

		if byts[0] == base.InterleavedFrameMagicByte {
			fr, err := c.ReadInterleavedFrame()
			if err != nil {
				return nil, err
			}
			return fr, nil
		}

		if byts[0] == 'R' && byts[1] == 'T' {
			res, err := c.ReadResponse()
			if err != nil {
				return nil, err
			}
			return res, nil
		}

		if (byts[0] == 'A' && byts[1] == 'N') ||
			(byts[0] == 'D' && byts[1] == 'E') ||
			(byts[0] == 'G' && byts[1] == 'E') ||
			(byts[0] == 'O' && byts[1] == 'P') ||
			(byts[0] == 'P' && byts[1] == 'A') ||
			(byts[0] == 'P' && byts[1] == 'L') ||
			(byts[0] == 'R' && byts[1] == 'E') ||
			(byts[0] == 'S' && byts[1] == 'E') ||
			(byts[0] == 'T' && byts[1] == 'E') {
			req, err := c.ReadRequest()
			if err != nil {
				return nil, err
			}
			return req, nil
		}

		// silently discard unrecognized bytes (for instance the extra
		// blank lines that may sit between messages).
		_, err = c.br.Discard(1)
		if err != nil {
			return nil, err
		}
	}
}

// ReadRequest reads a Request.
func (c *Conn) ReadRequest() (*base.Request, error) {
	var req base.Request
	err := req.Unmarshal(c.br)
	return &req, err
}

// ReadResponse reads a Response.
func (c *Conn) ReadResponse() (*base.Response, error) {
	var res base.Response
	err := res.Unmarshal(c.br)
	return &res, err
}

// ReadInterleavedFrame reads a InterleavedFrame.
func (c *Conn) ReadInterleavedFrame() (*base.InterleavedFrame, error) {
	// Read the 4-byte frame header with ReadByte instead of a slice passed
	// through io.ReadFull: the latter makes the header array escape to the
	// heap on every frame.
	magic, err := c.br.ReadByte()
	if err != nil {
		return nil, err
	}

	if magic != base.InterleavedFrameMagicByte {
		return nil, fmt.Errorf("invalid magic byte (0x%.2x)", magic)
	}

	channel, err := c.br.ReadByte()
	if err != nil {
		return nil, err
	}

	lenHi, err := c.br.ReadByte()
	if err != nil {
		return nil, err
	}

	lenLo, err := c.br.ReadByte()
	if err != nil {
		return nil, err
	}

	// it's useless to check payloadLen since it's limited to 65535
	payloadLen := int(uint16(lenHi)<<8 | uint16(lenLo))

	payload := c.payloadArena.alloc(payloadLen)
	if _, err := io.ReadFull(c.br, payload); err != nil {
		return nil, err
	}

	c.fr.Channel = int(channel)
	c.fr.Payload = payload

	return &c.fr, nil
}

// WriteRequest writes a request.
func (c *Conn) WriteRequest(req *base.Request) error {
	buf, _ := req.Marshal()
	_, err := c.w.Write(buf)
	return err
}

// WriteResponse writes a response.
func (c *Conn) WriteResponse(res *base.Response) error {
	buf, _ := res.Marshal()
	_, err := c.w.Write(buf)
	return err
}

// WriteInterleavedFrame writes an interleaved frame.
func (c *Conn) WriteInterleavedFrame(fr *base.InterleavedFrame, buf []byte) error {
	n, _ := fr.MarshalTo(buf)
	_, err := c.w.Write(buf[:n])
	return err
}

package bencode

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"strconv"
)

// rawBlockSize is the size of each chunk used to accumulate a raw bencode
// value. Keeping the captured bytes in fixed blocks means a deeply nested
// tree does not repeatedly copy the whole trailing subtree while unwinding
// (the old append-based accumulation was O(depth * value size) in total
// allocated bytes).
const rawBlockSize = 4096

// rawRecorder accumulates the exact encoded bytes of one raw bencode value
// as a sequence of blocks. Every consumed byte is written exactly once; no
// nested value re-copies its bytes into its parent.
type rawRecorder struct {
	blocks [][]byte // completed full blocks
	cur    []byte   // current block, len == used bytes, cap == rawBlockSize
}

func (rc *rawRecorder) init() {
	if rc.cur == nil && len(rc.blocks) == 0 {
		rc.cur = make([]byte, 0, rawBlockSize)
	}
}

func (rc *rawRecorder) flushBlock() {
	rc.blocks = append(rc.blocks, rc.cur)
	rc.cur = make([]byte, 0, rawBlockSize)
}

func (rc *rawRecorder) writeByte(b byte) {
	rc.init()
	if len(rc.cur) == cap(rc.cur) {
		rc.flushBlock()
	}
	rc.cur = append(rc.cur, b)
}

func (rc *rawRecorder) write(p []byte) {
	if len(p) == 0 {
		return
	}
	rc.init()
	for len(p) > 0 {
		if len(rc.cur) == cap(rc.cur) {
			rc.flushBlock()
			continue
		}
		n := copy(rc.cur[len(rc.cur):cap(rc.cur)], p)
		rc.cur = rc.cur[:len(rc.cur)+n]
		p = p[n:]
		if len(rc.cur) == cap(rc.cur) {
			rc.flushBlock()
		}
	}
}

// appendBody reads exactly n string-body bytes from r straight into the
// recorder. Reading proceeds in chunks and the recorder only grows with data
// actually received, so a fraudulent huge length prefix followed by a quick
// disconnect cannot allocate the claimed length. A short read at EOF is
// reported as io.ErrUnexpectedEOF.
func (rc *rawRecorder) appendBody(r *bufio.Reader, n int64) error {
	rc.init()
	var got int64
	for got < n {
		if len(rc.cur) == cap(rc.cur) {
			rc.flushBlock()
		}
		space := cap(rc.cur) - len(rc.cur)
		want := n - got
		if int64(space) < want {
			want = int64(space)
		}
		nr, err := r.Read(rc.cur[len(rc.cur) : len(rc.cur)+int(want)])
		rc.cur = rc.cur[:len(rc.cur)+nr]
		got += int64(nr)
		if err != nil {
			if errors.Is(err, io.EOF) {
				if got >= n {
					return nil
				}
				return io.ErrUnexpectedEOF
			}
			return err
		}
	}
	return nil
}

// bytes returns the complete encoded value as one contiguous slice owned by
// the caller. When the whole value fit in the current block that block is
// returned directly; otherwise the blocks are joined into a fresh exact-size
// buffer.
func (rc *rawRecorder) bytes() []byte {
	if len(rc.blocks) == 0 {
		return rc.cur
	}
	total := len(rc.cur)
	for _, b := range rc.blocks {
		total += len(b)
	}
	out := make([]byte, total)
	off := 0
	for _, b := range rc.blocks {
		copy(out[off:], b)
		off += len(b)
	}
	copy(out[off:], rc.cur)
	return out
}

// rawDecoder parses one bencode value while recording every encoded byte in
// its recorder. It enforces the same limits and validation as the regular
// parser.
type rawDecoder struct {
	r     *bufio.Reader
	state *decodeState
	rc    rawRecorder

	// Strict dictionary key ordering state.
	lastKey    string
	hasLastKey bool
}

// parseValue dispatches on the already-consumed introducer byte c.
func (d *rawDecoder) parseValue(c byte) error {
	switch {
	case c >= '0' && c <= '9':
		// String: put the first digit back so readStringLength scans the
		// complete prefix uniformly.
		if err := d.r.UnreadByte(); err != nil {
			return err
		}
		return d.readStringToken()

	case c == 'i':
		d.rc.writeByte('i')
		return d.readIntegerToken()

	case c == 'l':
		d.rc.writeByte('l')
		return d.readListBody()

	case c == 'd':
		d.rc.writeByte('d')
		return d.readDictBody()

	default:
		return fmt.Errorf("Unexpected character: '%v'", c)
	}
}

// readStringToken reads a "<len>:<body>" string value, recording its exact
// encoded bytes. The body is copied directly into the recorder without an
// extra buffer.
func (d *rawDecoder) readStringToken() error {
	lenBuf, err := readNumBytes(d.r, ':')
	if err != nil {
		return err
	}
	if d.state.opts.Strict {
		if err := validateStrictStringLength(lenBuf); err != nil {
			return err
		}
	}
	strLen, err := strconv.ParseInt(string(lenBuf), 10, 64)
	if err != nil {
		return fmt.Errorf("bencode: invalid string length %q: %w", string(lenBuf), err)
	}
	if err := d.state.checkStringLength(strLen); err != nil {
		return err
	}

	// Record the length prefix exactly as scanned: digits plus ':'.
	d.rc.write(lenBuf)
	d.rc.writeByte(':')
	return d.rc.appendBody(d.r, strLen)
}

// readKeyToken reads a dictionary key string, records its encoded bytes and
// returns the decoded key. The common case (the whole key body is already in
// the bufio buffer) uses one string allocation and copies the peeked bytes
// into the recorder; the slow path grows a body buffer safely.
func (d *rawDecoder) readKeyToken() (string, error) {
	lenBuf, err := readNumBytes(d.r, ':')
	if err != nil {
		return "", err
	}
	if d.state.opts.Strict {
		if err := validateStrictStringLength(lenBuf); err != nil {
			return "", err
		}
	}
	strLen, err := strconv.ParseInt(string(lenBuf), 10, 64)
	if err != nil {
		return "", fmt.Errorf("bencode: invalid string length %q: %w", string(lenBuf), err)
	}
	if err := d.state.checkStringLength(strLen); err != nil {
		return "", err
	}

	d.rc.write(lenBuf)
	d.rc.writeByte(':')

	if strLen >= 0 && int64(d.r.Buffered()) >= strLen {
		if b, perr := d.r.Peek(int(strLen)); perr == nil && int64(len(b)) == strLen {
			key := string(b)
			d.rc.write(b)
			if _, derr := d.r.Discard(int(strLen)); derr != nil {
				return "", derr
			}
			return key, nil
		}
	}

	body, err := readStringBody(d.r, strLen)
	if err != nil {
		return "", err
	}
	d.rc.write(body)
	return string(body), nil
}

func (d *rawDecoder) readIntegerToken() error {
	buf, err := readNumBytes(d.r, 'e')
	if err != nil {
		return err
	}
	if d.state.opts.Strict {
		if err := validateStrictInteger(buf); err != nil {
			return err
		}
		if _, err := strconv.ParseInt(string(buf), 10, 64); err != nil {
			return fmt.Errorf("bencode: invalid integer %q: %w", string(buf), err)
		}
	} else {
		str := string(buf)
		if _, err := strconv.ParseInt(str, 10, 64); err != nil {
			if _, err := strconv.ParseUint(str, 10, 64); err != nil {
				if _, err := strconv.ParseFloat(str, 64); err != nil {
					return fmt.Errorf("bencode: bad integer %q", str)
				}
			}
		}
	}
	d.rc.write(buf)
	d.rc.writeByte('e')
	return nil
}

func (d *rawDecoder) readListBody() error {
	if err := d.state.incDepth(); err != nil {
		return err
	}
	defer d.state.decDepth()

	for {
		next, err := d.r.ReadByte()
		if err != nil {
			return unexpectedEOF(err)
		}
		if next == 'e' {
			d.rc.writeByte('e')
			return nil
		}
		if err := d.r.UnreadByte(); err != nil {
			return err
		}
		if err := d.parseChild(); err != nil {
			return err
		}
	}
}

func (d *rawDecoder) readDictBody() error {
	if err := d.state.incDepth(); err != nil {
		return err
	}
	defer d.state.decDepth()

	for {
		next, err := d.r.ReadByte()
		if err != nil {
			return unexpectedEOF(err)
		}
		if next == 'e' {
			d.rc.writeByte('e')
			return nil
		}
		if err := d.r.UnreadByte(); err != nil {
			return err
		}

		key, err := d.readDictKey()
		if err != nil {
			return err
		}
		if d.state.opts.Strict {
			if d.hasLastKey {
				if key == d.lastKey {
					return fmt.Errorf("bencode: duplicate dictionary key %q", key)
				}
				if key < d.lastKey {
					return fmt.Errorf("bencode: dictionary keys not in ascending order: %q followed by %q", d.lastKey, key)
				}
			}
			d.lastKey = key
			d.hasLastKey = true
		}

		if err := d.parseChild(); err != nil {
			return err
		}
	}
}

// readDictKey reads a dictionary key string. As in the regular parser, a
// non-digit first byte is rejected as a non-string key (in strict mode a
// leading sign is passed through to the strict length validator, which
// reports the precise sign error).
func (d *rawDecoder) readDictKey() (string, error) {
	if err := d.state.incElement(); err != nil {
		return "", err
	}
	c, err := d.r.ReadByte()
	if err != nil {
		return "", unexpectedEOF(err)
	}
	if (c < '0' || c > '9') && !(d.state.opts.Strict && (c == '+' || c == '-')) {
		return "", errors.New("bencode: non-string dictionary key")
	}
	if err := d.r.UnreadByte(); err != nil {
		return "", err
	}
	return d.readKeyToken()
}

// parseChild reads and parses one nested value (list element or dict value).
func (d *rawDecoder) parseChild() error {
	if err := d.state.incElement(); err != nil {
		return err
	}
	c, err := d.r.ReadByte()
	if err != nil {
		return unexpectedEOF(err)
	}
	return d.parseValue(c)
}

// readRawTop parses a raw value at the top level of an Unmarshal call. An
// EOF before the first byte is a clean boundary and is returned as io.EOF.
func readRawTop(r *bufio.Reader, state *decodeState) ([]byte, error) {
	if err := state.incElement(); err != nil {
		return nil, err
	}
	c, err := r.ReadByte()
	if err != nil {
		return nil, boundaryEOF(err)
	}
	d := &rawDecoder{r: r, state: state}
	if err := d.parseValue(c); err != nil {
		return nil, err
	}
	return d.rc.bytes(), nil
}

// readRawValue parses a nested raw value (a RawMessage element inside a
// slice or map). The enclosing container is open, so EOF is truncation.
func readRawValue(r *bufio.Reader, state *decodeState) ([]byte, error) {
	if err := state.incElement(); err != nil {
		return nil, err
	}
	c, err := r.ReadByte()
	if err != nil {
		return nil, unexpectedEOF(err)
	}
	d := &rawDecoder{r: r, state: state}
	if err := d.parseValue(c); err != nil {
		return nil, err
	}
	return d.rc.bytes(), nil
}

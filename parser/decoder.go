package parser

import (
	"bufio"
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"io/ioutil"
	"reflect"
	"strings"

	"github.com/googollee/go-socket.io/engineio/session"
	"github.com/googollee/go-socket.io/logger"
)

const (
	bufferTypeName = "Buffer"
)

type FrameReader interface {
	NextReader() (session.FrameType, io.ReadCloser, error)
}

type byteReader interface {
	io.Reader

	ReadByte() (byte, error)
	UnreadByte() error
}

type Decoder struct {
	r FrameReader

	lastFrame    io.ReadCloser
	packetReader byteReader

	bufferCount uint64
	isEvent     bool
}

func NewDecoder(r FrameReader) *Decoder {
	return &Decoder{
		r: r,
	}
}

func (d *Decoder) Close() error {
	var err error

	if d.lastFrame != nil {
		err = d.lastFrame.Close()
		d.lastFrame = nil
	}

	return err
}

func (d *Decoder) DiscardLast() (err error) {
	if d.lastFrame != nil {
		err = d.lastFrame.Close()
		d.lastFrame = nil
	}

	return err
}

func (d *Decoder) DecodeHeader(header *Header, event *string) error {
	ft, r, err := d.r.NextReader()
	if err != nil {
		return err
	}

	if ft != session.TEXT {
		return errInvalidFirstPacketType
	}

	d.lastFrame = r
	br, ok := r.(byteReader)
	if !ok {
		br = bufio.NewReader(r)
	}
	d.packetReader = br

	bufferCount, err := d.readHeader(header)
	if err != nil {
		return err
	}

	d.bufferCount = bufferCount
	if header.Type == binaryEvent || header.Type == binaryAck {
		header.Type -= 3
	}

	d.isEvent = header.Type == Event
	if d.isEvent {
		if err := d.readEvent(event); err != nil {
			return err
		}
	}

	return nil
}

func (d *Decoder) DecodeArgs(types []reflect.Type) ([]reflect.Value, error) {
	r := d.packetReader.(io.Reader)
	if d.isEvent {
		r = io.MultiReader(strings.NewReader("["), r)
	}

	ret := make([]reflect.Value, len(types))
	values := make([]interface{}, len(types))

	for i, typ := range types {
		if typ.Kind() == reflect.Ptr {
			typ = typ.Elem()
		}
		ret[i] = reflect.New(typ)
		values[i] = ret[i].Interface()
	}

	if err := json.NewDecoder(r).Decode(&values); err != nil {
		if err == io.EOF {
			err = nil
		}
		_ = d.DiscardLast()

		return nil, err
	}

	//we can't use defer or call DiscardLast before decoding, because
	//there are buffered readers involved and if we invoke .Close() json will encounter unexpected EOF.
	_ = d.DiscardLast()

	for i, typ := range types {
		if typ.Kind() != reflect.Ptr {
			ret[i] = ret[i].Elem()
		}
	}

	buffers := make([]Buffer, d.bufferCount)
	for i := range buffers {
		ft, r, err := d.r.NextReader()
		if err != nil {
			return nil, err
		}

		buffers[i].Data, err = d.readBuffer(ft, r)
		if err != nil {
			return nil, err
		}
	}

	for i := range ret {
		if err := d.detachBuffer(ret[i], buffers); err != nil {
			return nil, err
		}
	}

	return ret, nil
}

func (d *Decoder) readUint64FromText(r byteReader) (uint64, bool, error) {
	var ret uint64
	var hasRead bool

	for {
		b, err := r.ReadByte()
		if err != nil {
			if hasRead {
				return ret, true, nil
			}

			return 0, false, err
		}

		if !('0' <= b && b <= '9') {
			_ = r.UnreadByte()
			return ret, hasRead, nil
		}
		hasRead = true
		ret = ret*10 + uint64(b-'0')
	}
}

func (d *Decoder) readString(r byteReader, until byte) (string, error) {
	var ret bytes.Buffer
	var hasRead bool

	for {
		b, err := r.ReadByte()
		if err != nil {
			if hasRead {
				return ret.String(), nil
			}
			return "", err
		}

		if b == until {
			return ret.String(), nil
		}

		if err := ret.WriteByte(b); err != nil {
			return "", err
		}
		hasRead = true
	}
}

func (d *Decoder) readHeader(header *Header) (uint64, error) {
	typ, err := d.packetReader.ReadByte()
	if err != nil {
		return 0, err
	}

	header.Type = Type(typ - '0')
	if header.Type > binaryAck {
		return 0, ErrInvalidPacketType
	}

	num, hasNum, err := d.readUint64FromText(d.packetReader)
	if err != nil {
		if err == io.EOF {
			err = nil
		}

		return 0, err
	}

	nextByte, err := d.packetReader.ReadByte()
	if err != nil {
		header.ID = num
		header.NeedAck = hasNum

		if err == io.EOF {
			err = nil
		}

		return 0, err
	}

	// check if buffer count
	var bufferCount uint64
	if nextByte == '-' {
		bufferCount = num
		hasNum = false
		num = 0
	} else {
		_ = d.packetReader.UnreadByte()
	}

	// check namespace
	nextByte, err = d.packetReader.ReadByte()
	if err != nil {
		if err == io.EOF {
			err = nil
		}
		return bufferCount, err
	}

	if nextByte == '/' {
		_ = d.packetReader.UnreadByte()
		header.Namespace, err = d.readString(d.packetReader, ',')
		if err != nil {
			if err == io.EOF {
				err = nil
			}
			return bufferCount, err
		}

		queryPos := strings.IndexByte(header.Namespace, '?')
		if queryPos > -1 {
			header.Query = header.Namespace[queryPos+1:]
			header.Namespace = header.Namespace[:queryPos]
		}
	} else {
		_ = d.packetReader.UnreadByte()
	}

	// read id
	header.ID, header.NeedAck, err = d.readUint64FromText(d.packetReader)
	if err != nil {
		if err == io.EOF {
			err = nil
		}

		return bufferCount, err
	}

	if !header.NeedAck {
		// 313["data"], id has been read at beginning, need add back.
		header.ID = num
		header.NeedAck = hasNum
	}

	return bufferCount, err
}

func (d *Decoder) readEvent(event *string) error {
	b, err := d.packetReader.ReadByte()
	if err != nil {
		return err
	}

	if b != '[' {
		_ = d.packetReader.UnreadByte()

		return nil
	}

	var buf bytes.Buffer
	for {
		b, err := d.packetReader.ReadByte()
		if err != nil {
			return err
		}

		if b == ',' {
			break
		}
		if b == ']' {
			_ = d.packetReader.UnreadByte()
			break
		}

		buf.WriteByte(b)
	}

	return json.Unmarshal(buf.Bytes(), event)
}

func (d *Decoder) readBuffer(ft session.FrameType, r io.ReadCloser) ([]byte, error) {
	defer func() {
		if err := r.Close(); err != nil {
			logger.Error("close reader:", err)
		}
	}()

	if ft != session.BINARY {
		return nil, errInvalidBinaryBufferType
	}

	return ioutil.ReadAll(r)
}

func (d *Decoder) detachBuffer(v reflect.Value, buffers []Buffer) error {
	for v.Kind() == reflect.Ptr || v.Kind() == reflect.Interface {
		v = v.Elem()
	}

	switch v.Kind() {
	case reflect.Struct:
		if v.Type().Name() == bufferTypeName {
			if !v.CanAddr() {
				return errFailedBufferAddress
			}
			buffer := v.Addr().Interface().(*Buffer)
			if buffer.isBinary {
				*buffer = buffers[buffer.num]
			}
			return nil
		}
		for i := 0; i < v.NumField(); i++ {
			if err := d.detachBuffer(v.Field(i), buffers); err != nil {
				return err
			}
		}

	case reflect.Map:
		for _, key := range v.MapKeys() {
			if err := d.detachBuffer(v.MapIndex(key), buffers); err != nil {
				return err
			}
		}

	case reflect.Array, reflect.Slice:
		for i := 0; i < v.Len(); i++ {
			if err := d.detachBuffer(v.Index(i), buffers); err != nil {
				return err
			}
		}
	}

	return nil
}

// DecodeArgsGeneric decodes the current packet body into generic values without
// a user-provided function signature. It returns the decoded arguments as a
// []interface{}.
//
// Every binary attachment announced by the packet header is read from the
// transport and attached as *Buffer at its placeholder position before any
// result is returned. If an attachment frame is missing or has the wrong type,
// the method returns an error and no partially decoded argument slice is
// handed to the caller.
func (d *Decoder) DecodeArgsGeneric() ([]interface{}, error) {
	r := d.packetReader.(io.Reader)
	if d.isEvent {
		// readEvent consumed the event name together with the separating
		// comma; re-add the opening bracket so the remaining argument list
		// parses as a JSON array.
		r = io.MultiReader(strings.NewReader("["), r)
	}

	var rawArgs []json.RawMessage
	if err := json.NewDecoder(r).Decode(&rawArgs); err != nil {
		if err == io.EOF {
			// Packet without a JSON body (e.g. an ack with no arguments).
			rawArgs = nil
		} else {
			_ = d.DiscardLast()
			return nil, err
		}
	}

	// The text frame is fully consumed; release it before reading binary
	// frames, mirroring DecodeArgs.
	_ = d.DiscardLast()

	buffers := make([]Buffer, d.bufferCount)
	for i := range buffers {
		ft, fr, err := d.r.NextReader()
		if err != nil {
			return nil, err
		}

		buffers[i].Data, err = d.readBuffer(ft, fr)
		if err != nil {
			return nil, err
		}
	}

	args := make([]interface{}, 0, len(rawArgs))
	for _, raw := range rawArgs {
		arg, err := decodeGenericArg(raw, buffers)
		if err != nil {
			return nil, err
		}
		args = append(args, arg)
	}

	return args, nil
}

func decodeGenericArg(raw json.RawMessage, buffers []Buffer) (interface{}, error) {
	var v interface{}
	if err := json.Unmarshal(raw, &v); err != nil {
		return nil, err
	}

	return attachGenericBuffers(v, buffers)
}

// attachGenericBuffers replaces socket.io binary placeholders with the
// collected Buffer values. It walks nested objects and arrays so attachments
// inside structs represented as maps are resolved as well.
func attachGenericBuffers(v interface{}, buffers []Buffer) (interface{}, error) {
	switch t := v.(type) {
	case map[string]interface{}:
		if num, ok := placeholderBufferNum(t); ok {
			if int(num) >= len(buffers) {
				return nil, fmt.Errorf("%w: index %d, have %d", errInvalidBufferIndex, num, len(buffers))
			}

			b := buffers[num]
			return &b, nil
		}

		if t["type"] == bufferTypeName {
			if data, ok := t["data"].([]interface{}); ok {
				out := make([]byte, len(data))
				for i, d := range data {
					n, ok := d.(float64)
					if !ok || n < 0 || n > 255 || n != float64(byte(n)) {
						return nil, fmt.Errorf("invalid Buffer byte value: %v", d)
					}
					out[i] = byte(n)
				}

				return &Buffer{Data: out}, nil
			}
		}

		for key, elem := range t {
			nv, err := attachGenericBuffers(elem, buffers)
			if err != nil {
				return nil, err
			}
			t[key] = nv
		}

		return t, nil

	case []interface{}:
		for i, elem := range t {
			nv, err := attachGenericBuffers(elem, buffers)
			if err != nil {
				return nil, err
			}
			t[i] = nv
		}

		return t, nil

	default:
		return v, nil
	}
}

func placeholderBufferNum(m map[string]interface{}) (uint64, bool) {
	placeholder, ok := m["_placeholder"].(bool)
	if !ok || !placeholder {
		return 0, false
	}

	num, ok := m["num"].(float64)
	if !ok || num < 0 || num != float64(uint64(num)) {
		return 0, false
	}

	return uint64(num), true
}

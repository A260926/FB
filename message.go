package dbus

import (
	"bytes"
	"encoding/binary"
	"errors"
	"io"
	"reflect"
	"strconv"
	"sync"
)

const protoVersion byte = 1

// maxMessageLen is the maximum allowed length of a D-Bus message (fixed
// header, header fields and body combined), as defined by the D-Bus
// specification.
const maxMessageLen = 1 << 27

// Flags represents the possible flags of a D-Bus message.
type Flags byte

const (
	// FlagNoReplyExpected signals that the message is not expected to generate
	// a reply. If this flag is set on outgoing messages, any possible reply
	// will be discarded.
	FlagNoReplyExpected Flags = 1 << iota
	// FlagNoAutoStart signals that the message bus should not automatically
	// start an application when handling this message.
	FlagNoAutoStart
	// FlagAllowInteractiveAuthorization may be set on a method call
	// message to inform the receiving side that the caller is prepared
	// to wait for interactive authorization, which might take a
	// considerable time to complete. For instance, if this flag is set,
	// it would be appropriate to query the user for passwords or
	// confirmation via Polkit or a similar framework.
	FlagAllowInteractiveAuthorization
)

// Type represents the possible types of a D-Bus message.
type Type byte

const (
	TypeMethodCall Type = 1 + iota
	TypeMethodReply
	TypeError
	TypeSignal
	typeMax
)

func (t Type) String() string {
	switch t {
	case TypeMethodCall:
		return "method call"
	case TypeMethodReply:
		return "reply"
	case TypeError:
		return "error"
	case TypeSignal:
		return "signal"
	}
	return "invalid"
}

// HeaderField represents the possible byte codes for the headers
// of a D-Bus message.
type HeaderField byte

const (
	FieldPath HeaderField = 1 + iota
	FieldInterface
	FieldMember
	FieldErrorName
	FieldReplySerial
	FieldDestination
	FieldSender
	FieldSignature
	FieldUnixFDs
	fieldMax
)

// An InvalidMessageError describes the reason why a D-Bus message is regarded as
// invalid.
type InvalidMessageError string

func (e InvalidMessageError) Error() string {
	return "dbus: invalid message: " + string(e)
}

// fieldType are the types of the various header fields.
var fieldTypes = [fieldMax]reflect.Type{
	FieldPath:        objectPathType,
	FieldInterface:   stringType,
	FieldMember:      stringType,
	FieldErrorName:   stringType,
	FieldReplySerial: uint32Type,
	FieldDestination: stringType,
	FieldSender:      stringType,
	FieldSignature:   signatureType,
	FieldUnixFDs:     uint32Type,
}

// requiredFields lists the header fields that are required by the different
// message types.
var requiredFields = [typeMax][]HeaderField{
	TypeMethodCall:  {FieldPath, FieldMember},
	TypeMethodReply: {FieldReplySerial},
	TypeError:       {FieldErrorName, FieldReplySerial},
	TypeSignal:      {FieldPath, FieldInterface, FieldMember},
}

// Message represents a single D-Bus message.
type Message struct {
	Type
	Flags
	Headers map[HeaderField]Variant
	Body    []any

	serial uint32
}

type header struct {
	Field byte
	Variant
}

// errInvalidByteOrder and errMessageTooLong are framing errors: after them
// the stream can no longer be resynchronized at a message boundary, so no
// further messages can be read. They are returned as InvalidMessageError to
// keep the documented error contract of DecodeMessage, but unlike the
// InvalidMessageErrors produced by header validation (which describe a
// single, fully consumed message that may be skipped) they are fatal to the
// connection.
var (
	errInvalidByteOrder = InvalidMessageError("invalid byte order")
	errMessageTooLong   = InvalidMessageError("message is too long")
)

// isFatalMessageError reports whether err indicates that the message stream
// is corrupt or broken and no further messages can be read from it, as
// opposed to a single invalid message that was fully consumed and can be
// skipped.
func isFatalMessageError(err error) bool {
	switch err {
	case errInvalidByteOrder, errMessageTooLong:
		return true
	}
	_, ok := err.(InvalidMessageError)
	return !ok
}

// messageReader decodes a stream of D-Bus messages from a reader. Its
// internal buffers are reused across messages to keep the number of reads on
// the underlying reader and the number of allocations low. It is not safe for
// concurrent use.
type messageReader struct {
	dec     *decoder
	cshead  [16]byte
	frame   []byte
	headers []header
}

func newMessageReader() *messageReader {
	return &messageReader{dec: newDecoder(nil, binary.LittleEndian, nil)}
}

// messageReaderPool lets the one-shot DecodeMessage helpers reuse
// messageReaders. The buffers inside a messageReader are only ever appended
// to, or overwritten after the decoded values have been copied out of them,
// so reusing one cannot corrupt previously returned messages.
var messageReaderPool = sync.Pool{
	New: func() any { return newMessageReader() },
}

// decode reads exactly one message from rd; the next message can be read from
// rd right after it. All reads are exact, so the result does not depend on
// how the input is chunked.
func (r *messageReader) decode(rd io.Reader, fds []int) (*Message, error) {
	// The fixed-size part of the header: byte order, type, flags, protocol
	// version, body length, serial and the length of the header fields.
	if _, err := io.ReadFull(rd, r.cshead[:1]); err != nil {
		return nil, err
	}
	var order binary.ByteOrder
	switch r.cshead[0] {
	case 'l':
		order = binary.LittleEndian
	case 'B':
		order = binary.BigEndian
	default:
		return nil, errInvalidByteOrder
	}
	if _, err := io.ReadFull(rd, r.cshead[1:]); err != nil {
		return nil, err
	}
	bodyLen := uint64(order.Uint32(r.cshead[4:8]))
	headersLen := uint64(order.Uint32(r.cshead[12:16]))
	if headersLen+bodyLen+16 > maxMessageLen {
		return nil, errMessageTooLong
	}
	// The sum is bounded by maxMessageLen, so the int conversions are safe.
	hlen := int(headersLen)
	// The header fields are padded to a multiple of 8 before the body starts.
	hlenPadded := (hlen + 7) &^ 7
	frame, err := readFull(rd, r.frame, hlenPadded+int(bodyLen))
	if err != nil {
		return nil, err
	}
	r.frame = frame

	msg := &Message{
		Type:   Type(r.cshead[1]),
		Flags:  Flags(r.cshead[2]),
		serial: order.Uint32(r.cshead[8:12]),
	}

	// Decode the header fields. Their array length was already read as part
	// of the fixed header, so it is prepended to the fields for the decoder.
	dec := r.dec
	dec.Reset(io.MultiReader(
		bytes.NewReader(r.cshead[12:16]),
		bytes.NewReader(frame[:hlen]),
	), order, fds)
	dec.pos = 12
	vs, err := dec.Decode(Signature{"a(yv)"})
	if err != nil {
		return nil, err
	}
	// Store reuses the backing array of r.headers across messages whenever
	// it is large enough.
	if err = Store(vs, &r.headers); err != nil {
		return nil, err
	}
	msg.Headers = make(map[HeaderField]Variant, len(r.headers))
	for _, v := range r.headers {
		msg.Headers[HeaderField(v.Field)] = v.Variant
	}

	if err = msg.validateHeader(); err != nil {
		return nil, err
	}
	sig, _ := msg.Headers[FieldSignature].value.(Signature)
	if sig.str != "" {
		dec.Reset(bytes.NewReader(frame[hlenPadded:]), order, fds)
		vs, err := dec.Decode(sig)
		if err != nil {
			return nil, err
		}
		msg.Body = vs
	}
	return msg, nil
}

func DecodeMessageWithFDs(rd io.Reader, fds []int) (msg *Message, err error) {
	mr := messageReaderPool.Get().(*messageReader)
	defer messageReaderPool.Put(mr)
	return mr.decode(rd, fds)
}

// DecodeMessage tries to decode a single message in the D-Bus wire format
// from the given reader. The byte order is figured out from the first byte.
// The possibly returned error can be an error of the underlying reader, an
// InvalidMessageError or a FormatError.
func DecodeMessage(rd io.Reader) (msg *Message, err error) {
	return DecodeMessageWithFDs(rd, nil)
}

type nullwriter struct{}

func (nullwriter) Write(p []byte) (cnt int, err error) {
	return len(p), nil
}

func (msg *Message) CountFds() (int, error) {
	if len(msg.Body) == 0 {
		return 0, nil
	}
	enc := newEncoder(nullwriter{}, nativeEndian, make([]int, 0))
	err := enc.Encode(msg.Body...)
	return len(enc.fds), err
}

func (msg *Message) EncodeToWithFDs(out io.Writer, order binary.ByteOrder) (fds []int, err error) {
	if err := msg.validateHeader(); err != nil {
		return nil, err
	}
	var vs [7]any
	switch order {
	case binary.LittleEndian:
		vs[0] = byte('l')
	case binary.BigEndian:
		vs[0] = byte('B')
	default:
		return nil, errors.New("dbus: invalid byte order")
	}
	body := new(bytes.Buffer)
	fds = make([]int, 0)
	enc := newEncoder(body, order, fds)
	if len(msg.Body) != 0 {
		err = enc.Encode(msg.Body...)
		if err != nil {
			return
		}
	}
	vs[1] = msg.Type
	vs[2] = msg.Flags
	vs[3] = protoVersion
	vs[4] = uint32(len(body.Bytes()))
	vs[5] = msg.serial
	headers := make([]header, 0, len(msg.Headers))
	for k, v := range msg.Headers {
		headers = append(headers, header{byte(k), v})
	}
	vs[6] = headers
	var buf bytes.Buffer
	enc = newEncoder(&buf, order, enc.fds)
	err = enc.Encode(vs[:]...)
	if err != nil {
		return
	}
	enc.align(8)
	if _, err := body.WriteTo(&buf); err != nil {
		return nil, err
	}
	if buf.Len() > maxMessageLen {
		return nil, InvalidMessageError("message is too long")
	}
	if _, err := buf.WriteTo(out); err != nil {
		return nil, err
	}
	return enc.fds, nil
}

// EncodeTo encodes and sends a message to the given writer. The byte order must
// be either binary.LittleEndian or binary.BigEndian. If the message is not
// valid or an error occurs when writing, an error is returned.
func (msg *Message) EncodeTo(out io.Writer, order binary.ByteOrder) (err error) {
	_, err = msg.EncodeToWithFDs(out, order)
	return err
}

// IsValid checks whether msg is a valid message and returns an
// InvalidMessageError or FormatError if it is not.
func (msg *Message) IsValid() error {
	return msg.EncodeTo(io.Discard, nativeEndian)
}

func (msg *Message) validateHeader() error {
	if msg.Flags & ^(FlagNoAutoStart|FlagNoReplyExpected|FlagAllowInteractiveAuthorization) != 0 {
		return InvalidMessageError("invalid flags")
	}
	if msg.Type == 0 || msg.Type >= typeMax {
		return InvalidMessageError("invalid message type")
	}
	for k, v := range msg.Headers {
		if k == 0 || k >= fieldMax {
			return InvalidMessageError("invalid header")
		}
		if reflect.TypeOf(v.value) != fieldTypes[k] {
			return InvalidMessageError("invalid type of header field")
		}
	}
	for _, v := range requiredFields[msg.Type] {
		if _, ok := msg.Headers[v]; !ok {
			return InvalidMessageError("missing required header")
		}
	}
	if path, ok := msg.Headers[FieldPath]; ok {
		if !path.value.(ObjectPath).IsValid() {
			return InvalidMessageError("invalid path name")
		}
	}
	if iface, ok := msg.Headers[FieldInterface]; ok {
		if !isValidInterface(iface.value.(string)) {
			return InvalidMessageError("invalid interface name")
		}
	}
	if member, ok := msg.Headers[FieldMember]; ok {
		if !isValidMember(member.value.(string)) {
			return InvalidMessageError("invalid member name")
		}
	}
	if errname, ok := msg.Headers[FieldErrorName]; ok {
		if !isValidInterface(errname.value.(string)) {
			return InvalidMessageError("invalid error name")
		}
	}
	if len(msg.Body) != 0 {
		if _, ok := msg.Headers[FieldSignature]; !ok {
			return InvalidMessageError("missing signature")
		}
	}

	return nil
}

// Serial returns the message's serial number. The returned value is only valid
// for messages received by eavesdropping.
func (msg *Message) Serial() uint32 {
	return msg.serial
}

// String returns a string representation of a message similar to the format of
// dbus-monitor.
func (msg *Message) String() string {
	if err := msg.IsValid(); err != nil {
		return "<invalid>"
	}
	s := msg.Type.String()
	if v, ok := msg.Headers[FieldSender]; ok {
		s += " from " + v.value.(string)
	}
	if v, ok := msg.Headers[FieldDestination]; ok {
		s += " to " + v.value.(string)
	}
	s += " serial " + strconv.FormatUint(uint64(msg.serial), 10)
	if v, ok := msg.Headers[FieldReplySerial]; ok {
		s += " reply_serial " + strconv.FormatUint(uint64(v.value.(uint32)), 10)
	}
	if v, ok := msg.Headers[FieldUnixFDs]; ok {
		s += " unixfds " + strconv.FormatUint(uint64(v.value.(uint32)), 10)
	}
	if v, ok := msg.Headers[FieldPath]; ok {
		s += " path " + string(v.value.(ObjectPath))
	}
	if v, ok := msg.Headers[FieldInterface]; ok {
		s += " interface " + v.value.(string)
	}
	if v, ok := msg.Headers[FieldErrorName]; ok {
		s += " error " + v.value.(string)
	}
	if v, ok := msg.Headers[FieldMember]; ok {
		s += " member " + v.value.(string)
	}
	if len(msg.Body) != 0 {
		s += "\n"
	}
	for i, v := range msg.Body {
		s += "  " + MakeVariant(v).String()
		if i != len(msg.Body)-1 {
			s += "\n"
		}
	}
	return s
}

// Copyright 2012 The GoSNMP Authors. All rights reserved.  Use of this
// source code is governed by a BSD-style license that can be found in the
// LICENSE file.

// Copyright 2009 The Go Authors. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package gosnmp

import (
	"bytes"
	"encoding/binary"
	"errors"
	"fmt"
	"log"
	"math"
	"net"
	"os"
	"strconv"
)

// variable struct is used by decodeValue()
type variable struct {
	Value any
	Type  Asn1BER
}

// helper error modes
var (
	ErrBase128IntegerTooLarge  = errors.New("base 128 integer too large")
	ErrBase128IntegerTruncated = errors.New("base 128 integer truncated")
	ErrFloatBufferTooShort     = errors.New("float buffer too short")
	ErrFloatTooLarge           = errors.New("float too large")
	ErrIntegerTooLarge         = errors.New("integer too large")
	ErrInvalidOidLength        = errors.New("invalid OID length")
	ErrInvalidPacketLength     = errors.New("invalid packet length")
	ErrZeroByteBuffer          = errors.New("zero byte buffer")
	ErrZeroLenInteger          = errors.New("zero length integer")
)

// -- helper functions (mostly) in alphabetical order --------------------------

// Check makes checking errors easy, so they actually get a minimal check
func (x *GoSNMP) Check(err error) {
	if err != nil {
		x.Logger.Printf("Check: %v", err)
		os.Exit(1)
	}
}

// Check makes checking errors easy, so they actually get a minimal check
func (packet *SnmpPacket) Check(err error) {
	if err != nil {
		packet.Logger.Printf("Check: %v", err)
		os.Exit(1)
	}
}

// Check makes checking errors easy, so they actually get a minimal check
func Check(err error) {
	if err != nil {
		log.Fatalf("Check: %v", err)
	}
}

// decodeValue decodes the value TLV of a varbind. data is the complete TLV
// (tag, length and content). On success retVal receives the type and the
// value with the same Go dynamic types the historical decoder produced.
// Malformed or out-of-range encodings return an error; callers must fail the
// whole packet rather than keep a zero-valued varbind.
func (x *GoSNMP) decodeValue(data []byte, retVal *variable) error {
	if len(data) == 0 {
		return ErrZeroByteBuffer
	}

	tag := Asn1BER(data[0])
	length, cursor, err := parseLength(data)
	if err != nil {
		return err
	}
	// parseLength reports the total TLV size including the tag; make sure
	// the declared TLV actually fits the bytes we were given and that the
	// content window is well-formed before slicing it.
	if length > len(data) || cursor > length {
		return fmt.Errorf("truncated %s value TLV: declared total length %d, available %d bytes", tag, length, len(data))
	}
	content := data[cursor:length]

	switch tag {
	case Integer:
		// 0x02. Signed BER integer; decoded into a platform int exactly as
		// before (parseInt enforces the int width).
		ret, err := parseInt(content)
		if err != nil {
			return fmt.Errorf("decode Integer: %w", err)
		}
		retVal.Type = Integer
		retVal.Value = ret
	case Uinteger32:
		// 0x47. Unsigned 32-bit; the historical decoder round-tripped the
		// signed parse through uint32, so the stored Go type stays uint32.
		ret, err := parseUint32(content)
		if err != nil {
			return fmt.Errorf("decode Uinteger32: %w", err)
		}
		retVal.Type = Uinteger32
		retVal.Value = ret
	case OctetString:
		// 0x04. The returned slice aliases data, matching the old behavior.
		retVal.Type = OctetString
		retVal.Value = content
	case Null:
		// 0x05
		retVal.Type = Null
		retVal.Value = nil
	case ObjectIdentifier:
		// 0x06
		oid, err := parseObjectIdentifier(content)
		if err != nil {
			return fmt.Errorf("error parsing OID Value: %w", err)
		}
		retVal.Type = ObjectIdentifier
		retVal.Value = oid
	case IPAddress:
		// 0x40
		retVal.Type = IPAddress
		// content is just the address bytes; the historical code derived the
		// same length as length-cursor.
		switch len(content) {
		case 0: // real life, buggy devices returning bad data
			retVal.Value = nil
			return nil
		case 4: // IPv4
			if len(content) < 4 {
				return fmt.Errorf("not enough data for ipv4 address: %x", content)
			}
			retVal.Value = net.IP(content[0:4]).String()
		case 16: // IPv6
			if len(content) < 16 {
				return fmt.Errorf("not enough data for ipv6 address: %x", content)
			}
			d := make(net.IP, 16)
			copy(d, content[0:16])
			retVal.Value = d.String()
		default:
			return fmt.Errorf("got ipaddress len %d, expected 4 or 16", len(content))
		}
	case Counter32:
		// 0x41. Unsigned 32-bit; the stored Go type remains uint (the
		// historical parseUint result type).
		ret, err := parseUint(content)
		if err != nil {
			return fmt.Errorf("decode Counter32: %w", err)
		}
		retVal.Type = Counter32
		retVal.Value = ret
	case Gauge32:
		// 0x42. Unsigned 32-bit; stored as uint like before.
		ret, err := parseUint(content)
		if err != nil {
			return fmt.Errorf("decode Gauge32: %w", err)
		}
		retVal.Type = Gauge32
		retVal.Value = ret
	case TimeTicks:
		// 0x43. Unsigned 32-bit; the historical parseUint32 result is uint32.
		ret, err := parseUint32(content)
		if err != nil {
			return fmt.Errorf("decode TimeTicks: %w", err)
		}
		retVal.Type = TimeTicks
		retVal.Value = ret
	case Opaque:
		// 0x44
		return parseOpaque(x.Logger, content, retVal)
	case Counter64:
		// 0x46. Unsigned 64-bit; stored as uint64.
		ret, err := parseUint64Content(content)
		if err != nil {
			return fmt.Errorf("decode Counter64: %w", err)
		}
		retVal.Type = Counter64
		retVal.Value = ret
	case NoSuchObject:
		// 0x80
		retVal.Type = NoSuchObject
		retVal.Value = nil
	case NoSuchInstance:
		// 0x81
		retVal.Type = NoSuchInstance
		retVal.Value = nil
	case EndOfMibView:
		// 0x82 (also the zero value of Asn1BER/UnknownType)
		retVal.Type = EndOfMibView
		retVal.Value = nil
	default:
		// Unimplemented/unknown tag: keep the historical lenient mapping so
		// callers still receive an UnknownType varbind; structural and length
		// validation above has already rejected malformed TLV framing.
		x.Logger.Printf("decodeValue: type %x isn't implemented", tag)
		retVal.Type = UnknownType
		retVal.Value = nil
	}
	return nil
}

// appendBase128Int appends a base-128 encoded integer to the given slice.
// Returns the extended slice.
func appendBase128Int(dst []byte, n int64) []byte {
	if n == 0 {
		return append(dst, 0)
	}

	// Count number of 7-bit groups needed
	l := 0
	for i := n; i > 0; i >>= 7 {
		l++
	}

	// Encode from most significant to least significant 7-bit group
	for i := l - 1; i >= 0; i-- {
		o := byte(n>>uint(i*7)) & 0x7f //nolint:gosec
		if i != 0 {
			o |= 0x80
		}
		dst = append(dst, o)
	}

	return dst
}

/*
	snmp Integer32 and INTEGER:
	-2^31 and 2^31-1 inclusive (-2147483648 to 2147483647 decimal)
	(FYI https://groups.google.com/forum/#!topic/comp.protocols.snmp/1xaAMzCe_hE)

	versus:

	snmp Counter32, Gauge32, TimeTicks, Unsigned32: (below)
	non-negative integer, maximum value of 2^32-1 (4294967295 decimal)
*/

// marshalInt32 builds a byte representation of a signed 32 bit int in BigEndian form
// ie -2^31 and 2^31-1 inclusive (-2147483648 to 2147483647 decimal)
func marshalInt32(value int) ([]byte, error) {
	if value < math.MinInt32 || value > math.MaxInt32 {
		return nil, fmt.Errorf("unable to marshal: %d overflows int32", value)
	}
	const mask1 uint32 = 0xFFFFFF80
	const mask2 uint32 = 0xFFFF8000
	const mask3 uint32 = 0xFF800000
	// const mask4 uint32 = 0x80000000
	// ITU-T Rec. X.690 (2002) 8.3.2
	// If the contents octets of an integer value encoding consist of more than
	// one octet, then the bits of the first octet and bit 8 of the second octet:
	//  a) shall not all be ones; and
	//  b) shall not all be zero
	// These rules ensure that an integer value is always encoded in the smallest
	// possible number of octets.
	val := uint32(value) //nolint:gosec
	switch {
	case val&mask1 == 0 || val&mask1 == mask1:
		return []byte{byte(val)}, nil
	case val&mask2 == 0 || val&mask2 == mask2:
		return []byte{byte(val >> 8), byte(val)}, nil
	case val&mask3 == 0 || val&mask3 == mask3:
		return []byte{byte(val >> 16), byte(val >> 8), byte(val)}, nil
	default:
		return []byte{byte(val >> 24), byte(val >> 16), byte(val >> 8), byte(val)}, nil
	}
}

// marshalUint64 encodes a uint64 into BER-compliant bytes for SNMP Counter64.
// It trims leading zero bytes and prepends one if MSB is set (per X.690 §8.3.2)
func marshalUint64(v any) ([]byte, error) {
	// gracefully handle type assertion to uint64
	source, ok := v.(uint64)
	if !ok {
		return nil, fmt.Errorf("marshalUint64: input is not a uint64")
	}
	// Step 1: Encode uint64 in big-endian (8 bytes)
	bs := make([]byte, 8)
	binary.BigEndian.PutUint64(bs, source)

	// Step 2: Trim leading 0x00 bytes (X.690 §8.3.2: use minimal number of octets)
	trimmed := bytes.TrimLeft(bs, "\x00")

	// Step 3: Ensure at least one byte remains
	if len(trimmed) == 0 {
		return []byte{0}, nil
	}

	// Step 4: If the MSB of the first byte is set, prepend 0x00 to indicate positive value
	if trimmed[0]&0x80 > 0 {
		trimmed = append([]byte{0}, trimmed...)
	}
	return trimmed, nil
}

// Counter32, Gauge32, TimeTicks, Unsigned32, SNMPError
func marshalUint32(v any) ([]byte, error) {
	var source uint32
	switch val := v.(type) {
	case uint32:
		source = val
	case uint:
		source = uint32(val) //nolint:gosec
	case uint8:
		source = uint32(val)
	case SNMPError:
		source = uint32(val)
	// We could do others here, but coercing from anything else is dangerous.
	// Even uint could be 64 bits, though in practice nothing we work with is.
	default:
		return nil, fmt.Errorf("unable to marshal %T to uint32", v)
	}
	buf := make([]byte, 4)
	binary.BigEndian.PutUint32(buf, source)
	var i int
	for i = 0; i < 3; i++ {
		if buf[i] != 0 {
			break
		}
	}
	buf = buf[i:]
	// if the highest bit in buf is set and x is not negative - prepend a byte to make it positive
	if len(buf) > 0 && buf[0]&0x80 > 0 {
		buf = append([]byte{0}, buf...)
	}
	return buf, nil
}

func marshalFloat32(v any) ([]byte, error) {
	source, ok := v.(float32)
	if !ok {
		return nil, fmt.Errorf("marshalFloat32: expected float32, got %T", v)
	}
	buf := make([]byte, 4)
	binary.BigEndian.PutUint32(buf, math.Float32bits(source))
	return buf, nil
}

func marshalFloat64(v any) ([]byte, error) {
	source, ok := v.(float64)
	if !ok {
		return nil, fmt.Errorf("marshalFloat64: expected float64, got %T", v)
	}
	buf := make([]byte, 8)
	binary.BigEndian.PutUint64(buf, math.Float64bits(source))
	return buf, nil
}

// marshalLength builds a byte representation of length
//
// http://luca.ntop.org/Teaching/Appunti/asn1.html
//
// Length octets. There are two forms: short (for lengths between 0 and 127),
// and long definite (for lengths between 0 and 2^1008 -1).
//
//   - Short form. One octet. Bit 8 has value "0" and bits 7-1 give the length.
//   - Long form. Two to 127 octets. Bit 8 of first octet has value "1" and bits
//     7-1 give the number of additional length octets. Second and following
//     octets give the length, base 256, most significant digit first.
func marshalLength(length int) ([]byte, error) {
	// more convenient to pass length as int than uint64. Therefore check < 0
	if length < 0 {
		return nil, fmt.Errorf("length must be >= 0")
	}
	if length <= 127 {
		return []byte{byte(length)}, nil
	}

	// Encode length as big-endian uint64 and find first non-zero byte
	var buf [8]byte
	binary.BigEndian.PutUint64(buf[:], uint64(length))

	// Find first non-zero byte to trim leading zeros
	start := 0
	for start < 8 && buf[start] == 0 {
		start++
	}

	// Build result: header byte + length bytes
	numBytes := 8 - start
	result := make([]byte, 1+numBytes)
	result[0] = byte(128 | numBytes) //nolint:gosec
	copy(result[1:], buf[start:])
	return result, nil
}

// marshalTLV writes a BER TLV (type-length-value) to buf using proper length
// encoding. Handles values of any size, including those exceeding 127 bytes.
func marshalTLV(buf *bytes.Buffer, tag byte, value []byte) error {
	length, err := marshalLength(len(value))
	if err != nil {
		return err
	}
	buf.WriteByte(tag)
	buf.Write(length)
	buf.Write(value)
	return nil
}

func marshalObjectIdentifier(oid string) ([]byte, error) {
	oidLength := len(oid)

	// Worst-case: 2 chars per output byte (e.g., ".128" = 4 chars → 2 bytes)
	// This ratio holds at base-128 boundaries; smaller values use more chars per byte
	out := make([]byte, 0, oidLength/2)

	var firstArc int64
	i := 0
	for j := 0; j < oidLength; {
		if oid[j] == '.' {
			j++
			continue
		}
		var val int64
		for j < oidLength && oid[j] != '.' {
			ch := int64(oid[j] - '0')
			if ch > 9 {
				return nil, fmt.Errorf("unable to marshal OID: Invalid object identifier")
			}
			val *= 10
			val += ch
			// Bounding each sub-identifier here also keeps the int64
			// accumulator from wrapping on absurdly long digit runs
			if val > MaxObjectSubIdentifierValue {
				return nil, fmt.Errorf("unable to marshal OID: Value out of range")
			}
			j++
		}
		switch i {
		case 0:
			if val > 2 {
				return nil, fmt.Errorf("unable to marshal OID: Invalid object identifier")
			}
			firstArc = val
		case 1:
			// First sub-identifier encodes arc1 and arc2 as (arc1*40 + arc2)
			// in base 128; arc2 <= 39 when arc1 < 2 (X.690 8.19)
			if firstArc < 2 && val >= 40 {
				return nil, fmt.Errorf("unable to marshal OID: Invalid object identifier")
			}
			if val > MaxObjectSubIdentifierValue-80 {
				return nil, fmt.Errorf("unable to marshal OID: Value out of range")
			}
			out = appendBase128Int(out, firstArc*40+val)
		default:
			out = appendBase128Int(out, val)
		}
		i++
	}
	if i < 2 || i > 128 {
		return nil, fmt.Errorf("unable to marshal OID: Invalid object identifier")
	}

	return out, nil
}

// TODO no tests
func ipv4toBytes(ip net.IP) []byte {
	return []byte(ip)[12:]
}

// parseOpaque  parses a Opaque encoded data
// Known data-types is OpaqueDouble and OpaqueFloat
// Other data decoded as binary Opaque data
// TODO: add OpaqueCounter64 (0x76), OpaqueInteger64 (0x80), OpaqueUinteger64 (0x81)
func parseOpaque(logger Logger, data []byte, retVal *variable) error {
	if len(data) == 0 {
		return ErrZeroByteBuffer
	}
	if len(data) > 2 && data[0] == AsnExtensionTag {
		switch Asn1BER(data[1]) {
		case OpaqueDouble:
			// 0x79
			data = data[1:]
			logger.Print("decodeValue: type is OpaqueDouble")
			length, cursor, err := parseLength(data)
			if err != nil {
				return err
			}
			if length > len(data) {
				return fmt.Errorf("not enough data for OpaqueDouble %x (data %d length %d)", data, len(data), length)
			}
			retVal.Type = OpaqueDouble
			retVal.Value, err = parseFloat64(data[cursor:length])
			if err != nil {
				return err
			}
		case OpaqueFloat:
			// 0x78
			data = data[1:]
			logger.Print("decodeValue: type is OpaqueFloat")
			length, cursor, err := parseLength(data)
			if err != nil {
				return err
			}
			if length > len(data) {
				return fmt.Errorf("not enough data for OpaqueFloat %x (data %d length %d)", data, len(data), length)
			}
			if cursor > length {
				return fmt.Errorf("invalid cursor position for OpaqueFloat %x (data %d length %d cursor %d)", data, len(data), length, cursor)
			}
			retVal.Type = OpaqueFloat
			retVal.Value, err = parseFloat32(data[cursor:length])
			if err != nil {
				return err
			}
		default:
			logger.Print("decodeValue: type is Opaque")
			retVal.Type = Opaque
			retVal.Value = data[0:]
		}
	} else {
		logger.Print("decodeValue: type is Opaque")
		retVal.Type = Opaque
		retVal.Value = data[0:]
	}
	return nil
}

// parseBase128Uint32 parses a base-128 encoded unsigned integer from the given
// offset in the given byte slice. Returns the value and the new offset.
func parseBase128Uint32(bytes []byte, initOffset int) (uint32, int, error) {
	var ret uint64
	offset := initOffset
	for offset < len(bytes) {
		b := bytes[offset]
		offset++
		ret = (ret << 7) | uint64(b&0x7f)
		if ret > math.MaxUint32 {
			return 0, 0, ErrBase128IntegerTooLarge
		}
		if b&0x80 == 0 {
			return uint32(ret), offset, nil
		}
	}
	return 0, 0, ErrBase128IntegerTruncated
}

// parseInt64 treats the given bytes as a big-endian, signed integer and
// returns the result.
func parseInt64(bytes []byte) (int64, error) {
	switch {
	case len(bytes) == 0:
		// X.690 8.3.1: Encoding of an integer value:
		// The encoding of an integer value shall be primitive.
		// The contents octets shall consist of one or more octets.
		return 0, ErrZeroLenInteger
	case len(bytes) > 8:
		// We'll overflow an int64 in this case.
		return 0, ErrIntegerTooLarge
	}
	var ret int64
	for bytesRead := range bytes {
		ret <<= 8
		ret |= int64(bytes[bytesRead])
	}
	// Shift up and down in order to sign extend the result.
	ret <<= 64 - uint8(len(bytes))*8 //nolint:gosec
	ret >>= 64 - uint8(len(bytes))*8 //nolint:gosec
	return ret, nil
}

// parseInt treats the given bytes as a big-endian, signed integer and returns
// the result.
func parseInt(bytes []byte) (int, error) {
	ret64, err := parseInt64(bytes)
	if err != nil {
		return 0, err
	}
	if ret64 != int64(int(ret64)) {
		return 0, ErrIntegerTooLarge
	}
	return int(ret64), nil
}

// maxInt is the largest value representable by the platform int type (which
// is 32-bit on 386 and 64-bit on amd64/arm64).
const maxInt = int(^uint(0) >> 1)

// parseLength parses and calculates an snmp packet length
// and returns an error when invalid data is detected.
//
// The returned length is the TLV's total encoded size (tag octet + length
// octets + content octets) and cursor is the offset of the first content
// octet relative to the start of data, so the content is data[cursor:length].
//
// http://luca.ntop.org/Teaching/Appunti/asn1.html
//
// Length octets. There are two forms: short (for lengths between 0 and 127),
// and long definite (for lengths between 0 and 2^1008 -1).
//
//   - Short form. One octet. Bit 8 has value "0" and bits 7-1 give the length.
//   - Long form. Two to 127 octets. Bit 8 of first octet has value "1" and bits
//     7-1 give the number of additional length octets. Second and following
//     octets give the length, base 256, most significant digit first.
func parseLength(bytes []byte) (int, int, error) {
	var cursor, length int
	switch {
	case len(bytes) < 2:
		// Handle a lone tag (and the empty slice): the only available byte
		// is treated as both the header and the total TLV length, matching
		// the historical behavior relied on by callers and tests.
		cursor = len(bytes)
		length = len(bytes)
	case int(bytes[1]) <= 127:
		length = int(bytes[1]) + 2 // tag + one length octet
		cursor = 2
	case bytes[1] == 0x80:
		// Indefinite length encoding (0x80) is prohibited in SNMP per RFC 3417
		// Section 8: "When encoding the length field, only the definite form is
		// used; use of the indefinite form encoding is prohibited."
		return 0, 0, fmt.Errorf("%w: indefinite length encoding (0x80) is not permitted in SNMP", ErrInvalidPacketLength)
	default:
		numOctets := int(bytes[1]) & 127
		if len(bytes) < 2+numOctets {
			// The declared long-form length octets are missing.
			return 0, 0, ErrInvalidPacketLength
		}
		// Accumulate in uint64 with explicit overflow detection instead of
		// shifting a signed int. A wrapping accumulation could turn an
		// absurd length field into a small positive number, after which the
		// TLV would be silently accepted as empty, a tiny integer or a short
		// OID.
		var content uint64
		for i := range numOctets {
			b := uint64(bytes[2+i])
			if content > (math.MaxUint64-b)/256 {
				return 0, 0, ErrInvalidPacketLength
			}
			content = content*256 + b
		}
		header := 2 + numOctets
		total := content + uint64(header)
		if total > uint64(maxInt) {
			return 0, 0, ErrInvalidPacketLength
		}
		length = int(total)
		cursor = header
	}
	if length < 0 {
		// Invalid data detected, return an error.
		return 0, 0, ErrInvalidPacketLength
	}
	return length, cursor, nil
}

// readIntegerTLV decodes a complete INTEGER TLV at data[0]. It returns the
// signed integer value and the TLV's total encoded length (used to advance
// the parse cursor). It is the allocation-light counterpart of the Integer
// branch of parseRawField for the fixed header fields.
func readIntegerTLV(data []byte) (int, int, error) {
	if len(data) < 2 {
		return 0, 0, ErrInvalidPacketLength
	}
	total, header, err := parseLength(data)
	if err != nil {
		return 0, 0, err
	}
	if total > len(data) || header > total {
		return 0, 0, fmt.Errorf("truncated INTEGER TLV (total %d, available %d)", total, len(data))
	}
	if Asn1BER(data[0]) != Integer {
		return 0, 0, fmt.Errorf("expected INTEGER tag 0x%02x, got 0x%02x", Integer, data[0])
	}
	v, err := parseInt(data[header:total])
	if err != nil {
		return 0, 0, err
	}
	return v, total, nil
}

// readOctetStringTLV decodes a complete OCTET STRING TLV at data[0] and
// returns its content as a string (a copy, as the historical parser did)
// together with the TLV's total encoded length.
func readOctetStringTLV(data []byte) (string, int, error) {
	if len(data) < 2 {
		return "", 0, ErrInvalidPacketLength
	}
	total, header, err := parseLength(data)
	if err != nil {
		return "", 0, err
	}
	if total > len(data) || header > total {
		return "", 0, fmt.Errorf("truncated OCTET STRING TLV (total %d, available %d)", total, len(data))
	}
	if Asn1BER(data[0]) != OctetString {
		return "", 0, fmt.Errorf("expected OCTET STRING tag 0x%02x, got 0x%02x", OctetString, data[0])
	}
	return string(data[header:total]), total, nil
}

// readRequestIDTLV decodes the request-id INTEGER TLV at data[0] and returns
// its value as uint32 plus the TLV's total encoded length. The request-id
// field is uint32 in SnmpPacket, so the BER content must name a value in the
// uint32 range (the single leading 0x00 padding octet used for values with
// the high bit set is accepted); over-wide encodings fail with
// ErrIntegerTooLarge.
func readRequestIDTLV(data []byte) (uint32, int, error) {
	if len(data) < 2 {
		return 0, 0, ErrInvalidPacketLength
	}
	total, header, err := parseLength(data)
	if err != nil {
		return 0, 0, err
	}
	if total > len(data) || header > total {
		return 0, 0, fmt.Errorf("truncated request-id TLV (total %d, available %d)", total, len(data))
	}
	if Asn1BER(data[0]) != Integer {
		return 0, 0, fmt.Errorf("expected INTEGER tag 0x%02x, got 0x%02x", Integer, data[0])
	}
	id, err := parseUint32Content(data[header:total])
	if err != nil {
		return 0, 0, err
	}
	return id, total, nil
}

// appendObjectIdentifierText appends the dotted-decimal representation of a
// BER OBJECT IDENTIFIER content octet string (src) to dst. It is the
// allocation-free core of parseObjectIdentifier: callers supply a buffer and
// own the returned slice.
func appendObjectIdentifierText(dst []byte, src []byte) ([]byte, error) {
	if len(src) == 0 {
		// net-snmp decodes a zero-length encoded OID as ".0.0"
		return append(dst, '.', '0', '.', '0'), nil
	}

	// First sub-identifier encodes arc1 and arc2 as (arc1*40 + arc2);
	// arc1 is 0, 1, or 2, with arc2 <= 39 when arc1 < 2.
	// Remaining arcs are encoded individually.
	v, offset, err := parseBase128Uint32(src, 0)
	if err != nil {
		return dst, err
	}
	dst = append(dst, '.')
	if v < 80 {
		dst = strconv.AppendUint(dst, uint64(v/40), 10)
		dst = append(dst, '.')
		dst = strconv.AppendUint(dst, uint64(v%40), 10)
	} else {
		dst = append(dst, '2', '.')
		dst = strconv.AppendUint(dst, uint64(v-80), 10)
	}

	for offset < len(src) {
		dst = append(dst, '.')
		v, offset, err = parseBase128Uint32(src, offset)
		if err != nil {
			return dst, err
		}
		dst = strconv.AppendUint(dst, uint64(v), 10)
	}
	return dst, nil
}

// parseObjectIdentifier parses an OBJECT IDENTIFIER from the given bytes and
// returns it. An object identifier is a sequence of variable length integers
// that are assigned in a hierarchy.
func parseObjectIdentifier(src []byte) (string, error) {
	// Wire OIDs are short (typically under a few dozen characters), so decode
	// into a stack-backed buffer: the only heap allocation on the common path
	// is the returned string. OIDs longer than the buffer transparently fall
	// back to a growable heap slice.
	var stackBuf [192]byte
	out, err := appendObjectIdentifierText(stackBuf[:0], src)
	if err != nil {
		return "", err
	}
	return string(out), nil
}

func parseRawField(logger Logger, data []byte, msg string) (any, int, error) {
	if len(data) == 0 {
		return nil, 0, fmt.Errorf("empty data passed to parseRawField")
	}
	logger.Printf("parseRawField: %s", msg)
	switch Asn1BER(data[0]) {
	case Integer:
		length, cursor, err := parseLength(data)
		if err != nil {
			return nil, 0, err
		}
		if length > len(data) {
			return nil, 0, fmt.Errorf("not enough data for Integer (%d vs %d): %x", length, len(data), data)
		}
		if cursor > length {
			return nil, 0, fmt.Errorf("invalid cursor position for Integer %x (data %d length %d cursor %d)", data, len(data), length, cursor)
		}
		i, err := parseInt(data[cursor:length])
		if err != nil {
			return nil, 0, fmt.Errorf("unable to parse raw INTEGER: %x err: %w", data, err)
		}
		return i, length, nil
	case OctetString:
		length, cursor, err := parseLength(data)
		if err != nil {
			return nil, 0, err
		}
		if length > len(data) {
			return nil, 0, fmt.Errorf("not enough data for OctetString (%d vs %d): %x", length, len(data), data)
		}
		if cursor > length {
			return nil, 0, fmt.Errorf("invalid cursor position for OctetString %x (data %d length %d cursor %d)", data, len(data), length, cursor)
		}
		return string(data[cursor:length]), length, nil
	case ObjectIdentifier:
		length, cursor, err := parseLength(data)
		if err != nil {
			return nil, 0, err
		}
		if length > len(data) {
			return nil, 0, fmt.Errorf("not enough data for OID (%d vs %d): %x", length, len(data), data)
		}
		if cursor > length {
			return nil, 0, fmt.Errorf("invalid cursor position for OID %x (data %d length %d cursor %d)", data, len(data), length, cursor)
		}
		oid, err := parseObjectIdentifier(data[cursor:length])
		return oid, length, err
	case IPAddress:
		length, cursor, err := parseLength(data)
		if err != nil {
			return nil, 0, err
		}
		// length includes header bytes, ipLen is just the address bytes
		ipLen := length - cursor
		switch ipLen {
		case 0: // real life, buggy devices returning bad data
			return nil, length, nil
		case 4: // IPv4
			if len(data) < cursor+4 {
				return nil, 0, fmt.Errorf("not enough data for ipv4 address: %x", data)
			}
			return net.IP(data[cursor : cursor+4]).String(), length, nil
		default:
			return nil, 0, fmt.Errorf("got ipaddress len %d, expected 4", ipLen)
		}
	case TimeTicks:
		length, cursor, err := parseLength(data)
		if err != nil {
			return nil, 0, err
		}
		if length > len(data) {
			return nil, 0, fmt.Errorf("not enough data for TimeTicks (%d vs %d): %x", length, len(data), data)
		}
		if cursor > length {
			return nil, 0, fmt.Errorf("invalid cursor position for TimeTicks %x (data %d length %d cursor %d)", data, len(data), length, cursor)
		}
		// The v1 trap timestamp is a TimeTicks (uint32) field; parseUint now
		// enforces the 32-bit range and returns the historical uint type for
		// the SnmpTrap.Timestamp field.
		ret, err := parseUint(data[cursor:length])
		if err != nil {
			return nil, 0, fmt.Errorf("error parsing TimeTicks: %w", err)
		}
		return ret, length, nil
	}

	return nil, 0, fmt.Errorf("unknown field type: %x", data[0])
}

// parseUint64 treats the given bytes as a big-endian, unsigned integer and returns
// the result.
func parseUint64(bytes []byte) (uint64, error) {
	var ret uint64
	if len(bytes) > 9 || (len(bytes) > 8 && bytes[0] != 0x0) {
		// We'll overflow a uint64 in this case.
		return 0, ErrIntegerTooLarge
	}
	for bytesRead := range bytes {
		ret <<= 8
		ret |= uint64(bytes[bytesRead])
	}
	return ret, nil
}

// parseUint32 treats the given bytes as a big-endian unsigned 32-bit SNMP
// integer and returns the result. Encodings whose value or length exceed
// the uint32 range fail with ErrIntegerTooLarge (see parseUint32Content).
func parseUint32(bytes []byte) (uint32, error) {
	return parseUint32Content(bytes)
}

// parseUint treats the given bytes as a big-endian unsigned 32-bit SNMP
// integer and returns the result as a platform uint. The historical decoder
// used this for Counter32 and Gauge32, whose Go value type is uint; the
// range check is now strict instead of truncating on 64-bit platforms.
func parseUint(bytes []byte) (uint, error) {
	ret, err := parseUint32Content(bytes)
	if err != nil {
		return 0, err
	}
	return uint(ret), nil
}

// parseUint32Content decodes the content octets of a 32-bit unsigned SNMP
// integer type (Counter32, Gauge32, TimeTicks, Uinteger32, and the
// request-id field, which is stored as uint32).
//
// These types hold a value in [0, 2^32-1]. BER carries the value as a
// two's-complement integer and adds a single leading 0x00 padding octet when
// the value's most significant bit is set, so a legal encoding has at most
// five content octets and a five-octet encoding must begin with 0x00.
// Anything wider - a long run of leading zero octets or a five-octet value
// whose first octet is non-zero - names a value outside the type's range and
// is reported as ErrIntegerTooLarge.
func parseUint32Content(content []byte) (uint32, error) {
	n := len(content)
	switch {
	case n == 0:
		// X.690 8.3.1: the contents octets of an integer encoding consist
		// of one or more octets.
		return 0, ErrZeroLenInteger
	case n > 5:
		return 0, ErrIntegerTooLarge
	case n == 5 && content[0] != 0x00:
		// Five significant octets cannot fit in a uint32.
		return 0, ErrIntegerTooLarge
	}
	start := 0
	if n == 5 {
		// Skip the BER positive-sign padding octet.
		start = 1
	}
	var ret uint32
	for _, b := range content[start:] {
		ret = ret<<8 | uint32(b)
	}
	return ret, nil
}

// parseUint64Content is the 64-bit counterpart of parseUint32Content for
// Counter64: a legal encoding has at most nine content octets, and the
// nine-octet form must start with the single 0x00 padding octet.
func parseUint64Content(content []byte) (uint64, error) {
	n := len(content)
	switch {
	case n == 0:
		return 0, ErrZeroLenInteger
	case n > 9:
		return 0, ErrIntegerTooLarge
	case n == 9 && content[0] != 0x00:
		return 0, ErrIntegerTooLarge
	}
	start := 0
	if n == 9 {
		start = 1
	}
	var ret uint64
	for _, b := range content[start:] {
		ret = ret<<8 | uint64(b)
	}
	return ret, nil
}

func parseFloat32(bytes []byte) (float32, error) {
	if len(bytes) > 4 {
		// We'll overflow a uint64 in this case.
		return 0, ErrFloatTooLarge
	}
	if len(bytes) < 4 {
		// We'll cause a panic in binary.BigEndian.Uint32() in this case
		return 0, ErrFloatBufferTooShort
	}
	return math.Float32frombits(binary.BigEndian.Uint32(bytes)), nil
}

func parseFloat64(bytes []byte) (float64, error) {
	if len(bytes) > 8 {
		// We'll overflow a uint64 in this case.
		return 0, ErrFloatTooLarge
	}
	if len(bytes) < 8 {
		// We'll cause a panic in binary.BigEndian.Uint64() in this case
		return 0, ErrFloatBufferTooShort
	}
	return math.Float64frombits(binary.BigEndian.Uint64(bytes)), nil
}

// -- Bit String ---------------------------------------------------------------

// BitStringValue is the structure to use when you want an ASN.1 BIT STRING type. A
// bit string is padded up to the nearest byte in memory and the number of
// valid bits is recorded. Padding bits will be zero.
type BitStringValue struct {
	Bytes     []byte // bits packed into bytes.
	BitLength int    // length in bits.
}

// At returns the bit at the given index. If the index is out of range it
// returns false.
func (b BitStringValue) At(i int) int {
	if i < 0 || i >= b.BitLength {
		return 0
	}
	x := i / 8
	y := 7 - uint(i%8)
	return int(b.Bytes[x]>>y) & 1
}

// RightAlign returns a slice where the padding bits are at the beginning. The
// slice may share memory with the BitString.
func (b BitStringValue) RightAlign() []byte {
	shift := uint(8 - (b.BitLength % 8))
	if shift == 8 || len(b.Bytes) == 0 {
		return b.Bytes
	}

	a := make([]byte, len(b.Bytes))
	a[0] = b.Bytes[0] >> shift
	for i := 1; i < len(b.Bytes); i++ {
		a[i] = b.Bytes[i-1] << (8 - shift)
		a[i] |= b.Bytes[i] >> shift
	}

	return a
}

// -- SnmpVersion --------------------------------------------------------------

func (s SnmpVersion) String() string {
	switch s {
	case Version1:
		return "1"
	case Version2c:
		return "2c"
	case Version3:
		return "3"
	default:
		return "3"
	}
}

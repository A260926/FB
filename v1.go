package proxyproto

import (
	"bufio"
	"bytes"
	"fmt"
	"math"
	"net"
	"net/netip"
	"strconv"
)

const (
	crlf      = "\r\n"
	separator = " "

	// v1ProtoTCP4 and v1ProtoTCP6 are the PROXY protocol v1 transport-protocol
	// tokens for TCP over IPv4 and IPv6 respectively (net has no constants for
	// these textual identifiers).
	v1ProtoTCP4 = "TCP4"
	v1ProtoTCP6 = "TCP6"
)

// V1AcceptIPv4InTCP6 permits plain IPv4 literals in the address fields of a v1
// TCP6 line, promoting them to v4-mapped IPv6 (::ffff:x.x.x.x). Some proxies
// (notably the nginx OSS stream module) emit such lines when the client and
// backend address families differ. The spec forbids them — "the advertised
// protocol family dictates what format to use" — so this compatibility mode is
// disabled by default.
//
// Note the promotion is lossy: round-trip serialization renders the address as
// "::ffff:x.x.x.x" rather than the original "x.x.x.x".
//
// Like DefaultReadHeaderTimeout, this is a package-level variable to keep it
// easy to override. Set it at program init; it must not be modified
// concurrently with parsing.
var V1AcceptIPv4InTCP6 = false

func parseVersion1(reader *bufio.Reader) (*Header, error) {
	return parseVersion1Into(new(Header), reader)
}

// parseVersion1Into parses a v1 header into header, letting Conn reuse its
// embedded Header storage instead of allocating one per connection. header is
// overwritten; it must not alias reader.
func parseVersion1Into(header *Header, reader *bufio.Reader) (*Header, error) {
	//The header cannot be more than 107 bytes long. Per spec:
	//
	//   (...)
	//   - worst case (optional fields set to 0xff) :
	//     "PROXY UNKNOWN ffff:f...f:ffff ffff:f...f:ffff 65535 65535\r\n"
	//     => 5 + 1 + 7 + 1 + 39 + 1 + 39 + 1 + 5 + 1 + 5 + 2 = 107 chars
	//
	//   So a 108-byte buffer is always enough to store all the line and a
	//   trailing zero for string processing.
	//
	// It must also be CRLF terminated, as above. The header does not otherwise
	// contain a CR or LF byte.
	//
	// ISSUE #69
	// We can't use Peek here as it will block trying to fill the buffer, which
	// will never happen if the header is TCP4 or TCP6 (max. 56 and 104 bytes
	// respectively) and the server is expected to speak first.
	//
	// Similarly, we can't use ReadString or ReadBytes as these will keep reading
	// until the delimiter is found; an abusive client could easily disrupt a
	// server by sending a large amount of data that do not contain a LF byte.
	// Another means of attack would be to start connections and simply not send
	// data after the initial PROXY signature bytes, accumulating a large
	// number of blocked goroutines on the server. ReadSlice will also block for
	// a delimiter when the internal buffer does not fill up.
	//
	// A plain Read is also problematic since we risk reading past the end of the
	// header without being able to easily put the excess bytes back into the reader's
	// buffer (with the current implementation's design).
	//
	// So we use a ReadByte loop: it never reads past the end of the header, and
	// it refills the buffer transparently when the line arrives across several
	// TCP segments. That makes a split header parse exactly like one that
	// arrived at once, which load balancers cannot be relied on to guarantee.
	//
	// Two bounds keep the loop safe against a peer that streams bytes forever
	// without a LF:
	//
	//   - a legal line is at most 107 bytes (enforced below), and
	//   - the line must fit the configured buffer (checked after the loop), so
	//     an undersized WithBufferSize rejects v1 instead of buffering without
	//     bound.
	buf := make([]byte, 0, 107)
	for {
		b, err := reader.ReadByte()
		if err != nil {
			return nil, fmt.Errorf("%w: %w", ErrCantReadVersion1Header, err)
		}
		buf = append(buf, b)
		if b == '\n' {
			// End of header found
			break
		}
		if len(buf) == 107 {
			// No delimiter in first 107 bytes
			return nil, ErrVersion1HeaderTooLong
		}
		// If the buffer runs dry, ReadByte refills it transparently. That is
		// the normal case for a header split across TCP segments (down to one
		// byte per segment), so it is not itself an error: the 107-byte bound
		// above still caps how much a peer can make us buffer.
	}

	// A header must fit in one buffer's worth of data. The default buffer holds
	// every legal v1 line, so well-behaved senders are unaffected no matter how
	// the line is segmented. This preserves the documented WithBufferSize
	// contract: a buffer smaller than the line rejects v1 headers outright.
	if len(buf) > reader.Size() {
		return nil, ErrCantReadVersion1Header
	}

	// Check for CR before LF.
	if len(buf) < 2 || buf[len(buf)-2] != '\r' {
		return nil, ErrLineMustEndWithCrlf
	}

	// Check full signature. Read dispatches to this parser after peeking only
	// the first 5 bytes ("PROXY"), so the first token must still be checked to
	// be exactly "PROXY": per spec the line starts with "PROXY" followed by
	// exactly one space, and anything else (e.g. "PROXYjunk TCP4 ...") is not a
	// v1 header.
	//
	// The line is split on single spaces without allocating: the tokens are
	// substrings of one string conversion, so the header line costs one
	// allocation rather than one per token.
	line := string(buf[:len(buf)-2])
	var tokens [6]string
	count := 0
	start := 0
	for i := 0; i <= len(line); i++ {
		if i == len(line) || line[i] == separator[0] {
			if count < len(tokens) {
				tokens[count] = line[start:i]
			}
			count++
			start = i + 1
		}
	}
	if count < 1 || tokens[0] != "PROXY" {
		return nil, ErrCantReadVersion1Header
	}

	// Expect at least 2 tokens: "PROXY" and the transport protocol.
	if count < 2 {
		return nil, ErrCantReadAddressFamilyAndProtocol
	}

	// Read address family and protocol
	var transportProtocol AddressFamilyAndProtocol
	switch tokens[1] {
	case v1ProtoTCP4:
		transportProtocol = TCPv4
	case v1ProtoTCP6:
		transportProtocol = TCPv6
	case "UNKNOWN":
		transportProtocol = UNSPEC // doesn't exist in v1 but fits UNKNOWN
	default:
		return nil, ErrCantReadAddressFamilyAndProtocol
	}

	// Expect exactly 6 tokens when UNKNOWN is not present. The spec's TCP4/TCP6
	// line is "PROXY <proto> <src> <dst> <sport> <dport>"; trailing tokens are
	// not permitted. (UNKNOWN is handled leniently below, per spec: the receiver
	// must ignore anything up to the CRLF.)
	if transportProtocol != UNSPEC && count != 6 {
		return nil, ErrCantReadAddressFamilyAndProtocol
	}

	// When a signature is found, fill a v1 header with Command set to PROXY.
	// Command doesn't exist in v1 but set it for other parts of this library
	// to rely on it for determining connection details.
	*header = Header{Version: 1, Command: PROXY, TransportProtocol: transportProtocol}

	// When UNKNOWN, set the command to LOCAL and return early
	if header.TransportProtocol == UNSPEC {
		header.Command = LOCAL
		return header, nil
	}

	// Otherwise, continue to read addresses and ports. Both TCPAddr values and
	// the bytes backing their IP fields come from a single allocation.
	block := new(v1AddrBlock)
	var src, dst []byte
	if transportProtocol == TCPv4 {
		src, dst = block.ip[:4], block.ip[4:8]
	} else {
		src, dst = block.ip[:16], block.ip[16:32]
	}
	if err := parseV1IPBytes(header.TransportProtocol, tokens[2], src); err != nil {
		return nil, err
	}
	if err := parseV1IPBytes(header.TransportProtocol, tokens[3], dst); err != nil {
		return nil, err
	}
	sourcePort, err := parseV1PortNumber(tokens[4])
	if err != nil {
		return nil, err
	}
	destPort, err := parseV1PortNumber(tokens[5])
	if err != nil {
		return nil, err
	}
	block.src = net.TCPAddr{IP: src, Port: sourcePort}
	block.dst = net.TCPAddr{IP: dst, Port: destPort}
	header.SourceAddr = &block.src
	header.DestinationAddr = &block.dst

	return header, nil
}

// v1AddrBlock packs the two TCP addresses of a parsed v1 header and the bytes
// backing their IP fields into one allocation, so a header costs a single
// object for its addresses instead of one per address plus one per IP slice.
type v1AddrBlock struct {
	src, dst net.TCPAddr
	ip       [32]byte
}

func (header *Header) formatVersion1() ([]byte, error) {
	// As of version 1, only "TCP4" ( \x54 \x43 \x50 \x34 ) for TCP over IPv4,
	// and "TCP6" ( \x54 \x43 \x50 \x36 ) for TCP over IPv6 are allowed.
	var proto string
	switch header.TransportProtocol {
	case TCPv4:
		proto = v1ProtoTCP4
	case TCPv6:
		proto = v1ProtoTCP6
	default:
		// Unknown connection (short form)
		return []byte("PROXY UNKNOWN" + crlf), nil
	}

	sourceAddr, sourceOK := header.SourceAddr.(*net.TCPAddr)
	destAddr, destOK := header.DestinationAddr.(*net.TCPAddr)
	if !sourceOK || !destOK {
		return nil, ErrInvalidAddress
	}

	// A hand-built header can carry any int; the spec requires ports in the
	// decimal range 0..65535, so validate before serializing (mirrors the v2
	// port check in formatVersion2).
	if sourceAddr.Port < 0 || sourceAddr.Port > math.MaxUint16 || destAddr.Port < 0 || destAddr.Port > math.MaxUint16 {
		return nil, ErrInvalidPortNumber
	}

	// netip.Addr (not net.IP) is used here so String() honors the address family
	// declared by TransportProtocol. AddrFromSlice reports ok=false when the slice
	// is nil (e.g. To4() on an IPv6-only address), which the guard below rejects.
	var sourceIP, destIP netip.Addr
	switch header.TransportProtocol {
	case TCPv4:
		sourceIP, sourceOK = netip.AddrFromSlice(sourceAddr.IP.To4())
		destIP, destOK = netip.AddrFromSlice(destAddr.IP.To4())
	case TCPv6:
		// Use netip.Addr instead of net.IP to guarantee an Is6() address; i.e. a
		// v4-mapped IP in a TCP6 header serializes as ::ffff:1.2.3.4 instead of
		// net.IP.String()'s collapsed 1.2.3.4.
		sourceIP, sourceOK = netip.AddrFromSlice(sourceAddr.IP.To16())
		destIP, destOK = netip.AddrFromSlice(destAddr.IP.To16())
	default:
		// Unreachable today: the proto switch at the top of this function already
		// returns for anything other than TCPv4/TCPv6. Kept so a future protocol
		// can't fall through with zero-value IPs while sourceOK/destOK still hold
		// from the type assertion above.
		return nil, ErrInvalidAddress
	}
	if !sourceOK || !destOK {
		return nil, ErrInvalidAddress
	}

	buf := bytes.NewBuffer(make([]byte, 0, 108))
	buf.Write(SIGV1)
	buf.WriteString(separator)
	buf.WriteString(proto)
	buf.WriteString(separator)
	buf.WriteString(sourceIP.String())
	buf.WriteString(separator)
	buf.WriteString(destIP.String())
	buf.WriteString(separator)
	buf.WriteString(strconv.Itoa(sourceAddr.Port))
	buf.WriteString(separator)
	buf.WriteString(strconv.Itoa(destAddr.Port))
	buf.WriteString(crlf)

	return buf.Bytes(), nil
}

func parseV1PortNumber(portStr string) (int, error) {
	// Per spec, a v1 port is 1..5 decimal digits in the range 0..65535, with no
	// leading zero and no sign. ParseUint with bitSize 16 enforces all of that
	// (it rejects empty strings, signs, non-digits, and values above 65535)
	// except the leading zero ("080"), which the spec forbids and which creates
	// ambiguity for anything downstream that re-parses the address.
	if len(portStr) > 1 && portStr[0] == '0' {
		return 0, ErrInvalidPortNumber
	}
	port, err := strconv.ParseUint(portStr, 10, 16)
	if err != nil {
		return 0, fmt.Errorf("%w: %w", ErrInvalidPortNumber, err)
	}
	return int(port), nil
}

// parseV1IPBytes parses addrStr and copies the address into dst, which must be
// 4 bytes for TCPv4 or 16 bytes for TCPv6. It writes into caller-provided
// storage so a parsed header needs no per-IP allocation.
func parseV1IPBytes(protocol AddressFamilyAndProtocol, addrStr string, dst []byte) error {
	addr, err := parseV1Addr(protocol, addrStr)
	if err != nil {
		return err
	}
	if addr.Is4() {
		a := addr.As4()
		copy(dst, a[:])
		return nil
	}
	a := addr.As16()
	copy(dst, a[:])
	return nil
}

// parseV1Addr parses and validates a v1 address literal according to the
// declared transport protocol, returning its netip form.
func parseV1Addr(protocol AddressFamilyAndProtocol, addrStr string) (netip.Addr, error) {
	addr, err := netip.ParseAddr(addrStr)
	if err != nil {
		return netip.Addr{}, fmt.Errorf("%w: %w", ErrInvalidAddress, err)
	}
	// netip accepts zoned literals ("fe80::1%eth0"). The spec's address grammar
	// does not (hex digits and colons only), and net.IP cannot carry a zone, so
	// accepting one would silently forward an address the sender never wrote.
	// Per spec, "any sequence which does not exactly match the protocol must be
	// discarded".
	if addr.Zone() != "" {
		return netip.Addr{}, ErrInvalidAddress
	}

	switch protocol {
	case TCPv4:
		if addr.Is4() {
			return addr, nil
		}
	case TCPv6:
		if addr.Is6() || addr.Is4In6() {
			return addr, nil
		}
		// Plain IPv4 in a TCP6 line is spec-invalid but emitted by some proxies;
		// see V1AcceptIPv4InTCP6 for the compatibility trade-off.
		if V1AcceptIPv4InTCP6 && addr.Is4() {
			return netip.AddrFrom16(addr.As16()), nil
		}
	}

	return netip.Addr{}, ErrInvalidAddress
}

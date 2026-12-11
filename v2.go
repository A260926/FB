package proxyproto

import (
	"bufio"
	"bytes"
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"math"
	"net"
)

// MaxV2HeaderSize is the maximum accepted value of a v2 header's 16-bit length
// field, i.e. the number of bytes following the fixed 16-byte prefix (address
// block plus TLVs).
//
// The spec allows up to 65535, but parseVersion2 allocates this many bytes
// before reading, so a lower limit mitigates memory-allocation DoS from
// untrusted peers while allowing real-world legitimate headers.
// PP2_SUBTYPE_SSL_CLIENT_CERT (a DER-encoded certificate) is typically between
// 1 and 2KiB, so the 4KiB default leaves room for other TLVs; deployments
// expecting larger headers may raise it.
//
// Like DefaultReadHeaderTimeout, this is a package-level variable to keep it
// easy to override. Set it at program init; it must not be modified
// concurrently with parsing.
var MaxV2HeaderSize uint16 = 4096

var (
	lengthUnspec      = uint16(0)
	lengthV4          = uint16(12)
	lengthV6          = uint16(36)
	lengthUnix        = uint16(216)
	lengthUnspecBytes = func() []byte {
		a := make([]byte, 2)
		binary.BigEndian.PutUint16(a, lengthUnspec)
		return a
	}()
	lengthV4Bytes = func() []byte {
		a := make([]byte, 2)
		binary.BigEndian.PutUint16(a, lengthV4)
		return a
	}()
	lengthV6Bytes = func() []byte {
		a := make([]byte, 2)
		binary.BigEndian.PutUint16(a, lengthV6)
		return a
	}()
	lengthUnixBytes = func() []byte {
		a := make([]byte, 2)
		binary.BigEndian.PutUint16(a, lengthUnix)
		return a
	}()
	errUint16Overflow = errors.New("proxyproto: uint16 overflow")
)

type _addrUnix struct {
	Src [108]byte
	Dst [108]byte
}

// parseVersion2Into parses a v2 header into header, letting Conn reuse its
// embedded Header storage instead of allocating one per connection. header is
// overwritten; it must not alias reader.
func parseVersion2Into(header *Header, reader *bufio.Reader) (*Header, error) {
	// Skip first 12 bytes (signature)
	for range 12 {
		if _, err := reader.ReadByte(); err != nil {
			return nil, fmt.Errorf("%w: %w", ErrCantReadProtocolVersionAndCommand, err)
		}
	}

	*header = Header{Version: 2}

	// Read the 13th byte, protocol version and command
	b13, err := reader.ReadByte()
	if err != nil {
		return nil, fmt.Errorf("%w: %w", ErrCantReadProtocolVersionAndCommand, err)
	}
	header.Command = ProtocolVersionAndCommand(b13)
	if _, ok := supportedCommand[header.Command]; !ok {
		return nil, ErrUnsupportedProtocolVersionAndCommand
	}

	// Read the 14th byte, address family and protocol
	b14, err := reader.ReadByte()
	if err != nil {
		return nil, fmt.Errorf("%w: %w", ErrCantReadAddressFamilyAndProtocol, err)
	}
	header.TransportProtocol = AddressFamilyAndProtocol(b14)
	// Per spec (section 2.2) only the listed address family / transport protocol
	// combinations are defined; "other values are unspecified and must not be
	// emitted in version 2 of this protocol and must be rejected as invalid by
	// receivers". That mandate has no command carve-out, so it applies to LOCAL
	// too: the family byte is ignored when interpreting a LOCAL address block,
	// but an undefined byte still makes the frame invalid. Rejecting bytes that
	// share a known family with an undefined transport — e.g. 0x13 (IPv4
	// family, transport 3) — also matters for PROXY: such a byte passes the
	// IsIPv4/IsIPv6 checks below, has an address struct read for it, and then
	// yields a nil net.Addr from newIPAddr. That nil is stored as
	// SourceAddr/DestinationAddr and panics any caller that does
	// RemoteAddr().String() (e.g. logging), a remotely triggerable crash.
	if !supportedTransportProtocol[header.TransportProtocol] {
		return nil, ErrUnsupportedAddressFamilyAndProtocol
	}
	// UNSPEC carries no address block to trust. For LOCAL it is the family the
	// spec expects senders to use; for PROXY the spec leaves it to the receiver
	// to accept or reject, and this library rejects it.
	if header.TransportProtocol == UNSPEC && header.Command != LOCAL {
		return nil, ErrUnsupportedAddressFamilyAndProtocol
	}

	// Make sure there are bytes available as specified in length
	var lengthBuf [2]byte
	if _, err := io.ReadFull(reader, lengthBuf[:]); err != nil {
		return nil, fmt.Errorf("%w: %w", ErrCantReadLength, err)
	}
	length := binary.BigEndian.Uint16(lengthBuf[:])

	if !header.validateLength(length) {
		// A LOCAL connection is one the proxy opened itself (e.g. health
		// checks). Per spec (section 2.2) the receiver must use the real
		// connection endpoints (Conn.RemoteAddr/LocalAddr short-circuit on
		// IsLocal), must skip exactly `length` bytes, and "must not assume zero
		// is presented for LOCAL connections". So a LOCAL frame whose length
		// does not fit its declared family's address-block layout — e.g.
		// LOCAL + TCPv4 + length 0 — is still valid: skip the block, which the
		// spec says to discard, and normalize the header to UNSPEC so it stays
		// serializable via Format/WriteTo. A LOCAL frame whose length does fit
		// the family layout is instead decoded exactly like a PROXY frame
		// below, preserving the (informational) addresses and any trailing
		// TLVs, so the header round-trips byte for byte.
		if header.Command == LOCAL {
			if length > MaxV2HeaderSize {
				return nil, ErrInvalidLength
			}
			if _, err := reader.Discard(int(length)); err != nil {
				return nil, fmt.Errorf("%w: %w", ErrInvalidLength, err)
			}
			header.TransportProtocol = UNSPEC
			return header, nil
		}
		return nil, ErrInvalidLength
	}

	// Return early if the length is zero, which means that
	// there's no address information and TLVs present for UNSPEC.
	if length == 0 {
		return header, nil
	}

	if length > MaxV2HeaderSize {
		return nil, ErrInvalidLength
	}

	// Read addresses, ports and TLVs from the length-delimited payload. length
	// has already been validated against the family's address-block size for
	// every protocol that reaches here, so the address block never reads past
	// the declared length.
	remaining := int(length)

	// Read addresses and ports for protocols other than UNSPEC.
	// Ignore address information for UNSPEC, and skip straight to read TLVs,
	// since the length is greater than zero.
	if header.TransportProtocol != UNSPEC {
		switch {
		case header.TransportProtocol.IsIPv4():
			// Layout: src[4] dst[4] srcPort[2] dstPort[2].
			var block [12]byte
			if _, err = io.ReadFull(reader, block[:]); err != nil {
				return nil, fmt.Errorf("%w: %w", ErrInvalidAddress, err)
			}
			header.SourceAddr, header.DestinationAddr = newV2IPAddrs(header.TransportProtocol, block[:8],
				binary.BigEndian.Uint16(block[8:10]), binary.BigEndian.Uint16(block[10:12]))
			remaining -= int(lengthV4)
		case header.TransportProtocol.IsIPv6():
			// Layout: src[16] dst[16] srcPort[2] dstPort[2].
			var block [36]byte
			if _, err = io.ReadFull(reader, block[:]); err != nil {
				return nil, fmt.Errorf("%w: %w", ErrInvalidAddress, err)
			}
			header.SourceAddr, header.DestinationAddr = newV2IPAddrs(header.TransportProtocol, block[:32],
				binary.BigEndian.Uint16(block[32:34]), binary.BigEndian.Uint16(block[34:36]))
			remaining -= int(lengthV6)
		case header.TransportProtocol.IsUnix():
			var addr _addrUnix
			if _, err = io.ReadFull(reader, addr.Src[:]); err != nil {
				return nil, fmt.Errorf("%w: %w", ErrInvalidAddress, err)
			}
			if _, err = io.ReadFull(reader, addr.Dst[:]); err != nil {
				return nil, fmt.Errorf("%w: %w", ErrInvalidAddress, err)
			}
			unixBlock := new(v2UnixAddrBlock)

			network := networkUnix
			if header.TransportProtocol.IsDatagram() {
				network = networkUnixgram
			}
			unixBlock.src = net.UnixAddr{Net: network, Name: parseUnixName(addr.Src[:])}
			unixBlock.dst = net.UnixAddr{Net: network, Name: parseUnixName(addr.Dst[:])}
			header.SourceAddr = &unixBlock.src
			header.DestinationAddr = &unixBlock.dst
			remaining -= int(lengthUnix)
		}
	}

	// Copy bytes for optional Type-Length-Value vector
	header.rawTLVs = make([]byte, remaining) // Allocate minimum size slice
	if remaining > 0 {
		n, err := io.ReadFull(reader, header.rawTLVs)
		if err != nil && err != io.EOF {
			return nil, err
		}
		if n != remaining {
			return nil, ErrInvalidLength
		}
	}

	return header, nil
}

// newV2IPAddrs builds the source and destination addresses of a v2 IPv4/IPv6
// TCP (stream) or UDP (datagram) header. block is the raw address block without
// the two ports (8 bytes for IPv4, 32 for IPv6). Both addresses are packed into
// a single allocation, with their IP fields backed by that same allocation.
func newV2IPAddrs(transport AddressFamilyAndProtocol, block []byte, srcPort, dstPort uint16) (net.Addr, net.Addr) {
	half := len(block) / 2
	if transport.IsDatagram() {
		pair := new(v2UDPAddrPair)
		copy(pair.ip[:], block)
		pair.src = net.UDPAddr{IP: pair.ip[:half], Port: int(srcPort)}
		pair.dst = net.UDPAddr{IP: pair.ip[half : 2*half], Port: int(dstPort)}
		return &pair.src, &pair.dst
	}
	pair := new(v2TCPAddrPair)
	copy(pair.ip[:], block)
	pair.src = net.TCPAddr{IP: pair.ip[:half], Port: int(srcPort)}
	pair.dst = net.TCPAddr{IP: pair.ip[half : 2*half], Port: int(dstPort)}
	return &pair.src, &pair.dst
}

// v2TCPAddrPair and v2UDPAddrPair pack both addresses of a v2 header and the
// bytes backing their IP fields into one allocation, so parsing a header does
// not allocate once per address plus once per IP slice. The IPv6 block is the
// larger of the two families, so the backing array is sized for it.
type v2TCPAddrPair struct {
	ip  [32]byte
	src net.TCPAddr
	dst net.TCPAddr
}

type v2UDPAddrPair struct {
	ip  [32]byte
	src net.UDPAddr
	dst net.UDPAddr
}

// v2UnixAddrBlock packs the two Unix addresses of a v2 header into one
// allocation.
type v2UnixAddrBlock struct {
	src, dst net.UnixAddr
}

func (header *Header) formatVersion2() ([]byte, error) {
	var buf bytes.Buffer
	buf.Write(SIGV2)
	buf.WriteByte(header.Command.toByte())
	buf.WriteByte(header.TransportProtocol.toByte())
	if header.TransportProtocol.IsUnspec() {
		// For UNSPEC, write no addresses and ports but only TLVs if they are present
		hdrLen, err := addTLVLen(lengthUnspecBytes, len(header.rawTLVs))
		if err != nil {
			return nil, err
		}
		buf.Write(hdrLen)
	} else {
		var addrSrc, addrDst []byte
		if header.TransportProtocol.IsIPv4() {
			hdrLen, err := addTLVLen(lengthV4Bytes, len(header.rawTLVs))
			if err != nil {
				return nil, err
			}
			buf.Write(hdrLen)
			sourceIP, destIP, _ := header.IPs()
			addrSrc = sourceIP.To4()
			addrDst = destIP.To4()
		} else if header.TransportProtocol.IsIPv6() {
			hdrLen, err := addTLVLen(lengthV6Bytes, len(header.rawTLVs))
			if err != nil {
				return nil, err
			}
			buf.Write(hdrLen)
			sourceIP, destIP, _ := header.IPs()
			addrSrc = sourceIP.To16()
			addrDst = destIP.To16()
		} else if header.TransportProtocol.IsUnix() {
			hdrLen, err := addTLVLen(lengthUnixBytes, len(header.rawTLVs))
			if err != nil {
				return nil, err
			}
			buf.Write(hdrLen)
			sourceAddr, destAddr, ok := header.UnixAddrs()
			if !ok {
				return nil, ErrInvalidAddress
			}
			addrSrc = formatUnixName(sourceAddr.Name)
			addrDst = formatUnixName(destAddr.Name)
		}

		if addrSrc == nil || addrDst == nil {
			return nil, ErrInvalidAddress
		}
		buf.Write(addrSrc)
		buf.Write(addrDst)

		if sourcePort, destPort, ok := header.Ports(); ok {
			if sourcePort < 0 || sourcePort > math.MaxUint16 || destPort < 0 || destPort > math.MaxUint16 {
				return nil, ErrInvalidPortNumber
			}
			portBytes := make([]byte, 2)

			//nolint:gosec // Bounds are checked above.
			binary.BigEndian.PutUint16(portBytes, uint16(sourcePort))
			buf.Write(portBytes)

			//nolint:gosec // Bounds are checked above.
			binary.BigEndian.PutUint16(portBytes, uint16(destPort))
			buf.Write(portBytes)
		}
	}

	if len(header.rawTLVs) > 0 {
		buf.Write(header.rawTLVs)
	}

	return buf.Bytes(), nil
}

func (header *Header) validateLength(length uint16) bool {
	if header.TransportProtocol.IsIPv4() {
		return length >= lengthV4
	} else if header.TransportProtocol.IsIPv6() {
		return length >= lengthV6
	} else if header.TransportProtocol.IsUnix() {
		return length >= lengthUnix
	} else if header.TransportProtocol.IsUnspec() {
		return length >= lengthUnspec
	}
	return false
}

// addTLVLen adds the length of the TLV to the header length or errors on uint16 overflow.
func addTLVLen(cur []byte, tlvLen int) ([]byte, error) {
	if tlvLen == 0 {
		return cur, nil
	}
	curLen := binary.BigEndian.Uint16(cur)
	newLen := int(curLen) + tlvLen
	if newLen >= 1<<16 {
		return nil, errUint16Overflow
	}
	a := make([]byte, 2)
	//nolint:gosec // newLen bounds are validated above.
	binary.BigEndian.PutUint16(a, uint16(newLen))
	return a, nil
}

func newIPAddr(transport AddressFamilyAndProtocol, ip net.IP, port uint16) net.Addr {
	if transport.IsStream() {
		return &net.TCPAddr{IP: ip, Port: int(port)}
	}
	if transport.IsDatagram() {
		return &net.UDPAddr{IP: ip, Port: int(port)}
	}
	return nil
}

func parseUnixName(b []byte) string {
	before, _, ok := bytes.Cut(b, []byte{0})
	if !ok {
		return string(b)
	}
	return string(before)
}

func formatUnixName(name string) []byte {
	n := int(lengthUnix) / 2
	if len(name) >= n {
		return []byte(name[:n])
	}
	pad := make([]byte, n-len(name))
	return append([]byte(name), pad...)
}

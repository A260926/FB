package proxyproto

import (
	"bytes"
	"errors"
	"io"
	"net"
	"strconv"
	"testing"
	"time"
)

// chunkedStreamConn feeds a byte stream in prescribed chunk sizes, recording
// how many times the underlying Read was called. It implements net.Conn so the
// proxy-protocol code can wrap it exactly like a real connection.
type chunkedStreamConn struct {
	data   []byte
	off    int
	chunks []int // bytes returned per Read; once exhausted, the rest arrives at once
	ci     int
	reads  int
}

func (c *chunkedStreamConn) Read(p []byte) (int, error) {
	c.reads++
	if c.off >= len(c.data) {
		return 0, io.EOF
	}
	n := len(p)
	if c.ci < len(c.chunks) {
		n = min(n, c.chunks[c.ci])
		c.ci++
	}
	n = min(n, len(c.data)-c.off)
	copy(p, c.data[c.off:c.off+n])
	c.off += n
	return n, nil
}
func (c *chunkedStreamConn) Write(b []byte) (int, error)      { return len(b), nil }
func (c *chunkedStreamConn) Close() error                     { return nil }
func (c *chunkedStreamConn) LocalAddr() net.Addr              { return chunkStreamAddr{} }
func (c *chunkedStreamConn) RemoteAddr() net.Addr             { return chunkStreamAddr{} }
func (c *chunkedStreamConn) SetDeadline(time.Time) error      { return nil }
func (c *chunkedStreamConn) SetReadDeadline(time.Time) error  { return nil }
func (c *chunkedStreamConn) SetWriteDeadline(time.Time) error { return nil }

type chunkStreamAddr struct{}

func (chunkStreamAddr) Network() string { return "chunkstream" }
func (chunkStreamAddr) String() string  { return "chunkstream" }

func testV2HeaderTCP4() []byte {
	h := &Header{
		Version:           2,
		Command:           PROXY,
		TransportProtocol: TCPv4,
		SourceAddr:        &net.TCPAddr{IP: net.ParseIP("10.20.30.40"), Port: 51234},
		DestinationAddr:   &net.TCPAddr{IP: net.ParseIP("10.0.0.5"), Port: 443},
	}
	_ = h.SetTLVs([]TLV{{Type: PP2_TYPE_AUTHORITY, Value: []byte("shop.example.com")}})
	b, _ := h.Format()
	return b
}

func testV2HeaderTCP6() []byte {
	h := &Header{
		Version:           2,
		Command:           PROXY,
		TransportProtocol: TCPv6,
		SourceAddr:        &net.TCPAddr{IP: net.ParseIP("2001:db8::23"), Port: 51234},
		DestinationAddr:   &net.TCPAddr{IP: net.ParseIP("2001:db8::5"), Port: 443},
	}
	b, _ := h.Format()
	return b
}

func testV2HeaderUnix() []byte {
	h := &Header{
		Version:           2,
		Command:           PROXY,
		TransportProtocol: UnixStream,
		SourceAddr:        &net.UnixAddr{Net: networkUnix, Name: "/tmp/src.sock"},
		DestinationAddr:   &net.UnixAddr{Net: networkUnix, Name: "/tmp/dst.sock"},
	}
	b, _ := h.Format()
	return b
}

type streamOutcome struct {
	err  error
	hdr  *Header
	body []byte
}

// readAllWithChunks reads the stream through Conn.Read in a loop, the way an
// application that consumes the connection itself would.
func readAllWithChunks(stream []byte, chunks []int, policy Policy) streamOutcome {
	c := NewConn(&chunkedStreamConn{data: stream, chunks: chunks}, WithPolicy(policy))
	var out bytes.Buffer
	buf := make([]byte, 64)
	for {
		n, err := c.Read(buf)
		out.Write(buf[:n])
		if err != nil {
			return streamOutcome{err: err, hdr: c.ProxyHeader(), body: out.Bytes()}
		}
	}
}

// forwardWithChunks forwards the whole stream through Conn.WriteTo, the way a
// relay that splices the connection to a backend would.
func forwardWithChunks(stream []byte, chunks []int, policy Policy) streamOutcome {
	c := NewConn(&chunkedStreamConn{data: stream, chunks: chunks}, WithPolicy(policy))
	var out bytes.Buffer
	_, err := c.WriteTo(&out)
	return streamOutcome{err: err, hdr: c.ProxyHeader(), body: out.Bytes()}
}

func requireSameOutcome(t *testing.T, label string, got, want streamOutcome) {
	t.Helper()
	if !errors.Is(got.err, want.err) && !(got.err == nil && want.err == nil) {
		t.Fatalf("%s: err = %v, want %v", label, got.err, want.err)
	}
	if got.hdr == nil || want.hdr == nil {
		if (got.hdr == nil) != (want.hdr == nil) {
			t.Fatalf("%s: header = %+v, want %+v", label, got.hdr, want.hdr)
		}
	} else if !got.hdr.EqualsTo(want.hdr) {
		t.Fatalf("%s: header = %+v, want %+v", label, got.hdr, want.hdr)
	}
	if !bytes.Equal(got.body, want.body) {
		t.Fatalf("%s: body = %q, want %q", label, got.body, want.body)
	}
}

// TestFragmentedHeaderEquivalence is the core fragmentation requirement: any
// segmentation of the header and payload — down to one byte per TCP segment, and
// at every possible split point — must produce the same header, the same error,
// and the same payload bytes as a single-segment delivery. Both application
// styles are covered: looping over Conn.Read and forwarding via Conn.WriteTo.
func TestFragmentedHeaderEquivalence(t *testing.T) {
	payload := []byte("GET /cart HTTP/1.1\r\nHost: shop.example.com\r\n\r\n")
	streams := map[string][]byte{
		"v1 tcp4":   append([]byte("PROXY TCP4 198.51.100.23 10.0.0.5 49152 443\r\n"), payload...),
		"v1 tcp6":   append([]byte("PROXY TCP6 2001:db8::23 2001:db8::5 49153 8443\r\n"), payload...),
		"v1 unk":    append([]byte("PROXY UNKNOWN\r\n"), payload...),
		"v2 tcp4":   append(testV2HeaderTCP4(), payload...),
		"v2 tcp6":   append(testV2HeaderTCP6(), payload...),
		"v2 unix":   append(testV2HeaderUnix(), payload...),
		"raw (USE)": append([]byte("RAWPAYLOAD"), payload...),
	}
	for name, stream := range streams {
		t.Run(name, func(t *testing.T) {
			baseRead := readAllWithChunks(stream, nil, USE)
			baseWT := forwardWithChunks(stream, nil, USE)

			// One byte per segment: the pathological case from the report.
			oneByte := make([]int, len(stream))
			for i := range oneByte {
				oneByte[i] = 1
			}
			segmentations := map[string][]int{
				"13 then rest": {13},
				"5 then rest":  {5},
				"one-byte":     oneByte,
				"3 chunks":     {7, 19, 3},
			}

			// Exhaustively split the stream at every position.
			for split := 1; split < len(stream); split++ {
				same := strconv.Itoa(split)
				requireSameOutcome(t, "read split@"+same, readAllWithChunks(stream, []int{split}, USE), baseRead)
				requireSameOutcome(t, "writeto split@"+same, forwardWithChunks(stream, []int{split}, USE), baseWT)
			}
			for segName, segs := range segmentations {
				requireSameOutcome(t, "read "+segName, readAllWithChunks(stream, segs, USE), baseRead)
				requireSameOutcome(t, "writeto "+segName, forwardWithChunks(stream, segs, USE), baseWT)
			}
		})
	}
}

// TestFragmentedHeaderErrorEquivalence pins that a header truncated at any byte
// boundary, and every malformed header, reports the same error regardless of
// how the bytes were segmented.
func TestFragmentedHeaderErrorEquivalence(t *testing.T) {
	valid := map[string][]byte{
		"v1": []byte("PROXY TCP4 198.51.100.23 10.0.0.5 49152 443\r\n"),
		"v2": testV2HeaderTCP4(),
	}
	for name, hdr := range valid {
		for cut := 0; cut < len(hdr); cut++ {
			trunc := hdr[:cut]
			base := readAllWithChunks(trunc, nil, USE)
			for split := 0; split <= cut; split++ {
				got := readAllWithChunks(trunc, []int{split}, USE)
				if errorText(got.err) != errorText(base.err) {
					t.Fatalf("%s cut=%d split=%d: err=%v, want %v", name, cut, split, got.err, base.err)
				}
			}
		}
	}

	malformed := map[string][]byte{
		"v1 bad proto":  []byte("PROXY TCP9 1.2.3.4 5.6.7.8 80 443\r\n"),
		"v1 bad addr":   []byte("PROXY TCP4 nope 5.6.7.8 80 443\r\n"),
		"v1 lf only":    []byte("PROXY TCP4 1.2.3.4 5.6.7.8 80 443\n"),
		"v1 too long":   append(append([]byte("PROXY UNKNOWN "), bytes.Repeat([]byte("x"), 100)...), '\r', '\n'),
		"v2 bad family": append(append(SIGV2, byte(PROXY), 0x13), 0, 12),
		"v2 bad length": append(append(SIGV2, byte(PROXY), byte(TCPv4)), 0, 0),
		"v2 short tlv":  append(append(SIGV2, byte(PROXY), byte(TCPv4)), append([]byte{0, 16}, make([]byte, 12)...)...),
	}
	for name, stream := range malformed {
		base := readAllWithChunks(stream, nil, USE)
		for split := 0; split <= len(stream); split++ {
			got := readAllWithChunks(stream, []int{split}, USE)
			if errorText(got.err) != errorText(base.err) {
				t.Fatalf("%s split=%d: err=%v, want %v", name, split, got.err, base.err)
			}
		}
	}
}

// errorText renders an error for comparison; nil and the empty string are the
// same "no error" outcome. Two independently constructed wrapped errors compare
// equal by text but not by identity.
func errorText(err error) string {
	if err == nil {
		return ""
	}
	return err.Error()
}

// TestHeaderReadCallBudget pins the read-call requirement: reading a header that
// arrives in one segment must not cost noticeably more underlying reads than
// before. A whole header plus payload is still consumed with at most two reads.
func TestHeaderReadCallBudget(t *testing.T) {
	payload := []byte("GET / HTTP/1.1\r\n\r\n")
	streams := map[string][]byte{
		"v1": append([]byte("PROXY TCP4 198.51.100.23 10.0.0.5 49152 443\r\n"), payload...),
		"v2": append(testV2HeaderTCP4(), payload...),
	}
	for sname, stream := range streams {
		for _, mode := range []string{"Read", "WriteTo"} {
			cr := &chunkedStreamConn{data: stream}
			pc := NewConn(cr, WithPolicy(USE))
			if mode == "Read" {
				_, _ = pc.Read(make([]byte, 4096))
			} else {
				_, _ = pc.WriteTo(io.Discard)
			}
			t.Logf("%s/%s: %d underlying reads for a one-segment header+payload", sname, mode, cr.reads)
			if cr.reads > 2 {
				t.Fatalf("%s/%s: %d underlying reads, expected at most 2", sname, mode, cr.reads)
			}
		}
	}
}

// TestHeaderAllocationBudget pins the per-connection allocation reduction for
// reading a PROXY header and the first payload bytes. The bounds sit well below
// the historical ~800 bytes / ~11 objects so a regression toward the old
// per-connection allocations (a fresh bufio.Reader and a Header per connection,
// per-address allocations, token slices) fails loudly.
func TestHeaderAllocationBudget(t *testing.T) {
	payload := []byte("GET / HTTP/1.1\r\n\r\n")
	streams := [][]byte{
		append([]byte("PROXY TCP4 198.51.100.23 10.0.0.5 49152 443\r\n"), payload...),
		append(testV2HeaderTCP4(), payload...),
	}
	buf := make([]byte, 4096)
	run := func() {
		for _, stream := range streams {
			c := NewConn(&chunkedStreamConn{data: stream}, WithPolicy(USE))
			_, _ = c.Read(buf)
		}
	}
	// Warm the reader pool so the pooled bufio.Reader is not charged to the
	// measured run.
	for range 100 {
		run()
	}
	allocs := testing.AllocsPerRun(1000, run)
	perConn := allocs / float64(len(streams))
	if perConn > 8 {
		t.Fatalf("per-connection allocations = %.1f objects, want <= 8", perConn)
	}
}

// TestListenerSkipLeavesStreamIntact pins the headerless pass-through path with
// a policy that allows it: bytes are handed to the caller unchanged.
func TestListenerSkipLeavesStreamIntact(t *testing.T) {
	stream := []byte("GET / HTTP/1.1\r\n\r\n")
	got := readAllWithChunks(stream, []int{1, 2, 3}, USE)
	if got.err != io.EOF {
		t.Fatalf("err = %v, want EOF", got.err)
	}
	if got.hdr != nil {
		t.Fatalf("headerless connection exposed a header: %+v", got.hdr)
	}
	if !bytes.Equal(got.body, stream) {
		t.Fatalf("body = %q, want %q", got.body, stream)
	}
}

// TestWithBufferSizeSplitHeader pins that a custom buffer large enough for the
// line still parses a header delivered one byte per segment, and that a buffer
// too small for the line keeps rejecting with ErrCantReadVersion1Header even
// when the bytes arrive in a single read.
func TestWithBufferSizeSplitHeader(t *testing.T) {
	payload := []byte("ping")
	stream := append([]byte("PROXY TCP4 1.2.3.4 5.6.7.8 80 443\r\n"), payload...)
	oneByte := make([]int, len(stream))
	for i := range oneByte {
		oneByte[i] = 1
	}

	t.Run("large buffer, byte-by-byte", func(t *testing.T) {
		c := NewConn(&chunkedStreamConn{data: stream, chunks: oneByte}, WithPolicy(USE), WithBufferSize(128))
		var out bytes.Buffer
		if _, err := c.WriteTo(&out); err != nil {
			t.Fatalf("WriteTo: %v", err)
		}
		if !bytes.Equal(out.Bytes(), payload) {
			t.Fatalf("body = %q, want %q", out.Bytes(), payload)
		}
		if h := c.ProxyHeader(); h == nil || h.SourceAddr.String() != "1.2.3.4:80" {
			t.Fatalf("unexpected header: %+v", h)
		}
	})

	t.Run("undersized buffer rejected", func(t *testing.T) {
		c := NewConn(&chunkedStreamConn{data: stream}, WithPolicy(USE), WithBufferSize(16))
		if _, err := c.Read(make([]byte, 4)); !errors.Is(err, ErrCantReadVersion1Header) {
			t.Fatalf("expected ErrCantReadVersion1Header, got %v", err)
		}
	})
}

// headerreplay replays a few captured PROXY protocol connections through
// proxyproto.Conn, once as a single segment and once as the load balancer
// actually delivered them (several segments), and prints what the server
// side saw plus the per-connection allocation cost of header handling.
package main

import (
	"bytes"
	"fmt"
	"io"
	"net"
	"runtime"
	"time"

	proxyproto "github.com/pires/go-proxyproto"
)

type capture struct {
	name     string
	segments [][]byte
}

func v2Header() []byte {
	h := &proxyproto.Header{
		Version:           2,
		Command:           proxyproto.PROXY,
		TransportProtocol: proxyproto.TCPv4,
		SourceAddr:        &net.TCPAddr{IP: net.ParseIP("10.20.30.40"), Port: 51234},
		DestinationAddr:   &net.TCPAddr{IP: net.ParseIP("10.0.0.5"), Port: 443},
	}
	_ = h.SetTLVs([]proxyproto.TLV{{Type: proxyproto.PP2_TYPE_AUTHORITY, Value: []byte("shop.example.com")}})
	b, _ := h.Format()
	return b
}

func captures() []capture {
	v1 := []byte("PROXY TCP4 198.51.100.23 10.0.0.5 49152 443\r\n")
	v1b := []byte("PROXY TCP6 2001:db8::23 2001:db8::5 49153 8443\r\n")
	v2 := v2Header()
	app := []byte("GET /cart HTTP/1.1\r\nHost: shop.example.com\r\n\r\n")
	return []capture{
		{"v1 tcp4", [][]byte{v1[:22], v1[22:], app}},
		{"v1 tcp6", [][]byte{v1b[:9], v1b[9:40], v1b[40:], app[:10], app[10:]}},
		{"v2 tcp4+tlv", [][]byte{v2[:7], v2[7:30], v2[30:], app}},
	}
}

func serve(segments [][]byte) (string, []byte, error) {
	srv, cli := net.Pipe()
	go func() {
		for _, s := range segments {
			if _, err := cli.Write(s); err != nil {
				break
			}
		}
		_ = cli.Close()
	}()
	c := proxyproto.NewConn(srv, proxyproto.WithPolicy(proxyproto.USE))
	defer c.Close()
	data, err := io.ReadAll(c)
	if err != nil {
		return "", nil, err
	}
	return c.RemoteAddr().String(), data, nil
}

// pipeless is an in-memory connection that hands out the whole capture.
type pipeless struct {
	data []byte
	off  int
}

func (m *pipeless) Read(b []byte) (int, error) {
	if m.off >= len(m.data) {
		return 0, io.EOF
	}
	n := copy(b, m.data[m.off:])
	m.off += n
	return n, nil
}
func (m *pipeless) Write(b []byte) (int, error)      { return len(b), nil }
func (m *pipeless) Close() error                     { return nil }
func (m *pipeless) LocalAddr() net.Addr              { return pipeAddr{} }
func (m *pipeless) RemoteAddr() net.Addr             { return pipeAddr{} }
func (m *pipeless) SetDeadline(time.Time) error      { return nil }
func (m *pipeless) SetReadDeadline(time.Time) error  { return nil }
func (m *pipeless) SetWriteDeadline(time.Time) error { return nil }

type pipeAddr struct{}

func (pipeAddr) Network() string { return "pipe" }
func (pipeAddr) String() string  { return "pipe" }

func main() {
	for _, c := range captures() {
		whole := bytes.Join(c.segments, nil)
		ra, data, err := serve([][]byte{whole})
		fmt.Printf("%-12s one segment : remote=%v app=%dB err=%v\n", c.name, ra, len(data), err)
		ra, data, err = serve(c.segments)
		fmt.Printf("%-12s %d segments  : remote=%v app=%dB err=%v\n", c.name, len(c.segments), ra, len(data), err)
	}

	// Allocation cost of accepting one proxied connection and reading its
	// first request bytes.
	streams := [][]byte{}
	for _, c := range captures() {
		streams = append(streams, bytes.Join(c.segments, nil))
	}
	buf := make([]byte, 4096)
	run := func() {
		for _, s := range streams {
			mc := &pipeless{data: s}
			pc := proxyproto.NewConn(mc, proxyproto.WithPolicy(proxyproto.USE))
			_, _ = pc.Read(buf)
		}
	}
	for i := 0; i < 100; i++ {
		run()
	}
	runtime.GC()
	var m0, m1 runtime.MemStats
	runtime.ReadMemStats(&m0)
	const n = 2000
	for i := 0; i < n; i++ {
		run()
	}
	runtime.ReadMemStats(&m1)
	conns := float64(n * len(streams))
	fmt.Printf("per connection: %.0f bytes, %.1f objects allocated\n",
		float64(m1.TotalAlloc-m0.TotalAlloc)/conns, float64(m1.Mallocs-m0.Mallocs)/conns)
}

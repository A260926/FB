package socketio

import (
	"bytes"
	"errors"
	"io"
	"net"
	"net/http"
	"net/url"
	"sync"
	"testing"
	"time"

	"github.com/stretchr/testify/require"

	"github.com/googollee/go-socket.io/engineio/session"
	"github.com/googollee/go-socket.io/parser"
)

// ErrMemConnClosed is returned by memConn operations after Close.
var ErrMemConnClosed = errors.New("mem transport: connection closed")

// memFrame is one complete transport frame: the frame type (text/binary) and
// its raw payload.
type memFrame struct {
	ft  session.FrameType
	msg []byte
}

// memAddr is a net.Addr for the in-memory transport.
type memAddr struct{ addr string }

func (a memAddr) Network() string { return "mem" }
func (a memAddr) String() string  { return a.addr }

// memConn is an in-memory implementation of engineio.Conn. Two endpoints are
// paired with newMemPair: a frame written by one endpoint is delivered to the
// other endpoint's NextReader. No sockets or ports are involved.
type memConn struct {
	id string

	mu       sync.Mutex
	inbound  chan *memFrame
	peer     *memConn
	closed   bool
	closeCh  chan struct{}
	closeOne sync.Once

	context interface{}

	// writeErr, when set, makes every NextWriter fail with this error.
	writeErr error
}

func newMemConn(id string) *memConn {
	return &memConn{
		id:      id,
		inbound: make(chan *memFrame, 256),
		closeCh: make(chan struct{}),
	}
}

// newMemPair returns two paired in-memory connections: the first is used by
// the server under test, the second by the protocol peer in the test.
func newMemPair() (server, client *memConn) {
	server = newMemConn("mem-server")
	client = newMemConn("mem-client")
	server.peer = client
	client.peer = server

	return server, client
}

func (m *memConn) ID() string { return m.id }

func (m *memConn) URL() url.URL {
	return url.URL{Scheme: "mem", Host: m.id}
}

func (m *memConn) LocalAddr() net.Addr  { return memAddr{addr: m.id + "-local"} }
func (m *memConn) RemoteAddr() net.Addr { return memAddr{addr: m.id + "-remote"} }

func (m *memConn) RemoteHeader() http.Header { return http.Header{} }

func (m *memConn) SetContext(v interface{}) {
	m.mu.Lock()
	m.context = v
	m.mu.Unlock()
}

func (m *memConn) Context() interface{} {
	m.mu.Lock()
	defer m.mu.Unlock()
	return m.context
}

func (m *memConn) Close() error {
	m.closeOne.Do(func() {
		m.mu.Lock()
		m.closed = true
		m.mu.Unlock()
		close(m.closeCh)
	})

	return nil
}

// NextReader returns the next frame delivered by the peer.
func (m *memConn) NextReader() (session.FrameType, io.ReadCloser, error) {
	select {
	case f, ok := <-m.inbound:
		if !ok || f == nil {
			return 0, nil, io.EOF
		}
		return f.ft, &memFrameReader{r: bytes.NewReader(f.msg)}, nil
	case <-m.closeCh:
		return 0, nil, io.EOF
	}
}

// NextWriter returns a WriteCloser that buffers one frame and delivers it to
// the paired endpoint when closed.
func (m *memConn) NextWriter(ft session.FrameType) (io.WriteCloser, error) {
	m.mu.Lock()
	if m.closed {
		m.mu.Unlock()
		return nil, ErrMemConnClosed
	}
	if m.writeErr != nil {
		err := m.writeErr
		m.mu.Unlock()
		return nil, err
	}
	m.mu.Unlock()

	return &memWriter{conn: m, ft: ft}, nil
}

// inject enqueues a raw frame from the peer side without going through the
// encoder. It is used to craft malformed protocol sequences.
func (m *memConn) inject(ft session.FrameType, msg []byte) error {
	f := &memFrame{ft: ft, msg: append([]byte(nil), msg...)}

	select {
	case m.inbound <- f:
		return nil
	case <-m.closeCh:
		return ErrMemConnClosed
	}
}

// memFrameReader is an io.ReadCloser that also exposes ReadByte/UnreadByte so
// the parser decoder can use its fast byte path.
type memFrameReader struct {
	r *bytes.Reader
}

func (r *memFrameReader) Read(p []byte) (int, error) { return r.r.Read(p) }
func (r *memFrameReader) ReadByte() (byte, error)    { return r.r.ReadByte() }
func (r *memFrameReader) UnreadByte() error          { return r.r.UnreadByte() }
func (r *memFrameReader) Close() error               { return nil }

type memWriter struct {
	conn   *memConn
	ft     session.FrameType
	buf    bytes.Buffer
	closed bool
}

func (w *memWriter) Write(p []byte) (int, error) {
	return w.buf.Write(p)
}

func (w *memWriter) WriteByte(b byte) error {
	return w.buf.WriteByte(b)
}

func (w *memWriter) Close() error {
	if w.closed {
		return nil
	}
	w.closed = true

	f := &memFrame{
		ft:  w.ft,
		msg: append([]byte(nil), w.buf.Bytes()...),
	}

	select {
	case w.conn.peer.inbound <- f:
	case <-w.conn.closeCh:
		// This endpoint is gone; drop the frame.
	}

	return nil
}

// memPeer is the test-side protocol peer built on a memConn. It uses the real
// parser encoder/decoder so packets are wire-compatible with the server.
type memPeer struct {
	encoder *parser.Encoder
	decoder *parser.Decoder
}

func newMemPeer(conn *memConn) *memPeer {
	return &memPeer{
		encoder: parser.NewEncoder(conn),
		decoder: parser.NewDecoder(conn),
	}
}

// sendPacket encodes one socket.io packet. The body is the full JSON argument
// array (for events this must include the event name as its first element,
// matching conn.write's assembly).
func (p *memPeer) sendPacket(h parser.Header, body []interface{}) error {
	if body == nil {
		return p.encoder.Encode(h)
	}

	return p.encoder.Encode(h, body)
}

// sendAck replies to a request header with an Ack carrying the given args.
// An Ack header keeps NeedAck set so the encoder emits the correlation id on
// the wire (the decoder reads the id from the same position).
func (p *memPeer) sendAck(req parser.Header, args ...interface{}) error {
	h := parser.Header{
		Type:      parser.Ack,
		ID:        req.ID,
		NeedAck:   true,
		Namespace: req.Namespace,
	}

	return p.sendPacket(h, args)
}

// readPacket decodes the next packet header and its generic arguments.
func (p *memPeer) readPacket() (parser.Header, string, []interface{}, error) {
	var h parser.Header

	var event string
	if err := p.decoder.DecodeHeader(&h, &event); err != nil {
		return h, event, nil, err
	}

	args, err := p.decoder.DecodeArgsGeneric()
	if err != nil {
		return h, event, nil, err
	}

	return h, event, args, nil
}

// ackTestEnv wires a socketio Server to a paired memory transport and exposes
// the protocol peer and captured namespace connections.
type ackTestEnv struct {
	t    *testing.T
	srv  *Server
	srvC *memConn
	cliC *memConn
	peer *memPeer
}

func newAckTestEnv(t *testing.T) *ackTestEnv {
	t.Helper()

	srv := NewServer(nil)

	// The server's connect() requires a root namespace handler.
	srv.OnConnect(rootNamespace, func(Conn) error { return nil })
	srv.OnConnect(aliasRootNamespace, func(Conn) error { return nil })

	srvC, cliC := newMemPair()
	env := &ackTestEnv{
		t:    t,
		srv:  srv,
		srvC: srvC,
		cliC: cliC,
		peer: newMemPeer(cliC),
	}

	go srv.serveConn(srvC)

	t.Cleanup(func() {
		_ = srvC.Close()
		_ = cliC.Close()
		_ = srv.Close()
	})

	return env
}

// captureNamespace registers an OnConnect handler that returns the server
// namespace connection through the returned channel once the namespace is
// connected.
func (e *ackTestEnv) captureNamespace(ns string) <-chan *namespaceConn {
	got := make(chan *namespaceConn, 1)

	e.srv.OnConnect(ns, func(c Conn) error {
		nc, ok := c.(*namespaceConn)
		require.True(e.t, ok, "expected *namespaceConn, got %T", c)

		select {
		case got <- nc:
		default:
		}

		return nil
	})

	return got
}

// connectNamespace sends a namespace Connect packet from the peer and waits
// for the server's OnConnect to capture the namespace connection.
func (e *ackTestEnv) connectNamespace(ns string) *namespaceConn {
	e.t.Helper()

	got := e.captureNamespace(ns)

	require.NoError(e.t, e.peer.sendPacket(parser.Header{
		Type:      parser.Connect,
		Namespace: ns,
	}, nil))

	select {
	case nc := <-got:
		return nc
	case <-time.After(5 * time.Second):
		e.t.Fatalf("timed out waiting for namespace %q connect", ns)
		return nil
	}
}

// disconnectNamespace sends a namespace Disconnect packet from the peer.
func (e *ackTestEnv) disconnectNamespace(ns string) {
	e.t.Helper()

	require.NoError(e.t, e.peer.sendPacket(parser.Header{
		Type:      parser.Disconnect,
		Namespace: ns,
	}, []interface{}{"client namespace disconnect"}))
}

// startPeerPump runs a read loop over peer packets and invokes onPacket for
// each decoded packet. The loop exits when the test closes the peer transport
// during cleanup.
func (e *ackTestEnv) startPeerPump(onPacket func(h parser.Header, event string, args []interface{})) {
	go func() {
		for {
			h, event, args, err := e.peer.readPacket()
			if err != nil {
				return
			}

			onPacket(h, event, args)
		}
	}()
}

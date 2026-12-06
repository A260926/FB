package socketio

import (
	"fmt"
	"io"
	"net"
	"net/http"
	"net/url"
	"reflect"
	"sync"
	"sync/atomic"
	"time"

	"github.com/googollee/go-socket.io/engineio"
	"github.com/googollee/go-socket.io/parser"
)

// Conn is a connection in go-socket.io
type Conn interface {
	io.Closer
	Namespace

	// ID returns session id
	ID() string
	URL() url.URL
	LocalAddr() net.Addr
	RemoteAddr() net.Addr
	RemoteHeader() http.Header
}

type conn struct {
	engineio.Conn

	id    uint64
	nsGen uint64

	handlers   *namespaceHandlers
	namespaces *namespaces

	encoder *parser.Encoder
	decoder *parser.Decoder

	writeChan chan parser.Payload
	errorChan chan error
	quitChan  chan struct{}

	closeOnce sync.Once

	// ackClock/ackTimeout drive the wait timer of EmitWithAck. Tests inject
	// a controllable clock and a short timeout; production uses the real
	// clock and defaultAckTimeout.
	ackClock   ackClock
	ackTimeout time.Duration
}

func newConn(engineConn engineio.Conn, handlers *namespaceHandlers) *conn {
	return &conn{
		Conn:       engineConn,
		encoder:    parser.NewEncoder(engineConn),
		decoder:    parser.NewDecoder(engineConn),
		errorChan:  make(chan error),
		writeChan:  make(chan parser.Payload),
		quitChan:   make(chan struct{}),
		handlers:   handlers,
		namespaces: newNamespaces(),
		ackClock:   realAckClock{},
		ackTimeout: defaultAckTimeout,
	}
}

func (c *conn) Close() error {
	var err error

	c.closeOnce.Do(func() {
		// for each namespace, leave all rooms, call the disconnect handler,
		// and fail every outstanding context acknowledgement of that
		// namespace generation.
		c.namespaces.Range(func(ns string, nc *namespaceConn) {
			if nh, _ := c.handlers.Get(ns); nh != nil && nh.onDisconnect != nil {
				nh.onDisconnect(nc, clientDisconnectMsg)
			}
			nc.LeaveAll()
			nc.acks.failAll(ErrConnectionClosed)
		})
		err = c.Conn.Close()

		close(c.quitChan)
	})

	return err
}

// nextNamespaceGeneration returns a monotonic generation number for a
// namespace connection created on this underlying connection. It never
// resets, so a reconnect to the same namespace gets a fresh generation.
func (c *conn) nextNamespaceGeneration() uint64 {
	return atomic.AddUint64(&c.nsGen, 1)
}

func (c *conn) connect() error {
	rootHandler, ok := c.handlers.Get(rootNamespace)
	if !ok {
		return errUnavailableRootHandler
	}

	root := newNamespaceConn(c, aliasRootNamespace, rootHandler.broadcast)
	c.namespaces.Set(rootNamespace, root)

	root.Join(root.Conn.ID())

	c.namespaces.Range(func(ns string, nc *namespaceConn) {
		nc.SetContext(c.Conn.Context())
	})

	header := parser.Header{
		Type: parser.Connect,
	}

	if err := c.encoder.Encode(header); err != nil {
		return err
	}

	handler, ok := c.handlers.Get(header.Namespace)
	if ok {
		_, err := handler.dispatch(root, header)
		return err
	}

	return nil
}

// nextID returns a connection-global monotonic packet/ack id. It is atomic so
// Emit/EmitWithAck may be called concurrently from different namespace
// connections sharing the same underlying connection.
func (c *conn) nextID() uint64 {
	return atomic.AddUint64(&c.id, 1)
}

// failAckWrite settles the EmitWithAck promise attached to a packet whose
// encoding or transport write failed. It is a no-op when the packet is not an
// acknowledgement request or the promise was already settled by an ACK,
// cancellation, timeout or lifecycle cleanup.
func (c *conn) failAckWrite(header parser.Header, writeErr error) {
	if !header.NeedAck || header.ID == 0 {
		return
	}

	nc, ok := c.namespaces.Get(header.Namespace)
	if !ok || nc.acks == nil {
		return
	}

	nc.acks.cancel(header.ID, fmt.Errorf("%w: %v", ErrAckWrite, writeErr))
}

func (c *conn) write(header parser.Header, args ...reflect.Value) {
	data := make([]interface{}, len(args))

	for i := range data {
		data[i] = args[i].Interface()
	}

	pkg := parser.Payload{
		Header: header,
		Data:   data,
	}

	select {
	case c.writeChan <- pkg:
	case <-c.quitChan:
		return
	}
}

func (c *conn) onError(namespace string, err error) {
	select {
	case c.errorChan <- newErrorMessage(namespace, err):
	case <-c.quitChan:
		return
	}
}

func (c *conn) namespace(nsp string) *namespaceHandler {
	handler, _ := c.handlers.Get(nsp)
	return handler
}

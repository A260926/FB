package socketio

import (
	"context"
	"reflect"
	"sync"

	"github.com/googollee/go-socket.io/parser"
)

// Namespace describes a communication channel that allows you to split the logic of your application
// over a single shared connection.
type Namespace interface {
	// Context of this connection. You can save one context for one
	// connection, and share it between all handlers. The handlers
	// are called in one goroutine, so no need to lock context if it
	// only accessed in one connection.
	Context() interface{}
	SetContext(ctx interface{})

	Namespace() string
	Emit(eventName string, v ...interface{})

	// EmitWithAck emits eventName to the client and waits for its
	// acknowledgement. The returned slice holds the decoded acknowledgement
	// arguments; binary attachments are delivered as *parser.Buffer.
	//
	// The wait ends with an error when ctx is cancelled or its deadline
	// expires, when the acknowledgement timeout elapses, when the network write
	// fails, when this namespace generation is disconnected, or when the whole
	// connection closes. A successful acknowledgement is consumed exactly
	// once; late or duplicate acknowledgements are ignored.
	//
	// Like Emit, the packet is handed to the connection's write loop and the
	// acknowledgement is dispatched on the read loop. Do not call
	// EmitWithAck from the connection's own event handler goroutine: that
	// would block the read loop that delivers the acknowledgement. Call it
	// from another goroutine (for example an HTTP handler or a timer).
	EmitWithAck(ctx context.Context, eventName string, v ...interface{}) ([]interface{}, error)

	Join(room string)
	Leave(room string)
	LeaveAll()
	Rooms() []string
}

type namespaceConn struct {
	*conn
	broadcast Broadcast

	namespace  string
	context    interface{}
	generation uint64

	ack sync.Map

	// acks tracks context-based EmitWithAck requests for this namespace
	// generation. It is replaced together with the namespaceConn when a
	// client disconnects and reconnects the same namespace.
	acks *ackRegistry
}

func newNamespaceConn(conn *conn, namespace string, broadcast Broadcast) *namespaceConn {
	nc := &namespaceConn{
		conn:       conn,
		namespace:  namespace,
		broadcast:  broadcast,
		generation: conn.nextNamespaceGeneration(),
		acks:       newAckRegistry(conn.ackClock, conn.ackTimeout),
	}

	return nc
}

func (nc *namespaceConn) SetContext(ctx interface{}) {
	nc.context = ctx
}

func (nc *namespaceConn) Context() interface{} {
	return nc.context
}

func (nc *namespaceConn) Namespace() string {
	return nc.namespace
}

func (nc *namespaceConn) Emit(eventName string, v ...interface{}) {
	header := parser.Header{
		Type: parser.Event,
	}

	if nc.namespace != aliasRootNamespace {
		header.Namespace = nc.namespace
	}

	if l := len(v); l > 0 {
		last := v[l-1]
		lastV := reflect.TypeOf(last)

		if lastV.Kind() == reflect.Func {
			f := newAckFunc(last)

			header.ID = nc.conn.nextID()
			header.NeedAck = true

			nc.ack.Store(header.ID, f)
			v = v[:l-1]
		}
	}

	args := make([]reflect.Value, len(v)+1)
	args[0] = reflect.ValueOf(eventName)

	for i := 1; i < len(args); i++ {
		args[i] = reflect.ValueOf(v[i-1])
	}

	nc.conn.write(header, args...)
}

// EmitWithAck sends an event that requires an acknowledgement and blocks until
// the client replies or the wait is terminated by context, timeout, write
// failure, namespace disconnect or connection close.
func (nc *namespaceConn) EmitWithAck(ctx context.Context, eventName string, v ...interface{}) ([]interface{}, error) {
	if ctx == nil {
		ctx = context.Background()
	}

	// A context that is already done must not produce a packet at all.
	if err := ctx.Err(); err != nil {
		return nil, err
	}

	if nc.conn == nil {
		return nil, ErrConnectionClosed
	}

	if nc.acks == nil {
		// Zero-value namespaceConn (used by some unit tests); give it a
		// working registry with the default clock and timeout.
		nc.acks = newAckRegistry(nc.conn.ackClock, nc.conn.ackTimeout)
	}

	// The id comes from the connection-global monotonic counter. It never
	// restarts for the lifetime of the underlying connection, so wire ids
	// stay unique across namespace disconnect/reconnect generations even
	// though each generation owns an independent pending registry.
	id := nc.conn.nextID()

	promise := newAckPromise(id)
	nc.acks.add(promise)

	timer := nc.acks.clock.NewTimer(nc.acks.timeout)
	defer timer.Stop()

	header := parser.Header{
		Type:    parser.Event,
		ID:      id,
		NeedAck: true,
	}

	if nc.namespace != aliasRootNamespace {
		header.Namespace = nc.namespace
	}

	args := make([]reflect.Value, len(v)+1)
	args[0] = reflect.ValueOf(eventName)

	for i := 1; i < len(args); i++ {
		args[i] = reflect.ValueOf(v[i-1])
	}

	// Enqueue the packet for the write loop. If the connection is quitting,
	// write returns without enqueuing; conn.Close fails every pending
	// promise, so the wait still ends and the entry is removed.
	nc.conn.write(header, args...)

	select {
	case <-promise.done:
		// The acknowledgement dispatch (or a lifecycle cleanup) settled the
		// promise, possibly only after all binary attachments were decoded.
	case <-ctx.Done():
		nc.acks.cancel(id, ctx.Err())
	case <-timer.C():
		nc.acks.cancel(id, ErrAckTimeout)
	}

	return promise.waitResult()
}

func (nc *namespaceConn) Join(room string) {
	nc.broadcast.Join(room, nc)
}

func (nc *namespaceConn) Leave(room string) {
	nc.broadcast.Leave(room, nc)
}

func (nc *namespaceConn) LeaveAll() {
	nc.broadcast.LeaveAll(nc)
}

func (nc *namespaceConn) Rooms() []string {
	return nc.broadcast.Rooms(nc)
}

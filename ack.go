package socketio

import (
	"errors"
	"sync"
	"time"
)

// Terminal errors returned by EmitWithAck when the acknowledgement cannot be
// delivered as a normal result. Callers can use errors.Is to distinguish the
// reason; context cancellation and deadline exceed are returned directly
// from the caller's context.
var (
	// ErrAckTimeout is returned when no acknowledgement arrives before the
	// wait timer fires.
	ErrAckTimeout = errors.New("socketio: acknowledgement timeout")

	// ErrNamespaceDisconnected is returned when the namespace generation that
	// owns a request is disconnected before its acknowledgement arrives.
	ErrNamespaceDisconnected = errors.New("socketio: namespace disconnected")

	// ErrConnectionClosed is returned when the underlying engine.io
	// connection is closed before an acknowledgement arrives.
	ErrConnectionClosed = errors.New("socketio: connection closed")

	// ErrAckWrite is wrapped with the encoder/transport error when the request
	// packet cannot be written to the connection.
	ErrAckWrite = errors.New("socketio: failed to write acknowledgement request")

	// ErrAckDecode is wrapped with the decoder error when an acknowledgement
	// body (including its binary attachments) cannot be decoded completely.
	ErrAckDecode = errors.New("socketio: failed to decode acknowledgement")
)

// defaultAckTimeout bounds an EmitWithAck wait when the caller context has no
// deadline and the connection does not configure a different timeout.
const defaultAckTimeout = 30 * time.Second

// ackTimer is the timer surface used by the acknowledgement wait. It is
// implemented by *time.Timer in production and by a controllable fake timer
// in tests.
type ackTimer interface {
	C() <-chan time.Time
	Stop() bool
}

// ackClock creates wait timers. Tests inject a controllable clock so timeout
// races can be exercised without real sleeps.
type ackClock interface {
	NewTimer(d time.Duration) ackTimer
}

// realAckClock uses the standard library clock.
type realAckClock struct{}

func (realAckClock) NewTimer(d time.Duration) ackTimer {
	return &realAckTimer{t: time.NewTimer(d)}
}

type realAckTimer struct {
	t *time.Timer
}

func (t *realAckTimer) C() <-chan time.Time { return t.t.C }

func (t *realAckTimer) Stop() bool { return t.t.Stop() }

// ackPromise is a single outstanding context-based acknowledgement.
//
// The promise is owned by exactly one ackRegistry entry while it is pending.
// Settlement is idempotent: an ACK dispatch and a timeout/cancellation racing
// each other can only settle the promise once.
type ackPromise struct {
	id uint64

	// done is closed exactly once, when the promise reaches its final state.
	done chan struct{}

	mu      sync.Mutex
	args    []interface{}
	err     error
	settled bool
}

func newAckPromise(id uint64) *ackPromise {
	return &ackPromise{
		id:   id,
		done: make(chan struct{}),
	}
}

// complete settles the promise with the given result. It reports whether this
// call performed the final settlement; later calls are no-ops.
func (p *ackPromise) complete(args []interface{}, err error) bool {
	p.mu.Lock()
	defer p.mu.Unlock()

	if p.settled {
		return false
	}

	p.settled = true
	p.args = args
	p.err = err
	close(p.done)

	return true
}

// waitResult blocks until the promise is settled and returns its result.
func (p *ackPromise) waitResult() ([]interface{}, error) {
	<-p.done

	p.mu.Lock()
	defer p.mu.Unlock()

	return p.args, p.err
}

// ackRegistry tracks outstanding EmitWithAck requests for one namespace
// generation. A new namespaceConn (and therefore a new registry) is created
// whenever a client (re)connects a namespace, and disconnect/close fail all
// entries of the outgoing generation. Correlation ids are allocated from the
// connection-global monotonic counter (see conn.nextID), so on-wire ids never
// repeat across generations of the same underlying connection; a late ACK of
// an old generation therefore cannot claim a new generation's request.
type ackRegistry struct {
	mu      sync.Mutex
	pending map[uint64]*ackPromise

	clock   ackClock
	timeout time.Duration
}

func newAckRegistry(clock ackClock, timeout time.Duration) *ackRegistry {
	if clock == nil {
		clock = realAckClock{}
	}
	if timeout <= 0 {
		timeout = defaultAckTimeout
	}

	return &ackRegistry{
		pending: make(map[uint64]*ackPromise),
		clock:   clock,
		timeout: timeout,
	}
}

// add registers a pending promise.
func (r *ackRegistry) add(p *ackPromise) {
	if r == nil {
		return
	}

	r.mu.Lock()
	r.pending[p.id] = p
	r.mu.Unlock()
}

// take atomically removes and returns the promise registered under id. It
// returns nil when id is unknown (late, duplicate or foreign-generation ACK).
// Lookup and removal happen under the same lock so ACK dispatch and
// timeout/cancellation cannot both claim the same request.
func (r *ackRegistry) take(id uint64) *ackPromise {
	if r == nil {
		return nil
	}

	r.mu.Lock()
	defer r.mu.Unlock()

	p, ok := r.pending[id]
	if !ok {
		return nil
	}

	delete(r.pending, id)
	return p
}

// cancel removes the promise for id and settles it with err. If the promise
// was already claimed by an ACK or an earlier cancellation it returns nil.
func (r *ackRegistry) cancel(id uint64, err error) *ackPromise {
	p := r.take(id)
	if p == nil {
		return nil
	}

	p.complete(nil, err)
	return p
}

// count returns the number of still-pending requests. It is mainly used by
// tests and examples to assert the pending set drains to zero.
func (r *ackRegistry) count() int {
	if r == nil {
		return 0
	}

	r.mu.Lock()
	defer r.mu.Unlock()

	return len(r.pending)
}

// failAll removes every pending promise and settles it with err. It is used
// when a namespace generation is disconnected or the whole connection closes.
func (r *ackRegistry) failAll(err error) {
	if r == nil {
		return
	}

	r.mu.Lock()

	pending := make([]*ackPromise, 0, len(r.pending))
	for id, p := range r.pending {
		pending = append(pending, p)
		delete(r.pending, id)
	}
	r.mu.Unlock()

	for _, p := range pending {
		p.complete(nil, err)
	}
}

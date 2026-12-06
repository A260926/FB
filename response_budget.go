package negroni

import (
	"bufio"
	"context"
	"errors"
	"fmt"
	"net"
	"net/http"
	"sync"
	"time"
)

// DefaultResponseBudgetQueueSize is the default capacity of the bounded queue
// used between the handler goroutine and the goroutine that owns the HTTP
// connection. When the queue is full, a handler's Write (or Flush, or
// WriteHeader) blocks until the connection goroutine makes room or the
// response is aborted.
const DefaultResponseBudgetQueueSize = 16

var (
	// ErrResponseBudgetExceeded is returned by ResponseBudget writers for
	// every write attempted after the response budget has expired or the
	// request has been aborted. The same error value is returned every time,
	// so handlers can test for it with errors.Is.
	ErrResponseBudgetExceeded = errors.New("negroni: response budget exceeded")

	// ErrResponseBudgetHijackNotSupported is returned by Hijack while the
	// response budget middleware is in the chain. It wraps
	// http.ErrNotSupported.
	ErrResponseBudgetHijackNotSupported = fmt.Errorf(
		"negroni: hijacking is not supported by the response budget middleware: %w",
		http.ErrNotSupported)

	// ErrBudgetExceeded is an alias for ErrResponseBudgetExceeded.
	ErrBudgetExceeded = ErrResponseBudgetExceeded

	// ErrHijackNotSupported is an alias for
	// ErrResponseBudgetHijackNotSupported.
	ErrHijackNotSupported = ErrResponseBudgetHijackNotSupported
)

// Clock is the time source used by a ResponseBudget. Only Now is required; a
// Clock that also provides one of
//
//	NewTimer(time.Duration) Timer
//	NewTimer(time.Duration) *time.Timer
//	NewTimer(time.Duration) <-chan time.Time
//	After(time.Duration) <-chan time.Time
//
// supplies the timers used to wait for deadlines. Otherwise the system time
// source is used for waiting while Clock is still used to compute remaining
// time. A Clock is primarily useful in tests, where a controllable
// implementation makes deadline behavior deterministic.
type Clock interface {
	Now() time.Time
}

// Timer is a deadline timer as used by a ResponseBudget.
type Timer interface {
	// C is the channel on which the timer fires.
	C() <-chan time.Time
	// Stop prevents the timer from firing. It reports whether it stopped an
	// active timer.
	Stop() bool
	// Reset changes the timer to fire after d. It reports whether it stopped
	// an active timer.
	Reset(d time.Duration) bool
}

// BudgetClock is an alias for Clock.
type BudgetClock = Clock

// BudgetTimer is an alias for Timer.
type BudgetTimer = Timer

type systemClock struct{}

func (systemClock) Now() time.Time { return time.Now() }

func (systemClock) NewTimer(d time.Duration) Timer {
	return &systemTimer{t: time.NewTimer(d)}
}

type systemTimer struct {
	t *time.Timer
}

func (t *systemTimer) C() <-chan time.Time { return t.t.C }
func (t *systemTimer) Stop() bool          { return t.t.Stop() }
func (t *systemTimer) Reset(d time.Duration) bool {
	return t.t.Reset(d)
}

// channelTimer adapts a one-shot timer channel (as returned by After) to the
// Timer interface. A fresh timer is created for every wait, so Reset is
// meaningless and Stop is a best-effort no-op.
type channelTimer struct {
	ch <-chan time.Time
}

func (t channelTimer) C() <-chan time.Time      { return t.ch }
func (t channelTimer) Stop() bool               { return false }
func (t channelTimer) Reset(time.Duration) bool { return false }

// ResponseBudget is an optional Negroni middleware that puts a time budget
// around the response written by the handlers behind it.
//
// It enforces two independent limits:
//
//   - FirstByteTimeout bounds the time between the start of the request and
//     the first final response. Informational (1xx) responses other than 101
//     Switching Protocols do not end this phase and do not restart its
//     deadline: the deadline is always computed from the moment the request
//     entered the middleware. If the deadline expires before a final response
//     has been committed, the middleware answers 504 Gateway Timeout and the
//     response headers accumulated by the handler are discarded.
//
//   - IdleTimeout bounds the idle time between two actual outputs once the
//     response has started streaming (that is, once a final status has been
//     committed, the handler called Flush, or body bytes have been written).
//     When this deadline expires the response is aborted: no further bytes are
//     written to the connection, and no 504 or other page is appended to an
//     already-started response.
//
// The handler continues to use an ordinary http.ResponseWriter, and still runs
// in its own goroutine. The goroutine that owns the actual HTTP connection (the
// one running ServeHTTP) performs all commits, flushes and aborts. Handler
// output crosses a bounded queue (see QueueSize) to that goroutine, which
// provides backpressure: when the queue is full the handler's Write blocks, and
// it is released with a stable error (ErrResponseBudgetExceeded) if the
// response is aborted or the request is canceled. Writes are therefore
// asynchronous: a successful Write means the bytes were queued for the
// connection goroutine, not that they reached the network.
//
// # Limits
//
// Go cannot forcibly stop a goroutine. If the wrapped handler ignores its
// Request.Context and never returns, the middleware still returns without
// waiting for it, but the handler's goroutine (and any resources it holds)
// cannot be reclaimed by the middleware and keeps running. Likewise, if the
// underlying http.ResponseWriter.Write has entered an uncancelable block, the
// middleware cannot forcibly interrupt that write; the timeout is enforced by
// the connection goroutine as soon as it regains control. For these reasons the
// middleware never waits for the handler goroutine to exit before returning.
//
// # Protocol upgrades
//
// Because the connection must not be handed to a goroutine that is still
// subject to this budget (or left unsupervised after ServeHTTP returns),
// Hijack is not supported: it always returns
// ErrResponseBudgetHijackNotSupported. For the same reason an HTTP 101
// Switching Protocols response is refused with 501 Not Implemented, and
// subsequent writes return ErrResponseBudgetHijackNotSupported.
//
// A ResponseBudget contains no per-request state and may be reused for any
// number of requests, in a plain Negroni chain, a With-derived chain, and in
// combination with Recovery.
type ResponseBudget struct {
	// FirstByteTimeout bounds the time from the start of the request to the
	// first final response. A non-positive value disables this limit.
	FirstByteTimeout time.Duration

	// IdleTimeout bounds the idle time between two actual outputs after the
	// response has started streaming. A non-positive value disables this
	// limit.
	IdleTimeout time.Duration

	// QueueSize is the capacity of the bounded queue used between the
	// handler goroutine and the connection goroutine. A non-positive value
	// selects DefaultResponseBudgetQueueSize.
	QueueSize int

	// Clock supplies the time source. When nil the system clock is used. It
	// is primarily useful in tests.
	Clock Clock

	// Now optionally overrides Clock.Now. It is primarily useful in tests.
	Now func() time.Time
	// After optionally overrides the timer creation used for deadlines. It
	// returns a channel that receives a value after the duration elapses. It
	// is primarily useful in tests. Now and After may be used together to
	// provide a fully controllable clock.
	After func(time.Duration) <-chan time.Time
	// NewTimer optionally overrides the timer creation used for deadlines
	// with a Timer value. It takes precedence over Clock's timer creation and
	// After.
	NewTimer func(time.Duration) Timer

	// FirstByte is an alias for FirstByteTimeout; FirstByteTimeout takes
	// precedence when both are set.
	FirstByte time.Duration
	// Idle is an alias for IdleTimeout; IdleTimeout takes precedence when
	// both are set.
	Idle time.Duration
	// QueueCapacity is an alias for QueueSize; QueueSize takes precedence
	// when both are set.
	QueueCapacity int
}

// Budget is an alias for ResponseBudget.
type Budget = ResponseBudget

// ResponseBudgetMiddleware is an alias for ResponseBudget.
type ResponseBudgetMiddleware = ResponseBudget

// NewResponseBudget returns a ResponseBudget with the given first-byte and
// idle limits. Non-positive durations disable the corresponding limit.
func NewResponseBudget(firstByteTimeout, idleTimeout time.Duration) *ResponseBudget {
	return &ResponseBudget{
		FirstByteTimeout: firstByteTimeout,
		IdleTimeout:      idleTimeout,
	}
}

// NewResponseBudgetWithClock returns a ResponseBudget that uses the supplied
// clock. It is primarily useful in tests.
func NewResponseBudgetWithClock(firstByteTimeout, idleTimeout time.Duration, clock Clock) *ResponseBudget {
	b := NewResponseBudget(firstByteTimeout, idleTimeout)
	b.Clock = clock
	return b
}

// NewBudget is an alias for NewResponseBudget.
func NewBudget(firstByteTimeout, idleTimeout time.Duration) *ResponseBudget {
	return NewResponseBudget(firstByteTimeout, idleTimeout)
}

func (b *ResponseBudget) firstByteTimeout() time.Duration {
	if b.FirstByteTimeout > 0 {
		return b.FirstByteTimeout
	}
	return b.FirstByte
}

func (b *ResponseBudget) idleTimeout() time.Duration {
	if b.IdleTimeout > 0 {
		return b.IdleTimeout
	}
	return b.Idle
}

func (b *ResponseBudget) queueSize() int {
	n := b.QueueSize
	if n == 0 {
		n = b.QueueCapacity
	}
	if n <= 0 {
		return DefaultResponseBudgetQueueSize
	}
	return n
}

func (b *ResponseBudget) now() time.Time {
	if b.Now != nil {
		return b.Now()
	}
	if b.Clock != nil {
		return b.Clock.Now()
	}
	return time.Now()
}

func (b *ResponseBudget) newTimer(d time.Duration) Timer {
	if b.NewTimer != nil {
		return b.NewTimer(d)
	}
	if b.After != nil {
		return channelTimer{ch: b.After(d)}
	}
	if c := b.Clock; c != nil {
		switch c := c.(type) {
		case interface{ NewTimer(time.Duration) Timer }:
			return c.NewTimer(d)
		case interface {
			NewTimer(time.Duration) *time.Timer
		}:
			return &systemTimer{t: c.NewTimer(d)}
		case interface {
			NewTimer(time.Duration) <-chan time.Time
		}:
			return channelTimer{ch: c.NewTimer(d)}
		case interface {
			After(time.Duration) <-chan time.Time
		}:
			return channelTimer{ch: c.After(d)}
		}
	}
	return systemClock{}.NewTimer(d)
}

type budgetEventKind int

const (
	budgetEventInformational budgetEventKind = iota
	budgetEventFinal
	budgetEventWrite
	budgetEventFlush
	budgetEventDone
	budgetEventUnsupported
)

type budgetEvent struct {
	kind       budgetEventKind
	status     int
	header     http.Header
	data       []byte
	at         time.Time
	panicked   bool
	panicValue interface{}
}

// responseBudgetWriter is the http.ResponseWriter given to the wrapped handler.
// It never writes to the real writer itself; it queues output for the
// connection goroutine through the bounded events channel. It also implements
// negroni.ResponseWriter so that middleware placed inside the budget (most
// importantly Recovery) can inspect the state of the response.
type responseBudgetWriter struct {
	header  http.Header
	events  chan<- budgetEvent
	done    <-chan struct{}
	now     func() time.Time
	pending int
	status  int
	size    int

	beforeFuncs    []beforeFunc
	callingBefores bool

	unsupported bool
}

func (w *responseBudgetWriter) Header() http.Header {
	return w.header
}

func (w *responseBudgetWriter) isAborted() bool {
	select {
	case <-w.done:
		return true
	default:
		return false
	}
}

// send stamps the event with the time the handler produced it (so a queued
// event can never renew the budget by being applied late) and queues it. It
// blocks while the queue is full, and gives up (reporting failure) if the
// response is aborted or the request is canceled while it is blocked.
func (w *responseBudgetWriter) send(ev budgetEvent) bool {
	if w.isAborted() {
		return false
	}
	ev.at = w.now()
	select {
	case w.events <- ev:
		return true
	case <-w.done:
		return false
	}
}

func (w *responseBudgetWriter) WriteHeader(code int) {
	if w.Written() {
		return
	}
	if w.isAborted() {
		return
	}
	if code < 100 || code > 999 {
		panic(fmt.Sprintf("invalid WriteHeader code %v", code))
	}

	w.pending = code
	w.callBefore()

	// A Before callback may have written a header itself.
	if w.Written() || w.isAborted() {
		return
	}

	// Informational responses (except 101) are forwarded, but they are not a
	// final response and must not commit the response or advance the budget.
	if code >= 100 && code < 200 && code != http.StatusSwitchingProtocols {
		w.send(budgetEvent{
			kind:   budgetEventInformational,
			status: code,
			header: cloneHeader(w.header),
		})
		return
	}

	if code == http.StatusSwitchingProtocols {
		// The connection cannot be handed over while it is still owned by
		// this middleware, so the upgrade is refused.
		w.unsupported = true
		w.status = http.StatusSwitchingProtocols
		w.send(budgetEvent{
			kind:   budgetEventUnsupported,
			status: http.StatusNotImplemented,
			header: cloneHeader(w.header),
		})
		return
	}

	w.status = code
	w.send(budgetEvent{
		kind:   budgetEventFinal,
		status: code,
		header: cloneHeader(w.header),
	})
}

func (w *responseBudgetWriter) Write(b []byte) (int, error) {
	if w.unsupported {
		return 0, ErrResponseBudgetHijackNotSupported
	}
	if w.isAborted() {
		return 0, ErrResponseBudgetExceeded
	}

	if !w.Written() {
		// The status will be StatusOK if WriteHeader has not been called yet.
		w.WriteHeader(http.StatusOK)
	}
	if w.unsupported {
		return 0, ErrResponseBudgetHijackNotSupported
	}
	if w.isAborted() {
		return 0, ErrResponseBudgetExceeded
	}
	if len(b) == 0 {
		return 0, nil
	}

	// The caller may reuse the slice as soon as Write returns, so the data
	// must be copied before it is handed to the connection goroutine.
	data := make([]byte, len(b))
	copy(data, b)

	if !w.send(budgetEvent{kind: budgetEventWrite, data: data}) {
		return 0, ErrResponseBudgetExceeded
	}
	w.size += len(data)
	return len(data), nil
}

func (w *responseBudgetWriter) Flush() {
	if w.unsupported || w.isAborted() {
		return
	}
	if !w.Written() {
		w.WriteHeader(http.StatusOK)
	}
	if w.isAborted() || w.unsupported {
		return
	}
	w.send(budgetEvent{kind: budgetEventFlush})
}

// Hijack always refuses to hand over the connection.
func (w *responseBudgetWriter) Hijack() (net.Conn, *bufio.ReadWriter, error) {
	return nil, nil, ErrResponseBudgetHijackNotSupported
}

// Unwrap is intentionally not implemented: exposing the underlying writer
// would let handlers and http.ResponseController bypass the budget and take
// control of the connection.

func (w *responseBudgetWriter) Status() int {
	if w.Written() {
		return w.status
	}
	return w.pending
}

func (w *responseBudgetWriter) Written() bool {
	return w.status >= http.StatusOK || w.status == http.StatusSwitchingProtocols
}

func (w *responseBudgetWriter) Size() int {
	return w.size
}

func (w *responseBudgetWriter) Before(before func(ResponseWriter)) {
	w.beforeFuncs = append(w.beforeFuncs, before)
}

func (w *responseBudgetWriter) callBefore() {
	if w.callingBefores {
		return
	}
	w.callingBefores = true
	defer func() { w.callingBefores = false }()

	for i := len(w.beforeFuncs) - 1; i >= 0; i-- {
		w.beforeFuncs[i](w)
	}
}

// ServeHTTP implements the Handler interface.
func (b *ResponseBudget) ServeHTTP(rw http.ResponseWriter, r *http.Request, next http.HandlerFunc) {
	if b == nil {
		next(rw, r)
		return
	}

	start := b.now()
	firstByte := b.firstByteTimeout()
	idle := b.idleTimeout()

	baseCtx := context.Background()
	req := r
	if r != nil {
		baseCtx = r.Context()
	}
	ctx, cancel := context.WithCancel(baseCtx)
	if r != nil {
		// Hand the handler a request whose context is canceled when the
		// response is aborted, so cooperative handlers can stop early.
		req = r.WithContext(ctx)
	}

	// Baseline response headers already installed by outer middleware. The
	// handler edits a private copy; that keeps handler header mutations off
	// the shared map (the handler runs concurrently with this goroutine) and
	// makes it possible to drop uncommitted handler headers on a timeout
	// without disturbing outer middleware.
	baseline := cloneHeader(rw.Header())
	header := cloneHeader(baseline)

	events := make(chan budgetEvent, b.queueSize())
	done := make(chan struct{})
	var abortOnce sync.Once
	abort := func() {
		abortOnce.Do(func() { close(done) })
	}

	writer := &responseBudgetWriter{
		header: header,
		events: events,
		done:   done,
		now:    b.now,
	}

	// Cancellation of the request must release a handler blocked on a full
	// queue immediately, even if the connection goroutine is itself blocked
	// in an underlying write. The watcher only signals the abort; all
	// response writes are still performed by the connection goroutine.
	stopWatcher := make(chan struct{})
	watcherDone := make(chan struct{})
	go func() {
		defer close(watcherDone)
		select {
		case <-ctx.Done():
			abort()
		case <-stopWatcher:
		}
	}()
	defer func() {
		// Every exit path (normal completion, timeout, cancellation, or a
		// panic while writing) must release a handler blocked on the queue.
		abort()
		cancel()
		close(stopWatcher)
		<-watcherDone
	}()

	// The handler runs in its own goroutine so ServeHTTP never has to wait
	// for a handler that ignores its Context to observe a timeout.
	go func() {
		ev := budgetEvent{kind: budgetEventDone}
		defer func() {
			if p := recover(); p != nil {
				ev.panicked = true
				ev.panicValue = p
			}
			// Capture the headers as the handler left them. The handler is
			// done touching the private header map at this point.
			ev.header = cloneHeader(writer.header)
			select {
			case events <- ev:
			case <-done:
			}
		}()
		next(writer, req)
	}()

	committed := false
	active := firstByte > 0
	var deadline time.Time
	if active {
		deadline = start.Add(firstByte)
	}

	// timeout commits the final outcome when no final response has been
	// committed yet, and aborts the response otherwise. It is only called
	// from this goroutine, so exactly one outcome is ever written.
	timeout := func() {
		abort()
		cancel()
		if !committed {
			restoreHeader(rw.Header(), baseline)
			http.Error(rw, http.StatusText(http.StatusGatewayTimeout), http.StatusGatewayTimeout)
		}
	}

	// processEvent applies one event emitted by the handler goroutine. It
	// reports whether ServeHTTP should continue: false means the loop must
	// return.
	processEvent := func(ev budgetEvent) bool {
		// An abort that raced with a queued event takes precedence: once the
		// response is aborted, nothing more may be written to it.
		select {
		case <-done:
			return false
		default:
		}

		switch ev.kind {
		case budgetEventInformational:
			if committed {
				return true
			}
			applyHeader(rw.Header(), ev.header)
			rw.WriteHeader(ev.status)

		case budgetEventFinal:
			if committed {
				return true
			}
			applyHeader(rw.Header(), ev.header)
			rw.WriteHeader(ev.status)
			committed = true
			if idle > 0 {
				active = true
				deadline = ev.at.Add(idle)
			} else {
				active = false
			}

		case budgetEventUnsupported:
			abort()
			cancel()
			restoreHeader(rw.Header(), baseline)
			http.Error(rw, "101 Switching Protocols is not supported by the response budget middleware", http.StatusNotImplemented)
			return false

		case budgetEventWrite:
			n, err := rw.Write(ev.data)
			if n > 0 && idle > 0 {
				// The idle deadline is anchored at emission, not at delivery,
				// so a queued chunk cannot renew the budget late.
				active = true
				deadline = ev.at.Add(idle)
			}
			if err != nil {
				// The connection is broken; stop accepting output.
				abort()
				cancel()
				return false
			}

		case budgetEventFlush:
			if flusher, ok := rw.(http.Flusher); ok {
				flusher.Flush()
			}
			if idle > 0 {
				active = true
				deadline = ev.at.Add(idle)
			}

		case budgetEventDone:
			if ev.panicked {
				abort()
				cancel()
				panic(ev.panicValue)
			}
			if !committed {
				// A handler that returns without writing gets the implicit
				// 200 and headers net/http would send, even though its
				// headers only ever lived on the private copy.
				applyHeader(rw.Header(), ev.header)
				rw.WriteHeader(http.StatusOK)
				committed = true
			}
			abort()
			cancel()
			return false
		}
		return true
	}

	// drainPending processes the events already queued without blocking, so
	// that a final response (or a write) emitted before the deadline is not
	// discarded just because the deadline expired before this goroutine got
	// to it. Only a bounded snapshot of the queue is drained, so a handler
	// spamming informational responses cannot keep the deadline from firing.
	drainPending := func() bool {
		for n := len(events); n > 0; n-- {
			select {
			case ev := <-events:
				if !processEvent(ev) {
					return false
				}
			default:
				return true
			}
		}
		return true
	}
	for {
		select {
		case <-done:
			// Aborted by request cancellation.
			return
		default:
		}

		var timer Timer
		var timerC <-chan time.Time
		if active {
			if deadline.Sub(b.now()) <= 0 {
				// Let anything the handler queued before the deadline (most
				// importantly a final response) take effect first.
				if !drainPending() {
					return
				}
				if active && deadline.Sub(b.now()) <= 0 {
					// Prefer a request cancellation that happened
					// concurrently with the deadline: nobody is left to read
					// a 504, and the final outcome must be chosen once.
					if ctx.Err() != nil {
						abort()
						return
					}
					timeout()
					return
				}
			}
			if active {
				remaining := deadline.Sub(b.now())
				if remaining > 0 {
					timer = b.newTimer(remaining)
					timerC = timer.C()
				}
			}
		}

		select {
		case ev := <-events:
			if timer != nil {
				timer.Stop()
			}
			if !processEvent(ev) {
				return
			}

		case <-timerC:
			timer = nil
			// Drain what was queued in time before declaring the timeout.
			if !drainPending() {
				return
			}
			if !active || deadline.Sub(b.now()) > 0 {
				continue
			}
			// A cancellation that raced with the deadline takes precedence.
			if ctx.Err() != nil {
				abort()
				return
			}
			timeout()
			return

		case <-ctx.Done():
			if timer != nil {
				timer.Stop()
			}
			abort()
			return

		case <-done:
			if timer != nil {
				timer.Stop()
			}
			return
		}
	}
}

func cloneHeader(h http.Header) http.Header {
	out := make(http.Header, len(h))
	for k, values := range h {
		out[k] = append([]string(nil), values...)
	}
	return out
}

func applyHeader(dst, src http.Header) {
	if dst == nil {
		return
	}
	for k := range dst {
		delete(dst, k)
	}
	for k, values := range src {
		dst[k] = append([]string(nil), values...)
	}
}

func restoreHeader(dst, baseline http.Header) {
	if dst == nil {
		return
	}
	for k := range dst {
		delete(dst, k)
	}
	for k, values := range baseline {
		dst[k] = append([]string(nil), values...)
	}
}

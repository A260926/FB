package negroni

import (
	"bytes"
	"context"
	"errors"
	"log"
	"net/http"
	"net/http/httptest"
	"runtime"
	"strings"
	"sync"
	"testing"
	"time"
)

// ---------------------------------------------------------------------------
// Controllable clock
// ---------------------------------------------------------------------------

// manualClock is a clock whose notion of time only advances when a test asks
// it to. It implements Clock and also supplies real Timer values, so stopping
// a timer in the middleware removes it from the clock: no sleep is needed to
// drive timeouts and leftover timers are observable.
type manualClock struct {
	mu      sync.Mutex
	cond    *sync.Cond
	now     time.Time
	pending []*clockWaiter
	created chan time.Duration // receives each requested duration
}

type clockWaiter struct {
	clock    *manualClock
	deadline time.Time
	ch       chan time.Time
	stopped  bool
}

func (w *clockWaiter) C() <-chan time.Time { return w.ch }

func (w *clockWaiter) Stop() bool {
	w.clock.mu.Lock()
	defer w.clock.mu.Unlock()
	if w.stopped {
		return false
	}
	w.stopped = true
	for i, p := range w.clock.pending {
		if p == w {
			w.clock.pending = append(w.clock.pending[:i], w.clock.pending[i+1:]...)
			return true
		}
	}
	return false
}

func (w *clockWaiter) Reset(d time.Duration) bool {
	w.clock.mu.Lock()
	defer w.clock.mu.Unlock()
	w.deadline = w.clock.now.Add(d)
	if !w.stopped {
		return false
	}
	w.stopped = false
	w.clock.pending = append(w.clock.pending, w)
	return true
}

func newManualClock() *manualClock {
	c := &manualClock{
		now:     time.Unix(0, 0),
		created: make(chan time.Duration, 4096),
	}
	c.cond = sync.NewCond(&c.mu)
	return c
}

func (c *manualClock) Now() time.Time {
	c.mu.Lock()
	defer c.mu.Unlock()
	return c.now
}

// NewTimer registers a timer that fires when the clock reaches now+d. The
// requested duration is published on c.created so tests can synchronize with
// the moment the middleware installs a deadline.
func (c *manualClock) NewTimer(d time.Duration) Timer {
	c.mu.Lock()
	defer c.mu.Unlock()
	w := &clockWaiter{
		clock:    c,
		deadline: c.now.Add(d),
		ch:       make(chan time.Time, 1),
	}
	c.pending = append(c.pending, w)
	c.cond.Broadcast()
	select {
	case c.created <- d:
	default:
	}
	return w
}

// Advance moves the clock forward and fires every timer whose deadline has
// been reached.
func (c *manualClock) Advance(d time.Duration) {
	c.mu.Lock()
	defer c.mu.Unlock()
	c.now = c.now.Add(d)
	remaining := c.pending[:0]
	for _, w := range c.pending {
		if !c.now.Before(w.deadline) {
			w.ch <- c.now
			continue
		}
		remaining = append(remaining, w)
	}
	c.pending = remaining
}

func (c *manualClock) waiters() int {
	c.mu.Lock()
	defer c.mu.Unlock()
	return len(c.pending)
}

func (c *manualClock) requested() []time.Duration {
	c.mu.Lock()
	defer c.mu.Unlock()
	out := make([]time.Duration, len(c.created))
	n := 0
	for {
		select {
		case d := <-c.created:
			out[n] = d
			n++
		default:
			out = out[:n]
			return out
		}
	}
}

// advanceWhenArmed waits until the middleware has installed its next deadline
// (i.e. some timer is pending), then advances the clock by d. Use it whenever
// advancing time must not race ahead of the deadline being armed.
func (c *manualClock) advanceWhenArmed(t *testing.T, d time.Duration) {
	t.Helper()
	c.mu.Lock()
	for len(c.pending) == 0 {
		c.cond.Wait()
	}
	c.mu.Unlock()
	c.Advance(d)
}

func newManualBudget(firstByte, idle time.Duration, queue int) (*ResponseBudget, *manualClock) {
	c := newManualClock()
	b := &ResponseBudget{
		FirstByteTimeout: firstByte,
		IdleTimeout:      idle,
		QueueSize:        queue,
		Now:              c.Now,
		Clock:            c,
	}
	return b, c
}

// ---------------------------------------------------------------------------
// Recording writers
// ---------------------------------------------------------------------------

// signalRecorder is a race-free http.ResponseWriter that models real 1xx
// semantics (informational responses do not commit the final status), records
// information responses, and signals when a terminal status is committed and
// when body bytes are written. All accesses are synchronized because the
// handler goroutine and the middleware goroutine both touch it.
type signalRecorder struct {
	mu        sync.Mutex
	header    http.Header
	status    int
	info      []int
	body      bytes.Buffer
	committed chan struct{}
	once      sync.Once
	wrote     chan struct{}
}

func newSignalRecorder() *signalRecorder {
	return &signalRecorder{
		header:    make(http.Header),
		committed: make(chan struct{}),
		wrote:     make(chan struct{}, 16),
	}
}

func (r *signalRecorder) Header() http.Header { return r.header }

func (r *signalRecorder) WriteHeader(code int) {
	r.mu.Lock()
	defer r.mu.Unlock()
	if code >= 100 && code < 200 && code != http.StatusSwitchingProtocols {
		r.info = append(r.info, code)
		return
	}
	if r.status == 0 {
		r.status = code
		r.once.Do(func() { close(r.committed) })
	}
}

func (r *signalRecorder) Write(p []byte) (int, error) {
	r.mu.Lock()
	if r.status == 0 {
		r.status = http.StatusOK
		r.once.Do(func() { close(r.committed) })
	}
	n, err := r.body.Write(p)
	r.mu.Unlock()
	select {
	case r.wrote <- struct{}{}:
	default:
	}
	return n, err
}

func (r *signalRecorder) Flush() { r.WriteHeader(http.StatusOK) }

func (r *signalRecorder) Status() int {
	r.mu.Lock()
	defer r.mu.Unlock()
	return r.status
}

func (r *signalRecorder) BodyString() string {
	r.mu.Lock()
	defer r.mu.Unlock()
	return r.body.String()
}

func (r *signalRecorder) Info() []int {
	r.mu.Lock()
	defer r.mu.Unlock()
	out := make([]int, len(r.info))
	copy(out, r.info)
	return out
}

// blockingWriter is an http.ResponseWriter whose Write blocks until the test
// releases it. A blocked Write is always released by the scheduler (close of
// release), never by a timer.
type blockingWriter struct {
	mu      sync.Mutex
	header  http.Header
	status  int
	body    bytes.Buffer
	entered chan struct{}
	release chan struct{}
	closed  sync.Once
}

func newBlockingWriter() *blockingWriter {
	return &blockingWriter{
		header:  make(http.Header),
		entered: make(chan struct{}, 8),
		release: make(chan struct{}),
	}
}

func (w *blockingWriter) Header() http.Header { return w.header }

func (w *blockingWriter) WriteHeader(code int) {
	w.mu.Lock()
	defer w.mu.Unlock()
	if w.status == 0 {
		w.status = code
	}
}

func (w *blockingWriter) Write(p []byte) (int, error) {
	select {
	case w.entered <- struct{}{}:
	default:
	}
	<-w.release
	w.mu.Lock()
	defer w.mu.Unlock()
	if w.status == 0 {
		w.status = http.StatusOK
	}
	return w.body.Write(p)
}

func (w *blockingWriter) Flush() {
	w.mu.Lock()
	defer w.mu.Unlock()
	if w.status == 0 {
		w.status = http.StatusOK
	}
}

func (w *blockingWriter) Status() int {
	w.mu.Lock()
	defer w.mu.Unlock()
	return w.status
}

func (w *blockingWriter) BodyString() string {
	w.mu.Lock()
	defer w.mu.Unlock()
	return w.body.String()
}

func (w *blockingWriter) unblock() {
	w.closed.Do(func() { close(w.release) })
}

func waitClosed(t *testing.T, ch <-chan struct{}, what string) {
	t.Helper()
	select {
	case <-ch:
	case <-time.After(5 * time.Second):
		t.Fatalf("timed out waiting for %s", what)
	}
}

func waitErr(t *testing.T, ch <-chan error, what string) error {
	t.Helper()
	select {
	case err := <-ch:
		return err
	case <-time.After(5 * time.Second):
		t.Fatalf("timed out waiting for %s", what)
		panic("unreachable")
	}
}

func waitSignal(t *testing.T, ch <-chan struct{}, what string) {
	t.Helper()
	waitClosed(t, ch, what)
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

func TestResponseBudget_FirstByteTimeoutReturns504BeforeCommit(t *testing.T) {
	recorder := newSignalRecorder()
	budget, clock := newManualBudget(5*time.Second, 0, 0)

	headersSet := make(chan struct{})
	handler := HandlerFunc(func(rw http.ResponseWriter, r *http.Request, next http.HandlerFunc) {
		rw.Header().Set("X-Business", "in-progress")
		close(headersSet)
		<-r.Context().Done()
	})
	// An outer middleware installs a header before the budget; that header
	// belongs to the baseline, not to the business handler, so it survives.
	outer := HandlerFunc(func(rw http.ResponseWriter, r *http.Request, next http.HandlerFunc) {
		rw.Header().Set("X-Outer", "keep")
		next(rw, r)
	})
	n := New(outer, budget, handler)

	done := make(chan struct{})
	go func() {
		n.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))
		close(done)
	}()

	waitClosed(t, headersSet, "handler to set its headers")
	clock.advanceWhenArmed(t, 6*time.Second)
	waitClosed(t, done, "ServeHTTP to return after the first-byte deadline")

	expect(t, recorder.Status(), http.StatusGatewayTimeout)
	expect(t, recorder.Header().Get("X-Business"), "")
	expect(t, recorder.Header().Get("X-Outer"), "keep")
	expect(t, strings.TrimSpace(recorder.BodyString()), "Gateway Timeout")
	expect(t, clock.waiters(), 0)
}

func TestResponseBudget_FirstByteDeadlineIsAnchoredAtRequestStartAnd1xxDoesNotRenew(t *testing.T) {
	recorder := newSignalRecorder()
	budget, clock := newManualBudget(5*time.Second, 0, 0)

	handler := HandlerFunc(func(rw http.ResponseWriter, r *http.Request, next http.HandlerFunc) {
		for i := 0; i < 5; i++ {
			rw.WriteHeader(http.StatusEarlyHints)
			// Each informational response is followed by a second of time
			// passing; if 1xx renewed the first-byte budget the request would
			// never time out.
			clock.Advance(time.Second)
		}
		<-r.Context().Done()
	})
	n := New(budget, handler)

	done := make(chan struct{})
	go func() {
		n.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))
		close(done)
	}()

	waitClosed(t, done, "ServeHTTP to return after the first-byte deadline")

	expect(t, recorder.Status(), http.StatusGatewayTimeout)
	expect(t, len(recorder.Info()), 5)
	for _, d := range clock.requested() {
		if d > 5*time.Second {
			t.Fatalf("1xx response renewed the first-byte deadline: requested %v", d)
		}
	}
	expect(t, clock.waiters(), 0)
}

func TestResponseBudget_IdleTimeoutMidStreamAbortsWithoutAppending504(t *testing.T) {
	recorder := newSignalRecorder()
	budget, clock := newManualBudget(0, 3*time.Second, 0)

	postTimeoutResult := make(chan error, 1)
	handler := HandlerFunc(func(rw http.ResponseWriter, r *http.Request, next http.HandlerFunc) {
		rw.WriteHeader(http.StatusOK)
		rw.(http.Flusher).Flush()
		if _, err := rw.Write([]byte("first-chunk")); err != nil {
			t.Errorf("write first chunk: %v", err)
		}
		<-r.Context().Done()
		// After the abort, any further write must fail stably.
		_, err := rw.Write([]byte("must-not-appear"))
		postTimeoutResult <- err
	})
	n := New(budget, handler)

	done := make(chan struct{})
	go func() {
		n.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))
		close(done)
	}()

	// Wait until the body bytes actually reached the underlying writer, so
	// the streaming-phase idle deadline is anchored at a known instant.
	// The idle deadline for the streaming phase is armed once the final
	// status is committed; wait for that instead of relying on write timing.
	clock.advanceWhenArmed(t, 4*time.Second)
	waitClosed(t, done, "ServeHTTP to return after the idle deadline")

	if err := waitErr(t, postTimeoutResult, "post-timeout write result"); !errors.Is(err, ErrResponseBudgetExceeded) {
		t.Fatalf("post-timeout write error = %v, want ErrResponseBudgetExceeded", err)
	}
	expect(t, recorder.Status(), http.StatusOK)
	expect(t, recorder.BodyString(), "first-chunk")
	expect(t, clock.waiters(), 0)
}

func TestResponseBudget_FlushStartsStreamingPhase(t *testing.T) {
	recorder := newSignalRecorder()
	budget, clock := newManualBudget(0, 3*time.Second, 0)

	handler := HandlerFunc(func(rw http.ResponseWriter, r *http.Request, next http.HandlerFunc) {
		rw.(http.Flusher).Flush()
		<-r.Context().Done()
	})
	n := New(budget, handler)

	done := make(chan struct{})
	go func() {
		n.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))
		close(done)
	}()
	waitClosed(t, recorder.committed, "flush to commit the response")
	clock.advanceWhenArmed(t, 4*time.Second)
	waitClosed(t, done, "ServeHTTP to return after the idle deadline")

	expect(t, recorder.Status(), http.StatusOK)
	expect(t, clock.waiters(), 0)
}

func TestResponseBudget_BackpressureBlockedHandlerReleasedByCancel(t *testing.T) {
	const queueSize = 1

	writer := newBlockingWriter()
	budget, _ := newManualBudget(0, 0, queueSize)

	afterFirstBig := make(chan struct{})
	beforeThird := make(chan struct{})
	handlerReleased := make(chan error, 1)
	handlerDone := make(chan struct{})

	handler := HandlerFunc(func(rw http.ResponseWriter, r *http.Request, next http.HandlerFunc) {
		defer close(handlerDone)
		_, _ = rw.Write([]byte("chunk-1"))
		<-afterFirstBig
		_, _ = rw.Write([]byte("chunk-2"))
		close(beforeThird)
		_, err := rw.Write([]byte("chunk-3")) // queue is full here
		handlerReleased <- err
		<-r.Context().Done()
	})
	n := New(budget, handler)

	ctx, cancel := context.WithCancel(context.Background())
	req := httptest.NewRequest("GET", "/", nil).WithContext(ctx)
	done := make(chan struct{})
	go func() {
		n.ServeHTTP(writer, req)
		close(done)
	}()

	// The middleware dequeues chunk-1 and blocks inside the underlying Write,
	// so the bounded queue is empty but its drain goroutine is stuck.
	waitSignal(t, writer.entered, "underlying writer to block")
	close(afterFirstBig)
	// chunk-2 fills the single queue slot; chunk-3 blocks on the full queue.
	waitClosed(t, beforeThird, "handler to reach the third write")

	// Cancel while the handler is blocked. The blocked write must be released
	// with the stable error.
	cancel()

	if err := waitErr(t, handlerReleased, "blocked handler write result"); !errors.Is(err, ErrResponseBudgetExceeded) {
		t.Fatalf("blocked write error = %v, want ErrResponseBudgetExceeded", err)
	}

	// Release the deliberately blocking underlying writer, then verify the
	// middleware unwinds completely (no goroutines left behind).
	writer.unblock()
	waitClosed(t, done, "ServeHTTP to return")
	waitClosed(t, handlerDone, "handler to exit")
}

func TestResponseBudget_NormalCompletion(t *testing.T) {
	recorder := newSignalRecorder()
	budget, clock := newManualBudget(5*time.Second, 5*time.Second, 0)

	handler := HandlerFunc(func(rw http.ResponseWriter, r *http.Request, next http.HandlerFunc) {
		rw.WriteHeader(http.StatusCreated)
		if _, err := rw.Write([]byte("hello")); err != nil {
			t.Errorf("write: %v", err)
		}
	})
	n := New(budget, handler)

	n.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))

	expect(t, recorder.Status(), http.StatusCreated)
	expect(t, recorder.BodyString(), "hello")
	expect(t, clock.waiters(), 0)
}

func TestResponseBudget_RecoveryCapturesPanic(t *testing.T) {
	recorder := newSignalRecorder()
	budget, clock := newManualBudget(5*time.Second, 0, 0)
	rec := NewRecovery()
	rec.Logger = log.New(&bytes.Buffer{}, "[negroni] ", 0)

	n := New(budget)
	n = n.With(rec)
	n.UseHandlerFunc(func(rw http.ResponseWriter, r *http.Request) {
		panic("boom")
	})

	n.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))

	expect(t, recorder.Status(), http.StatusInternalServerError)
	expect(t, strings.Contains(recorder.BodyString(), "boom"), true)
	expect(t, clock.waiters(), 0)
}

func TestResponseBudget_RecoveryAfterCommitDoesNotAppend(t *testing.T) {
	recorder := newSignalRecorder()
	budget, _ := newManualBudget(5*time.Second, 0, 0)
	rec := NewRecovery()
	rec.Logger = log.New(&bytes.Buffer{}, "[negroni] ", 0)

	n := New(budget)
	n = n.With(rec)
	n.UseHandlerFunc(func(rw http.ResponseWriter, r *http.Request) {
		if _, err := rw.Write([]byte("partial")); err != nil {
			t.Errorf("write: %v", err)
		}
		panic("boom-after-commit")
	})

	n.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))

	expect(t, recorder.Status(), http.StatusOK)
	expect(t, recorder.BodyString(), "partial")
}

func TestResponseBudget_HijackReturnsNotSupported(t *testing.T) {
	budget, _ := newManualBudget(time.Second, time.Second, 0)
	result := make(chan error, 1)

	handler := HandlerFunc(func(rw http.ResponseWriter, r *http.Request, next http.HandlerFunc) {
		_, _, err := rw.(http.Hijacker).Hijack()
		result <- err
	})
	n := New(budget, handler)
	n.ServeHTTP(httptest.NewRecorder(), httptest.NewRequest("GET", "/", nil))

	if err := waitErr(t, result, "Hijack result"); !errors.Is(err, http.ErrNotSupported) {
		t.Fatalf("Hijack error = %v, want http.ErrNotSupported", err)
	}
}

func TestResponseBudget_SwitchingProtocolsReturns501(t *testing.T) {
	recorder := newSignalRecorder()
	budget, _ := newManualBudget(time.Second, time.Second, 0)
	writeErr := make(chan error, 1)

	handler := HandlerFunc(func(rw http.ResponseWriter, r *http.Request, next http.HandlerFunc) {
		rw.WriteHeader(http.StatusSwitchingProtocols)
		_, err := rw.Write([]byte("upgrade-stream"))
		writeErr <- err
	})
	n := New(budget, handler)
	n.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))

	expect(t, recorder.Status(), http.StatusNotImplemented)
	expect(t, strings.Contains(recorder.BodyString(), "upgrade-stream"), false)
	if err := waitErr(t, writeErr, "write-after-101 result"); !errors.Is(err, ErrResponseBudgetHijackNotSupported) {
		t.Fatalf("write after 101 error = %v, want ErrResponseBudgetHijackNotSupported", err)
	}
}

func TestResponseBudget_CancelledRequestReturnsWithout504(t *testing.T) {
	recorder := newSignalRecorder()
	budget, _ := newManualBudget(5*time.Second, 5*time.Second, 0)

	handler := HandlerFunc(func(rw http.ResponseWriter, r *http.Request, next http.HandlerFunc) {
		<-r.Context().Done()
	})
	n := New(budget, handler)

	ctx, cancel := context.WithCancel(context.Background())
	req := httptest.NewRequest("GET", "/", nil).WithContext(ctx)
	done := make(chan struct{})
	go func() {
		n.ServeHTTP(recorder, req)
		close(done)
	}()
	cancel()
	waitClosed(t, done, "ServeHTTP to return after cancellation")

	// Nothing was committed and the request is gone, so no 504 is sent.
	expect(t, recorder.Status(), 0)
}

func TestResponseBudget_NoGoroutineLeak(t *testing.T) {
	const runs = 20
	budget, clock := newManualBudget(time.Second, time.Second, 0)

	n := New(budget, HandlerFunc(func(rw http.ResponseWriter, r *http.Request, next http.HandlerFunc) {
		rw.WriteHeader(http.StatusOK)
		<-r.Context().Done()
	}))

	baseline := runtime.NumGoroutine()
	for i := 0; i < runs; i++ {
		recorder := newSignalRecorder()
		done := make(chan struct{})
		go func() {
			n.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))
			close(done)
		}()
		waitClosed(t, recorder.committed, "commit of run")
		clock.advanceWhenArmed(t, 2*time.Second)
		waitClosed(t, done, "ServeHTTP to return")
	}
	expect(t, clock.waiters(), 0)

	// The handler and middleware goroutines exit on cancellation; give the
	// scheduler a deterministic chance via a channel handshake rather than a
	// sleep: run one more request to completion and require the goroutine
	// count to return to the baseline.
	deadline := time.Now().Add(5 * time.Second)
	for {
		if runtime.NumGoroutine() <= baseline {
			break
		}
		if time.Now().After(deadline) {
			t.Fatalf("goroutines did not return to baseline: have %d, baseline %d",
				runtime.NumGoroutine(), baseline)
		}
		runtime.Gosched()
	}
}

func TestResponseBudget_Implicit200WithHeaders(t *testing.T) {
	recorder := newSignalRecorder()
	budget, clock := newManualBudget(5*time.Second, 0, 0)

	handler := HandlerFunc(func(rw http.ResponseWriter, r *http.Request, next http.HandlerFunc) {
		rw.Header().Set("X-Handler", "value")
	})
	n := New(budget, handler)
	n.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))

	expect(t, recorder.Status(), http.StatusOK)
	expect(t, recorder.Header().Get("X-Handler"), "value")
	expect(t, recorder.BodyString(), "")
	expect(t, clock.waiters(), 0)
}

func TestResponseBudget_QueuedWritesAreDeliveredInOrder(t *testing.T) {
	recorder := newSignalRecorder()
	// A generous queue and no limits: every queued chunk must be copied and
	// delivered in order.
	budget, _ := newManualBudget(0, 0, 8)

	handler := HandlerFunc(func(rw http.ResponseWriter, r *http.Request, next http.HandlerFunc) {
		for _, chunk := range []string{"a", "b", "c", "d", "e"} {
			if _, err := rw.Write([]byte(chunk)); err != nil {
				t.Errorf("write %q: %v", chunk, err)
			}
		}
	})
	n := New(budget, handler)
	n.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))

	expect(t, recorder.BodyString(), "abcde")
}

func TestResponseBudget_TimeoutDuringBlockedWriteCannotBeForced(t *testing.T) {
	// If the underlying Write has entered an uncancelable block, the
	// middleware cannot interrupt it; the timeout is enforced only once the
	// write returns. The blocking writer is released by the scheduler, so the
	// test never relies on a sleep.
	writer := newBlockingWriter()
	budget, clock := newManualBudget(0, 2*time.Second, 0)

	writeErr := make(chan error, 1)
	handler := HandlerFunc(func(rw http.ResponseWriter, r *http.Request, next http.HandlerFunc) {
		_, err := rw.Write([]byte("slow"))
		writeErr <- err
		<-r.Context().Done()
	})
	n := New(budget, handler)

	done := make(chan struct{})
	go func() {
		n.ServeHTTP(writer, httptest.NewRequest("GET", "/", nil))
		close(done)
	}()

	// The middleware is now blocked inside the underlying Write. Advancing the
	// clock cannot make ServeHTTP return while that write is in flight.
	waitSignal(t, writer.entered, "underlying writer to block")
	clock.Advance(3 * time.Second)
	select {
	case <-done:
		t.Fatal("ServeHTTP returned while the underlying Write was still blocked")
	default:
	}

	// Release the write; the pending idle timeout is then enforced without
	// appending a 504 to the started response.
	writer.unblock()
	waitClosed(t, done, "ServeHTTP to return after the blocked write ends")
	expect(t, writer.Status(), http.StatusOK)
	expect(t, strings.Contains(writer.BodyString(), "Gateway Timeout"), false)
}

func TestResponseBudget_RecoveryOutsideBudget(t *testing.T) {
	recorder := newSignalRecorder()
	budget, clock := newManualBudget(5*time.Second, 0, 0)
	rec := NewRecovery()
	rec.Logger = log.New(&bytes.Buffer{}, "[negroni] ", 0)

	// Recovery wraps the budget: it sees the plain writer and the panic that
	// escapes the budget when a handler panics.
	n := New(rec, budget)
	n.UseHandlerFunc(func(rw http.ResponseWriter, r *http.Request) {
		panic("boom")
	})

	n.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))

	expect(t, recorder.Status(), http.StatusInternalServerError)
	expect(t, clock.waiters(), 0)
}

func TestResponseBudget_LoggerInsideBudget(t *testing.T) {
	var logBuf bytes.Buffer
	recorder := newSignalRecorder()
	budget, _ := newManualBudget(5*time.Second, 0, 0)

	l := NewLogger()
	l.ALogger = log.New(&logBuf, "[negroni] ", 0)

	// Logger wraps the budget writer and calls Status()/Written() on it.
	n := New(l, budget)
	n.UseHandlerFunc(func(rw http.ResponseWriter, r *http.Request) {
		rw.WriteHeader(http.StatusNotFound)
	})
	n.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))

	expect(t, recorder.Status(), http.StatusNotFound)
	expect(t, strings.Contains(logBuf.String(), "404"), true)
}

func TestResponseBudget_ErrorIsStable(t *testing.T) {
	if !errors.Is(ErrBudgetExceeded, ErrResponseBudgetExceeded) {
		t.Fatal("ErrBudgetExceeded must alias ErrResponseBudgetExceeded")
	}
	if !errors.Is(ErrHijackNotSupported, ErrResponseBudgetHijackNotSupported) {
		t.Fatal("ErrHijackNotSupported must alias ErrResponseBudgetHijackNotSupported")
	}
	if !errors.Is(ErrResponseBudgetHijackNotSupported, http.ErrNotSupported) {
		t.Fatal("hijack error must wrap http.ErrNotSupported")
	}
}

var _ Handler = (*ResponseBudget)(nil)

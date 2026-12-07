package httprate

import (
	"context"
	"errors"
	"fmt"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"
)

// This file covers the optional WithConcurrency per-key admission mode:
// FIFO scheduling, per-key independence, queue overflow and cancellation,
// grant/cancel races, handoff after 429 / counter errors, cancellation while
// business is running, and panic cleanup. Every scenario drives the real
// RateLimiter.Handler chain through httptest, synchronizes with channel
// barriers, and inspects business concurrency, Counter calls and the bytes /
// status codes written to the ResponseWriter — not just the final code.

// ---------------------------------------------------------------------------
// Recording LimitCounter
// ---------------------------------------------------------------------------

type concCounterCall struct {
	method string
	key    string
	amount int
}

// concRecordingCounter is a LimitCounter that records every call and tracks the
// accumulated count per key so Get participates in the real weighted math.
type concRecordingCounter struct {
	mu            sync.Mutex
	calls         []concCounterCall
	counts        map[string]int
	getCalls      int
	failRemaining int32 // number of upcoming IncrementBy calls that return concCounterErr
	incErr        error
	getErr        error
	holdNext      chan struct{} // if set, the next IncrementBy blocks until it is closed
}

var concCounterErr = errors.New("concurrency-test: counter backend failure")

func newConcRecordingCounter() *concRecordingCounter {
	return &concRecordingCounter{
		counts: map[string]int{},
		incErr: concCounterErr,
	}
}

func (c *concRecordingCounter) Config(int, time.Duration) {}

func (c *concRecordingCounter) Increment(key string, window time.Time) error {
	return c.IncrementBy(key, window, 1)
}

func (c *concRecordingCounter) IncrementBy(key string, _ time.Time, amount int) error {
	c.mu.Lock()
	c.calls = append(c.calls, concCounterCall{method: "IncrementBy", key: key, amount: amount})
	fail := atomic.LoadInt32(&c.failRemaining) > 0
	if fail {
		atomic.AddInt32(&c.failRemaining, -1)
	}
	hold := c.holdNext
	c.holdNext = nil
	c.mu.Unlock()

	// Block outside the counter mutex so other counter operations can proceed
	// (in the handoff test the waiter only reaches Get after this call returns).
	if hold != nil {
		<-hold
	}
	if fail {
		return c.incErr
	}

	c.mu.Lock()
	c.counts[key] += amount
	c.mu.Unlock()
	return nil
}

// holdNextIncrement makes the next IncrementBy block until the returned
// channel is closed; it returns that channel for the test to close.
func (c *concRecordingCounter) holdNextIncrement() chan struct{} {
	ch := make(chan struct{})
	c.mu.Lock()
	c.holdNext = ch
	c.mu.Unlock()
	return ch
}

func (c *concRecordingCounter) Get(key string, _, _ time.Time) (int, int, error) {
	c.mu.Lock()
	defer c.mu.Unlock()
	c.getCalls++
	if c.getErr != nil {
		return 0, 0, c.getErr
	}
	return c.counts[key], 0, nil
}

func (c *concRecordingCounter) failNextIncrement(n int) {
	atomic.StoreInt32(&c.failRemaining, int32(n))
}

func (c *concRecordingCounter) incrementCalls() []concCounterCall {
	c.mu.Lock()
	defer c.mu.Unlock()
	return append([]concCounterCall(nil), c.calls...)
}

func (c *concRecordingCounter) incrementCount() int {
	c.mu.Lock()
	defer c.mu.Unlock()
	return len(c.calls)
}

func (c *concRecordingCounter) getCallCount() int {
	c.mu.Lock()
	defer c.mu.Unlock()
	return c.getCalls
}

func (c *concRecordingCounter) storedCount(key string) int {
	c.mu.Lock()
	defer c.mu.Unlock()
	return c.counts[key]
}

// ---------------------------------------------------------------------------
// Tracked ResponseWriter
// ---------------------------------------------------------------------------

// concTrackedWriter wraps httptest.ResponseRecorder and records every
// WriteHeader / Write so tests can prove whether a canceled or rejected
// request wrote anything at all.
type concTrackedWriter struct {
	*httptest.ResponseRecorder
	mu         sync.Mutex
	codes      []int
	writeCalls int
	writeBytes int
}

func newConcTrackedWriter() *concTrackedWriter {
	return &concTrackedWriter{ResponseRecorder: httptest.NewRecorder()}
}

func (w *concTrackedWriter) WriteHeader(code int) {
	w.mu.Lock()
	w.codes = append(w.codes, code)
	w.mu.Unlock()
	w.ResponseRecorder.WriteHeader(code)
}

func (w *concTrackedWriter) Write(p []byte) (int, error) {
	w.mu.Lock()
	w.writeCalls++
	w.writeBytes += len(p)
	w.mu.Unlock()
	return w.ResponseRecorder.Write(p)
}

func (w *concTrackedWriter) recordedCodes() []int {
	w.mu.Lock()
	defer w.mu.Unlock()
	return append([]int(nil), w.codes...)
}

func (w *concTrackedWriter) noResponseWritten() bool {
	w.mu.Lock()
	defer w.mu.Unlock()
	return len(w.codes) == 0 && w.writeCalls == 0
}

// ---------------------------------------------------------------------------
// Channel-barrier business handler with real concurrency accounting
// ---------------------------------------------------------------------------

type concBarrierHandler struct {
	mu        sync.Mutex
	order     []string
	gates     map[string]*concBarrierGate
	panicOn   map[string]string
	activeKey map[string]*int32
	maxKey    map[string]int32

	totalActive int32
	maxTotal    int32
}

type concBarrierGate struct {
	ch   chan struct{}
	once sync.Once
}

func newConcBarrierHandler() *concBarrierHandler {
	return &concBarrierHandler{
		gates:     map[string]*concBarrierGate{},
		panicOn:   map[string]string{},
		activeKey: map[string]*int32{},
		maxKey:    map[string]int32{},
	}
}

// gateFor installs a per-request barrier that blocks the business handler
// until release(id) is called. Call before starting the request.
func (b *concBarrierHandler) gateFor(id string) *concBarrierGate {
	g := &concBarrierGate{ch: make(chan struct{})}
	b.mu.Lock()
	b.gates[id] = g
	b.mu.Unlock()
	return g
}

// release opens the barrier for id; safe to call repeatedly.
func (b *concBarrierHandler) release(id string) {
	b.mu.Lock()
	g := b.gates[id]
	b.mu.Unlock()
	if g != nil {
		g.once.Do(func() { close(g.ch) })
	}
}

func (b *concBarrierHandler) panicOnID(id, msg string) {
	b.mu.Lock()
	b.panicOn[id] = msg
	b.mu.Unlock()
}

func (b *concBarrierHandler) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	id := r.Header.Get("X-Req-ID")
	key := r.Header.Get("X-Key")

	cur := atomic.AddInt32(&b.totalActive, 1)
	concUpdateMax(&b.maxTotal, cur)
	defer atomic.AddInt32(&b.totalActive, -1)

	b.mu.Lock()
	active := b.activeKey[key]
	if active == nil {
		active = new(int32)
		b.activeKey[key] = active
	}
	b.mu.Unlock()

	curKey := atomic.AddInt32(active, 1)
	b.mu.Lock()
	if curKey > b.maxKey[key] {
		b.maxKey[key] = curKey
	}
	b.mu.Unlock()
	defer atomic.AddInt32(active, -1)

	b.mu.Lock()
	b.order = append(b.order, id)
	g := b.gates[id]
	panicMsg := b.panicOn[id]
	b.mu.Unlock()

	if g != nil {
		<-g.ch
	}

	if panicMsg != "" {
		panic(panicMsg)
	}

	w.WriteHeader(http.StatusOK)
	_, _ = fmt.Fprintf(w, "ok-%s", id)
}

func concUpdateMax(p *int32, v int32) {
	for {
		old := atomic.LoadInt32(p)
		if v <= old || atomic.CompareAndSwapInt32(p, old, v) {
			return
		}
	}
}

func (b *concBarrierHandler) orderSnapshot() []string {
	b.mu.Lock()
	defer b.mu.Unlock()
	return append([]string(nil), b.order...)
}

func (b *concBarrierHandler) maxFor(key string) int32 {
	b.mu.Lock()
	defer b.mu.Unlock()
	return b.maxKey[key]
}

func (b *concBarrierHandler) activeFor(key string) int32 {
	b.mu.Lock()
	defer b.mu.Unlock()
	p := b.activeKey[key]
	if p == nil {
		return 0
	}
	return atomic.LoadInt32(p)
}

func (b *concBarrierHandler) maxTotalSeen() int32 {
	return atomic.LoadInt32(&b.maxTotal)
}

func (b *concBarrierHandler) containsID(id string) bool {
	for _, got := range b.orderSnapshot() {
		if got == id {
			return true
		}
	}
	return false
}

// ---------------------------------------------------------------------------
// Request runner
// ---------------------------------------------------------------------------

type concCall struct {
	id       string
	key      string
	w        *concTrackedWriter
	cancel   context.CancelFunc
	done     chan struct{}
	panicVal chan string
}

// concStart runs h.ServeHTTP in its own goroutine with a cancellable request
// context. mutate may wrap the context (e.g. WithIncrement). The goroutine
// recovers panics at the ServeHTTP boundary so tests can assert propagation
// without crashing the test binary.
func concStart(t *testing.T, h http.Handler, id, key string, mutate func(context.Context) context.Context) *concCall {
	t.Helper()
	ctx, cancel := context.WithCancel(context.Background())
	if mutate != nil {
		ctx = mutate(ctx)
	}
	req := httptest.NewRequestWithContext(ctx, http.MethodGet, "/page?item=1", nil)
	req.Header.Set("X-Key", key)
	req.Header.Set("X-Req-ID", id)

	c := &concCall{
		id:       id,
		key:      key,
		w:        newConcTrackedWriter(),
		cancel:   cancel,
		done:     make(chan struct{}),
		panicVal: make(chan string, 1),
	}

	go func() {
		defer close(c.done)
		defer func() {
			if p := recover(); p != nil {
				c.panicVal <- fmt.Sprint(p)
			}
		}()
		h.ServeHTTP(c.w, req)
	}()
	return c
}

func (c *concCall) waitDone(t *testing.T) {
	t.Helper()
	select {
	case <-c.done:
	case <-time.After(10 * time.Second):
		t.Fatalf("request %s did not finish within 10s", c.id)
	}
}

func (c *concCall) waitPanic(t *testing.T) string {
	t.Helper()
	select {
	case p := <-c.panicVal:
		return p
	case <-time.After(10 * time.Second):
		t.Fatalf("request %s did not panic within 10s", c.id)
	}
	return ""
}

// ---------------------------------------------------------------------------
// Synchronization helpers
// ---------------------------------------------------------------------------

func concWaitFor(t *testing.T, timeout time.Duration, cond func() bool, msg string) {
	t.Helper()
	deadline := time.Now().Add(timeout)
	for time.Now().Before(deadline) {
		if cond() {
			return
		}
		time.Sleep(time.Millisecond)
	}
	t.Fatalf("timed out waiting for %s", msg)
}

func concWaitOrderPrefix(t *testing.T, b *concBarrierHandler, want ...string) {
	t.Helper()
	concWaitFor(t, 10*time.Second, func() bool {
		got := b.orderSnapshot()
		if len(got) < len(want) {
			return false
		}
		for i := range want {
			if got[i] != want[i] {
				t.Fatalf("business entry order = %v, want prefix %v", got, want)
			}
		}
		return true
	}, fmt.Sprintf("business order prefix %v", want))
}

func concWaitExactOrder(t *testing.T, b *concBarrierHandler, want ...string) {
	t.Helper()
	concWaitFor(t, 10*time.Second, func() bool {
		got := b.orderSnapshot()
		if len(got) != len(want) {
			return false
		}
		for i := range want {
			if got[i] != want[i] {
				t.Fatalf("business entry order = %v, want exactly %v", got, want)
			}
		}
		return true
	}, fmt.Sprintf("business order exactly %v", want))
}

func concAssertNotEntered(t *testing.T, b *concBarrierHandler, id string, window time.Duration) {
	t.Helper()
	time.Sleep(window)
	if b.containsID(id) {
		t.Fatalf("request %s entered the business handler but must still be queued/blocked", id)
	}
}

func concQueueLen(rl *RateLimiter, key string) int {
	g := rl.concurrency
	g.mu.Lock()
	defer g.mu.Unlock()
	st := g.keys[key]
	if st == nil {
		return -1
	}
	return len(st.queue)
}

func concWaitQueueLen(t *testing.T, rl *RateLimiter, key string, want int) {
	t.Helper()
	concWaitFor(t, 5*time.Second, func() bool {
		return concQueueLen(rl, key) == want
	}, fmt.Sprintf("queue length for key %q == %d", key, want))
}

func concGateActive(rl *RateLimiter, key string) int {
	g := rl.concurrency
	g.mu.Lock()
	defer g.mu.Unlock()
	st := g.keys[key]
	if st == nil {
		return -1
	}
	return st.active
}

func concWaitGateEmpty(t *testing.T, rl *RateLimiter) {
	t.Helper()
	concWaitFor(t, 5*time.Second, func() bool {
		g := rl.concurrency
		g.mu.Lock()
		defer g.mu.Unlock()
		return len(g.keys) == 0
	}, "idle per-key gate state to be reclaimed")
}

func concCountingKeyFunc(key string, calls *atomic.Int32) KeyFunc {
	return func(r *http.Request) (string, error) {
		calls.Add(1)
		return key, nil
	}
}

func concConstKeyFunc(key string) KeyFunc {
	return func(r *http.Request) (string, error) {
		return key, nil
	}
}

// concJoinedKey is the key produced by WithKeyFuncs: it routes the KeyFunc
// through JoinKeys, which appends a ":" separator after the single component.
// White-box gate state and recorded Counter keys therefore use this form.
func concJoinedKey(key string) string { return key + ":" }

// ---------------------------------------------------------------------------
// Construction / configuration
// ---------------------------------------------------------------------------

func TestConcurrencyValidation(t *testing.T) {
	cases := []struct {
		name       string
		maxActive  int
		maxWaiting int
	}{
		{"zero active", 0, 0},
		{"negative active", -1, 2},
		{"negative waiting", 2, -1},
		{"both invalid", 0, -1},
	}
	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			defer func() {
				r := recover()
				if r == nil {
					t.Fatalf("NewRateLimiter(WithConcurrency(%d,%d)) did not panic", tc.maxActive, tc.maxWaiting)
				}
				if !strings.Contains(fmt.Sprint(r), "WithConcurrency") {
					t.Fatalf("panic %q does not identify WithConcurrency", r)
				}
			}()
			NewRateLimiter(10, time.Minute, WithConcurrency(tc.maxActive, tc.maxWaiting))
		})
	}

	// Boundary values that are valid must construct and configure the gate.
	rl := NewRateLimiter(10, time.Minute, WithConcurrency(1, 0), WithConcurrency(3, 7))
	if rl.concurrency == nil {
		t.Fatal("expected concurrency gate to be configured")
	}
	if rl.concurrency.maxActive != 3 || rl.concurrency.maxWaiting != 7 {
		t.Fatalf("gate config = (%d,%d), want (3,7) from the last option", rl.concurrency.maxActive, rl.concurrency.maxWaiting)
	}
}

func TestConcurrencyDisabledByDefault(t *testing.T) {
	rl := NewRateLimiter(10, time.Minute)
	if rl.concurrency != nil {
		t.Fatalf("gate must stay nil without WithConcurrency, got %+v", rl.concurrency)
	}
}

// ---------------------------------------------------------------------------
// Same-key FIFO, overflow, key-once, counter and write inspection
// ---------------------------------------------------------------------------

func TestConcurrencySameKeyFIFOAndQueueOverflow(t *testing.T) {
	counter := newConcRecordingCounter()
	var keyCalls atomic.Int32
	var rateLimitedCalls atomic.Int32

	rl := NewRateLimiter(1000, time.Hour,
		WithKeyFuncs(func(r *http.Request) (string, error) {
			keyCalls.Add(1)
			return r.Header.Get("X-Key"), nil
		}),
		WithLimitCounter(counter),
		WithConcurrency(1, 3),
		WithLimitHandler(func(w http.ResponseWriter, r *http.Request) {
			rateLimitedCalls.Add(1)
			http.Error(w, "must-not-happen-429", http.StatusTooManyRequests)
		}),
	)
	biz := newConcBarrierHandler()
	for _, id := range []string{"A", "B", "C", "D"} {
		biz.gateFor(id)
	}
	h := rl.Handler(biz)
	gk1 := concJoinedKey("k1")

	// A takes the single active slot and blocks inside the business handler.
	a := concStart(t, h, "A", "k1", nil)
	concWaitOrderPrefix(t, biz, "A")
	if got := biz.maxFor("k1"); got != 1 {
		t.Fatalf("k1 business concurrency while A active: max=%d, want 1", got)
	}

	// B, C, D fill the three waiting slots in arrival order.
	b := concStart(t, h, "B", "k1", nil)
	concWaitQueueLen(t, rl, gk1, 1)
	c := concStart(t, h, "C", "k1", nil)
	concWaitQueueLen(t, rl, gk1, 2)
	d := concStart(t, h, "D", "k1", nil)
	concWaitQueueLen(t, rl, gk1, 3)

	// E finds active + queue full -> immediate 503, no 429 callback.
	e := concStart(t, h, "E", "k1", nil)
	e.waitDone(t)
	if codes := e.w.recordedCodes(); len(codes) != 1 || codes[0] != http.StatusServiceUnavailable {
		t.Fatalf("overflow E codes = %v, want exactly [503]", codes)
	}
	if body := e.w.Body.String(); !strings.Contains(body, "Service Unavailable") {
		t.Fatalf("overflow E body = %q, want Service Unavailable", body)
	}
	if rateLimitedCalls.Load() != 0 {
		t.Fatalf("429 callback invoked %d times for queue-full rejection", rateLimitedCalls.Load())
	}
	if got := keyCalls.Load(); got != 5 {
		t.Fatalf("KeyFunc calls = %d, want exactly 5 (A..E once each)", got)
	}

	// While queued, B/C/D must have done no counter work and written nothing,
	// including no rate-limit headers.
	if n := counter.incrementCount(); n != 1 {
		t.Fatalf("Counter IncrementBy calls while only A admitted = %d, want 1", n)
	}
	if counter.getCallCount() != 1 {
		t.Fatalf("Counter Get calls while only A admitted = %d, want 1", counter.getCallCount())
	}
	for _, call := range []*concCall{b, c, d} {
		if !call.w.noResponseWritten() {
			t.Fatalf("queued %s wrote a response: codes=%v", call.id, call.w.recordedCodes())
		}
		if hdr := call.w.Header().Get("X-RateLimit-Limit"); hdr != "" {
			t.Fatalf("queued %s wrote rate-limit header X-RateLimit-Limit=%q", call.id, hdr)
		}
	}

	// Release A: B must be handed the slot next (strict FIFO).
	biz.release("A")
	a.waitDone(t)
	if codes := a.w.recordedCodes(); len(codes) != 1 || codes[0] != 200 {
		t.Fatalf("A codes = %v, want [200]", codes)
	}
	if a.w.Body.String() != "ok-A" {
		t.Fatalf("A body = %q, want ok-A", a.w.Body.String())
	}
	if rem := a.w.Header().Get("X-RateLimit-Remaining"); rem != "999" {
		t.Fatalf("A X-RateLimit-Remaining = %q, want 999 (limit 1000, increment 1)", rem)
	}
	concWaitOrderPrefix(t, biz, "A", "B")

	biz.release("B")
	b.waitDone(t)
	if codes := b.w.recordedCodes(); len(codes) != 1 || codes[0] != 200 {
		t.Fatalf("B codes = %v, want [200]", codes)
	}
	concWaitOrderPrefix(t, biz, "A", "B", "C")

	biz.release("C")
	c.waitDone(t)
	concWaitOrderPrefix(t, biz, "A", "B", "C", "D")

	biz.release("D")
	d.waitDone(t)

	concWaitExactOrder(t, biz, "A", "B", "C", "D")
	for _, call := range []*concCall{b, c, d} {
		if codes := call.w.recordedCodes(); len(codes) != 1 || codes[0] != 200 {
			t.Fatalf("%s codes = %v, want [200]", call.id, codes)
		}
		if call.w.Body.String() != "ok-"+call.id {
			t.Fatalf("%s body = %q", call.id, call.w.Body.String())
		}
	}

	if got := biz.maxFor("k1"); got != 1 {
		t.Fatalf("actual same-key business concurrency max = %d, want 1", got)
	}
	if got := keyCalls.Load(); got != 5 {
		t.Fatalf("KeyFunc calls after drain = %d, want 5", got)
	}

	incs := counter.incrementCalls()
	if len(incs) != 4 {
		t.Fatalf("Counter IncrementBy calls = %d, want 4 (A..D; E rejected)", len(incs))
	}
	for i, call := range incs {
		if call.key != gk1 || call.amount != 1 {
			t.Fatalf("increment #%d = %+v, want key %q amount 1", i, call, gk1)
		}
	}
	if counter.getCallCount() != 4 {
		t.Fatalf("Counter Get calls = %d, want 4", counter.getCallCount())
	}
	if rateLimitedCalls.Load() != 0 {
		t.Fatalf("429 callback calls = %d, want 0", rateLimitedCalls.Load())
	}
	concWaitGateEmpty(t, rl)
}

func TestConcurrencyZeroWaitingRejectsImmediately(t *testing.T) {
	counter := newConcRecordingCounter()
	var rateCalls atomic.Int32
	keyCalls := atomic.Int32{}

	rl := NewRateLimiter(1000, time.Hour,
		WithKeyFuncs(concCountingKeyFunc("k", &keyCalls)),
		WithLimitCounter(counter),
		WithConcurrency(1, 0),
		WithLimitHandler(func(w http.ResponseWriter, r *http.Request) {
			rateCalls.Add(1)
			http.Error(w, "429", http.StatusTooManyRequests)
		}),
	)
	biz := newConcBarrierHandler()
	biz.gateFor("A")
	h := rl.Handler(biz)
	gk := concJoinedKey("k")

	a := concStart(t, h, "A", "k", nil)
	concWaitOrderPrefix(t, biz, "A")

	b := concStart(t, h, "B", "k", nil)
	b.waitDone(t)
	if codes := b.w.recordedCodes(); len(codes) != 1 || codes[0] != 503 {
		t.Fatalf("B with maxWaiting=0 codes = %v, want [503]", codes)
	}
	if rateCalls.Load() != 0 {
		t.Fatalf("429 callback must not run for 503 overflow, got %d", rateCalls.Load())
	}
	if concQueueLen(rl, gk) != 0 {
		t.Fatalf("maxWaiting=0 must not enqueue waiters, queue len=%d", concQueueLen(rl, gk))
	}
	if counter.incrementCount() != 1 {
		t.Fatalf("only A may touch the counter, increments=%d", counter.incrementCount())
	}

	biz.release("A")
	a.waitDone(t)

	c := concStart(t, h, "C", "k", nil)
	concWaitOrderPrefix(t, biz, "A", "C")
	biz.release("C")
	c.waitDone(t)
	if codes := c.w.recordedCodes(); len(codes) != 1 || codes[0] != 200 {
		t.Fatalf("C after A release codes = %v, want [200]", codes)
	}
	concWaitGateEmpty(t, rl)
}

// ---------------------------------------------------------------------------
// Different keys are independent
// ---------------------------------------------------------------------------

func TestConcurrencyOtherKeyUnaffected(t *testing.T) {
	counter := newConcRecordingCounter()
	var keyCalls atomic.Int32

	rl := NewRateLimiter(1000, time.Hour,
		WithKeyFuncs(func(r *http.Request) (string, error) {
			keyCalls.Add(1)
			return r.Header.Get("X-Key"), nil
		}),
		WithLimitCounter(counter),
		WithConcurrency(1, 0),
	)
	biz := newConcBarrierHandler()
	biz.gateFor("A") // key k1
	biz.gateFor("K") // key k2
	h := rl.Handler(biz)
	gk1 := concJoinedKey("k1")
	gk2 := concJoinedKey("k2")

	a := concStart(t, h, "A", "k1", nil)
	concWaitOrderPrefix(t, biz, "A")
	if got := concGateActive(rl, gk1); got != 1 {
		t.Fatalf("k1 active = %d, want 1", got)
	}

	// k2 has its own slot and must start immediately even though k1 is busy.
	k := concStart(t, h, "K", "k2", nil)
	concWaitOrderPrefix(t, biz, "A", "K")
	if got := biz.maxFor("k1"); got != 1 {
		t.Fatalf("k1 max concurrency = %d, want 1", got)
	}
	if got := biz.maxFor("k2"); got != 1 {
		t.Fatalf("k2 max concurrency = %d, want 1", got)
	}
	if got := biz.maxTotalSeen(); got != 2 {
		t.Fatalf("global business concurrency max = %d, want 2 (one per key)", got)
	}
	if got := concGateActive(rl, gk2); got != 1 {
		t.Fatalf("k2 active = %d, want 1", got)
	}

	biz.release("A")
	a.waitDone(t)
	biz.release("K")
	k.waitDone(t)

	concWaitExactOrder(t, biz, "A", "K")
	for _, call := range []*concCall{a, k} {
		if codes := call.w.recordedCodes(); len(codes) != 1 || codes[0] != 200 {
			t.Fatalf("%s codes = %v, want [200]", call.id, codes)
		}
	}
	incs := counter.incrementCalls()
	if len(incs) != 2 {
		t.Fatalf("counter increments = %d, want 2 (one per key)", len(incs))
	}
	keys := map[string]bool{}
	for _, call := range incs {
		keys[call.key] = true
	}
	if !keys[gk1] || !keys[gk2] {
		t.Fatalf("increment keys = %v, want %q and %q", keys, gk1, gk2)
	}
	if got := keyCalls.Load(); got != 2 {
		t.Fatalf("KeyFunc calls = %d, want 2", got)
	}
	concWaitGateEmpty(t, rl)
}

// ---------------------------------------------------------------------------
// Cancellation of head and middle waiters
// ---------------------------------------------------------------------------

func TestConcurrencyCancelQueuedHeadAndMiddle(t *testing.T) {
	counter := newConcRecordingCounter()
	var keyCalls atomic.Int32
	var rateCalls, errCalls atomic.Int32

	rl := NewRateLimiter(1000, time.Hour,
		WithKeyFuncs(concCountingKeyFunc("k", &keyCalls)),
		WithLimitCounter(counter),
		WithConcurrency(1, 5),
		WithLimitHandler(func(w http.ResponseWriter, r *http.Request) {
			rateCalls.Add(1)
			http.Error(w, "429", http.StatusTooManyRequests)
		}),
		WithErrorHandler(func(w http.ResponseWriter, r *http.Request, err error) {
			errCalls.Add(1)
			http.Error(w, "error", http.StatusPreconditionRequired)
		}),
	)
	biz := newConcBarrierHandler()
	for _, id := range []string{"A", "B", "C", "D"} {
		biz.gateFor(id)
	}
	h := rl.Handler(biz)
	gk := concJoinedKey("k")

	a := concStart(t, h, "A", "k", nil)
	concWaitOrderPrefix(t, biz, "A")

	b := concStart(t, h, "B", "k", nil) // head waiter
	concWaitQueueLen(t, rl, gk, 1)
	c := concStart(t, h, "C", "k", nil) // middle waiter
	concWaitQueueLen(t, rl, gk, 2)
	d := concStart(t, h, "D", "k", nil) // tail waiter
	concWaitQueueLen(t, rl, gk, 3)

	// Cancel the head waiter.
	b.cancel()
	b.waitDone(t)
	if !b.w.noResponseWritten() {
		t.Fatalf("canceled head B wrote a response: codes=%v body=%q", b.w.recordedCodes(), b.w.Body.String())
	}
	if rateCalls.Load() != 0 || errCalls.Load() != 0 {
		t.Fatalf("callbacks after head cancel: 429=%d error=%d, want 0/0", rateCalls.Load(), errCalls.Load())
	}
	concWaitQueueLen(t, rl, gk, 2)

	// Cancel a middle waiter.
	c.cancel()
	c.waitDone(t)
	if !c.w.noResponseWritten() {
		t.Fatalf("canceled middle C wrote a response: codes=%v", c.w.recordedCodes())
	}
	concWaitQueueLen(t, rl, gk, 1)

	// Release the active A: the surviving tail D must be promoted, proving
	// canceled waiters were removed and FIFO among survivors holds.
	biz.release("A")
	a.waitDone(t)
	concWaitOrderPrefix(t, biz, "A", "D")

	biz.release("D")
	d.waitDone(t)
	if codes := d.w.recordedCodes(); len(codes) != 1 || codes[0] != 200 {
		t.Fatalf("D codes = %v, want [200]", codes)
	}
	concWaitExactOrder(t, biz, "A", "D")

	if got := keyCalls.Load(); got != 4 {
		t.Fatalf("KeyFunc calls = %d, want 4 (A..D once)", got)
	}
	if n := counter.incrementCount(); n != 2 {
		t.Fatalf("Counter increments = %d, want 2 (only A and D; canceled B/C consume no quota)", n)
	}
	if n := counter.getCallCount(); n != 2 {
		t.Fatalf("Counter Get calls = %d, want 2", n)
	}
	concWaitGateEmpty(t, rl)
}

// ---------------------------------------------------------------------------
// Grant / cancel interleaving
// ---------------------------------------------------------------------------

// TestConcurrencyGateGrantCancelRace stress-drives the coordinator directly:
// an active slot is released at the same instant a queued waiter's context is
// canceled. The gate mutex serializes the two decisions; after every
// iteration the accounting must be balanced and the key state reclaimed.
func TestConcurrencyGateGrantCancelRace(t *testing.T) {
	for iter := 0; iter < 200; iter++ {
		g := newConcurrencyGate(1, 4)

		slotA, outcome := g.acquire("k", context.Background())
		if outcome != concurrencyAdmitted || slotA == nil {
			t.Fatalf("iter %d: initial acquire outcome=%v slot=%v", iter, outcome, slotA)
		}

		ctx, cancel := context.WithCancel(context.Background())
		type raceResult struct {
			slot    *concurrencySlot
			outcome concurrencyOutcome
		}
		resCh := make(chan raceResult, 1)
		go func() {
			s, o := g.acquire("k", ctx)
			resCh <- raceResult{s, o}
		}()

		concWaitFor(t, 2*time.Second, func() bool {
			g.mu.Lock()
			defer g.mu.Unlock()
			st := g.keys["k"]
			return st != nil && len(st.queue) == 1
		}, fmt.Sprintf("iter %d waiter queued", iter))

		// Interleave the release of A's slot with the waiter's cancellation.
		go slotA.release()
		cancel()

		res := <-resCh
		switch res.outcome {
		case concurrencyAdmitted:
			if res.slot == nil {
				t.Fatalf("iter %d: admitted without slot", iter)
			}
			// The waiting goroutine won the grant branch and owns the slot.
			res.slot.release()
		case concurrencyCanceled:
			// Either cancellation removed the waiter, or cancelWaiter released
			// the granted slot on this path; nothing else to release.
		case concurrencyFull:
			t.Fatalf("iter %d: unexpected full outcome in race", iter)
		}
		cancel() // idempotent

		concWaitFor(t, 2*time.Second, func() bool {
			g.mu.Lock()
			defer g.mu.Unlock()
			return len(g.keys) == 0
		}, fmt.Sprintf("iter %d gate drained/reclaimed", iter))
	}
}

// TestConcurrencyHTTPCancelGrantInterleaving exercises the same race through
// the full HTTP chain with real request goroutines and recorders. In each
// iteration the queued W ends either canceled (no write, no counter use) or
// admitted (200, one extra counter increment); both are valid deterministic
// resolutions of the lock-serialized race, and the gate must always drain.
func TestConcurrencyHTTPCancelGrantInterleaving(t *testing.T) {
	for iter := 0; iter < 60; iter++ {
		counter := newConcRecordingCounter()
		var keyCalls atomic.Int32
		biz := newConcBarrierHandler()
		biz.gateFor("A") // A blocks until the test releases it
		biz.gateFor("W") // W's barrier is pre-opened so a granted W finishes
		biz.release("W")

		rl := NewRateLimiter(1000, time.Hour,
			WithKeyFuncs(concCountingKeyFunc("k", &keyCalls)),
			WithLimitCounter(counter),
			WithConcurrency(1, 2),
		)
		h := rl.Handler(biz)
		gk := concJoinedKey("k")

		a := concStart(t, h, "A", "k", nil)
		concWaitOrderPrefix(t, biz, "A")

		w := concStart(t, h, "W", "k", nil)
		concWaitQueueLen(t, rl, gk, 1)

		go biz.release("A")
		w.cancel()

		w.waitDone(t)
		a.waitDone(t)

		if codes := a.w.recordedCodes(); len(codes) != 1 || codes[0] != 200 {
			t.Fatalf("iter %d A codes = %v, want [200]", iter, codes)
		}

		wCodes := w.w.recordedCodes()
		switch {
		case len(wCodes) == 0:
			if biz.containsID("W") {
				t.Fatalf("iter %d: W has no response writes but entered business", iter)
			}
			if got := counter.incrementCount(); got != 1 {
				t.Fatalf("iter %d: canceled W consumed quota, increments=%d want 1", iter, got)
			}
		case len(wCodes) == 1 && wCodes[0] == 200:
			if !biz.containsID("W") {
				t.Fatalf("iter %d: W wrote 200 but never entered business", iter)
			}
			if got := counter.incrementCount(); got != 2 {
				t.Fatalf("iter %d: granted W increments=%d want 2", iter, got)
			}
		default:
			t.Fatalf("iter %d: unexpected W codes %v", iter, wCodes)
		}

		if got := keyCalls.Load(); got != 2 {
			t.Fatalf("iter %d KeyFunc calls=%d want 2", iter, got)
		}
		concWaitGateEmpty(t, rl)
	}
}

// ---------------------------------------------------------------------------
// Handoff after 429 (weighted rejection) and after Counter errors
// ---------------------------------------------------------------------------

func TestConcurrencyHandoffAfterRateLimited(t *testing.T) {
	counter := newConcRecordingCounter()
	var limitCalls atomic.Int32

	// Limit 2 with weight 1 per request: A consumes one (count=1). B carries
	// increment 2 -> 1+2 > 2 and is 429'd without incrementing. C carries
	// increment 1 -> 1+1 <= 2 and is admitted, proving the rejected B returned
	// its slot and the queue advanced.
	rl := NewRateLimiter(2, time.Hour,
		WithKeyFuncs(concConstKeyFunc("k")),
		WithLimitCounter(counter),
		WithConcurrency(1, 4),
		WithLimitHandler(func(w http.ResponseWriter, r *http.Request) {
			limitCalls.Add(1)
			http.Error(w, "slow-down", http.StatusTooManyRequests)
		}),
	)
	biz := newConcBarrierHandler()
	for _, id := range []string{"A", "B", "C"} {
		biz.gateFor(id)
	}
	h := rl.Handler(biz)
	gk := concJoinedKey("k")

	a := concStart(t, h, "A", "k", nil)
	concWaitOrderPrefix(t, biz, "A")

	b := concStart(t, h, "B", "k", func(ctx context.Context) context.Context {
		return WithIncrement(ctx, 2)
	})
	// Barrier on B's enqueue before starting C so B is definitively the head
	// waiter (goroutine launch order alone does not guarantee gate arrival).
	concWaitQueueLen(t, rl, gk, 1)
	c := concStart(t, h, "C", "k", nil)
	concWaitQueueLen(t, rl, gk, 2)

	biz.release("A")
	a.waitDone(t)

	// B goes through the weighted check and is rejected with 429.
	b.waitDone(t)
	if codes := b.w.recordedCodes(); len(codes) != 1 || codes[0] != 429 {
		t.Fatalf("B codes = %v, want [429]", codes)
	}
	if limitCalls.Load() != 1 {
		t.Fatalf("limit callback calls = %d, want 1", limitCalls.Load())
	}
	if rem := b.w.Header().Get("X-RateLimit-Remaining"); rem != "1" {
		t.Fatalf("B remaining header = %q, want 1", rem)
	}
	if inc := b.w.Header().Get("X-RateLimit-Increment"); inc != "2" {
		t.Fatalf("B increment header = %q, want 2", inc)
	}
	if !strings.Contains(b.w.Body.String(), "slow-down") {
		t.Fatalf("B body = %q, want custom 429 body", b.w.Body.String())
	}
	concAssertNotEntered(t, biz, "B", 150*time.Millisecond)

	// B's slot release hands the queue to C, which passes and runs business.
	concWaitOrderPrefix(t, biz, "A", "C")
	biz.release("C")
	c.waitDone(t)
	if codes := c.w.recordedCodes(); len(codes) != 1 || codes[0] != 200 {
		t.Fatalf("C codes = %v, want [200]", codes)
	}

	concWaitExactOrder(t, biz, "A", "C")
	incs := counter.incrementCalls()
	if len(incs) != 2 {
		t.Fatalf("IncrementBy calls = %d, want 2 (A and C; B rejected)", len(incs))
	}
	if incs[0].amount != 1 || incs[1].amount != 1 {
		t.Fatalf("increment amounts = [%d,%d], want [1,1]", incs[0].amount, incs[1].amount)
	}
	if counter.getCallCount() != 3 {
		t.Fatalf("Get calls = %d, want 3 (A, B, C each evaluated)", counter.getCallCount())
	}
	concWaitGateEmpty(t, rl)
}

func TestConcurrencyHandoffAfterCounterError(t *testing.T) {
	counter := newConcRecordingCounter()
	counter.failNextIncrement(1)         // the first IncrementBy (A) fails
	holdA := counter.holdNextIncrement() // and blocks inside the Counter call

	var errCalls, limitCalls atomic.Int32
	var errSeen atomic.Pointer[string]

	rl := NewRateLimiter(1000, time.Hour,
		WithKeyFuncs(concConstKeyFunc("k")),
		WithLimitCounter(counter),
		WithConcurrency(1, 4),
		WithErrorHandler(func(w http.ResponseWriter, r *http.Request, err error) {
			errCalls.Add(1)
			msg := err.Error()
			errSeen.Store(&msg)
			http.Error(w, "counter-broken: "+msg, http.StatusInternalServerError)
		}),
		WithLimitHandler(func(w http.ResponseWriter, r *http.Request) {
			limitCalls.Add(1)
			http.Error(w, "rate-callback-after-error", http.StatusTooManyRequests)
		}),
	)
	biz := newConcBarrierHandler()
	biz.gateFor("B") // A never reaches business: its Counter call fails first
	h := rl.Handler(biz)
	gk := concJoinedKey("k")

	a := concStart(t, h, "A", "k", nil)
	// A is parked inside IncrementBy (the call is recorded before blocking),
	// still holding its active slot.
	concWaitFor(t, 5*time.Second, func() bool { return counter.incrementCount() == 1 }, "A counter increment in flight")
	if got := concGateActive(rl, gk); got != 1 {
		t.Fatalf("A active while counter call in flight = %d, want 1", got)
	}

	b := concStart(t, h, "B", "k", nil)
	concWaitQueueLen(t, rl, gk, 1)

	// Release the stuck Counter call: it now returns the injected error.
	close(holdA)
	a.waitDone(t)

	// A's Counter fails: the error callback writes 500 first; RespondOnLimit
	// then also invokes the 429 callback (existing chain behavior). The slot
	// must still be returned.
	if errCalls.Load() != 1 {
		t.Fatalf("error callback calls = %d, want 1", errCalls.Load())
	}
	if limitCalls.Load() != 1 {
		t.Fatalf("rate-limit callback calls = %d, want 1 (RespondOnLimit always calls it on onLimit=true)", limitCalls.Load())
	}
	if msg := errSeen.Load(); msg == nil || !strings.Contains(*msg, "counter backend failure") {
		t.Fatalf("recorded error = %v, want counter failure", msg)
	}
	codesA := a.w.recordedCodes()
	if len(codesA) < 1 || codesA[0] != http.StatusInternalServerError {
		t.Fatalf("A write codes = %v, want first [500 ...]", codesA)
	}
	if a.w.Code != http.StatusInternalServerError {
		t.Fatalf("A effective recorder code = %d, want 500", a.w.Code)
	}
	if !strings.Contains(a.w.Body.String(), "counter-broken") {
		t.Fatalf("A body = %q, want error response body", a.w.Body.String())
	}

	// The failed A released the slot; B is handed over, the counter now
	// succeeds, and B runs the business handler.
	concWaitOrderPrefix(t, biz, "B")
	biz.release("B")
	b.waitDone(t)
	if codes := b.w.recordedCodes(); len(codes) != 1 || codes[0] != 200 {
		t.Fatalf("B codes = %v, want [200]", codes)
	}
	if got := counter.storedCount(gk); got != 1 {
		t.Fatalf("counter stored count for %q = %d, want 1 (only B's increment persisted)", gk, got)
	}
	if n := counter.incrementCount(); n != 2 {
		t.Fatalf("IncrementBy calls = %d, want 2 (one failed + one success)", n)
	}
	concWaitExactOrder(t, biz, "B")
	concWaitGateEmpty(t, rl)
}

// ---------------------------------------------------------------------------
// Cancellation while the business handler is still running
// ---------------------------------------------------------------------------

func TestConcurrencyCancelWhileBusinessRunningKeepsSlot(t *testing.T) {
	rl := NewRateLimiter(1000, time.Hour,
		WithKeyFuncs(concConstKeyFunc("k")),
		WithConcurrency(1, 2),
	)
	biz := newConcBarrierHandler()
	biz.gateFor("A")
	biz.gateFor("B")
	h := rl.Handler(biz)
	gk := concJoinedKey("k")

	a := concStart(t, h, "A", "k", nil)
	concWaitOrderPrefix(t, biz, "A")

	// Client goes away while A's (slow) business handler is still blocked.
	a.cancel()

	// A still occupies the active slot, so B must queue rather than enter.
	b := concStart(t, h, "B", "k", nil)
	concWaitQueueLen(t, rl, gk, 1)
	concAssertNotEntered(t, biz, "B", 250*time.Millisecond)
	if got := concGateActive(rl, gk); got != 1 {
		t.Fatalf("active slots while A running after cancel = %d, want 1", got)
	}
	if got := biz.activeFor("k"); got != 1 {
		t.Fatalf("business active for k = %d, want 1 (A still running)", got)
	}

	// Only when A's handler actually returns does the slot free and B proceed.
	biz.release("A")
	a.waitDone(t)
	if codes := a.w.recordedCodes(); len(codes) != 1 || codes[0] != 200 {
		t.Fatalf("A codes = %v, want [200] (business completes and writes despite cancel)", codes)
	}

	concWaitOrderPrefix(t, biz, "A", "B")
	biz.release("B")
	b.waitDone(t)
	if codes := b.w.recordedCodes(); len(codes) != 1 || codes[0] != 200 {
		t.Fatalf("B codes = %v, want [200]", codes)
	}
	concWaitExactOrder(t, biz, "A", "B")
	concWaitGateEmpty(t, rl)
}

// ---------------------------------------------------------------------------
// Panic cleanup and propagation
// ---------------------------------------------------------------------------

func TestConcurrencyPanicReleasesSlotAndPumpsQueue(t *testing.T) {
	rl := NewRateLimiter(1000, time.Hour,
		WithKeyFuncs(concConstKeyFunc("k")),
		WithConcurrency(1, 2),
	)
	biz := newConcBarrierHandler()
	biz.gateFor("A")
	biz.gateFor("B")
	biz.gateFor("C")
	biz.panicOnID("A", "conc-business-boom")
	h := rl.Handler(biz)
	gk := concJoinedKey("k")

	a := concStart(t, h, "A", "k", nil)
	concWaitOrderPrefix(t, biz, "A")

	b := concStart(t, h, "B", "k", nil)
	concWaitQueueLen(t, rl, gk, 1)

	// Unblock A's business; it panics. The middleware must not recover it but
	// must run the slot-release defer during unwinding.
	biz.release("A")
	if p := a.waitPanic(t); p != "conc-business-boom" {
		t.Fatalf("A panic value = %q, want conc-business-boom", p)
	}
	a.waitDone(t)

	// The released slot pumps the waiting B.
	concWaitOrderPrefix(t, biz, "A", "B")
	biz.release("B")
	b.waitDone(t)
	if codes := b.w.recordedCodes(); len(codes) != 1 || codes[0] != 200 {
		t.Fatalf("B codes after A panic = %v, want [200]", codes)
	}

	// A later request on the same key is admitted normally.
	c := concStart(t, h, "C", "k", nil)
	concWaitOrderPrefix(t, biz, "A", "B", "C")
	biz.release("C")
	c.waitDone(t)
	if codes := c.w.recordedCodes(); len(codes) != 1 || codes[0] != 200 {
		t.Fatalf("C codes = %v, want [200]", codes)
	}
	concWaitExactOrder(t, biz, "A", "B", "C")
	concWaitGateEmpty(t, rl)
}

// TestConcurrencyPanicPropagatesToCaller proves the gate never swallows a
// business panic: a direct ServeHTTP call recovers the original panic value,
// and the slot was released so the next request is admitted.
func TestConcurrencyPanicPropagatesToCaller(t *testing.T) {
	rl := NewRateLimiter(1000, time.Hour,
		WithKeyFuncs(concConstKeyFunc("k")),
		WithConcurrency(1, 0),
	)
	panicH := rl.Handler(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		panic("direct-conc-panic")
	}))

	req := httptest.NewRequest(http.MethodGet, "/", nil)
	w := newConcTrackedWriter()
	var recovered any
	func() {
		defer func() { recovered = recover() }()
		panicH.ServeHTTP(w, req)
	}()
	if recovered != "direct-conc-panic" {
		t.Fatalf("panic did not propagate through Handler: recovered=%v", recovered)
	}
	if !w.noResponseWritten() {
		t.Fatalf("panicking handler must not have written a response: codes=%v", w.recordedCodes())
	}
	concWaitGateEmpty(t, rl)

	// The panic's deferred release freed the only slot; a normal next request
	// goes through the full chain and succeeds.
	okH := rl.Handler(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.WriteHeader(http.StatusOK)
		_, _ = w.Write([]byte("after-panic"))
	}))
	w2 := newConcTrackedWriter()
	req2 := httptest.NewRequest(http.MethodGet, "/", nil)
	okH.ServeHTTP(w2, req2)
	if codes := w2.recordedCodes(); len(codes) != 1 || codes[0] != 200 {
		t.Fatalf("request after panic codes = %v, want [200]", codes)
	}
	if w2.Body.String() != "after-panic" {
		t.Fatalf("body = %q", w2.Body.String())
	}
	concWaitGateEmpty(t, rl)
}

// ---------------------------------------------------------------------------
// Multiple Handlers from one limiter share the gate
// ---------------------------------------------------------------------------

func TestConcurrencyHandlersShareGate(t *testing.T) {
	var keyCalls atomic.Int32
	rl := NewRateLimiter(1000, time.Hour,
		WithKeyFuncs(concCountingKeyFunc("shared-key", &keyCalls)),
		WithConcurrency(1, 1),
	)
	biz := newConcBarrierHandler()
	biz.gateFor("A")
	biz.gateFor("B")

	h1 := rl.Handler(biz)
	h2 := rl.Handler(biz)
	gk := concJoinedKey("shared-key")

	a := concStart(t, h1, "A", "shared-key", nil)
	concWaitOrderPrefix(t, biz, "A")

	b := concStart(t, h2, "B", "shared-key", nil)
	concWaitQueueLen(t, rl, gk, 1)

	biz.release("A")
	a.waitDone(t)
	concWaitOrderPrefix(t, biz, "A", "B")

	biz.release("B")
	b.waitDone(t)
	concWaitExactOrder(t, biz, "A", "B")
	if got := keyCalls.Load(); got != 2 {
		t.Fatalf("KeyFunc calls = %d, want 2 (one per request)", got)
	}
	concWaitGateEmpty(t, rl)
}

// ---------------------------------------------------------------------------
// Direct OnLimit / RespondOnLimit / Status stay count-only and slot-free
// ---------------------------------------------------------------------------

func TestConcurrencyDirectCallsBypassGate(t *testing.T) {
	counter := newConcRecordingCounter()
	rl := NewRateLimiter(2, time.Hour,
		WithLimitCounter(counter),
		WithConcurrency(1, 0),
	)

	// OnLimit drives the original weighted count rules directly.
	w1 := newConcTrackedWriter()
	r1 := httptest.NewRequest(http.MethodGet, "/", nil)
	if rl.OnLimit(w1, r1, "direct") {
		t.Fatal("OnLimit #1 with limit 2 should pass")
	}
	w2 := newConcTrackedWriter()
	r2 := httptest.NewRequest(http.MethodGet, "/", nil)
	if rl.OnLimit(w2, r2, "direct") {
		t.Fatal("OnLimit #2 with limit 2 should pass")
	}
	w3 := newConcTrackedWriter()
	r3 := httptest.NewRequest(http.MethodGet, "/", nil)
	if !rl.OnLimit(w3, r3, "direct") {
		t.Fatal("OnLimit #3 should be rate limited")
	}

	// RespondOnLimit performs the original 429 response path; neither call
	// creates admission state or needs a slot.
	w4 := newConcTrackedWriter()
	r4 := httptest.NewRequest(http.MethodGet, "/", nil)
	if !rl.RespondOnLimit(w4, r4, "direct") {
		t.Fatal("RespondOnLimit #4 should report limited")
	}
	if codes := w4.recordedCodes(); len(codes) != 1 || codes[0] != 429 {
		t.Fatalf("RespondOnLimit codes = %v, want [429]", codes)
	}

	// Status reads the same count math: the two admitted OnLimit calls stored
	// 2 increments; the third was rejected before IncrementBy, so rate == 2.
	if ok, rate, err := rl.Status("direct"); err != nil || !ok || rate != 2 {
		t.Fatalf("Status = (%v, %v, %v), want (true, 2, nil)", ok, rate, err)
	}
	if rl.concurrency == nil || len(rl.concurrency.keys) != 0 {
		t.Fatalf("direct count calls must not create gate state, gate=%+v", rl.concurrency)
	}
	if n := counter.incrementCount(); n != 2 {
		t.Fatalf("counter increments = %d, want 2", n)
	}
}

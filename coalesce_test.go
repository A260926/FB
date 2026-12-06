package melody

import (
	"context"
	"errors"
	"fmt"
	"net"
	"net/http"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/gorilla/websocket"
	"github.com/stretchr/testify/assert"
)

// ---------------------------------------------------------------------------
// Pure queue tests: merge interval, barriers, capacity accounting, copies and
// in-flight immutability.
// ---------------------------------------------------------------------------

func qText(s string) envelope {
	return envelope{t: websocket.TextMessage, msg: []byte(s)}
}

func drainQueue(q *writeQueue) []string {
	var got []string
	for {
		e, ok := q.pop()
		if !ok {
			return got
		}
		got = append(got, string(e.env.msg))
	}
}

// The headline ordering rule from the task:
//
//	A1(key=A), A2(key=A), command C (ordinary), A3(key=A)
//	must come out as A2, C, A3 — the two A values before C must never be
//	collapsed across the C barrier.
func TestWriteQueueBarrierSplitsInterval(t *testing.T) {
	q := newWriteQueue(64)

	replaced, err := q.enqueueKeyed("device:A", qText("A1"))
	assert.NoError(t, err)
	assert.False(t, replaced)

	replaced, err = q.enqueueKeyed("device:A", qText("A2"))
	assert.NoError(t, err)
	assert.True(t, replaced, "same-key waiting entry must be replaced in place")
	assert.Equal(t, 1, q.len(), "replacement must not add a queue slot")

	assert.NoError(t, q.enqueueBarrier(qText("C"))) // ordinary command = barrier

	replaced, err = q.enqueueKeyed("device:A", qText("A3"))
	assert.NoError(t, err)
	assert.False(t, replaced, "after a barrier the key starts a new interval")

	assert.Equal(t, []string{"A2", "C", "A3"}, drainQueue(q))
}

func TestWriteQueueMultipleKeysAndOrder(t *testing.T) {
	q := newWriteQueue(64)

	_, err := q.enqueueKeyed("a", qText("a1"))
	assert.NoError(t, err)
	_, err = q.enqueueKeyed("b", qText("b1"))
	assert.NoError(t, err)
	_, err = q.enqueueKeyed("a", qText("a2")) // replaces a1 at its original position
	assert.NoError(t, err)

	assert.Equal(t, 2, q.len())
	assert.Equal(t, []string{"a2", "b1"}, drainQueue(q))
}

func TestWriteQueueCapacityCountsWaitingEntries(t *testing.T) {
	q := newWriteQueue(2)

	_, err := q.enqueueKeyed("a", qText("a1"))
	assert.NoError(t, err)
	_, err = q.enqueueKeyed("b", qText("b1"))
	assert.NoError(t, err)
	assert.Equal(t, 2, q.len())

	// A brand-new keyed entry into a full queue is rejected, exactly like a
	// first ordinary enqueue.
	_, err = q.enqueueKeyed("c", qText("c1"))
	assert.ErrorIs(t, err, ErrMessageBufferFull)

	// Replacing an existing keyed entry takes no extra slot and still works
	// when the queue is full.
	replaced, err := q.enqueueKeyed("a", qText("a2-payload"))
	assert.NoError(t, err)
	assert.True(t, replaced)
	assert.Equal(t, 2, q.len())

	// Ordinary barriers are subject to the same capacity.
	err = q.enqueueBarrier(qText("barrier"))
	assert.ErrorIs(t, err, ErrMessageBufferFull)

	// Close/control frames bypass capacity and can never be dropped.
	q.enqueueClose(envelope{t: websocket.CloseMessage, msg: []byte("bye")})
	assert.Equal(t, 3, q.len())

	assert.Equal(t, []string{"a2-payload", "b1", "bye"}, drainQueue(q))
}

func TestWriteQueuePoppedEntryIsImmutable(t *testing.T) {
	q := newWriteQueue(8)

	_, err := q.enqueueKeyed("k", qText("first"))
	assert.NoError(t, err)

	first, ok := q.pop()
	assert.True(t, ok)

	// The popped entry left the index; a later same-key enqueue is a fresh
	// entry rather than a mutation of the in-flight one.
	replaced, err := q.enqueueKeyed("k", qText("second"))
	assert.NoError(t, err)
	assert.False(t, replaced)

	assert.Equal(t, "first", string(first.env.msg), "popped/in-flight payload must stay unchanged")

	second, ok := q.pop()
	assert.True(t, ok)
	assert.Equal(t, "second", string(second.env.msg))
}

// Even an empty key must not leave the index pointing at a popped entry,
// otherwise a later same-key enqueue could replace a dead/in-flight entry and
// lose the new message.
func TestWriteQueueEmptyKeyPopUnindexes(t *testing.T) {
	q := newWriteQueue(8)

	_, err := q.enqueueKeyed("", qText("first"))
	assert.NoError(t, err)

	first, ok := q.pop()
	assert.True(t, ok)
	assert.Equal(t, "first", string(first.env.msg))

	replaced, err := q.enqueueKeyed("", qText("second"))
	assert.NoError(t, err)
	assert.False(t, replaced, "the popped empty-key entry must not be reused as the replacement target")
	assert.Equal(t, 1, q.len())

	second, ok := q.pop()
	assert.True(t, ok)
	assert.Equal(t, "second", string(second.env.msg))
}

func TestWriteQueueCopiesCallerSlice(t *testing.T) {
	q := newWriteQueue(8)

	buf := []byte("device-status")
	_, err := q.enqueueKeyed("k", envelope{t: websocket.TextMessage, msg: buf})
	assert.NoError(t, err)

	// The caller reuses and mutates the backing slice after the call.
	for i := range buf {
		buf[i] = 'X'
	}
	buf = append(buf, "more"...)

	e, ok := q.pop()
	assert.True(t, ok)
	assert.Equal(t, "device-status", string(e.env.msg))

	// Ordinary barrier payloads are copied too.
	raw := []byte("command")
	assert.NoError(t, q.enqueueBarrier(envelope{t: websocket.TextMessage, msg: raw}))
	raw[0] = 'Z'
	e, ok = q.pop()
	assert.True(t, ok)
	assert.Equal(t, "command", string(e.env.msg))
}

func TestWriteQueueConcurrent(t *testing.T) {
	q := newWriteQueue(128)

	var wg sync.WaitGroup
	for g := 0; g < 8; g++ {
		wg.Add(1)
		go func(g int) {
			defer wg.Done()
			for i := 0; i < 200; i++ {
				key := fmt.Sprintf("dev-%d", g%3)
				_, _ = q.enqueueKeyed(key, qText(fmt.Sprintf("%d-%d", g, i)))
				if i%17 == 0 {
					_ = q.enqueueBarrier(qText(fmt.Sprintf("c-%d-%d", g, i)))
				}
			}
		}(g)
	}

	// Concurrent drainer.
	done := make(chan struct{})
	go func() {
		for {
			if _, ok := q.pop(); !ok {
				select {
				case <-done:
					return
				default:
					time.Sleep(time.Millisecond)
				}
			}
		}
	}()

	wg.Wait()
	close(done)
	// Drain anything left; must be race-free and terminate.
	drainQueue(q)
}

// ---------------------------------------------------------------------------
// Scripted blocking write end: precise scheduling of the real writePump.
// ---------------------------------------------------------------------------

var errFakeWrite = errors.New("scripted sink write failure")

type scriptedSink struct {
	mu      sync.Mutex
	records []sinkRecord
	calls   atomic.Int64

	started chan struct{} // one non-blocking signal per WriteMessage entry
	release chan struct{} // closed to unblock writes when block is set
	block   atomic.Bool
	once    sync.Once
	failOn  map[int64]error
}

type sinkRecord struct {
	typ     int
	payload []byte
}

func newScriptedSink() *scriptedSink {
	return &scriptedSink{
		started: make(chan struct{}, 128),
		release: make(chan struct{}),
		failOn:  map[int64]error{},
	}
}

func (f *scriptedSink) SetWriteDeadline(time.Time) error { return nil }

func (f *scriptedSink) WriteMessage(typ int, p []byte) error {
	n := f.calls.Add(1)
	select {
	case f.started <- struct{}{}:
	default:
	}

	if f.block.Load() {
		<-f.release
	}

	if err, ok := f.failOn[n]; ok {
		return err
	}

	f.mu.Lock()
	f.records = append(f.records, sinkRecord{typ: typ, payload: cloneBytes(p)})
	f.mu.Unlock()
	return nil
}

func (f *scriptedSink) releaseWrites() {
	f.once.Do(func() { close(f.release) })
}

func (f *scriptedSink) snapshot() []sinkRecord {
	f.mu.Lock()
	defer f.mu.Unlock()
	out := make([]sinkRecord, len(f.records))
	copy(out, f.records)
	return out
}

func (f *scriptedSink) payloads() []string {
	recs := f.snapshot()
	out := make([]string, 0, len(recs))
	for _, r := range recs {
		out = append(out, string(r.payload))
	}
	return out
}

func newCallbackMelody(t *testing.T) (*Melody, *callbackCollectors) {
	t.Helper()
	m := New()

	var sentMu sync.Mutex
	var sentText [][]byte
	var sentBin [][]byte
	var errMu sync.Mutex
	var gotErrs []error

	m.HandleSentMessage(func(_ *Session, msg []byte) {
		sentMu.Lock()
		sentText = append(sentText, cloneBytes(msg))
		sentMu.Unlock()
	})
	m.HandleSentMessageBinary(func(_ *Session, msg []byte) {
		sentMu.Lock()
		sentBin = append(sentBin, cloneBytes(msg))
		sentMu.Unlock()
	})
	m.HandleError(func(_ *Session, err error) {
		errMu.Lock()
		gotErrs = append(gotErrs, err)
		errMu.Unlock()
	})

	cc := &callbackCollectors{
		sentMu:   &sentMu,
		sentText: &sentText,
		sentBin:  &sentBin,
		errMu:    &errMu,
		errs:     &gotErrs,
	}
	return m, cc
}

type callbackCollectors struct {
	sentMu   *sync.Mutex
	sentText *[][]byte
	sentBin  *[][]byte
	errMu    *sync.Mutex
	errs     *[]error
}

func (c *callbackCollectors) text() []string {
	c.sentMu.Lock()
	defer c.sentMu.Unlock()
	out := make([]string, len(*c.sentText))
	for i, b := range *c.sentText {
		out[i] = string(b)
	}
	return out
}

func (c *callbackCollectors) binary() []string {
	c.sentMu.Lock()
	defer c.sentMu.Unlock()
	out := make([]string, len(*c.sentBin))
	for i, b := range *c.sentBin {
		out[i] = string(b)
	}
	return out
}

func (c *callbackCollectors) errors() []error {
	c.errMu.Lock()
	defer c.errMu.Unlock()
	out := make([]error, len(*c.errs))
	copy(out, *c.errs)
	return out
}

func newSinkSession(t *testing.T, m *Melody, sink messageWriter, capacity int) *Session {
	t.Helper()
	s := &Session{
		Keys:       map[string]any{},
		writer:     sink,
		queue:      newWriteQueue(capacity),
		outputDone: make(chan struct{}),
		melody:     m,
		open:       true,
	}
	t.Cleanup(func() {
		if sk, ok := sink.(*scriptedSink); ok {
			sk.releaseWrites()
		}
		s.close()
	})
	return s
}

func waitUntil(t *testing.T, timeout time.Duration, cond func() bool, msg string) {
	t.Helper()
	deadline := time.Now().Add(timeout)
	for time.Now().Before(deadline) {
		if cond() {
			return
		}
		time.Sleep(time.Millisecond)
	}
	if !cond() {
		t.Fatalf("timed out waiting for: %s", msg)
	}
}

// The exact A1,A2,C,A3 scenario driven through the real writePump with a
// recording write end. The burst is enqueued before the pump starts so the
// queue-level merge is deterministic; the pump must write A2, C, A3 and the
// sent callbacks must report exactly those real writes.
func TestWritePumpBarrierSequenceAndSentCallbacks(t *testing.T) {
	m, cc := newCallbackMelody(t)
	sink := newScriptedSink()
	s := newSinkSession(t, m, sink, 64)

	// Enqueue the full ordered burst while the pump is not running.
	assert.NoError(t, s.WriteCoalesced("device:A", []byte("A1")))
	assert.NoError(t, s.WriteCoalesced("device:A", []byte("A2")))
	assert.NoError(t, s.Write([]byte("C")))
	assert.NoError(t, s.WriteCoalesced("device:A", []byte("A3")))

	go s.writePump()

	waitUntil(t, 2*time.Second, func() bool {
		return len(sink.payloads()) == 3 && len(cc.text()) == 3
	}, "A2,C,A3 written and reported")

	assert.Equal(t, []string{"A2", "C", "A3"}, sink.payloads())
	assert.Equal(t, []string{"A2", "C", "A3"}, cc.text(),
		"sent callbacks must report only real writes, in order")
	assert.Empty(t, cc.errors())
}

// A message already popped and blocked inside the write end cannot be
// modified; a same-key update behind a different in-flight barrier still
// coalesces with the waiting entry.
func TestWritePumpInFlightWriteIsImmutable(t *testing.T) {
	m, cc := newCallbackMelody(t)
	sink := newScriptedSink()
	sink.block.Store(true)
	s := newSinkSession(t, m, sink, 8)

	go s.writePump()

	// Head is an ordinary barrier; the pump pops it and blocks in the write.
	assert.NoError(t, s.Write([]byte("CMD0")))
	select {
	case <-sink.started:
	case <-time.After(2 * time.Second):
		t.Fatal("pump did not start writing CMD0")
	}

	// A keyed state arrives while CMD0 is in flight...
	replaced := s.writeKeyed("dev", qText("K1"))
	assert.False(t, replaced)
	// ...and is replaced while still waiting.
	replaced = s.writeKeyed("dev", qText("K2"))
	assert.True(t, replaced)
	assert.Equal(t, 1, s.queue.len())

	// The blocked in-flight write must still be CMD0 (not mutated).
	assert.Empty(t, sink.snapshot(), "blocked write has not completed/recorded yet")

	sink.releaseWrites()

	waitUntil(t, 2*time.Second, func() bool {
		return len(sink.payloads()) == 2
	}, "CMD0 and merged K2 written")

	assert.Equal(t, []string{"CMD0", "K2"}, sink.payloads())
	assert.Equal(t, []string{"CMD0", "K2"}, cc.text())
	assert.Empty(t, cc.errors())
}

// A real write failure is reported to the error handler and produces no sent
// callback for the failed frame; the pump stops and later frames are not sent.
func TestWritePumpErrorCallbackMatchesRealFailure(t *testing.T) {
	m, cc := newCallbackMelody(t)
	sink := newScriptedSink()
	sink.failOn[2] = errFakeWrite // second write fails
	s := newSinkSession(t, m, sink, 8)

	assert.NoError(t, s.Write([]byte("M1")))
	assert.NoError(t, s.Write([]byte("M2")))
	assert.NoError(t, s.Write([]byte("M3")))

	go s.writePump()

	waitUntil(t, 2*time.Second, func() bool {
		errs := cc.errors()
		return len(errs) >= 1
	}, "write error reported")

	assert.Equal(t, []string{"M1"}, sink.payloads(), "M2 failed and M3 must not be written")
	assert.Equal(t, []string{"M1"}, cc.text(), "no sent callback for the failed frame")

	errs := cc.errors()
	assert.Len(t, errs, 1)
	assert.ErrorIs(t, errs[0], errFakeWrite)
}

func TestWritePumpBinarySentCallback(t *testing.T) {
	m, cc := newCallbackMelody(t)
	sink := newScriptedSink()
	s := newSinkSession(t, m, sink, 8)

	assert.NoError(t, s.WriteBinaryCoalesced("bin-key", []byte("B1")))
	assert.NoError(t, s.WriteBinaryCoalesced("bin-key", []byte("B2")))

	go s.writePump()

	waitUntil(t, 2*time.Second, func() bool {
		return len(sink.snapshot()) == 1 && len(cc.binary()) == 1
	}, "coalesced binary written once")

	recs := sink.snapshot()
	assert.Equal(t, websocket.BinaryMessage, recs[0].typ)
	assert.Equal(t, []string{"B2"}, sink.payloads())
	assert.Equal(t, []string{"B2"}, cc.binary())
}

// ---------------------------------------------------------------------------
// Hub-level scheduling proof: one slow session with a blocked write end must
// not delay the broadcast loop or a fast session.
// ---------------------------------------------------------------------------

func TestBroadcastCoalescedFastConnectionNotBlockedBySlow(t *testing.T) {
	m, cc := newCallbackMelody(t)

	slowSink := newScriptedSink()
	slowSink.block.Store(true)
	fastSink := newScriptedSink()

	slow := newSinkSession(t, m, slowSink, 8)
	fast := newSinkSession(t, m, fastSink, 64)
	m.hub.register(slow)
	m.hub.register(fast)

	go slow.writePump()
	go fast.writePump()

	// Prime the slow connection with a barrier and wait until its single
	// writer is blocked inside that write.
	assert.NoError(t, m.Broadcast([]byte("SLOW-PRIME")))
	select {
	case <-slowSink.started:
	case <-time.After(2 * time.Second):
		t.Fatal("slow sink never started the prime write")
	}

	// A long burst of same-key device states. On the slow connection every
	// update merges into the single waiting slot (its head is in flight); on
	// the fast connection everything drains immediately.
	const n = 200
	start := time.Now()
	for i := 0; i < n; i++ {
		err := m.BroadcastCoalesced("device:42:status", []byte(fmt.Sprintf("state-%03d", i)))
		assert.NoError(t, err)
	}
	broadcastElapsed := time.Since(start)
	assert.Less(t, broadcastElapsed, 2*time.Second,
		"broadcast enqueue loop must not block on the stalled slow connection")

	// The slow queue holds exactly one waiting (coalesced-to-latest) entry.
	assert.Equal(t, 1, slow.queue.len(), "all same-key updates collapse to one waiting slot")

	// While the slow writer is stuck inside the prime write, no frame has
	// completed a write on that sink (the prime is still in flight).
	assert.Empty(t, slowSink.payloads())

	// The fast connection drains the burst and reaches the final value well
	// before the slow connection is released.
	waitUntil(t, 2*time.Second, func() bool {
		for _, p := range fastSink.payloads() {
			if p == fmt.Sprintf("state-%0*d", 3, n-1) {
				return true
			}
		}
		return false
	}, "fast connection receives the latest state")

	fastGot := fastSink.payloads()
	assert.Contains(t, fastGot, "SLOW-PRIME")
	assert.Contains(t, fastGot, fmt.Sprintf("state-%03d", n-1))

	// Release the slow writer; it then writes the in-flight prime and the
	// single merged latest state.
	slowSink.releaseWrites()
	waitUntil(t, 2*time.Second, func() bool {
		return len(slowSink.payloads()) == 2
	}, "slow connection eventually drains after release")
	assert.Equal(t, []string{"SLOW-PRIME", fmt.Sprintf("state-%03d", n-1)}, slowSink.payloads())

	// No queue-full errors: coalescing absorbed the burst on the slow side.
	assert.Empty(t, cc.errors())
}

// A full queue on one session reports ErrMessageBufferFull without affecting
// another session or the broadcast call.
func TestBroadcastCoalescedFullQueueReportsErrorPerSession(t *testing.T) {
	m := New()
	var errMu sync.Mutex
	var reported []error
	m.HandleError(func(_ *Session, err error) {
		errMu.Lock()
		reported = append(reported, err)
		errMu.Unlock()
	})

	slowSink := newScriptedSink()
	slowSink.block.Store(true)
	fastSink := newScriptedSink()

	slow := newSinkSession(t, m, slowSink, 1)
	fast := newSinkSession(t, m, fastSink, 64)
	m.hub.register(slow)
	m.hub.register(fast)
	go slow.writePump()
	go fast.writePump()

	// Block the slow writer on its first (ordinary) message.
	m.hub.broadcast(envelope{t: websocket.TextMessage, msg: []byte("prime")})
	select {
	case <-slowSink.started:
	case <-time.After(2 * time.Second):
		t.Fatal("slow sink did not start")
	}

	// Queue capacity 1: the in-flight prime already left the queue, so one
	// new keyed entry can wait; a second DISTINCT key (new slot) is full.
	_, err := slow.queue.enqueueKeyed("k1", qText("k1-1"))
	assert.NoError(t, err)
	_, err = slow.queue.enqueueKeyed("k2", qText("k2-1"))
	assert.ErrorIs(t, err, ErrMessageBufferFull)

	// Through the public broadcast entry the full slow session is reported
	// via the error handler while the fast session still receives the message.
	assert.NoError(t, m.BroadcastCoalesced("k3", []byte("k3-value")))

	waitUntil(t, 2*time.Second, func() bool {
		errMu.Lock()
		n := len(reported)
		errMu.Unlock()
		return n >= 1
	}, "buffer-full error reported")

	waitUntil(t, 2*time.Second, func() bool {
		return containsString(fastSink.payloads(), "k3-value")
	}, "fast session gets the broadcast despite slow full queue")

	errMu.Lock()
	var sawFull bool
	for _, e := range reported {
		if errors.Is(e, ErrMessageBufferFull) {
			sawFull = true
		}
	}
	errMu.Unlock()
	assert.True(t, sawFull)
}

func containsString(xs []string, want string) bool {
	for _, x := range xs {
		if x == want {
			return true
		}
	}
	return false
}

// ---------------------------------------------------------------------------
// End-to-end tests over in-memory net.Pipe websocket connections (no TCP port
// binding, so they run inside the sandbox).
// ---------------------------------------------------------------------------

type pipeAddr struct{}

func (pipeAddr) Network() string { return "pipe" }
func (pipeAddr) String() string  { return "pipe" }

type pipeListener struct {
	conns chan net.Conn
	once  sync.Once
}

func newPipeListener() *pipeListener {
	return &pipeListener{conns: make(chan net.Conn, 16)}
}

func (l *pipeListener) Accept() (net.Conn, error) {
	c, ok := <-l.conns
	if !ok {
		return nil, net.ErrClosed
	}
	return c, nil
}

func (l *pipeListener) Close() error {
	l.once.Do(func() { close(l.conns) })
	return nil
}
func (l *pipeListener) Addr() net.Addr { return pipeAddr{} }

// dialPipeMelody wires a Melody instance to a client websocket over a pair of
// net.Pipe connections served by a real http.Server (and therefore the real
// Upgrader / HandleRequest / writePump / readPump). wantSessions is the hub
// session count expected once this dial has registered (1 for the first
// connection, 2 for the second, ...).
func dialPipeMelody(t *testing.T, m *Melody, rawQuery string, wantSessions int) *websocket.Conn {
	t.Helper()

	ln := newPipeListener()
	srv := &http.Server{Handler: http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		_ = m.HandleRequest(w, r)
	})}
	go func() { _ = srv.Serve(ln) }()
	t.Cleanup(func() { _ = srv.Close() })

	serverConn, clientConn := net.Pipe()
	ln.conns <- serverConn

	dialer := &websocket.Dialer{
		NetDialContext: func(context.Context, string, string) (net.Conn, error) {
			return clientConn, nil
		},
	}

	url := "ws://pipe/ws"
	if rawQuery != "" {
		url += "?" + rawQuery
	}
	ws, _, err := dialer.Dial(url, nil)
	if err != nil {
		t.Fatalf("dial pipe websocket: %v", err)
	}
	t.Cleanup(func() { _ = ws.Close() })

	waitUntil(t, 2*time.Second, func() bool { return m.Len() == wantSessions }, "server sees expected pipe session count")
	return ws
}

func readPipeMessage(t *testing.T, ws *websocket.Conn, timeout time.Duration) string {
	t.Helper()
	_ = ws.SetReadDeadline(time.Now().Add(timeout))
	_, msg, err := ws.ReadMessage()
	if err != nil {
		t.Fatalf("read pipe message: %v", err)
	}
	return string(msg)
}

func TestPipeCoalescedBroadcastDeliversLatestAndCopiesSlice(t *testing.T) {
	m := New()
	m.Config.MessageBufferSize = 64
	ws := dialPipeMelody(t, m, "", 1)

	// First call seeds the key; the caller's slice is mutated immediately
	// after the call returns and must not reach the queue.
	buf := []byte("device-state-original")
	assert.NoError(t, m.BroadcastCoalesced("device:7", buf))
	for i := range buf {
		buf[i] = 'Z'
	}

	got := readPipeMessage(t, ws, 2*time.Second)
	assert.Equal(t, "device-state-original", got)

	// A second burst with a barrier: the client is reading promptly, so this
	// mainly verifies real framing of coalesced + ordinary messages.
	assert.NoError(t, m.BroadcastCoalesced("device:7", []byte("s1")))
	assert.NoError(t, m.BroadcastCoalesced("device:7", []byte("s2")))
	assert.NoError(t, m.Broadcast([]byte("command")))

	var seen []string
	for {
		_ = ws.SetReadDeadline(time.Now().Add(500 * time.Millisecond))
		_, msg, err := ws.ReadMessage()
		if err != nil {
			break
		}
		seen = append(seen, string(msg))
	}
	assert.Contains(t, seen, "s2")
	assert.Contains(t, seen, "command")
	if idxS2 := indexOf(seen, "s2"); idxS2 >= 0 {
		assert.Less(t, idxS2, indexOf(seen, "command"),
			"pre-barrier state must precede the command barrier")
	}
}

func indexOf(xs []string, want string) int {
	for i, x := range xs {
		if x == want {
			return i
		}
	}
	return -1
}

func TestPipeCoalescedFilterIndependentPerConnection(t *testing.T) {
	m := New()
	m.HandleConnect(func(s *Session) {
		if s.Request.URL.Query().Get("id") == "target" {
			s.Set("target", true)
		} else {
			s.Set("target", false)
		}
	})

	target := dialPipeMelody(t, m, "id=target", 1)
	other := dialPipeMelody(t, m, "id=other", 2)

	err := m.BroadcastCoalescedFilter("device:9", []byte("for-target"), func(s *Session) bool {
		v, _ := s.Get("target")
		b, _ := v.(bool)
		return b
	})
	assert.NoError(t, err)

	assert.Equal(t, "for-target", readPipeMessage(t, target, 2*time.Second))

	// The non-matching connection must never receive the frame.
	_ = other.SetReadDeadline(time.Now().Add(300 * time.Millisecond))
	_, _, err = other.ReadMessage()
	assert.Error(t, err, "non-matching session should not be enqueued")
}

func TestPipeCoalescedSentCallbacksMatchClientReads(t *testing.T) {
	m := New()
	m.Config.MessageBufferSize = 64

	var mu sync.Mutex
	var sent [][]byte
	m.HandleSentMessage(func(_ *Session, msg []byte) {
		mu.Lock()
		sent = append(sent, cloneBytes(msg))
		mu.Unlock()
	})

	ws := dialPipeMelody(t, m, "", 1)

	// Burst that exercises both replacement and barriers against a promptly
	// reading client.
	assert.NoError(t, m.BroadcastCoalesced("k", []byte("a1")))
	assert.NoError(t, m.BroadcastCoalesced("k", []byte("a2")))
	assert.NoError(t, m.Broadcast([]byte("c")))
	assert.NoError(t, m.BroadcastCoalesced("k", []byte("a3")))

	var read []string
	for {
		_ = ws.SetReadDeadline(time.Now().Add(500 * time.Millisecond))
		_, msg, err := ws.ReadMessage()
		if err != nil {
			break
		}
		read = append(read, string(msg))
	}

	// Every server-reported sent frame must be exactly a frame the client
	// actually read, in the same order.
	waitUntil(t, time.Second, func() bool {
		mu.Lock()
		n := len(sent)
		mu.Unlock()
		return n == len(read)
	}, "sent callbacks settle")

	mu.Lock()
	var sentStrings []string
	for _, b := range sent {
		sentStrings = append(sentStrings, string(b))
	}
	mu.Unlock()

	assert.Equal(t, read, sentStrings, "sent callbacks must mirror real writes/read frames")
}

// Ordinary per-message Write semantics must keep working end-to-end over a
// real websocket stack (readPump -> handler -> Session.Write -> queue ->
// writePump), here over in-memory pipes instead of a TCP listener.
func TestPipeEchoKeepsPerMessageSemantics(t *testing.T) {
	m := New()
	m.HandleMessage(func(s *Session, msg []byte) {
		if err := s.Write(msg); err != nil {
			t.Errorf("echo write: %v", err)
		}
	})
	m.HandleMessageBinary(func(s *Session, msg []byte) {
		if err := s.WriteBinary(msg); err != nil {
			t.Errorf("binary echo write: %v", err)
		}
	})

	ws := dialPipeMelody(t, m, "", 1)

	payload := []byte("echo-one")
	assert.NoError(t, ws.WriteMessage(websocket.TextMessage, payload))
	assert.Equal(t, "echo-one", readPipeMessage(t, ws, 2*time.Second))

	bin := []byte{0x00, 0x01, 0x02, 0xff}
	assert.NoError(t, ws.WriteMessage(websocket.BinaryMessage, bin))
	_ = ws.SetReadDeadline(time.Now().Add(2 * time.Second))
	mt, got, err := ws.ReadMessage()
	assert.NoError(t, err)
	assert.Equal(t, websocket.BinaryMessage, mt)
	assert.Equal(t, bin, got)
}

func TestPipeMelodyCloseReachesClient(t *testing.T) {
	m := New()
	ws := dialPipeMelody(t, m, "", 1)

	assert.NoError(t, m.Close())

	_ = ws.SetReadDeadline(time.Now().Add(2 * time.Second))
	_, _, err := ws.ReadMessage()
	var closeErr *websocket.CloseError
	assert.ErrorAs(t, err, &closeErr, "client should receive the close frame")
}

func TestCoalescedBroadcastReturnsClosedAfterMelodyClose(t *testing.T) {
	m := New()
	assert.NoError(t, m.Close())
	assert.ErrorIs(t, m.BroadcastCoalesced("k", []byte("x")), ErrClosed)
	assert.ErrorIs(t, m.BroadcastCoalescedFilter("k", []byte("x"), func(*Session) bool { return true }), ErrClosed)
	assert.ErrorIs(t, m.BroadcastBinaryCoalesced("k", []byte("x")), ErrClosed)
	assert.ErrorIs(t, m.BroadcastBinaryCoalescedFilter("k", []byte("x"), func(*Session) bool { return true }), ErrClosed)
	assert.ErrorIs(t, m.BroadcastCoalescedWithDeadline("k", []byte("x"), time.Second), ErrClosed)
}

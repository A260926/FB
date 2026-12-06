package socketio

import (
	"context"
	"errors"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/stretchr/testify/assert"
	"github.com/stretchr/testify/require"

	"github.com/googollee/go-socket.io/engineio/session"
	"github.com/googollee/go-socket.io/parser"
)

// emitResult is the outcome of an asynchronous EmitWithAck call.
type emitResult struct {
	args []interface{}
	err  error
}

func emitAsync(nc *namespaceConn, ctx context.Context, event string, args ...interface{}) <-chan emitResult {
	ch := make(chan emitResult, 1)

	go func() {
		got, err := nc.EmitWithAck(ctx, event, args...)
		ch <- emitResult{args: got, err: err}
	}()

	return ch
}

func waitEmitResult(t *testing.T, ch <-chan emitResult) emitResult {
	t.Helper()

	select {
	case r := <-ch:
		return r
	case <-time.After(10 * time.Second):
		t.Fatal("EmitWithAck did not return within the test timeout")
		return emitResult{}
	}
}

func waitPendingCount(t *testing.T, nc *namespaceConn, want int) {
	t.Helper()

	require.Eventually(t, func() bool {
		return nc.acks.count() == want
	}, 2*time.Second, 5*time.Millisecond, "pending count never reached %d (got %d)", want, nc.acks.count())
}

func quitChanClosed(nc *namespaceConn) bool {
	select {
	case <-nc.conn.quitChan:
		return true
	default:
		return false
	}
}

// recordRequests runs a peer read loop and forwards every server Event packet
// carrying an ack id to the returned channel. The test drives all replies.
func (e *ackTestEnv) recordRequests() <-chan parser.Header {
	reqCh := make(chan parser.Header, 64)

	go func() {
		for {
			h, _, _, err := e.peer.readPacket()
			if err != nil {
				return
			}

			if h.Type == parser.Event && h.NeedAck {
				select {
				case reqCh <- h:
				default:
				}
			}
		}
	}()

	return reqCh
}

// fakeAckClock is a controllable ackClock: time only advances when Advance is
// called, and due timers fire synchronously into their buffered channels.
type fakeAckClock struct {
	mu     sync.Mutex
	now    time.Time
	timers []*fakeAckTimer
}

func newFakeAckClock() *fakeAckClock {
	return &fakeAckClock{now: time.Unix(1_700_000_000, 0)}
}

func (c *fakeAckClock) NewTimer(d time.Duration) ackTimer {
	c.mu.Lock()
	defer c.mu.Unlock()

	t := &fakeAckTimer{
		clock: c,
		at:    c.now.Add(d),
		ch:    make(chan time.Time, 1),
	}
	c.timers = append(c.timers, t)

	return t
}

// Advance moves the clock forward by d and fires every timer deadline reached.
func (c *fakeAckClock) Advance(d time.Duration) {
	c.mu.Lock()
	c.now = c.now.Add(d)
	now := c.now

	var due []*fakeAckTimer
	for _, t := range c.timers {
		if !t.fired && !t.stopped && !t.at.After(now) {
			t.fired = true
			due = append(due, t)
		}
	}
	c.mu.Unlock()

	for _, t := range due {
		select {
		case t.ch <- now:
		default:
		}
	}
}

type fakeAckTimer struct {
	clock   *fakeAckClock
	at      time.Time
	ch      chan time.Time
	fired   bool
	stopped bool
}

func (t *fakeAckTimer) C() <-chan time.Time { return t.ch }

func (t *fakeAckTimer) Stop() bool {
	t.clock.mu.Lock()
	defer t.clock.mu.Unlock()

	wasActive := !t.stopped
	t.stopped = true

	return wasActive
}

func TestEmitWithAckReturnsDecodedArgs(t *testing.T) {
	env := newAckTestEnv(t)

	env.startPeerPump(func(h parser.Header, _ string, _ []interface{}) {
		if h.Type != parser.Event || !h.NeedAck {
			return
		}

		require.NoError(t, env.peer.sendAck(h, "pong", 42, map[string]interface{}{"ok": true}))
	})

	nc := env.connectNamespace("/device")

	resCh := emitAsync(nc, context.Background(), "ping", "hello")
	res := waitEmitResult(t, resCh)

	require.NoError(t, res.err)
	require.Len(t, res.args, 3)
	assert.Equal(t, "pong", res.args[0])
	assert.Equal(t, float64(42), res.args[1])
	assert.Equal(t, map[string]interface{}{"ok": true}, res.args[2])

	waitPendingCount(t, nc, 0)
}

func TestEmitWithAckBinaryAttachments(t *testing.T) {
	env := newAckTestEnv(t)

	binaryDirect := &parser.Buffer{Data: []byte{0x00, 0x01, 0x02, 0xff}}
	binaryNested := &parser.Buffer{Data: []byte{9, 8}}

	var requestCount uint64

	// A single peer pump answers the first request with binary attachments
	// and a follow-up request with a plain ack, proving frame alignment.
	env.startPeerPump(func(h parser.Header, _ string, _ []interface{}) {
		if h.Type != parser.Event || !h.NeedAck {
			return
		}

		if atomic.AddUint64(&requestCount, 1) == 1 {
			require.NoError(t, env.peer.sendAck(h, "bin-result", binaryDirect, map[string]interface{}{
				"file": binaryNested,
			}))
			return
		}

		require.NoError(t, env.peer.sendAck(h, "after-binary"))
	})

	nc := env.connectNamespace("/device")

	resCh := emitAsync(nc, context.Background(), "fetch-binary", "go")
	res := waitEmitResult(t, resCh)

	require.NoError(t, res.err)
	require.Len(t, res.args, 3)
	assert.Equal(t, "bin-result", res.args[0])

	direct, ok := res.args[1].(*parser.Buffer)
	require.True(t, ok, "direct buffer should be *parser.Buffer, got %T", res.args[1])
	assert.Equal(t, []byte{0x00, 0x01, 0x02, 0xff}, direct.Data)

	nestedMap, ok := res.args[2].(map[string]interface{})
	require.True(t, ok)

	nested, ok := nestedMap["file"].(*parser.Buffer)
	require.True(t, ok, "nested buffer should be *parser.Buffer, got %T", nestedMap["file"])
	assert.Equal(t, []byte{9, 8}, nested.Data)

	waitPendingCount(t, nc, 0)

	// The read loop must stay healthy after a binary ack. A second plain
	// request/ack round trip proves frame alignment was preserved.
	res2 := waitEmitResult(t, emitAsync(nc, context.Background(), "after"))
	require.NoError(t, res2.err)
	require.Equal(t, []interface{}{"after-binary"}, res2.args)
	waitPendingCount(t, nc, 0)
}

func TestEmitWithAckIncompleteBinaryDoesNotDeliverPartial(t *testing.T) {
	env := newAckTestEnv(t)

	nc := env.connectNamespace("/device")
	reqCh := env.recordRequests()

	resCh := emitAsync(nc, context.Background(), "needs-two-buffers")

	var req parser.Header
	select {
	case req = <-reqCh:
	case <-time.After(5 * time.Second):
		t.Fatal("did not observe request")
	}

	waitPendingCount(t, nc, 1)

	// Craft a binaryAck header announcing two attachments, deliver only one
	// binary frame and then a text frame where the second binary frame is
	// expected. The decoder must fail before the waiter sees any result.
	// Frames are injected into the SERVER endpoint's inbound queue (the
	// peer endpoint's writer would deliver there via the pair as well).
	text := []byte("62-/device," + itoa(req.ID) +
		`[{"_placeholder":true,"num":0},{"_placeholder":true,"num":1}]`)
	require.NoError(t, env.srvC.inject(session.TEXT, text))
	require.NoError(t, env.srvC.inject(session.BINARY, []byte{1, 2, 3}))
	require.NoError(t, env.srvC.inject(session.TEXT, []byte("not-a-binary-frame")))

	res := waitEmitResult(t, resCh)

	require.Error(t, res.err)
	assert.Nil(t, res.args, "no half-decoded result may be delivered")
	assert.True(t, errors.Is(res.err, ErrAckDecode), "expected ErrAckDecode, got %v", res.err)

	waitPendingCount(t, nc, 0)

	// A decode failure desynchronizes the packet stream and the read loop
	// closes the whole connection.
	require.Eventually(t, func() bool { return quitChanClosed(nc) }, 2*time.Second, 5*time.Millisecond)
}

func TestEmitWithAckContextCancelAndLateAckIgnored(t *testing.T) {
	env := newAckTestEnv(t)

	var firstID uint64
	reqSeen := make(chan parser.Header, 1)
	recovered := make(chan struct{}, 1)

	env.startPeerPump(func(h parser.Header, _ string, _ []interface{}) {
		if h.Type != parser.Event || !h.NeedAck || h.Namespace != "/device" {
			return
		}

		if atomic.CompareAndSwapUint64(&firstID, 0, h.ID) {
			// First request: leave it unanswered so the caller cancels.
			reqSeen <- h
			return
		}

		require.NoError(t, env.peer.sendAck(h, "recovered-ok"))
		select {
		case recovered <- struct{}{}:
		default:
		}
	})

	nc := env.connectNamespace("/device")

	ctx, cancel := context.WithCancel(context.Background())
	resCh := emitAsync(nc, ctx, "cancel-me", "payload")

	var first parser.Header
	select {
	case first = <-reqSeen:
	case <-time.After(5 * time.Second):
		t.Fatal("peer did not see the request")
	}

	cancel()

	res := waitEmitResult(t, resCh)
	require.ErrorIs(t, res.err, context.Canceled)
	assert.Nil(t, res.args)
	waitPendingCount(t, nc, 0)

	// The late ACK for the cancelled request must be ignored (unknown id in
	// the current registry) and must not disturb the read loop.
	require.NoError(t, env.peer.sendAck(first, "too-late"))

	res2Ch := emitAsync(nc, context.Background(), "after-cancel")
	select {
	case <-recovered:
	case <-time.After(5 * time.Second):
		t.Fatal("peer did not answer the recovery request")
	}

	res2 := waitEmitResult(t, res2Ch)
	require.NoError(t, res2.err)
	require.Equal(t, []interface{}{"recovered-ok"}, res2.args)
	waitPendingCount(t, nc, 0)
}

func TestEmitWithAckTimeoutWithControlledClock(t *testing.T) {
	env := newAckTestEnv(t)

	clock := newFakeAckClock()

	var firstID uint64
	reqSeen := make(chan parser.Header, 1)
	recovered := make(chan struct{}, 1)

	env.startPeerPump(func(h parser.Header, _ string, _ []interface{}) {
		if h.Type != parser.Event || !h.NeedAck || h.Namespace != "/device" {
			return
		}

		if atomic.CompareAndSwapUint64(&firstID, 0, h.ID) {
			reqSeen <- h
			return
		}

		_ = env.peer.sendAck(h, "after-timeout-ok")
		select {
		case recovered <- struct{}{}:
		default:
		}
	})

	nc := env.connectNamespace("/device")

	// Install the controllable clock and a deterministic one-second timeout
	// before issuing the request.
	nc.acks.clock = clock
	nc.acks.timeout = time.Second

	resCh := emitAsync(nc, context.Background(), "slow-request")

	var first parser.Header
	select {
	case first = <-reqSeen:
	case <-time.After(5 * time.Second):
		t.Fatal("peer did not see the request")
	}

	// Advance the fake clock past the timeout deadline.
	clock.Advance(time.Second + time.Millisecond)

	res := waitEmitResult(t, resCh)
	require.ErrorIs(t, res.err, ErrAckTimeout)
	assert.Nil(t, res.args)
	waitPendingCount(t, nc, 0)

	// A late ACK after the timeout is consumed as unknown and ignored.
	require.NoError(t, env.peer.sendAck(first, "late-after-timeout"))

	res2Ch := emitAsync(nc, context.Background(), "after-timeout")
	select {
	case <-recovered:
	case <-time.After(5 * time.Second):
		t.Fatal("peer did not answer the recovery request")
	}

	res2 := waitEmitResult(t, res2Ch)
	require.NoError(t, res2.err)
	require.Equal(t, []interface{}{"after-timeout-ok"}, res2.args)
	waitPendingCount(t, nc, 0)
}

func TestEmitWithAckAckTimeoutRaceSingleResult(t *testing.T) {
	env := newAckTestEnv(t)

	clock := newFakeAckClock()
	nc := env.connectNamespace("/device")
	nc.acks.clock = clock
	nc.acks.timeout = time.Second

	reqCh := env.recordRequests()

	for round := 0; round < 10; round++ {
		resCh := emitAsync(nc, context.Background(), "race", round)

		var req parser.Header
		select {
		case req = <-reqCh:
		case <-time.After(5 * time.Second):
			t.Fatalf("round %d: did not observe request", round)
		}

		// Force the ACK delivery and the clock timeout to race.
		var wg sync.WaitGroup
		wg.Add(2)
		go func() {
			defer wg.Done()
			_ = env.peer.sendAck(req, "ack-wins", round)
		}()
		go func() {
			defer wg.Done()
			clock.Advance(time.Second + time.Millisecond)
		}()
		wg.Wait()

		res := waitEmitResult(t, resCh)

		switch {
		case res.err == nil:
			// ACK claimed the promise first; the complete result is returned.
			require.Equal(t, []interface{}{"ack-wins", float64(round)}, res.args, "round %d", round)
		case errors.Is(res.err, ErrAckTimeout):
			// Timeout claimed the promise first; the racing ACK is discarded.
		default:
			t.Fatalf("round %d: unexpected error %v", round, res.err)
		}

		waitPendingCount(t, nc, 0)
	}
}

func TestAckRegistrySettlementIsExactlyOnce(t *testing.T) {
	r := newAckRegistry(realAckClock{}, time.Second)
	p := newAckPromise(1)
	r.add(p)

	var wg sync.WaitGroup

	// Many dispatchers can race to claim the id; only one take succeeds.
	for i := 0; i < 32; i++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			if claimed := r.take(1); claimed != nil {
				claimed.complete([]interface{}{"ack"}, nil)
			}
		}()
	}

	wg.Add(1)
	go func() {
		defer wg.Done()
		r.cancel(1, ErrAckTimeout)
	}()

	wg.Wait()

	args, err := p.waitResult()
	require.Equal(t, 0, r.count())

	if err == nil {
		assert.Equal(t, []interface{}{"ack"}, args)
	} else {
		assert.True(t, errors.Is(err, ErrAckTimeout))
		assert.Nil(t, args)
	}
}

func TestEmitWithAckWriteFailureSettlesAndRemoves(t *testing.T) {
	env := newAckTestEnv(t)
	nc := env.connectNamespace("/device")

	// Make the server's transport writer fail for every subsequent packet.
	env.srvC.mu.Lock()
	env.srvC.writeErr = errors.New("mem write boom")
	env.srvC.mu.Unlock()

	resCh := emitAsync(nc, context.Background(), "write-fails")
	res := waitEmitResult(t, resCh)

	require.Error(t, res.err)
	assert.True(t, errors.Is(res.err, ErrAckWrite), "expected ErrAckWrite, got %v", res.err)
	assert.Contains(t, res.err.Error(), "mem write boom")
	assert.Nil(t, res.args)

	waitPendingCount(t, nc, 0)
}

func TestEmitWithAckConnectionCloseFailsPending(t *testing.T) {
	env := newAckTestEnv(t)
	nc := env.connectNamespace("/device")
	reqCh := env.recordRequests()

	resCh := emitAsync(nc, context.Background(), "in-flight")

	select {
	case <-reqCh:
	case <-time.After(5 * time.Second):
		t.Fatal("did not observe request")
	}
	waitPendingCount(t, nc, 1)

	// Closing the whole underlying connection must end the wait with
	// ErrConnectionClosed and remove the pending entry.
	require.NoError(t, nc.conn.Close())

	res := waitEmitResult(t, resCh)
	require.ErrorIs(t, res.err, ErrConnectionClosed)
	assert.Nil(t, res.args)

	waitPendingCount(t, nc, 0)
}

func TestUnknownAndDuplicateAcksIgnoredAndLegacyCallbackOnce(t *testing.T) {
	env := newAckTestEnv(t)
	nc := env.connectNamespace("/device")
	reqCh := env.recordRequests()

	// --- New promise path: duplicate ACK after completion is ignored. ---
	resCh := emitAsync(nc, context.Background(), "promise-once")

	var req parser.Header
	select {
	case req = <-reqCh:
	case <-time.After(5 * time.Second):
		t.Fatal("did not observe promise request")
	}

	require.NoError(t, env.peer.sendAck(req, "first"))
	res := waitEmitResult(t, resCh)
	require.NoError(t, res.err)
	require.Equal(t, []interface{}{"first"}, res.args)
	waitPendingCount(t, nc, 0)

	// Duplicate delivery of the same id.
	require.NoError(t, env.peer.sendAck(req, "duplicate"))

	// Unknown id with a body must be consumed and ignored.
	require.NoError(t, env.peer.sendAck(parser.Header{
		Type:      parser.Ack,
		ID:        9_999_999,
		Namespace: "/device",
	}, "unknown"))

	// Read loop still healthy: another promise round trip.
	resCh2 := emitAsync(nc, context.Background(), "promise-again")
	var req2 parser.Header
	select {
	case req2 = <-reqCh:
	case <-time.After(5 * time.Second):
		t.Fatal("did not observe second promise request")
	}
	require.NoError(t, env.peer.sendAck(req2, "second"))
	res2 := waitEmitResult(t, resCh2)
	require.NoError(t, res2.err)
	require.Equal(t, []interface{}{"second"}, res2.args)
	waitPendingCount(t, nc, 0)

	// --- Legacy callback path: the callback fires once; a duplicate ACK does
	// not invoke it again and an unknown id never touches a business callback.
	calls := make(chan string, 4)
	nc.Emit("legacy-event", func(msg string) {
		calls <- msg
	})

	var legacyReq parser.Header
	select {
	case legacyReq = <-reqCh:
	case <-time.After(5 * time.Second):
		t.Fatal("did not observe legacy request")
	}

	require.NoError(t, env.peer.sendAck(legacyReq, "legacy-ack"))

	select {
	case got := <-calls:
		assert.Equal(t, "legacy-ack", got)
	case <-time.After(5 * time.Second):
		t.Fatal("legacy callback was not invoked")
	}

	// Duplicate legacy ACK: the callback must not run a second time.
	require.NoError(t, env.peer.sendAck(legacyReq, "legacy-ack-dup"))

	select {
	case got := <-calls:
		t.Fatalf("legacy callback invoked again for duplicate ACK: %q", got)
	case <-time.After(300 * time.Millisecond):
		// Expected: no second call.
	}
}

func TestNamespaceReconnectGenerationIsolation(t *testing.T) {
	env := newAckTestEnv(t)
	reqCh := env.recordRequests()

	// Generation 1: connect /device and issue a request that stays pending.
	nc1 := env.connectNamespace("/device")
	clock1 := newFakeAckClock()
	nc1.acks.clock = clock1
	nc1.acks.timeout = time.Hour

	res1Ch := emitAsync(nc1, context.Background(), "gen1-request", "old")

	var req1 parser.Header
	select {
	case req1 = <-reqCh:
	case <-time.After(5 * time.Second):
		t.Fatal("did not observe gen1 request")
	}
	waitPendingCount(t, nc1, 1)

	// Disconnect /device: the generation-1 wait must fail and its entries be
	// removed.
	env.disconnectNamespace("/device")

	res1 := waitEmitResult(t, res1Ch)
	require.ErrorIs(t, res1.err, ErrNamespaceDisconnected)
	assert.Nil(t, res1.args)
	waitPendingCount(t, nc1, 0)

	// Reconnect the same namespace: a brand new namespaceConn/generation.
	nc2 := env.connectNamespace("/device")
	require.NotSame(t, nc1, nc2)
	assert.Equal(t, nc1.generation+1, nc2.generation)
	waitPendingCount(t, nc2, 0)

	// The late ACK from generation 1 carries the old wire id. It must not
	// match anything in generation 2's registry and must not call business
	// code.
	require.NoError(t, env.peer.sendAck(req1, "stale-gen1-ack"))
	time.Sleep(100 * time.Millisecond) // let the server process the stale packet
	waitPendingCount(t, nc2, 0)

	// Generation 2 issues its own request. The connection-global wire id
	// counter keeps monotonic ids, so even a restarted per-namespace counter
	// could not make the on-wire ids collide.
	res2Ch := emitAsync(nc2, context.Background(), "gen2-request", "new")

	var req2 parser.Header
	select {
	case req2 = <-reqCh:
	case <-time.After(5 * time.Second):
		t.Fatal("did not observe gen2 request")
	}

	assert.NotEqual(t, req1.ID, req2.ID, "wire ack ids must stay isolated across generations")
	assert.Greater(t, req2.ID, req1.ID)

	require.NoError(t, env.peer.sendAck(req2, "gen2-result", 7))

	res2 := waitEmitResult(t, res2Ch)
	require.NoError(t, res2.err)
	require.Equal(t, []interface{}{"gen2-result", float64(7)}, res2.args)
	waitPendingCount(t, nc2, 0)
}

func TestTwoNamespacesConcurrentOneCancelledOtherComplete(t *testing.T) {
	env := newAckTestEnv(t)

	deviceReq := make(chan parser.Header, 1)

	env.startPeerPump(func(h parser.Header, _ string, _ []interface{}) {
		if h.Type != parser.Event || !h.NeedAck {
			return
		}

		switch h.Namespace {
		case "/device":
			// Hold the device request open; the test cancels it.
			select {
			case deviceReq <- h:
			default:
			}
		case "/telemetry":
			// The other namespace always gets a complete answer.
			require.NoError(t, env.peer.sendAck(h, "telemetry-complete", 99,
				map[string]interface{}{"items": []interface{}{1.0, 2.0, 3.0}}))
		}
	})

	deviceNC := env.connectNamespace("/device")
	telemetryNC := env.connectNamespace("/telemetry")

	ctxDevice, cancelDevice := context.WithCancel(context.Background())

	deviceCh := emitAsync(deviceNC, ctxDevice, "device-job", "d")
	telemetryCh := emitAsync(telemetryNC, context.Background(), "telemetry-job", "t")

	select {
	case <-deviceReq:
	case <-time.After(5 * time.Second):
		t.Fatal("device request never reached peer")
	}

	cancelDevice()

	deviceRes := waitEmitResult(t, deviceCh)
	require.ErrorIs(t, deviceRes.err, context.Canceled)

	telemetryRes := waitEmitResult(t, telemetryCh)
	require.NoError(t, telemetryRes.err)
	require.Len(t, telemetryRes.args, 3)
	assert.Equal(t, "telemetry-complete", telemetryRes.args[0])
	assert.Equal(t, float64(99), telemetryRes.args[1])
	assert.Equal(t, map[string]interface{}{"items": []interface{}{float64(1), float64(2), float64(3)}},
		telemetryRes.args[2])

	// Both pending sets must drain to zero.
	waitPendingCount(t, deviceNC, 0)
	waitPendingCount(t, telemetryNC, 0)
}

// itoa formats a uint64 without importing strconv in every call site.
func itoa(v uint64) string {
	if v == 0 {
		return "0"
	}

	var buf [20]byte
	i := len(buf)

	for v > 0 {
		i--
		buf[i] = byte('0' + v%10)
		v %= 10
		v /= 10
	}

	return string(buf[i:])
}

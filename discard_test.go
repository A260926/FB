//go:build !js

package websocket

import (
	"bufio"
	"bytes"
	"compress/flate"
	"context"
	"encoding/binary"
	"fmt"
	"io"
	"net"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/coder/websocket/internal/test/assert"
)

// This file verifies Conn.Discard against a hand-crafted in-memory wire
// scenario. The tested Conn acts as the client end of a net.Pipe pair and the
// test drives the peer end with raw frames, which gives full control over
// fragmentation, interleaved control frames and compression dictionaries.

// discardBuildMsg1 is the decompressed body of the first, multi-frame
// compressed message. It carries repeated structure so the second message
// can reference its deflate window.
func discardBuildMsg1() []byte {
	tmpl := `{"device":"batch-001","seq":%d,"status":"ack","payload":"device-batch-response-0123456789-abcdefghijklmnopqrstuvwxyz-"}` + "\n"
	var b strings.Builder
	for i := 0; i < 160; i++ {
		fmt.Fprintf(&b, tmpl, i)
	}
	return []byte(b.String())
}

var discardMsg1 = discardBuildMsg1()

// discardMsg2 references discardMsg1's sliding window.
var discardMsg2 = []byte(
	"next-batch-message-after-discard " +
		strings.Repeat("device-batch-response-0123456789-abcdefghijklmnopqrstuvwxyz-", 48) +
		" tail-marker-9876543210",
)

const discardPingPayload = "mid-message-ping"

// discardCompressor compresses messages through one persistent flate writer
// and the library's trimLastFourBytesWriter, so consecutive messages share
// the compression context exactly like CompressionContextTakeover. The
// permessage-deflate trailing 00 00 ff ff flush marker is stripped.
type discardCompressor struct {
	tw *trimLastFourBytesWriter
	fw *flate.Writer
}

func newDiscardCompressor(t *testing.T) *discardCompressor {
	t.Helper()
	tw := &trimLastFourBytesWriter{}
	fw, err := flate.NewWriter(tw, flate.BestSpeed)
	assert.Success(t, err)
	return &discardCompressor{tw: tw, fw: fw}
}

func (dc *discardCompressor) compress(t *testing.T, msg []byte) []byte {
	t.Helper()

	var compressed bytes.Buffer
	dc.tw.w = &compressed

	_, err := dc.fw.Write(msg)
	assert.Success(t, err)
	assert.Success(t, dc.fw.Flush())

	// The trimmer holds back the final four bytes (the sync marker).
	assert.Equal(t, "deflate tail marker", []byte(deflateMessageTail), dc.tw.tail)
	dc.tw.reset()

	return append([]byte(nil), compressed.Bytes()...)
}

// discardSplit chunks b into pieces of at most size bytes.
func discardSplit(b []byte, size int) [][]byte {
	var chunks [][]byte
	for len(b) > 0 {
		n := min(size, len(b))
		chunks = append(chunks, b[:n])
		b = b[n:]
	}
	return chunks
}

type discardPeerEvent struct {
	opcode    opcode
	payload   []byte
	closeCode StatusCode
}

// discardRawPeer is the controllable peer end of a net.Pipe connection.
type discardRawPeer struct {
	conn net.Conn
	bw   *bufio.Writer
	br   *bufio.Reader

	events chan discardPeerEvent
	done   chan struct{}

	mu     sync.Mutex
	frames []discardPeerEvent
}

func newDiscardRawPeer(conn net.Conn) *discardRawPeer {
	p := &discardRawPeer{
		conn:   conn,
		bw:     bufio.NewWriterSize(conn, 4096),
		br:     bufio.NewReaderSize(conn, 4096),
		events: make(chan discardPeerEvent, 256),
		done:   make(chan struct{}),
	}
	go p.readLoop()
	return p
}

func (p *discardRawPeer) readLoop() {
	defer close(p.done)

	var hbuf [8]byte
	for {
		h, err := readFrameHeader(p.br, hbuf[:])
		if err != nil {
			return
		}
		payload := make([]byte, h.payloadLength)
		if _, err := io.ReadFull(p.br, payload); err != nil {
			return
		}
		if h.masked {
			mask(payload, h.maskKey)
		}

		ev := discardPeerEvent{opcode: h.opcode, payload: payload}
		if h.opcode == opClose && len(payload) >= 2 {
			ev.closeCode = StatusCode(binary.BigEndian.Uint16(payload))
		}

		p.mu.Lock()
		p.frames = append(p.frames, ev)
		p.mu.Unlock()

		select {
		case p.events <- ev:
		default:
		}
	}
}

func (p *discardRawPeer) send(h header, payload []byte) error {
	var hbuf [8]byte
	if err := writeFrameHeader(h, p.bw, hbuf[:]); err != nil {
		return err
	}
	if len(payload) > 0 {
		if _, err := p.bw.Write(payload); err != nil {
			return err
		}
	}
	return p.bw.Flush()
}

func (p *discardRawPeer) waitEvent(t *testing.T, want func(discardPeerEvent) bool, timeout time.Duration) discardPeerEvent {
	t.Helper()
	deadline := time.NewTimer(timeout)
	defer deadline.Stop()

	for {
		select {
		case ev := <-p.events:
			if want(ev) {
				return ev
			}
		case <-deadline.C:
			p.mu.Lock()
			var found *discardPeerEvent
			for i := range p.frames {
				if want(p.frames[i]) {
					found = &p.frames[i]
					break
				}
			}
			p.mu.Unlock()
			if found != nil {
				return *found
			}
			t.Fatal("timed out waiting for peer event")
			return discardPeerEvent{}
		}
	}
}

func (p *discardRawPeer) sawPong(payload string) bool {
	p.mu.Lock()
	defer p.mu.Unlock()
	for _, f := range p.frames {
		if f.opcode == opPong && string(f.payload) == payload {
			return true
		}
	}
	return false
}

// discardFixtureConn creates a tested Conn in client role over net.Pipe and
// a raw peer. The peer sends unmasked frames, as a server would.
func discardFixtureConn(t *testing.T) (*Conn, *discardRawPeer) {
	t.Helper()

	client, server := net.Pipe()
	c := newConn(connConfig{
		rwc:            client,
		client:         true,
		copts:          CompressionContextTakeover.opts(),
		flateThreshold: 64,
		br:             bufio.NewReaderSize(client, 4096),
		bw:             bufio.NewWriterSize(client, 4096),
	})
	// The Discard budget is the limit under test; the library message limit
	// must not interfere with the fixture sizes.
	c.SetReadLimit(-1)

	peer := newDiscardRawPeer(server)

	t.Cleanup(func() {
		_ = c.CloseNow()
		_ = client.Close()
		_ = server.Close()
		select {
		case <-peer.done:
		case <-time.After(2 * time.Second):
		}
	})

	return c, peer
}

// discardRichScript sends the required wire scenario:
//   - discardMsg1 compressed and split into many frames,
//   - a ping interleaved between two continuation frames,
//   - discardMsg2 compressed with a dictionary referencing discardMsg1.
//
// It blocks on pipe backpressure until the Conn reads everything.
func discardRichScript(t *testing.T, peer *discardRawPeer, comp1, comp2 []byte) error {
	t.Helper()

	chunks := discardSplit(comp1, 32)
	if len(chunks) < 5 {
		t.Fatalf("expected many compressed chunks, got %d", len(chunks))
	}

	pingAt := 2

	for i, chunk := range chunks {
		h := header{
			opcode:        opContinuation,
			payloadLength: int64(len(chunk)),
			fin:           i == len(chunks)-1,
		}
		if i == 0 {
			h.opcode = opText
			h.rsv1 = true
			h.fin = false
		}
		if err := peer.send(h, chunk); err != nil {
			return err
		}

		if i == pingAt {
			ping := header{opcode: opPing, fin: true, payloadLength: int64(len(discardPingPayload))}
			if err := peer.send(ping, []byte(discardPingPayload)); err != nil {
				return err
			}
		}
	}

	// The follow-up compressed message references the first dictionary.
	h2 := header{
		opcode:        opBinary,
		fin:           true,
		rsv1:          true,
		payloadLength: int64(len(comp2)),
	}
	return peer.send(h2, comp2)
}

func discardRunScriptAsync(t *testing.T, peer *discardRawPeer, comp1, comp2 []byte) <-chan error {
	t.Helper()
	errCh := make(chan error, 1)
	go func() {
		errCh <- discardRichScript(t, peer, comp1, comp2)
	}()
	return errCh
}

func discardWaitScript(t *testing.T, ch <-chan error) error {
	t.Helper()
	select {
	case err := <-ch:
		return err
	case <-time.After(10 * time.Second):
		t.Fatal("script did not exit")
		return nil
	}
}

// discardWaitReadLockHeld polls until Discard has acquired c.readMu and is
// holding it for the duration of its drain.
func discardWaitReadLockHeld(t *testing.T, c *Conn) {
	t.Helper()
	deadline := time.Now().Add(3 * time.Second)
	for time.Now().Before(deadline) {
		if c.readMu.tryLock() {
			// We grabbed the free lock; release it for Discard.
			c.readMu.unlock()
			time.Sleep(time.Millisecond)
			continue
		}
		return
	}
	t.Fatal("Discard never held the read lock")
}

func discardWaitClosed(t *testing.T, c *Conn) {
	t.Helper()
	select {
	case <-c.closed:
	case <-time.After(5 * time.Second):
		t.Fatal("connection was not closed")
	}
}

// TestDiscardSuccess verifies a full budget discard of the fragmented,
// compressed message with an interleaved ping. The decompression path keeps
// the context-takeover dictionary, and the following dictionary-referencing
// compressed message is then returned by a normal Read.
func TestDiscardSuccess(t *testing.T) {
	t.Parallel()

	ctx, cancel := context.WithTimeout(context.Background(), 15*time.Second)
	defer cancel()

	c, peer := discardFixtureConn(t)

	dc := newDiscardCompressor(t)
	comp1 := dc.compress(t, discardMsg1)
	comp2 := dc.compress(t, discardMsg2)

	scriptErr := discardRunScriptAsync(t, peer, comp1, comp2)

	typ, r, err := c.Reader(ctx)
	assert.Success(t, err)
	assert.Equal(t, "message type", MessageText, typ)

	// The business read the application-level message header (the first
	// decompressed bytes) and then decides to discard the rest.
	headerPrefix := make([]byte, 16)
	_, err = io.ReadFull(r, headerPrefix)
	assert.Success(t, err)
	assert.Equal(t, "prefix", string(discardMsg1[:16]), string(headerPrefix))

	remaining := int64(len(discardMsg1)) - int64(len(headerPrefix))
	n, err := c.Discard(ctx, remaining+4096)
	assert.Success(t, err)
	assert.Equal(t, "discarded bytes", remaining, n)

	// The dictionary must contain every decompressed byte of the discarded
	// message (including the prefix read through Reader).
	assert.Equal(t, "takeover dictionary", discardMsg1, c.msgReader.dict.buf)

	// The interleaved ping was handled on the read path and answered.
	if !peer.sawPong(discardPingPayload) {
		t.Fatal("expected the interleaved ping to be answered with a pong")
	}

	// A successful discard positions the connection at the next message.
	typ2, p2, err := c.Read(ctx)
	assert.Success(t, err)
	assert.Equal(t, "next message type", MessageBinary, typ2)
	assert.Equal(t, "next message content", string(discardMsg2), string(p2))

	assert.Success(t, discardWaitScript(t, scriptErr))
}

// TestDiscardExactBudget verifies the boundary: a budget exactly equal to
// the decompressed message length is a successful discard and still leaves
// the stream aligned for the next Read.
func TestDiscardExactBudget(t *testing.T) {
	t.Parallel()

	ctx, cancel := context.WithTimeout(context.Background(), 15*time.Second)
	defer cancel()

	c, peer := discardFixtureConn(t)

	dc := newDiscardCompressor(t)
	comp1 := dc.compress(t, discardMsg1)
	comp2 := dc.compress(t, discardMsg2)

	scriptErr := discardRunScriptAsync(t, peer, comp1, comp2)

	typ, _, err := c.Reader(ctx)
	assert.Success(t, err)
	assert.Equal(t, "message type", MessageText, typ)

	n, err := c.Discard(ctx, int64(len(discardMsg1)))
	assert.Success(t, err)
	assert.Equal(t, "discarded bytes", int64(len(discardMsg1)), n)
	assert.Equal(t, "takeover dictionary", discardMsg1, c.msgReader.dict.buf)

	if !peer.sawPong(discardPingPayload) {
		t.Fatal("expected the interleaved ping to be answered with a pong")
	}

	typ2, p2, err := c.Read(ctx)
	assert.Success(t, err)
	assert.Equal(t, "next message type", MessageBinary, typ2)
	assert.Equal(t, "next message content", string(discardMsg2), string(p2))

	assert.Success(t, discardWaitScript(t, scriptErr))
}

// TestDiscardOverBudget verifies that exhausting the budget before the
// message ends returns ErrDiscardLimit, sends a 1009 close frame and closes
// the connection. The unread fragments must not become the next message.
func TestDiscardOverBudget(t *testing.T) {
	t.Parallel()

	ctx, cancel := context.WithTimeout(context.Background(), 15*time.Second)
	defer cancel()

	c, peer := discardFixtureConn(t)

	dc := newDiscardCompressor(t)
	comp1 := dc.compress(t, discardMsg1)
	comp2 := dc.compress(t, discardMsg2)

	scriptErr := discardRunScriptAsync(t, peer, comp1, comp2)

	_, _, err := c.Reader(ctx)
	assert.Success(t, err)

	const budget = 256
	n, err := c.Discard(ctx, budget)
	assert.Error(t, err)
	assert.ErrorIs(t, ErrDiscardLimit, err)
	if n < budget {
		t.Fatalf("expected at least %d discarded bytes, got %d", budget, n)
	}

	// The peer observes the explicit close with StatusMessageTooBig.
	closeEv := peer.waitEvent(t, func(ev discardPeerEvent) bool {
		return ev.opcode == opClose && ev.closeCode == StatusMessageTooBig
	}, 5*time.Second)
	assert.Equal(t, "close code", StatusMessageTooBig, closeEv.closeCode)

	// The Conn itself is closed.
	discardWaitClosed(t, c)

	// No next message can be read; the context-aware lock reports closed.
	readCtx, readCancel := context.WithTimeout(context.Background(), 2*time.Second)
	defer readCancel()
	_, _, err = c.Reader(readCtx)
	assert.ErrorIs(t, net.ErrClosed, err)

	// The script writer unwinds once the pipe is closed; its send error is
	// expected because the scenario tears the connection down early.
	_ = discardWaitScript(t, scriptErr)
}

// TestDiscardCancel verifies cancellation while Discard is blocked waiting
// for the withheld remainder of a fragmented message. The context error is
// returned, the connection is closed and the read lock is released.
func TestDiscardCancel(t *testing.T) {
	t.Parallel()

	c, peer := discardFixtureConn(t)

	dc := newDiscardCompressor(t)
	comp1 := dc.compress(t, discardMsg1)
	chunks := discardSplit(comp1, 32)

	gate := make(chan struct{})
	firstSent := make(chan struct{})
	scriptErr := make(chan error, 1)
	go func() {
		// Send only the first non-final frame and then withhold the rest.
		err := peer.send(header{
			opcode:        opText,
			fin:           false,
			rsv1:          true,
			payloadLength: int64(len(chunks[0])),
		}, chunks[0])
		close(firstSent)
		if err != nil {
			scriptErr <- err
			return
		}
		<-gate
		// The connection is gone by now; this write fails and unwinds.
		_ = peer.send(header{opcode: opContinuation, fin: true, payloadLength: 0}, nil)
		scriptErr <- nil
	}()

	bgCtx, bgCancel := context.WithCancel(context.Background())
	defer bgCancel()

	// Reader reads the first frame header; this also lets the peer's first
	// frame write complete through pipe rendezvous.
	_, _, err := c.Reader(bgCtx)
	assert.Success(t, err)

	select {
	case <-firstSent:
	case <-time.After(5 * time.Second):
		t.Fatal("peer never sent the first frame")
	}

	cancelCtx, cancel := context.WithCancel(context.Background())
	discardRes := make(chan struct {
		n   int64
		err error
	}, 1)
	go func() {
		n, err := c.Discard(cancelCtx, 1<<30)
		discardRes <- struct {
			n   int64
			err error
		}{n, err}
	}()

	discardWaitReadLockHeld(t, c)
	cancel()

	select {
	case res := <-discardRes:
		assert.ErrorIs(t, context.Canceled, res.err)
	case <-time.After(5 * time.Second):
		t.Fatal("Discard did not return after context cancellation")
	}

	discardWaitClosed(t, c)

	readCtx, readCancel := context.WithTimeout(context.Background(), 2*time.Second)
	defer readCancel()
	_, _, err = c.Reader(readCtx)
	assert.ErrorIs(t, net.ErrClosed, err)

	close(gate)
	select {
	case <-scriptErr:
	case <-time.After(5 * time.Second):
		t.Fatal("gated script did not exit")
	}
}

// TestDiscardReaderGuardUnchanged pins the existing Reader behavior: calling
// Reader while a fragmented message is open and unread still returns
// "previous message not read to completion". A successful Discard then lets
// the next Reader return the following message.
func TestDiscardReaderGuardUnchanged(t *testing.T) {
	t.Parallel()

	ctx, cancel := context.WithTimeout(context.Background(), 15*time.Second)
	defer cancel()

	c, peer := discardFixtureConn(t)

	const firstPart = "hello"
	const secondPart = "-world"
	const nextMsg = "next"

	firstErr := make(chan error, 1)
	go func() {
		firstErr <- peer.send(header{
			opcode:        opText,
			fin:           false,
			payloadLength: int64(len(firstPart)),
		}, []byte(firstPart))
	}()

	typ, _, err := c.Reader(ctx)
	assert.Success(t, err)
	assert.Equal(t, "message type", MessageText, typ)
	assert.Success(t, discardWaitScript(t, firstErr))

	// No payload byte beyond the frame header has been consumed and the
	// first frame is not FIN, so the unchanged guard rejects a second Reader.
	_, _, err = c.Reader(ctx)
	assert.Error(t, err)
	assert.Contains(t, err, "previous message not read to completion")

	restErr := make(chan error, 1)
	go func() {
		if err := peer.send(header{
			opcode:        opContinuation,
			fin:           true,
			payloadLength: int64(len(secondPart)),
		}, []byte(secondPart)); err != nil {
			restErr <- err
			return
		}
		restErr <- peer.send(header{
			opcode:        opText,
			fin:           true,
			payloadLength: int64(len(nextMsg)),
		}, []byte(nextMsg))
	}()

	n, err := c.Discard(ctx, 1024)
	assert.Success(t, err)
	assert.Equal(t, "discarded bytes", int64(len(firstPart)+len(secondPart)), n)

	typ2, p, err := c.Read(ctx)
	assert.Success(t, err)
	assert.Equal(t, "next type", MessageText, typ2)
	assert.Equal(t, "next message", nextMsg, string(p))

	assert.Success(t, discardWaitScript(t, restErr))
}

// TestDiscardWithoutActiveMessage verifies a Discard before Reader is a
// clear error and does not disturb the connection.
func TestDiscardWithoutActiveMessage(t *testing.T) {
	t.Parallel()

	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
	defer cancel()

	c, peer := discardFixtureConn(t)

	scriptErr := make(chan error, 1)
	go func() {
		scriptErr <- peer.send(header{
			opcode:        opText,
			fin:           true,
			payloadLength: 3,
		}, []byte("abc"))
	}()

	n, err := c.Discard(ctx, 100)
	assert.Error(t, err)
	assert.Equal(t, "returned bytes", int64(0), n)

	typ, p, err := c.Read(ctx)
	assert.Success(t, err)
	assert.Equal(t, "type", MessageText, typ)
	assert.Equal(t, "message", "abc", string(p))

	assert.Success(t, discardWaitScript(t, scriptErr))
}

// TestDiscardPeerCloseCleanup verifies a close frame interleaved between
// fragments is handled through the normal path and leaves the connection
// closed with the received CloseError and no stuck read lock.
func TestDiscardPeerCloseCleanup(t *testing.T) {
	t.Parallel()

	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
	defer cancel()

	c, peer := discardFixtureConn(t)

	scriptErr := make(chan error, 1)
	go func() {
		if err := peer.send(header{
			opcode:        opText,
			fin:           false,
			payloadLength: 4,
		}, []byte("data")); err != nil {
			scriptErr <- err
			return
		}
		closePayload := []byte{0x03, 0xe8} // 1000 normal closure
		scriptErr <- peer.send(header{
			opcode:        opClose,
			fin:           true,
			payloadLength: int64(len(closePayload)),
		}, closePayload)
	}()

	_, _, err := c.Reader(ctx)
	assert.Success(t, err)

	_, err = c.Discard(ctx, 1024)
	assert.Error(t, err)
	assert.Equal(t, "close status", StatusNormalClosure, CloseStatus(err))

	peer.waitEvent(t, func(ev discardPeerEvent) bool {
		return ev.opcode == opClose && ev.closeCode == StatusNormalClosure
	}, 5*time.Second)

	discardWaitClosed(t, c)

	readCtx, readCancel := context.WithTimeout(context.Background(), 2*time.Second)
	defer readCancel()
	_, _, err = c.Reader(readCtx)
	assert.ErrorIs(t, net.ErrClosed, err)

	assert.Success(t, discardWaitScript(t, scriptErr))
}

// TestDiscardProtocolErrorLockRelease verifies a protocol error encountered
// mid-discard returns and releases the read lock.
func TestDiscardProtocolErrorLockRelease(t *testing.T) {
	t.Parallel()

	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
	defer cancel()

	c, peer := discardFixtureConn(t)

	scriptErr := make(chan error, 1)
	go func() {
		if err := peer.send(header{
			opcode:        opText,
			fin:           false,
			payloadLength: 4,
		}, []byte("data")); err != nil {
			scriptErr <- err
			return
		}
		// RSV2 is reserved and illegal on a continuation frame.
		scriptErr <- peer.send(header{
			opcode:        opContinuation,
			fin:           false,
			rsv2:          true,
			payloadLength: 0,
		}, nil)
	}()

	_, _, err := c.Reader(ctx)
	assert.Success(t, err)

	_, err = c.Discard(ctx, 1024)
	assert.Error(t, err)
	assert.Contains(t, err, "unexpected rsv bits")

	peer.waitEvent(t, func(ev discardPeerEvent) bool {
		return ev.opcode == opClose && ev.closeCode == StatusProtocolError
	}, 5*time.Second)

	// The Discard deferred unlock must have released the read mutex.
	if !c.readMu.tryLock() {
		t.Fatal("read lock still held after protocol error")
	}
	c.readMu.unlock()

	assert.Success(t, discardWaitScript(t, scriptErr))
}

// TestDiscardConcurrentReader enforces the single-reader constraint while a
// Discard is blocked on a withheld fragment: a concurrent Reader with a
// short context fails on the context-aware lock, a concurrent Read on the
// old reader is serialized and sees EOF once Discard finishes, and the next
// message is then read normally.
func TestDiscardConcurrentReader(t *testing.T) {
	t.Parallel()

	bgCtx, bgCancel := context.WithCancel(context.Background())
	defer bgCancel()

	c, peer := discardFixtureConn(t)

	const part0 = "zero-"
	const part1 = "one-two-three"
	const nextMsg = "concurrent-next"

	gate := make(chan struct{})
	firstSent := make(chan struct{})
	scriptErr := make(chan error, 1)
	go func() {
		err := peer.send(header{
			opcode:        opText,
			fin:           false,
			payloadLength: int64(len(part0)),
		}, []byte(part0))
		close(firstSent)
		if err != nil {
			scriptErr <- err
			return
		}
		<-gate
		if err := peer.send(header{
			opcode:        opContinuation,
			fin:           true,
			payloadLength: int64(len(part1)),
		}, []byte(part1)); err != nil {
			scriptErr <- err
			return
		}
		scriptErr <- peer.send(header{
			opcode:        opText,
			fin:           true,
			payloadLength: int64(len(nextMsg)),
		}, []byte(nextMsg))
	}()

	typ, r, err := c.Reader(bgCtx)
	assert.Success(t, err)
	assert.Equal(t, "type", MessageText, typ)

	select {
	case <-firstSent:
	case <-time.After(5 * time.Second):
		t.Fatal("first fragment not sent")
	}

	discardRes := make(chan struct {
		n   int64
		err error
	}, 1)
	go func() {
		n, err := c.Discard(bgCtx, 1024)
		discardRes <- struct {
			n   int64
			err error
		}{n, err}
	}()

	discardWaitReadLockHeld(t, c)

	// A concurrent Read on the already-open reader blocks on the read lock
	// and is serialized until Discard completes; it then observes EOF.
	readRes := make(chan error, 1)
	go func() {
		buf := make([]byte, 64)
		_, err := r.Read(buf)
		readRes <- err
	}()

	// A concurrent Reader with a bounded context cannot steal the lock.
	lockCtx, lockCancel := context.WithTimeout(context.Background(), 300*time.Millisecond)
	_, _, lockErr := c.Reader(lockCtx)
	lockCancel()
	assert.Error(t, lockErr)
	assert.ErrorIs(t, context.DeadlineExceeded, lockErr)

	// Release the withheld remainder and let Discard finish.
	close(gate)

	select {
	case res := <-discardRes:
		assert.Success(t, res.err)
		assert.Equal(t, "discarded", int64(len(part0)+len(part1)), res.n)
	case <-time.After(5 * time.Second):
		t.Fatal("Discard did not complete")
	}

	select {
	case err := <-readRes:
		assert.ErrorIs(t, io.EOF, err)
	case <-time.After(5 * time.Second):
		t.Fatal("concurrent Read did not return after Discard")
	}

	typ2, p, err := c.Read(bgCtx)
	assert.Success(t, err)
	assert.Equal(t, "next type", MessageText, typ2)
	assert.Equal(t, "next message", nextMsg, string(p))

	assert.Success(t, discardWaitScript(t, scriptErr))
}

// TestDiscardEmptyMessage checks Discard on an empty message with budget 0.
func TestDiscardEmptyMessage(t *testing.T) {
	t.Parallel()

	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
	defer cancel()

	c, peer := discardFixtureConn(t)

	scriptErr := make(chan error, 1)
	go func() {
		scriptErr <- peer.send(header{opcode: opText, fin: true}, nil)
	}()

	_, _, err := c.Reader(ctx)
	assert.Success(t, err)

	n, err := c.Discard(ctx, 0)
	assert.Success(t, err)
	assert.Equal(t, "count", int64(0), n)

	assert.Success(t, discardWaitScript(t, scriptErr))
}

// TestDiscardSingleFrameCompressed covers the simplest compressed flow: a
// single FIN compressed frame discarded with an exact budget, followed by a
// normal Read of the next message.
func TestDiscardSingleFrameCompressed(t *testing.T) {
	t.Parallel()

	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
	defer cancel()

	c, peer := discardFixtureConn(t)

	singleMsg := []byte(strings.Repeat("single-frame-compressed-payload-0123456789-", 40))
	nextMsg := "after-single-frame-discard"

	dc := newDiscardCompressor(t)
	comp := dc.compress(t, singleMsg)

	scriptErr := make(chan error, 1)
	go func() {
		if err := peer.send(header{
			opcode:        opBinary,
			fin:           true,
			rsv1:          true,
			payloadLength: int64(len(comp)),
		}, comp); err != nil {
			scriptErr <- err
			return
		}
		scriptErr <- peer.send(header{
			opcode:        opText,
			fin:           true,
			payloadLength: int64(len(nextMsg)),
		}, []byte(nextMsg))
	}()

	typ, _, err := c.Reader(ctx)
	assert.Success(t, err)
	assert.Equal(t, "type", MessageBinary, typ)

	n, err := c.Discard(ctx, int64(len(singleMsg)))
	assert.Success(t, err)
	assert.Equal(t, "discarded", int64(len(singleMsg)), n)
	assert.Equal(t, "dictionary", singleMsg, c.msgReader.dict.buf)

	typ2, p, err := c.Read(ctx)
	assert.Success(t, err)
	assert.Equal(t, "next type", MessageText, typ2)
	assert.Equal(t, "next message", nextMsg, string(p))

	assert.Success(t, discardWaitScript(t, scriptErr))
}

// Compile-time guard that the public API has the intended signature.
var _ func(*Conn, context.Context, int64) (int64, error) = (*Conn).Discard

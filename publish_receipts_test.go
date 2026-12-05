package amqp091

import (
	"bufio"
	"bytes"
	"context"
	"errors"
	"fmt"
	"io"
	"net"
	"reflect"
	"sync"
	"sync/atomic"
	"testing"
	"time"
)

// TestPublishReceipts drives the real AMQP framing over net.Pipe with an
// in-process protocol peer. The peer decodes the actual frames the client
// writes (method + header + body), reads the reserved token header from the
// wire, and scripts basic.return / basic.ack / basic.nack frames back.
func TestPublishReceipts(t *testing.T) {
	t.Run("routing", testPublishReceiptRouting)
	t.Run("mixed_confirms", testPublishReceiptMixedConfirms)
	t.Run("shutdown", testPublishReceiptShutdown)
}

const receiptTestTimeout = 10 * time.Second

// ---------------------------------------------------------------------------
// In-process AMQP peer
// ---------------------------------------------------------------------------

// receivedPublish is a basic.publish reassembled from the peer's frames.
type receivedPublish struct {
	channel   uint16
	exchange  string
	key       string
	mandatory bool
	immediate bool
	props     properties
	headers   Table
	body      []byte
	token     string
	messageID string
}

type receiptPeer struct {
	t    *testing.T
	conn net.Conn
	br   *bufio.Reader
	rd   *reader
	bw   *bufio.Writer
	wr   *writer

	sendMu sync.Mutex

	pubs             chan *receivedPublish
	confirmSelects   atomic.Int32
	channelOpens     atomic.Int32
	connectionCloses atomic.Int32

	closeOnce sync.Once
	done      chan struct{}

	errMu sync.Mutex
	err   error
}

func newReceiptPeer(t *testing.T, server net.Conn) *receiptPeer {
	t.Helper()
	p := &receiptPeer{
		t:    t,
		conn: server,
		br:   bufio.NewReader(server),
		bw:   bufio.NewWriter(server),
		pubs: make(chan *receivedPublish, 64),
		done: make(chan struct{}),
	}
	p.rd = &reader{r: p.br}
	p.wr = &writer{w: p.bw}
	go p.serve()
	return p
}

func (p *receiptPeer) setErr(err error) {
	if err == nil {
		return
	}
	p.errMu.Lock()
	if p.err == nil {
		p.err = err
	}
	p.errMu.Unlock()
}

func (p *receiptPeer) peerErr() error {
	p.errMu.Lock()
	defer p.errMu.Unlock()
	return p.err
}

func (p *receiptPeer) close() {
	p.closeOnce.Do(func() {
		_ = p.conn.Close()
	})
	<-p.done
}

// sendFrame writes one frame from the peer goroutine or the test goroutine.
func (p *receiptPeer) sendFrame(f frame) error {
	p.sendMu.Lock()
	defer p.sendMu.Unlock()
	return p.wr.WriteFrame(f)
}

func (p *receiptPeer) sendMethod(channel uint16, m message) error {
	return p.sendFrame(&methodFrame{ChannelId: channel, Method: m})
}

// sendMessage writes a content-bearing method (basic.return) as method,
// header and body frames exactly like a real broker would.
func (p *receiptPeer) sendMessage(channel uint16, msg messageWithContent) error {
	props, body := msg.getContent()
	class, _ := msg.id()
	if err := p.sendMethod(channel, msg); err != nil {
		return err
	}
	if err := p.sendFrame(&headerFrame{
		ChannelId:  channel,
		ClassId:    class,
		Size:       uint64(len(body)),
		Properties: props,
	}); err != nil {
		return err
	}
	if len(body) > 0 {
		if err := p.sendFrame(&bodyFrame{ChannelId: channel, Body: body}); err != nil {
			return err
		}
	}
	return nil
}

func (p *receiptPeer) sendAck(channel, tag uint64, multiple bool) error {
	return p.sendMethod(uint16(channel), &basicAck{DeliveryTag: tag, Multiple: multiple})
}

func (p *receiptPeer) sendNack(channel, tag uint64, multiple bool) error {
	return p.sendMethod(uint16(channel), &basicNack{DeliveryTag: tag, Multiple: multiple, Requeue: false})
}

// sendReturnOf echoes the received properties/body back as a basic.return,
// so the client decodes the real reserved header from the wire.
func (p *receiptPeer) sendReturnOf(pub *receivedPublish, code uint16, text string) error {
	ret := &basicReturn{
		ReplyCode:  code,
		ReplyText:  text,
		Exchange:   pub.exchange,
		RoutingKey: pub.key,
	}
	ret.setContent(pub.props, pub.body)
	return p.sendMessage(pub.channel, ret)
}

func (p *receiptPeer) handshake() error {
	var header [8]byte
	if _, err := io.ReadFull(p.br, header[:]); err != nil {
		return fmt.Errorf("read protocol header: %w", err)
	}
	if string(header[:4]) != "AMQP" || header[4] != 0 || header[5] != 0 || header[6] != 9 || header[7] != 1 {
		return fmt.Errorf("unexpected protocol header %v", header)
	}

	if err := p.sendMethod(0, &connectionStart{
		VersionMajor:     0,
		VersionMinor:     9,
		ServerProperties: Table{"product": "receipt-test-peer", "version": "test"},
		Mechanisms:       "PLAIN",
		Locales:          "en_US",
	}); err != nil {
		return err
	}

	if _, err := p.readMethod(&connectionStartOk{}); err != nil {
		return fmt.Errorf("start-ok: %w", err)
	}

	if err := p.sendMethod(0, &connectionTune{
		ChannelMax: 2047,
		FrameMax:   1 << 20,
		Heartbeat:  0,
	}); err != nil {
		return err
	}

	if _, err := p.readMethod(&connectionTuneOk{}); err != nil {
		return fmt.Errorf("tune-ok: %w", err)
	}
	if _, err := p.readMethod(&connectionOpen{}); err != nil {
		return fmt.Errorf("open: %w", err)
	}
	return p.sendMethod(0, &connectionOpenOk{})
}

// readMethod reads one method frame and verifies its concrete type matches
// want (a pointer to the expected method struct).
func (p *receiptPeer) readMethod(want message) (message, error) {
	f, err := p.rd.ReadFrame()
	if err != nil {
		return nil, err
	}
	mf, ok := f.(*methodFrame)
	if !ok {
		return nil, fmt.Errorf("expected method frame, got %T", f)
	}
	if reflect.TypeOf(mf.Method) != reflect.TypeOf(want) {
		return nil, fmt.Errorf("expected %T, got %T", want, mf.Method)
	}
	return mf.Method, nil
}

func (p *receiptPeer) serve() {
	defer close(p.done)

	if err := p.handshake(); err != nil {
		p.setErr(err)
		return
	}

	for {
		f, err := p.rd.ReadFrame()
		if err != nil {
			p.setErr(fmt.Errorf("peer read: %w", err))
			return
		}

		mf, ok := f.(*methodFrame)
		if !ok {
			// Header/body frames are only consumed while reassembling a
			// publish inside readPublish; seeing one here means desync.
			p.setErr(fmt.Errorf("unexpected frame %T outside publish reassembly", f))
			return
		}

		switch m := mf.Method.(type) {
		case *connectionClose:
			p.connectionCloses.Add(1)
			_ = p.sendMethod(0, &connectionCloseOk{})
			return
		case *channelClose:
			_ = p.sendMethod(mf.ChannelId, &channelCloseOk{})
			return
		case *channelOpen:
			p.channelOpens.Add(1)
			if err := p.sendMethod(mf.ChannelId, &channelOpenOk{}); err != nil {
				p.setErr(err)
				return
			}
		case *confirmSelect:
			p.confirmSelects.Add(1)
			if err := p.sendMethod(mf.ChannelId, &confirmSelectOk{}); err != nil {
				p.setErr(err)
				return
			}
		case *basicPublish:
			pub, err := p.readPublish(mf.ChannelId, m)
			if err != nil {
				p.setErr(err)
				return
			}
			select {
			case p.pubs <- pub:
			case <-p.done:
				return
			}
		default:
			// start-ok/tune-ok/open are consumed during handshake; other
			// methods are not used by these tests.
		}
	}
}

func (p *receiptPeer) readPublish(channel uint16, m *basicPublish) (*receivedPublish, error) {
	hf, err := p.rd.ReadFrame()
	if err != nil {
		return nil, err
	}
	header, ok := hf.(*headerFrame)
	if !ok {
		return nil, fmt.Errorf("expected header frame after basic.publish, got %T", hf)
	}

	var body []byte
	for uint64(len(body)) < header.Size {
		bf, err := p.rd.ReadFrame()
		if err != nil {
			return nil, err
		}
		bodyFrame, ok := bf.(*bodyFrame)
		if !ok {
			return nil, fmt.Errorf("expected body frame, got %T", bf)
		}
		body = append(body, bodyFrame.Body...)
	}

	pub := &receivedPublish{
		channel:   channel,
		exchange:  m.Exchange,
		key:       m.RoutingKey,
		mandatory: m.Mandatory,
		immediate: m.Immediate,
		props:     header.Properties,
		headers:   header.Properties.Headers,
		body:      body,
		messageID: header.Properties.MessageId,
	}
	if tok, ok := header.Properties.Headers[PublishReceiptTokenHeader].(string); ok {
		pub.token = tok
	}
	return pub, nil
}

func (p *receiptPeer) waitPublish(t *testing.T) *receivedPublish {
	t.Helper()
	select {
	case pub := <-p.pubs:
		return pub
	case <-time.After(receiptTestTimeout):
		t.Fatalf("peer did not receive a basic.publish; peer error: %v", p.peerErr())
		return nil
	}
}

func (p *receiptPeer) assertNoPublish(t *testing.T, quiet time.Duration) {
	t.Helper()
	select {
	case pub := <-p.pubs:
		t.Fatalf("peer received unexpected publish: key=%q token=%q", pub.key, pub.token)
	case <-time.After(quiet):
	}
}

func (p *receiptPeer) waitConfirmSelects(t *testing.T, want int32) {
	t.Helper()
	waitUntil(t, receiptTestTimeout, func() bool {
		return p.confirmSelects.Load() >= want
	}, fmt.Sprintf("peer saw %d confirm.select frames, want %d (peer err=%v)", p.confirmSelects.Load(), want, p.peerErr()))
}

// ---------------------------------------------------------------------------
// Environment and assertion helpers
// ---------------------------------------------------------------------------

func receiptTestConfig() Config {
	return Config{
		SASL:      []Authentication{&PlainAuth{Username: "guest", Password: "guest"}},
		Heartbeat: 0,
	}
}

// newReceiptEnv wires a net.Pipe pair, runs the fake peer handshake, opens a
// real Connection and Channel through the library, and registers cleanup.
func newReceiptEnv(t *testing.T, cfg Config) (*receiptPeer, *Connection, *Channel) {
	t.Helper()
	server, client := net.Pipe()
	peer := newReceiptPeer(t, server)

	if cfg.SASL == nil {
		cfg.SASL = receiptTestConfig().SASL
	}
	if cfg.Heartbeat == 0 {
		cfg.Heartbeat = 0 // explicit: disable heartbeats on the pipe
	}

	conn, err := Open(client, cfg)
	if err != nil {
		peer.close()
		t.Fatalf("Open over net.Pipe: %v", err)
	}
	ch, err := conn.Channel()
	if err != nil {
		_ = conn.Close()
		peer.close()
		t.Fatalf("Connection.Channel: %v", err)
	}

	t.Cleanup(func() {
		peer.close()
		_ = conn.Close()
	})
	return peer, conn, ch
}

func mustPublishReceipt(t *testing.T, ch *Channel, key string, msg Publishing) *PublishReceipt {
	t.Helper()
	r, err := ch.PublishWithReceipt("", key, msg)
	if err != nil {
		t.Fatalf("PublishWithReceipt(key=%q): %v", key, err)
	}
	return r
}

func waitReceiptOutcome(t *testing.T, r *PublishReceipt) ReceiptOutcome {
	t.Helper()
	ctx, cancel := context.WithTimeout(context.Background(), receiptTestTimeout)
	defer cancel()
	out, err := r.Wait(ctx)
	if err != nil {
		t.Fatalf("receipt token=%s tag=%d wait: %v", r.token, r.tag, err)
	}
	return out
}

func waitReceiptStatus(t *testing.T, r *PublishReceipt, want ReceiptStatus) ReceiptOutcome {
	t.Helper()
	out := waitReceiptOutcome(t, r)
	if out.Status != want {
		t.Fatalf("receipt token=%s tag=%d: status=%q want %q (acked=%v, return=%v)",
			r.token, r.tag, out.Status, want, out.Acked, out.Return != nil)
	}
	return out
}

func waitUntil(t *testing.T, timeout time.Duration, cond func() bool, msg string) {
	t.Helper()
	deadline := time.Now().Add(timeout)
	for time.Now().Before(deadline) {
		if cond() {
			return
		}
		time.Sleep(10 * time.Millisecond)
	}
	t.Fatal(msg)
}

func drainReturn(t *testing.T, c <-chan Return, timeout time.Duration) Return {
	t.Helper()
	select {
	case r := <-c:
		return r
	case <-time.After(timeout):
		t.Fatal("timed out waiting for NotifyReturn delivery")
		return Return{}
	}
}

func assertNoReturn(t *testing.T, c <-chan Return, quiet time.Duration) {
	t.Helper()
	select {
	case r := <-c:
		t.Fatalf("unexpected return delivered to legacy listener: code=%d token=%v", r.ReplyCode, r.Headers[PublishReceiptTokenHeader])
	case <-time.After(quiet):
	}
}

func deepHeaders() Table {
	return Table{
		"biz-id": "same-business-id",
		"nested": Table{
			"items": []any{"alpha", 42, true, []byte("bytes-value")},
			"child": Table{"k": "v"},
		},
		"raw-bytes": []byte("header-bytes"),
	}
}

// ---------------------------------------------------------------------------
// routing: explicit enablement, validation, token correlation for two
// publishes sharing one MessageId but ending Routed vs Returned.
// ---------------------------------------------------------------------------

func testPublishReceiptRouting(t *testing.T) {
	peer, _, ch := newReceiptEnv(t, receiptTestConfig())

	// Receipt API is unavailable before explicit enablement.
	if r, err := ch.PublishWithReceipt("", "any.where", Publishing{Body: []byte("x")}); !errors.Is(err, ErrPublishReceiptsDisabled) || r != nil {
		t.Fatalf("before Enable: r=%v err=%v, want ErrPublishReceiptsDisabled", r, err)
	}
	peer.assertNoPublish(t, 150*time.Millisecond)

	// The bound must be a positive integer; validation happens before any
	// confirm.select frame is written.
	for _, bad := range []int{0, -1, -100} {
		if err := ch.EnablePublishReceipts(bad); err == nil {
			t.Fatalf("EnablePublishReceipts(%d) accepted", bad)
		}
	}
	if peer.confirmSelects.Load() != 0 {
		t.Fatalf("invalid Enable wrote %d confirm.select frames", peer.confirmSelects.Load())
	}

	if err := ch.EnablePublishReceipts(4); err != nil {
		t.Fatalf("EnablePublishReceipts(4): %v", err)
	}
	peer.waitConfirmSelects(t, 1)

	// A caller-supplied reserved header is rejected before any frame/sequence.
	reservedMsg := Publishing{
		MessageId: "dup-001",
		Headers:   Table{PublishReceiptTokenHeader: "forged-token", "biz": "x"},
		Body:      []byte("forged"),
	}
	if r, err := ch.PublishWithReceipt("", "route.ok", reservedMsg); !errors.Is(err, ErrPublishReceiptTokenReserved) || r != nil {
		t.Fatalf("reserved header: r=%v err=%v want ErrPublishReceiptTokenReserved", r, err)
	}
	peer.assertNoPublish(t, 150*time.Millisecond)
	if _, ok := reservedMsg.Headers[PublishReceiptTokenHeader]; !ok {
		t.Fatal("caller headers map was mutated by rejection path")
	}

	// Legacy listener keeps observing returns with full content/order.
	legacy := make(chan Return, 8)
	ch.NotifyReturn(legacy)

	originalHeaders := deepHeaders()
	wantHeaders := cloneTableDeep(originalHeaders)

	// Publish 1: same business MessageId, routable -> ack without return.
	msg1 := Publishing{
		MessageId: "dup-001",
		Headers:   cloneTableDeep(originalHeaders),
		Body:      []byte("payload-one"),
	}
	r1 := mustPublishReceipt(t, ch, "route.ok", msg1)
	pub1 := peer.waitPublish(t)

	if pub1.token == "" || pub1.token != r1.token {
		t.Fatalf("peer token %q does not match receipt token %q", pub1.token, r1.token)
	}
	if !pub1.mandatory || pub1.immediate {
		t.Fatalf("flags on wire: mandatory=%v immediate=%v, want true/false", pub1.mandatory, pub1.immediate)
	}
	if pub1.exchange != "" || pub1.key != "route.ok" {
		t.Fatalf("wire exchange/key = %q/%q", pub1.exchange, pub1.key)
	}
	if pub1.messageID != "dup-001" {
		t.Fatalf("business MessageId not preserved on wire: %q", pub1.messageID)
	}
	// Compare against the caller headers plus token after a wire
	// encode/decode round trip so decoded field types (e.g. int32 for the
	// AMQP 'I' integer type) match what the peer actually decoded.
	expectedWire := encodeDecodeTable(t, withTokenForTest(wantHeaders, pub1.token))
	if !reflect.DeepEqual(pub1.headers, expectedWire) {
		t.Fatalf("wire headers mismatch:\n got=%#v\nwant=%#v", pub1.headers, expectedWire)
	}
	if !reflect.DeepEqual(msg1.Headers, wantHeaders) {
		t.Fatalf("caller Headers were modified:\n got=%#v\nwant=%#v", msg1.Headers, wantHeaders)
	}
	if string(msg1.Body) != "payload-one" {
		t.Fatal("caller Body was modified")
	}

	if err := peer.sendAck(1, 1, false); err != nil {
		t.Fatal(err)
	}
	out1 := waitReceiptStatus(t, r1, ReceiptRouted)
	if !out1.Acked || out1.DeliveryTag != 1 || out1.Generation != 1 || out1.Return != nil {
		t.Fatalf("routed outcome wrong: %+v", out1)
	}

	// Publish 2: identical business MessageId (and same header shape), but
	// unroutable -> real basic.return carrying the token, then ack.
	msg2 := Publishing{
		MessageId: "dup-001",
		Headers:   cloneTableDeep(originalHeaders),
		Body:      []byte("payload-two"),
	}
	r2 := mustPublishReceipt(t, ch, "route.missing", msg2)
	pub2 := peer.waitPublish(t)

	if pub2.token == "" || pub2.token == r1.token || pub2.token != r2.token {
		t.Fatalf("token uniqueness/binding failed: r1=%q r2=%q peer=%q", r1.token, r2.token, pub2.token)
	}
	if pub2.messageID != "dup-001" {
		t.Fatalf("second MessageId: %q", pub2.messageID)
	}

	if err := peer.sendReturnOf(pub2, NoRoute, "NO_ROUTE"); err != nil {
		t.Fatal(err)
	}

	// The legacy listener receives the return with unchanged content and the
	// echoed reserved header.
	ret := drainReturn(t, legacy, receiptTestTimeout)
	if ret.ReplyCode != NoRoute || ret.ReplyText != "NO_ROUTE" || ret.Exchange != "" || ret.RoutingKey != "route.missing" {
		t.Fatalf("legacy return metadata wrong: %+v", ret)
	}
	if ret.MessageId != "dup-001" {
		t.Fatalf("legacy return MessageId=%q", ret.MessageId)
	}
	if tok, _ := ret.Headers[PublishReceiptTokenHeader].(string); tok != r2.token {
		t.Fatalf("legacy return token=%q want %q", ret.Headers[PublishReceiptTokenHeader], r2.token)
	}
	if string(ret.Body) != "payload-two" {
		t.Fatalf("legacy return body=%q", ret.Body)
	}
	if nested, ok := ret.Headers["nested"].(Table); !ok || nested["child"] == nil {
		t.Fatalf("nested headers not preserved in return: %#v", ret.Headers["nested"])
	}

	// RabbitMQ orders return before the confirm; now deliver the ack.
	if err := peer.sendAck(1, 2, false); err != nil {
		t.Fatal(err)
	}
	out2 := waitReceiptStatus(t, r2, ReceiptReturned)
	if !out2.Acked || out2.DeliveryTag != 2 || out2.Generation != 1 {
		t.Fatalf("returned outcome confirmation fields wrong: %+v", out2)
	}
	if out2.Return == nil {
		t.Fatal("Returned outcome missing return snapshot")
	}
	if out2.Return.ReplyCode != NoRoute || out2.Return.ReplyText != "NO_ROUTE" ||
		out2.Return.MessageId != "dup-001" {
		t.Fatalf("return snapshot metadata wrong: %+v", out2.Return)
	}
	if out2.Return.Headers[PublishReceiptTokenHeader] != r2.token {
		t.Fatalf("snapshot token header mismatch")
	}
	if string(out2.Return.Body) != "payload-two" {
		t.Fatalf("snapshot body=%q", out2.Return.Body)
	}
	if out2.Return.Headers["biz-id"] != "same-business-id" {
		t.Fatalf("business header lost: %#v", out2.Return.Headers)
	}

	// Every reader gets an independent deep snapshot: mutating one outcome
	// (including nested maps and body bytes) must not touch another.
	snapA, err := r2.Wait(context.Background())
	if err != nil {
		t.Fatal(err)
	}
	snapB, err := r2.Wait(context.Background())
	if err != nil {
		t.Fatal(err)
	}
	snapA.Status = ReceiptNacked
	snapA.Acked = false
	snapA.Return.Headers["tampered"] = "yes"
	snapA.Return.Headers["nested"].(Table)["child"].(Table)["k"] = "mutated"
	snapA.Return.Body[0]++
	if snapB.Status != ReceiptReturned || snapB.Acked != true {
		t.Fatalf("second snapshot changed after mutating first: %+v", snapB)
	}
	if _, ok := snapB.Return.Headers["tampered"]; ok {
		t.Fatal("snapshot Headers map aliases another reader")
	}
	if child := snapB.Return.Headers["nested"].(Table)["child"].(Table); child["k"] != "v" {
		t.Fatalf("nested header map aliases another reader: %#v", child)
	}
	if snapB.Return.Body[0] != 'p' {
		t.Fatalf("snapshot Body aliases another reader: %q", snapB.Return.Body)
	}
	if cur, ok := r2.Outcome(); !ok || cur.Status != ReceiptReturned {
		t.Fatalf("Outcome() non-blocking = %+v ok=%v", cur, ok)
	}

	// The routed receipt never produced a return; the healthy listener has
	// nothing else and no drops were counted.
	assertNoReturn(t, legacy, 150*time.Millisecond)
	if drops := ch.ReturnNotifyDropped(); drops != 0 {
		t.Fatalf("healthy listener caused %d drops", drops)
	}
}

// withTokenForTest builds the expected wire headers table for comparison.
func withTokenForTest(base Table, token string) Table {
	out := cloneTableDeep(base)
	out[PublishReceiptTokenHeader] = token
	return out
}

// encodeDecodeTable round-trips a headers table through the package's own
// table codec, returning the same dynamic types a protocol peer decodes.
func encodeDecodeTable(t *testing.T, in Table) Table {
	t.Helper()
	var buf bytes.Buffer
	if err := writeTable(&buf, in); err != nil {
		t.Fatalf("encode expected table: %v", err)
	}
	out, err := readTable(&buf)
	if err != nil {
		t.Fatalf("decode expected table: %v", err)
	}
	return out
}

// ---------------------------------------------------------------------------
// mixed_confirms: out-of-order confirms, multiple=true batch, return-then-nack,
// nack-without-return, ordinary Publish interleave, full legacy listener drop
// accounting, capacity release and wait cancellation.
// ---------------------------------------------------------------------------

func testPublishReceiptMixedConfirms(t *testing.T) {
	t.Run("ordering_batch_and_interleave", testMixedOrderingBatch)
	t.Run("overflow_capacity_and_cancel", testMixedOverflowCapacityCancel)
	t.Run("stranger_returns_order", testMixedStrangerReturns)
}

func testMixedOrderingBatch(t *testing.T) {
	peer, _, ch := newReceiptEnv(t, receiptTestConfig())
	if err := ch.EnablePublishReceipts(8); err != nil {
		t.Fatal(err)
	}
	peer.waitConfirmSelects(t, 1)

	healthy := make(chan Return, 16)
	ch.NotifyReturn(healthy)
	full := make(chan Return, 1) // registered but never drained
	ch.NotifyReturn(full)

	// Tag order is the allocation order under the publish lock.
	ra := mustPublishReceipt(t, ch, "mix.a", Publishing{MessageId: "m-a", Body: []byte("a")})
	pubA := peer.waitPublish(t)

	dcPlain, err := ch.PublishWithDeferredConfirm("", "mix.plain", true, false,
		Publishing{MessageId: "m-plain", Body: []byte("plain")})
	if err != nil {
		t.Fatalf("ordinary PublishWithDeferredConfirm interleave: %v", err)
	}
	pubPlain := peer.waitPublish(t)
	if pubPlain.token != "" {
		t.Fatalf("ordinary publish must not carry receipt token, got %q", pubPlain.token)
	}

	rb := mustPublishReceipt(t, ch, "mix.b", Publishing{MessageId: "m-b", Body: []byte("b")})
	pubB := peer.waitPublish(t)

	rc := mustPublishReceipt(t, ch, "mix.c", Publishing{MessageId: "m-c", Body: []byte("c")})
	pubC := peer.waitPublish(t)

	rd := mustPublishReceipt(t, ch, "mix.d", Publishing{MessageId: "m-d", Body: []byte("d")})
	pubD := peer.waitPublish(t)

	re := mustPublishReceipt(t, ch, "mix.e", Publishing{MessageId: "m-e", Body: []byte("e")})
	pubE := peer.waitPublish(t)

	// Sanity: the peer observed six ordered publishes with the expected flags.
	for i, pub := range []*receivedPublish{pubA, pubPlain, pubB, pubC, pubD, pubE} {
		if !pub.mandatory {
			t.Fatalf("publish %d not mandatory", i+1)
		}
	}

	// B (tag 3) is mandatory-unroutable: return first (it fills the cap-1
	// "full" legacy listener and the healthy one).
	if err := peer.sendReturnOf(pubB, PreconditionFailed, "UNROUTABLE-B"); err != nil {
		t.Fatal(err)
	}

	// Out-of-order single nack for C (tag 4): no return -> Nacked.
	if err := peer.sendNack(1, 4, false); err != nil {
		t.Fatal(err)
	}
	outC := waitReceiptStatus(t, rc, ReceiptNacked)
	if outC.Acked {
		t.Fatal("nack receipt reported Acked=true")
	}

	// Out-of-order single nack for B (tag 3) after its return -> Returned,
	// preserving the false ack bit and return details.
	if err := peer.sendNack(1, 3, false); err != nil {
		t.Fatal(err)
	}
	outB := waitReceiptStatus(t, rb, ReceiptReturned)
	if outB.Acked {
		t.Fatal("return-then-nack receipt reported Acked=true")
	}
	if outB.Return == nil || outB.Return.ReplyCode != PreconditionFailed || outB.Return.ReplyText != "UNROUTABLE-B" {
		t.Fatalf("B return details wrong: %+v", outB.Return)
	}
	if outB.Return.Headers[PublishReceiptTokenHeader] != rb.token {
		t.Fatal("B return token mismatch")
	}

	// Batch ack with multiple=true at tag 6 covers A(1), the ordinary
	// publish(2), D(5) and E(6); B/C already settled and must not change.
	if err := peer.sendAck(1, 6, true); err != nil {
		t.Fatal(err)
	}
	outA := waitReceiptStatus(t, ra, ReceiptRouted)
	if !outA.Acked || outA.DeliveryTag != 1 {
		t.Fatalf("A outcome %+v", outA)
	}
	outD := waitReceiptStatus(t, rd, ReceiptRouted)
	if outD.DeliveryTag != 5 {
		t.Fatalf("D tag=%d want 5", outD.DeliveryTag)
	}
	outE := waitReceiptStatus(t, re, ReceiptRouted)
	if outE.DeliveryTag != 6 {
		t.Fatalf("E tag=%d want 6", outE.DeliveryTag)
	}

	// The interleaved ordinary DeferredConfirmation still resolves with the
	// real batch ack bit.
	ack, err := dcPlain.WaitContext(contextWithTimeout(t))
	if err != nil || !ack {
		t.Fatalf("interleaved DeferredConfirmation: ack=%v err=%v", ack, err)
	}

	// The healthy legacy listener got B's return exactly once with content.
	ret := drainReturn(t, healthy, receiptTestTimeout)
	if ret.ReplyText != "UNROUTABLE-B" || ret.Headers[PublishReceiptTokenHeader] != rb.token {
		t.Fatalf("healthy listener return wrong: %+v", ret)
	}
	assertNoReturn(t, healthy, 150*time.Millisecond)

	// The cap-1 listener accepted the first return; no send was dropped yet.
	select {
	case got := <-full:
		if got.Headers[PublishReceiptTokenHeader] != rb.token {
			t.Fatalf("full listener queued wrong token: %v", got.Headers[PublishReceiptTokenHeader])
		}
	default:
		t.Fatal("cap-1 listener should hold B's return")
	}
	if drops := ch.ReturnNotifyDropped(); drops != 0 {
		t.Fatalf("unexpected drops before overflow: %d", drops)
	}

	// All receipt slots released after settlement; tracker accounting back
	// to zero for this generation.
	waitUntil(t, receiptTestTimeout, func() bool { return ch.receipts.activeCount() == 0 }, "receipt active count did not drain")
}

func testMixedOverflowCapacityCancel(t *testing.T) {
	peer, _, ch := newReceiptEnv(t, receiptTestConfig())
	if err := ch.EnablePublishReceipts(2); err != nil {
		t.Fatal(err)
	}
	peer.waitConfirmSelects(t, 1)

	// A legacy listener with buffer 1 that the application never reads.
	full := make(chan Return, 1)
	ch.NotifyReturn(full)

	// Fill both receipt slots; both messages are returned by the peer.
	r1 := mustPublishReceipt(t, ch, "cap.one", Publishing{MessageId: "cap-1", Body: []byte("1")})
	pub1 := peer.waitPublish(t)
	if err := peer.sendReturnOf(pub1, NoRoute, "R1"); err != nil {
		t.Fatal(err)
	}
	// The first return occupies the cap-1 listener buffer; the application
	// never reads it, so it stays full for the rest of the phase.
	waitUntil(t, receiptTestTimeout, func() bool { return len(full) == 1 }, "first return did not queue in cap-1 listener")

	r2 := mustPublishReceipt(t, ch, "cap.two", Publishing{MessageId: "cap-2", Body: []byte("2")})
	pub2 := peer.waitPublish(t)
	if err := peer.sendReturnOf(pub2, NoRoute, "R2"); err != nil {
		t.Fatal(err)
	}
	// Second return cannot fit the full legacy buffer -> non-blocking drop.
	waitUntil(t, receiptTestTimeout, func() bool { return ch.ReturnNotifyDropped() == 1 }, "expected one legacy drop for full listener")

	// In-flight bound reached: immediate rejection, no frame, no seq number.
	nextSeqBefore := ch.GetNextPublishSeqNo()
	if r, err := ch.PublishWithReceipt("", "cap.three", Publishing{Body: []byte("3")}); !errors.Is(err, ErrPublishReceiptInFlightFull) || r != nil {
		t.Fatalf("full bound: r=%v err=%v want ErrPublishReceiptInFlightFull", r, err)
	}
	peer.assertNoPublish(t, 200*time.Millisecond)
	if got := ch.GetNextPublishSeqNo(); got != nextSeqBefore {
		t.Fatalf("rejected publish consumed sequence: before=%d after=%d", nextSeqBefore, got)
	}
	if ch.receipts.activeCount() != 2 {
		t.Fatalf("active slots=%d want 2", ch.receipts.activeCount())
	}

	// Context cancellation stops only this wait; protocol ownership stays.
	ctx, cancel := context.WithCancel(context.Background())
	canceledErr := make(chan error, 1)
	go func() {
		_, err := r1.Wait(ctx)
		canceledErr <- err
	}()
	otherOut := make(chan ReceiptOutcome, 1)
	go func() {
		out, err := r1.Wait(context.Background())
		if err == nil {
			otherOut <- out
		}
	}()
	time.Sleep(150 * time.Millisecond) // let the waiters park
	cancel()
	select {
	case err := <-canceledErr:
		if !errors.Is(err, context.Canceled) {
			t.Fatalf("canceled wait err=%v want context.Canceled", err)
		}
	case <-time.After(receiptTestTimeout):
		t.Fatal("canceled Wait did not return")
	}
	if _, settled := r1.Outcome(); settled {
		t.Fatal("r1 settled before confirmation despite canceled waiter")
	}
	if ch.receipts.activeCount() != 2 {
		t.Fatal("canceled wait released a receipt slot")
	}

	// Confirm r1 (return already seen -> Returned, ack=true). This releases
	// one slot; the background waiter receives the same terminal outcome.
	if err := peer.sendAck(1, 1, false); err != nil {
		t.Fatal(err)
	}
	out1 := waitReceiptStatus(t, r1, ReceiptReturned)
	if !out1.Acked || out1.Return == nil || out1.Return.ReplyText != "R1" {
		t.Fatalf("r1 outcome %+v", out1)
	}
	select {
	case out := <-otherOut:
		if out.Status != ReceiptReturned || out.Token != r1.token {
			t.Fatalf("background waiter got %+v", out)
		}
	case <-time.After(receiptTestTimeout):
		t.Fatal("other waiter did not receive terminal state")
	}

	// One slot free while r2 remains in flight: a new receipt is accepted and
	// gets sequence tag 3 (the rejected attempt did not consume tag 3).
	r3 := mustPublishReceipt(t, ch, "cap.three-accepted", Publishing{MessageId: "cap-3", Body: []byte("3")})
	pub3 := peer.waitPublish(t)
	if r3.tag != 3 {
		t.Fatalf("r3 tag=%d want 3 (seq must not be consumed by rejection)", r3.tag)
	}
	if pub3.token != r3.token {
		t.Fatal("r3 token binding mismatch")
	}

	// Settle r2 (its return was dropped from the legacy buffer but the
	// internal receipt retained it) and r3 as routed.
	if err := peer.sendAck(1, 2, false); err != nil {
		t.Fatal(err)
	}
	out2 := waitReceiptStatus(t, r2, ReceiptReturned)
	if out2.Return == nil || out2.Return.ReplyText != "R2" {
		t.Fatalf("internal receipt lost dropped legacy return: %+v", out2.Return)
	}
	if err := peer.sendAck(1, 3, false); err != nil {
		t.Fatal(err)
	}
	out3 := waitReceiptStatus(t, r3, ReceiptRouted)
	if !out3.Acked {
		t.Fatal("r3 should be routed/acked")
	}
	waitUntil(t, receiptTestTimeout, func() bool { return ch.receipts.activeCount() == 0 }, "slots not released after confirms")

	// The legacy buffer is still full with r1's return (never read again).
	// Two more returned publishes each lose their legacy notification to the
	// non-blocking drop path, while their receipts still settle correctly.
	r4 := mustPublishReceipt(t, ch, "cap.four", Publishing{Body: []byte("4")})
	pub4 := peer.waitPublish(t)
	if err := peer.sendReturnOf(pub4, NoRoute, "R4"); err != nil {
		t.Fatal(err)
	}
	r5 := mustPublishReceipt(t, ch, "cap.five", Publishing{Body: []byte("5")})
	pub5 := peer.waitPublish(t)
	if err := peer.sendReturnOf(pub5, NoRoute, "R5"); err != nil {
		t.Fatal(err)
	}
	waitUntil(t, receiptTestTimeout, func() bool { return ch.ReturnNotifyDropped() == 3 }, "drop counter did not reach 3")

	if err := peer.sendAck(1, 4, false); err != nil {
		t.Fatal(err)
	}
	waitReceiptStatus(t, r4, ReceiptReturned)
	if err := peer.sendAck(1, 5, false); err != nil {
		t.Fatal(err)
	}
	waitReceiptStatus(t, r5, ReceiptReturned)

	// The single queued legacy notification is the earliest one (r1), with
	// original order/content for the buffer that had room.
	queued := drainReturn(t, full, receiptTestTimeout)
	if queued.Headers[PublishReceiptTokenHeader] != r1.token {
		t.Fatalf("full listener retained token %v, want r1 %q", queued.Headers[PublishReceiptTokenHeader], r1.token)
	}
	if drops := ch.ReturnNotifyDropped(); drops != 3 {
		t.Fatalf("total drops=%d want 3", drops)
	}
}

func contextWithTimeout(t *testing.T) context.Context {
	t.Helper()
	ctx, cancel := context.WithTimeout(context.Background(), receiptTestTimeout)
	t.Cleanup(cancel)
	return ctx
}

// testMixedStrangerReturns verifies that returns without the reserved token
// (ordinary Publish interleaved) or with an unknown/foreign token are never
// assigned to the earliest in-flight receipt: they only reach legacy
// NotifyReturn listeners, in wire order and with content intact.
func testMixedStrangerReturns(t *testing.T) {
	peer, _, ch := newReceiptEnv(t, receiptTestConfig())
	if err := ch.EnablePublishReceipts(4); err != nil {
		t.Fatal(err)
	}
	peer.waitConfirmSelects(t, 1)

	legacy := make(chan Return, 8)
	ch.NotifyReturn(legacy)

	// Receipt publish occupies tag 1 and is eventually routed.
	r := mustPublishReceipt(t, ch, "stranger.receipt", Publishing{MessageId: "str-1", Body: []byte("r")})
	pubR := peer.waitPublish(t)
	if pubR.token == "" {
		t.Fatal("receipt publish missing token on wire")
	}

	// Ordinary interleaved Publish occupies tag 2 and is unroutable: its
	// return carries no reserved header at all.
	dcOrd, err := ch.PublishWithDeferredConfirm("", "stranger.plain", true, false,
		Publishing{MessageId: "str-plain", Body: []byte("p")})
	if err != nil {
		t.Fatalf("ordinary interleaved publish: %v", err)
	}
	pubOrd := peer.waitPublish(t)
	if pubOrd.token != "" {
		t.Fatalf("ordinary publish must not carry token, got %q", pubOrd.token)
	}
	if err := peer.sendReturnOf(pubOrd, NoRoute, "ORDINARY_NO_TOKEN"); err != nil {
		t.Fatal(err)
	}

	// A return with a token no current receipt owns (stale generation or a
	// non-receipt client) is likewise a stranger.
	foreign := &basicReturn{ReplyCode: NoRoute, ReplyText: "FOREIGN_TOKEN", Exchange: "", RoutingKey: "foreign"}
	foreign.setContent(properties{
		MessageId: "stranger-msg",
		Headers:   Table{PublishReceiptTokenHeader: "does-not-exist-token"},
	}, []byte("foreign-body"))
	if err := peer.sendMessage(1, foreign); err != nil {
		t.Fatal(err)
	}

	// Buffered legacy listener keeps original order and content.
	first := drainReturn(t, legacy, receiptTestTimeout)
	if first.ReplyText != "ORDINARY_NO_TOKEN" || first.MessageId != "str-plain" || string(first.Body) != "p" {
		t.Fatalf("first stranger return wrong: %+v", first)
	}
	if _, hasToken := first.Headers[PublishReceiptTokenHeader]; hasToken {
		t.Fatal("token-less return unexpectedly carried the reserved header")
	}
	second := drainReturn(t, legacy, receiptTestTimeout)
	if second.ReplyText != "FOREIGN_TOKEN" || second.MessageId != "stranger-msg" ||
		second.Headers[PublishReceiptTokenHeader] != "does-not-exist-token" || string(second.Body) != "foreign-body" {
		t.Fatalf("foreign-token return wrong: %+v", second)
	}
	assertNoReturn(t, legacy, 150*time.Millisecond)
	if drops := ch.ReturnNotifyDropped(); drops != 0 {
		t.Fatalf("buffered listener dropped %d notifications", drops)
	}

	// Confirm the ordinary publish (tag 2) first, out of order relative to
	// tag 1; its DeferredConfirmation still resolves.
	if err := peer.sendAck(1, 2, false); err != nil {
		t.Fatal(err)
	}
	ack, err := dcOrd.WaitContext(contextWithTimeout(t))
	if err != nil || !ack {
		t.Fatalf("ordinary DeferredConfirmation after ack tag2: ack=%v err=%v", ack, err)
	}

	// The receipt (tag 1) gets its ack and is Routed with no return attached:
	// neither stranger return was mis-assigned to it.
	if err := peer.sendAck(1, 1, false); err != nil {
		t.Fatal(err)
	}
	out := waitReceiptStatus(t, r, ReceiptRouted)
	if out.Return != nil || out.DeliveryTag != 1 || out.Token != r.token {
		t.Fatalf("stranger returns leaked into receipt outcome: %+v", out)
	}
}

// ---------------------------------------------------------------------------
// shutdown: abrupt disconnect settles unknowns (return retained), a write
// failure leaves no placeholder, and the real auto-recovery path rotates
// generations so old tokens never match new publishes.
// ---------------------------------------------------------------------------

func testPublishReceiptShutdown(t *testing.T) {
	t.Run("disconnect_unknown", testShutdownDisconnectUnknown)
	t.Run("write_failure_no_placeholder", testShutdownWriteFailure)
	t.Run("recovery_new_generation", testShutdownRecoveryNewGeneration)
}

func testShutdownDisconnectUnknown(t *testing.T) {
	peer, conn, ch := newReceiptEnv(t, receiptTestConfig())
	if err := ch.EnablePublishReceipts(4); err != nil {
		t.Fatal(err)
	}
	peer.waitConfirmSelects(t, 1)

	legacy := make(chan Return, 4)
	ch.NotifyReturn(legacy)

	// rReturn: server returned it but no confirm arrived before the break.
	rReturn := mustPublishReceipt(t, ch, "down.returned", Publishing{MessageId: "down-1", Body: []byte("with-return")})
	pubReturn := peer.waitPublish(t)
	if err := peer.sendReturnOf(pubReturn, NoRoute, "NO_ROUTE_ON_DISCONNECT"); err != nil {
		t.Fatal(err)
	}
	got := drainReturn(t, legacy, receiptTestTimeout)
	if got.Headers[PublishReceiptTokenHeader] != rReturn.token {
		t.Fatal("return not delivered before disconnect")
	}

	// rPending: nothing came back at all.
	rPending := mustPublishReceipt(t, ch, "down.pending", Publishing{MessageId: "down-2", Body: []byte("pending")})
	pubPending := peer.waitPublish(t)
	if pubPending.token == "" {
		t.Fatal("pending publish missing token")
	}

	// Abruptly drop the broker side of the pipe. Recovery is disabled in
	// this Config, so the shutdown chain runs closeResources and settles.
	peer.close()

	outReturn := waitReceiptStatus(t, rReturn, ReceiptUnknown)
	if outReturn.Acked {
		t.Fatal("disconnected receipt must not be reported acked")
	}
	if outReturn.Return == nil {
		t.Fatal("Unknown receipt with a prior return must retain return details")
	}
	if outReturn.Return.ReplyCode != NoRoute || outReturn.Return.ReplyText != "NO_ROUTE_ON_DISCONNECT" ||
		outReturn.Return.MessageId != "down-1" || outReturn.Return.Headers[PublishReceiptTokenHeader] != rReturn.token ||
		string(outReturn.Return.Body) != "with-return" {
		t.Fatalf("retained return after disconnect wrong: %+v", outReturn.Return)
	}

	outPending := waitReceiptStatus(t, rPending, ReceiptUnknown)
	if outPending.Acked || outPending.Return != nil {
		t.Fatalf("pending disconnect outcome must be Unknown without return: %+v", outPending)
	}

	// Repeated waits return the same terminal snapshot.
	again, err := rReturn.Wait(context.Background())
	if err != nil || again.Status != ReceiptUnknown || again.Return == nil {
		t.Fatalf("repeat wait after shutdown: %+v err=%v", again, err)
	}

	// The connection/channel are marked closed by the shutdown chain.
	waitUntil(t, receiptTestTimeout, ch.IsClosed, "channel did not close after pipe break")
	_ = conn.Close()
}

func testShutdownWriteFailure(t *testing.T) {
	peer, _, ch := newReceiptEnv(t, receiptTestConfig())
	if err := ch.EnablePublishReceipts(1); err != nil {
		t.Fatal(err)
	}
	peer.waitConfirmSelects(t, 1)

	// Kill the broker transport before the receipt publish. The write path
	// must surface an error and roll back sequence + receipt placeholder.
	peer.close()

	r, err := ch.PublishWithReceipt("", "write.fails", Publishing{Body: []byte("partial")})
	if err == nil {
		t.Fatalf("publish after transport close succeeded with receipt %+v; want error", r)
	}
	if r != nil {
		t.Fatalf("failed publish returned a receipt handle: %+v", r)
	}
	waitUntil(t, receiptTestTimeout, func() bool { return ch.receipts.activeCount() == 0 }, "failed write left a receipt slot occupied")
	if !ch.receipts.empty() {
		t.Fatalf("failed write left receipt bindings or capacity slots")
	}
}

type peerFarm struct {
	t     *testing.T
	mu    sync.Mutex
	peers []*receiptPeer
}

func (f *peerFarm) dial(_, _ string) (net.Conn, error) {
	server, client := net.Pipe()
	p := newReceiptPeer(f.t, server)
	f.mu.Lock()
	f.peers = append(f.peers, p)
	f.mu.Unlock()
	return client, nil
}

func (f *peerFarm) last() *receiptPeer {
	f.mu.Lock()
	defer f.mu.Unlock()
	if len(f.peers) == 0 {
		return nil
	}
	return f.peers[len(f.peers)-1]
}

func (f *peerFarm) closeAll() {
	f.mu.Lock()
	peers := append([]*receiptPeer(nil), f.peers...)
	f.mu.Unlock()
	for _, p := range peers {
		p.close()
	}
}

func testShutdownRecoveryNewGeneration(t *testing.T) {
	farm := &peerFarm{t: t}
	t.Cleanup(farm.closeAll)

	initialClient, err := farm.dial("tcp", "unused:0")
	if err != nil {
		t.Fatal(err)
	}
	cfg := receiptTestConfig()
	cfg.Dial = farm.dial
	cfg.Recovery = &Recovery{
		ReconnectionConfig:   &ReconnectionConfig{MaxRetryCount: 2, RetryInterval: time.Millisecond},
		TopologyRecoveryMode: TopologyRecoveryDisabled,
	}
	conn, err := Open(initialClient, cfg)
	if err != nil {
		t.Fatalf("Open recovery config: %v", err)
	}
	// Connection.Reconnect re-parses c.url; the custom Dial ignores the addr.
	conn.url = "amqp://guest:guest@127.0.0.1:5672/"
	t.Cleanup(func() { _ = conn.Close() })

	ch, err := conn.Channel()
	if err != nil {
		t.Fatal(err)
	}
	legacy := make(chan Return, 8)
	ch.NotifyReturn(legacy)
	if err := ch.EnablePublishReceipts(4); err != nil {
		t.Fatal(err)
	}
	peer0 := farm.last()
	peer0.waitConfirmSelects(t, 1)

	// Old generation: one returned-but-unconfirmed receipt and one silent one.
	rOldReturn := mustPublishReceipt(t, ch, "gen1.returned", Publishing{MessageId: "same-id", Body: []byte("old-return")})
	pubOldReturn := peer0.waitPublish(t)
	if err := peer0.sendReturnOf(pubOldReturn, NoRoute, "OLD_GEN_RETURN"); err != nil {
		t.Fatal(err)
	}
	drainReturn(t, legacy, receiptTestTimeout)

	rOldPending := mustPublishReceipt(t, ch, "gen1.pending", Publishing{MessageId: "same-id", Body: []byte("old-pending")})
	pubOldPending := peer0.waitPublish(t)
	_ = pubOldPending

	oldToken := rOldReturn.token
	if ch.receipts.generationValue() != 1 {
		t.Fatalf("initial generation=%d want 1", ch.receipts.generationValue())
	}

	// Break the first transport. Recovery is enabled, so shutdown does not
	// tear down closeResources; the generation rotation happens in
	// Channel.resetState during the real reconnect.
	peer0.close()
	waitUntil(t, receiptTestTimeout, ch.IsClosed, "channel did not mark closed after break")

	// The old receipts are still open before the reconnect rotation.
	if _, settled := rOldReturn.Outcome(); settled {
		t.Fatal("old receipt settled before recovery rotation")
	}

	recErr := make(chan error, 1)
	go func() { recErr <- conn.Reconnect() }()
	select {
	case err := <-recErr:
		if err != nil {
			t.Fatalf("Connection.Reconnect: %v", err)
		}
	case <-time.After(20 * time.Second):
		t.Fatal("automatic-style reconnect did not complete")
	}

	peer1 := farm.last()
	if peer1 == peer0 || peer1 == nil {
		t.Fatal("reconnect did not create a new protocol peer")
	}
	peer1.waitChannelOpen(t, 1)
	peer1.waitConfirmSelects(t, 1)

	// Old receipts stayed in generation 1 and are now Unknown, with the
	// pre-rotation return preserved.
	outOldReturn := waitReceiptStatus(t, rOldReturn, ReceiptUnknown)
	if outOldReturn.Generation != 1 || outOldReturn.Token != oldToken {
		t.Fatalf("old returned receipt moved generations: %+v", outOldReturn)
	}
	if outOldReturn.Return == nil || outOldReturn.Return.ReplyText != "OLD_GEN_RETURN" ||
		outOldReturn.Return.Headers[PublishReceiptTokenHeader] != oldToken {
		t.Fatalf("old return details not preserved across rotation: %+v", outOldReturn.Return)
	}
	outOldPending := waitReceiptStatus(t, rOldPending, ReceiptUnknown)
	if outOldPending.Generation != 1 || outOldPending.Return != nil {
		t.Fatalf("old pending receipt wrong after rotation: %+v", outOldPending)
	}
	if gen := ch.receipts.generationValue(); gen != 2 {
		t.Fatalf("new generation=%d want 2", gen)
	}

	// New generation publish on the same Channel: seq restarts at tag 1 and
	// gets a fresh token that cannot collide with the old one.
	rNew := mustPublishReceipt(t, ch, "gen2.routed", Publishing{MessageId: "same-id", Body: []byte("new-gen")})
	pubNew := peer1.waitPublish(t)
	if rNew.generation != 2 {
		t.Fatalf("new receipt generation=%d want 2", rNew.generation)
	}
	if rNew.tag != 1 {
		t.Fatalf("new generation tag=%d want 1 (sequence restart)", rNew.tag)
	}
	if pubNew.token != rNew.token || pubNew.token == oldToken {
		t.Fatalf("new token binding/collision: new=%q peer=%q old=%q", rNew.token, pubNew.token, oldToken)
	}
	if pubNew.messageID != "same-id" {
		t.Fatal("business MessageId must survive generation rotation unchanged")
	}
	if !pubNew.mandatory || pubNew.immediate {
		t.Fatal("new generation publish lost mandatory=true/immediate=false")
	}
	if err := peer1.sendAck(1, 1, false); err != nil {
		t.Fatal(err)
	}
	outNew := waitReceiptStatus(t, rNew, ReceiptRouted)
	if !outNew.Acked || outNew.DeliveryTag != 1 || outNew.Generation != 2 {
		t.Fatalf("new generation outcome wrong: %+v", outNew)
	}

	// A return carrying the OLD token on the NEW generation is a stranger:
	// it must only reach legacy listeners and must not resurrect/re-match
	// the settled old receipt or touch the new receipt.
	stale := &basicReturn{ReplyCode: NoRoute, ReplyText: "STALE_OLD_TOKEN", Exchange: "", RoutingKey: "old-gen"}
	stale.setContent(properties{
		MessageId: "same-id",
		Headers:   Table{PublishReceiptTokenHeader: oldToken},
	}, []byte("stale"))
	if err := peer1.sendMessage(1, stale); err != nil {
		t.Fatal(err)
	}
	staleRet := drainReturn(t, legacy, receiptTestTimeout)
	if staleRet.ReplyText != "STALE_OLD_TOKEN" || staleRet.Headers[PublishReceiptTokenHeader] != oldToken {
		t.Fatalf("stale-token return not delivered to legacy listener: %+v", staleRet)
	}
	if again, _ := rOldReturn.Wait(context.Background()); again.Status != ReceiptUnknown {
		t.Fatalf("old receipt changed after stale token return: %s", again.Status)
	}
	if cur, ok := rNew.Outcome(); !ok || cur.Status != ReceiptRouted {
		t.Fatalf("new receipt disturbed by stale return: %+v ok=%v", cur, ok)
	}
	if drops := ch.ReturnNotifyDropped(); drops != 0 {
		t.Fatalf("buffered legacy listener dropped %d notifications in recovery phase", drops)
	}
}

func (p *receiptPeer) waitChannelOpen(t *testing.T, want int32) {
	t.Helper()
	waitUntil(t, receiptTestTimeout, func() bool { return p.channelOpens.Load() >= want },
		fmt.Sprintf("peer saw %d channel.open frames, want %d (err=%v)", p.channelOpens.Load(), want, p.peerErr()))
}

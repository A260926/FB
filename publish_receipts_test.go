package amqp091

import (
	"context"
	"errors"
	"sync"
	"sync/atomic"
	"testing"
	"time"
)

// startPeer spins up a fake broker plus a client Connection and waits until
// the handshake is complete.
func startPeer(t *testing.T) (*fakeBroker, *Connection) {
	t.Helper()
	b := newFakeBroker(t)
	go b.Run()
	c, err := b.Open(Config{
		Locale:    "en_US",
		Heartbeat: 0,
		FrameSize: 4096,
		SASL:      []Authentication{&PlainAuth{Username: "guest", Password: "guest"}},
		// Recovery lets the shutdown subtest exercise a recovery-style restart
		// of the confirm sequence. It never dials: the test peer serves it.
		Recovery: &Recovery{
			ReconnectionConfig: &ReconnectionConfig{
				MaxRetryCount: 3,
				RetryInterval: time.Millisecond,
			},
			TopologyRecoveryMode: TopologyRecoveryDisabled,
			ConnectionRecovery:   disabledConnectionRecovery{},
		},
	})
	if err != nil {
		t.Fatalf("open connection against local peer: %v", err)
	}
	t.Cleanup(func() {
		_ = b.server.Close()
		<-b.done
	})
	return b, c
}

// openReceiptChannel opens a channel, enables receipt mode, and returns the
// channel together with its numeric id.
func openReceiptChannel(t *testing.T, c *Connection, maxInFlight int) (*Channel, uint16) {
	t.Helper()
	ch, err := c.Channel()
	if err != nil {
		t.Fatalf("open channel: %v", err)
	}
	if err := ch.EnablePublishReceipts(maxInFlight); err != nil {
		t.Fatalf("enable publish receipts: %v", err)
	}
	return ch, ch.id
}

func waitReceipt(t *testing.T, r *PublishReceipt) PublishReceiptResult {
	t.Helper()
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	res, err := r.Wait(ctx)
	if err != nil {
		t.Fatalf("waiting receipt %q: %v", r.Token, err)
	}
	return res
}

// disabledConnectionRecovery keeps the test connection from attempting a
// dial-based reconnect; the tests drive Reconnect explicitly against the
// local peer.
type disabledConnectionRecovery struct{}

func (disabledConnectionRecovery) OnConnectionClose(*Connection, *Error) {}
func (disabledConnectionRecovery) OnChannelClose(*Channel, *Error)       {}

func TestPublishReceipts(t *testing.T) {
	t.Run("routing", testPublishReceiptRouting)
	t.Run("mixed_confirms", testPublishReceiptMixedConfirms)
	t.Run("shutdown", testPublishReceiptShutdown)
}

func TestPublishReceiptsRouting(t *testing.T) { testPublishReceiptRouting(t) }

// testPublishReceiptRouting covers the routed/returned distinction, the
// reserved token, caller data preservation, duplicate/empty MessageIds,
// selective returns, and legacy listener behaviour (ordering, full buffers,
// drop counting, unknown/tokenless returns).
func testPublishReceiptRouting(t *testing.T) {
	b, c := startPeer(t)
	ch, id := openReceiptChannel(t, c, 4)
	defer ch.Close()

	// Caller data that must survive untouched. Two tables share the same business
	// MessageId; nested tables and arrays must not be mutated.
	originalHeaders := Table{
		"witness": "first",
		"nested":  Table{"inner": "value", "deep": Table{"x": int32(1)}},
		"array":   []any{"a", Table{"b": "c"}, []byte("bytes")},
	}
	originalBody := []byte("payload")
	msg := Publishing{Headers: originalHeaders, MessageId: "same-id", ContentType: "text/plain", Body: originalBody}

	r1, err := ch.PublishWithReceipt("events", "routed", msg)
	if err != nil {
		t.Fatalf("publish routed: %v", err)
	}
	r2, err := ch.PublishWithReceipt("events", "missing", msg)
	if err != nil {
		t.Fatalf("publish returned: %v", err)
	}
	if r1.Token == r2.Token {
		t.Fatalf("tokens must be unique, both %q", r1.Token)
	}
	if r1.DeliveryTag != 1 || r2.DeliveryTag != 2 {
		t.Fatalf("delivery tags = %d,%d want 1,2", r1.DeliveryTag, r2.DeliveryTag)
	}
	if r1.Generation != r2.Generation || r1.Generation == 0 {
		t.Fatalf("generation = %d,%d", r1.Generation, r2.Generation)
	}

	pubs := b.waitForPublish(id, 2)
	if pubs[0].Props.MessageId != "same-id" || pubs[1].Props.MessageId != "same-id" {
		t.Fatalf("business MessageId not preserved: %q,%q", pubs[0].Props.MessageId, pubs[1].Props.MessageId)
	}
	for i, p := range pubs {
		if !p.Mandatory || p.Immediate {
			t.Fatalf("publish %d flags mandatory=%v immediate=%v, want true/false", i, p.Mandatory, p.Immediate)
		}
		if got, _ := p.Props.Headers[PublishReceiptTokenHeader].(string); got == "" {
			t.Fatalf("publish %d missing reserved token header", i)
		}
	}
	if pubs[0].Props.Headers[PublishReceiptTokenHeader] != r1.Token || pubs[1].Props.Headers[PublishReceiptTokenHeader] != r2.Token {
		t.Fatalf("tokens on the wire %v,%v do not match receipts %q,%q",
			pubs[0].Props.Headers[PublishReceiptTokenHeader], pubs[1].Props.Headers[PublishReceiptTokenHeader], r1.Token, r2.Token)
	}
	// Caller's headers/body must be byte-for-byte unchanged.
	if _, has := originalHeaders[PublishReceiptTokenHeader]; has {
		t.Fatal("reserved header leaked into caller's Headers")
	}
	if originalHeaders["witness"] != "first" {
		t.Fatal("caller Headers mutated")
	}
	if nested, ok := originalHeaders["nested"].(Table); !ok || nested["inner"] != "value" {
		t.Fatal("caller nested table mutated")
	}
	if string(originalBody) != "payload" {
		t.Fatal("caller Body mutated")
	}

	// Server returns only the second message (which shares MessageId and has a
	// different body) and then acks both out of order: ack 1 first, then ack 2.
	if err := b.sendReturn(pubs[1], 312, "NO_ROUTE"); err != nil {
		t.Fatalf("send return: %v", err)
	}
	// Give the reader a moment to record the return before confirming.
	time.Sleep(5 * time.Millisecond)
	if err := b.sendAck(id, 1, false); err != nil {
		t.Fatalf("ack 1: %v", err)
	}
	if err := b.sendAck(id, 2, false); err != nil {
		t.Fatalf("ack 2: %v", err)
	}

	res1 := waitReceipt(t, r1)
	res2 := waitReceipt(t, r2)

	if res1.Status != ReceiptRouted || !res1.Ack || res1.HasReturn {
		t.Fatalf("routed receipt = %+v", res1)
	}
	if res2.Status != ReceiptReturned {
		t.Fatalf("returned receipt status = %v want returned", res2.Status)
	}
	if !res2.Ack || !res2.HasReturn {
		t.Fatalf("returned receipt ack=%v hasReturn=%v want true/true", res2.Ack, res2.HasReturn)
	}
	if res2.Return.ReplyCode != 312 || res2.Return.ReplyText != "NO_ROUTE" {
		t.Fatalf("return reason = %d %q", res2.Return.ReplyCode, res2.Return.ReplyText)
	}
	if res2.Return.MessageId != "same-id" || string(res2.Return.Body) != "payload" {
		t.Fatalf("return content MessageId=%q body=%q", res2.Return.MessageId, res2.Return.Body)
	}
	if got, _ := res2.Return.Headers[PublishReceiptTokenHeader].(string); got != r2.Token {
		t.Fatalf("return token %q want %q", got, r2.Token)
	}
	if res2.Return.Headers["witness"] != "first" {
		t.Fatalf("return lost caller header")
	}

	// Snapshot independence: mutating one result must not affect another.
	res2Again := waitReceipt(t, r2)
	if res2Again.Return.Headers["witness"] != "first" {
		t.Fatal("second wait saw mutated header")
	}
	res2.Return.Headers["witness"] = "mutated"
	res2.Return.Body[0] = 'X'
	res2Again2 := waitReceipt(t, r2)
	if res2Again2.Return.Headers["witness"] != "first" || string(res2Again2.Return.Body) != "payload" {
		t.Fatalf("mutation leaked across snapshots: %v %q", res2Again2.Return.Headers["witness"], res2Again2.Return.Body)
	}

	// Caller-supplied reserved header is rejected before any sequence allocation.
	before := ch.GetNextPublishSeqNo()
	bad := msg
	bad.Headers = Table{PublishReceiptTokenHeader: "mine"}
	if _, err := ch.PublishWithReceipt("events", "k", bad); !errors.Is(err, ErrPublishReceiptReservedHeader) {
		t.Fatalf("reserved header rejection = %v", err)
	}
	if after := ch.GetNextPublishSeqNo(); after != before {
		t.Fatalf("rejected publish advanced sequence: before=%d after=%d", before, after)
	}

	// A return with a missing or unfamiliar token must never be guessed onto
	// the earliest in-flight receipt; it only reaches the legacy listener.
	// Register the legacy listener before sending anything so nothing races.
	legacy := ch.NotifyReturn(make(chan Return, 8))
	r3, err := ch.PublishWithReceipt("events", "pending", msg)
	if err != nil {
		t.Fatalf("publish r3: %v", err)
	}
	pubs = b.waitForPublish(id, 3)
	if err := b.sendReturnHeaders(id, "events", "pending", properties{
		MessageId: "same-id",
		Headers:   Table{"unrelated": "x"},
	}, []byte("unknown-body"), 312, "NO_ROUTE"); err != nil {
		t.Fatalf("send unknown return: %v", err)
	}
	select {
	case got := <-legacy:
		if got.Headers["unrelated"] != "x" {
			t.Fatalf("legacy return got %+v", got)
		}
	case <-time.After(time.Second):
		t.Fatal("tokenless return was not delivered to legacy listener")
	}
	// r3 must still be pending: the unknown return did not settle or poison it.
	select {
	case <-r3.Done():
		t.Fatalf("r3 settled from an unrelated return: %+v", mustResult(t, r3))
	default:
	}
	if err := b.sendAck(id, 3, false); err != nil {
		t.Fatalf("ack 3: %v", err)
	}
	if res := waitReceipt(t, r3); res.Status != ReceiptRouted || res.HasReturn {
		t.Fatalf("r3 result = %+v", res)
	}

	// In receipt mode the legacy listener still receives unrelated returns
	// with their content intact.
	if err := b.sendReturn(pubs[1], 312, "NO_ROUTE"); err != nil {
		t.Fatalf("send order return: %v", err)
	}
	select {
	case got := <-legacy:
		if got.Headers["witness"] != "first" {
			t.Fatalf("legacy content lost: %+v", got)
		}
	case <-time.After(time.Second):
		t.Fatal("legacy return not received in receipt mode")
	}

	// ...and a full legacy listener drops without stalling the reader, with a
	// queryable count, while the internal receipt still sees the return.
	_ = legacy
	fullListener := ch.NotifyReturn(make(chan Return, 1))
	// Fill it.
	fullListener <- Return{ReplyCode: 999}
	r4, err := ch.PublishWithReceipt("events", "returned4", msg)
	if err != nil {
		t.Fatalf("publish r4: %v", err)
	}
	pubs = b.waitForPublish(id, 4)
	if err := b.sendReturn(pubs[3], 312, "NO_ROUTE"); err != nil {
		t.Fatalf("send r4 return: %v", err)
	}
	if err := b.sendAck(id, 4, false); err != nil {
		t.Fatalf("ack r4: %v", err)
	}
	res4 := waitReceipt(t, r4)
	if res4.Status != ReceiptReturned || !res4.HasReturn {
		t.Fatalf("full listener prevented receipt settlement: %+v", res4)
	}
	if got := ch.DroppedReturnNotifications(); got == 0 {
		t.Fatal("expected a dropped legacy notification to be counted")
	}
	// And the reader clearly is not wedged: another publish/ack works.
	r5, err := ch.PublishWithReceipt("events", "after-drop", msg)
	if err != nil {
		t.Fatalf("publish after drop: %v", err)
	}
	pubs = b.waitForPublish(id, 5)
	if err := b.sendAck(id, 5, false); err != nil {
		t.Fatalf("ack 5: %v", err)
	}
	if res := waitReceipt(t, r5); res.Status != ReceiptRouted {
		t.Fatalf("publish after drop = %+v", res)
	}
}

// testPublishReceiptMixedConfirms covers interleaved ordinary Publish calls
// sharing the confirm sequence, out-of-order and multiple confirmations, nacks,
// full in-flight rejection without frame/sequence consumption, in-flight
// release, and wait-context cancellation.
func testPublishReceiptMixedConfirms(t *testing.T) {
	b, c := startPeer(t)
	ch, id := openReceiptChannel(t, c, 3)
	defer ch.Close()

	msg := Publishing{Headers: Table{"id": "same"}, MessageId: "dup", Body: []byte("body")}

	r1, err := ch.PublishWithReceipt("ex", "one", msg)
	if err != nil {
		t.Fatalf("pub1: %v", err)
	}
	// An ordinary Publish is interleaved and takes tag 2. It is not a receipt.
	if err := ch.Publish("ex", "plain", false, false, msg); err != nil {
		t.Fatalf("plain publish: %v", err)
	}
	r2, err := ch.PublishWithReceipt("ex", "two", msg)
	if err != nil {
		t.Fatalf("pub2: %v", err)
	}
	if r1.DeliveryTag != 1 || r2.DeliveryTag != 3 {
		t.Fatalf("tags with interleaved Publish = %d,%d want 1,3", r1.DeliveryTag, r2.DeliveryTag)
	}
	// The plain publish must not have inherited the receipt token.
	pubs := b.waitForPublish(id, 3)
	if _, has := pubs[1].Props.Headers[PublishReceiptTokenHeader]; has {
		t.Fatal("ordinary Publish inherited a receipt token")
	}
	if len(pubs[1].Props.Headers) != len(msg.Headers) {
		t.Fatalf("ordinary Publish headers changed: %v", pubs[1].Props.Headers)
	}

	// Fill the in-flight bound (3): r1, r2, and one more.
	r3, err := ch.PublishWithReceipt("ex", "three", msg)
	if err != nil {
		t.Fatalf("pub3: %v", err)
	}
	pubs = b.waitForPublish(id, 4)
	if r3.DeliveryTag != 4 {
		t.Fatalf("r3 tag = %d want 4", r3.DeliveryTag)
	}
	// At the limit: rejection writes no frame and consumes no sequence.
	before := ch.GetNextPublishSeqNo()
	_, err = ch.PublishWithReceipt("ex", "rejected", msg)
	if !errors.Is(err, ErrPublishReceiptsFull) {
		t.Fatalf("full in-flight rejection = %v", err)
	}
	if after := ch.GetNextPublishSeqNo(); after != before {
		t.Fatalf("rejected publish consumed sequence: %d -> %d", before, after)
	}
	// Peer saw no frame for the rejected publish.
	if got := len(b.publishes(id)); got != 4 {
		t.Fatalf("rejected publish wrote frames: broker saw %d publishes", got)
	}

	// Nack without a return -> Nacked (single), and out-of-order multiple ack
	// covering 1..4 settles the rest. Send nack 4 first.
	if err := b.sendNack(id, 4, false); err != nil {
		t.Fatalf("nack 4: %v", err)
	}
	if res := waitReceipt(t, r3); res.Status != ReceiptNacked || res.Ack || res.HasReturn {
		t.Fatalf("nack result = %+v", res)
	}
	// Nack released r3's slot, so a new publish is admitted.
	r4, err := ch.PublishWithReceipt("ex", "four", msg)
	if err != nil {
		t.Fatalf("publish after slot released: %v", err)
	}
	if r4.DeliveryTag != 5 {
		t.Fatalf("r4 tag = %d want 5", r4.DeliveryTag)
	}
	pubs = b.waitForPublish(id, 5)
	// Ack 5 with multiple=true covers 1..5 in one shot (r1, r2, r4).
	if err := b.sendAck(id, 5, true); err != nil {
		t.Fatalf("multiple ack: %v", err)
	}
	if res := waitReceipt(t, r1); res.Status != ReceiptRouted {
		t.Fatalf("r1 = %+v", res)
	}
	if res := waitReceipt(t, r2); res.Status != ReceiptRouted {
		t.Fatalf("r2 = %+v", res)
	}
	if res := waitReceipt(t, r4); res.Status != ReceiptRouted {
		t.Fatalf("r4 = %+v", res)
	}

	// Wait cancellation stops only that wait; the receipt still settles later
	// and other/later waiters see the same terminal state. Slot is retained.
	r5, err := ch.PublishWithReceipt("ex", "five", msg)
	if err != nil {
		t.Fatalf("publish r5: %v", err)
	}
	pubs = b.waitForPublish(id, 6)
	ctx, cancel := context.WithCancel(context.Background())
	cancel()
	if _, err := r5.Wait(ctx); !errors.Is(err, context.Canceled) {
		t.Fatalf("cancelled wait = %v", err)
	}
	// In-flight accounting must still include r5: fill the rest of the bound
	// (limit is 3) with two more receipts; r5 occupies one.
	r6, err := ch.PublishWithReceipt("ex", "six", msg)
	if err != nil {
		t.Fatalf("publish r6: %v", err)
	}
	r7, err := ch.PublishWithReceipt("ex", "seven", msg)
	if err != nil {
		t.Fatalf("publish r7: %v", err)
	}
	if _, err := ch.PublishWithReceipt("ex", "over", msg); !errors.Is(err, ErrPublishReceiptsFull) {
		t.Fatalf("cancelled waiter released the slot: %v", err)
	}
	pubs = b.waitForPublish(id, 8)
	// Settle r5 after the cancelled wait; its terminal state is still visible.
	if err := b.sendAck(id, 6, false); err != nil {
		t.Fatalf("ack r5: %v", err)
	}
	res5 := waitReceipt(t, r5)
	if res5.Status != ReceiptRouted || !res5.Ack {
		t.Fatalf("r5 after cancelled wait = %+v", res5)
	}
	// Settle r6/r7; their release admits more work.
	if err := b.sendAck(id, 7, false); err != nil {
		t.Fatalf("ack r6: %v", err)
	}
	if err := b.sendAck(id, 8, false); err != nil {
		t.Fatalf("ack r7: %v", err)
	}
	if res := waitReceipt(t, r6); res.Status != ReceiptRouted {
		t.Fatalf("r6 = %+v", res)
	}
	if res := waitReceipt(t, r7); res.Status != ReceiptRouted {
		t.Fatalf("r7 = %+v", res)
	}
	if _, err := ch.PublishWithReceipt("ex", "after-settle", msg); err != nil {
		t.Fatalf("slots not released after settles: %v", err)
	}
	pubs = b.waitForPublish(id, 9)
	// Settle tag 9 so the ordered legacy NotifyPublish stream is not held back;
	// its receipt was not retained by the caller.
	if err := b.sendAck(id, 9, false); err != nil {
		t.Fatalf("ack after-settle: %v", err)
	}

	// A returned message that is then nacked is Returned, with Ack=false and
	// the real nack bit preserved in the result's Ack field.
	r8, err := ch.PublishWithReceipt("ex", "return-nack", msg)
	if err != nil {
		t.Fatalf("publish r8: %v", err)
	}
	pubs = b.waitForPublish(id, 10)
	if err := b.sendReturn(pubs[9], 312, "NO_ROUTE"); err != nil {
		t.Fatalf("return r8: %v", err)
	}
	if err := b.sendNack(id, 10, false); err != nil {
		t.Fatalf("nack r8: %v", err)
	}
	res8 := waitReceipt(t, r8)
	if res8.Status != ReceiptReturned || res8.Ack || !res8.HasReturn || res8.Return.ReplyCode != 312 {
		t.Fatalf("return+nack = %+v", res8)
	}

	// The legacy NotifyPublish listener still sees ordinary confirmations in
	// order while receipt mode is enabled. Register a listener first and
	// publish two ordinary messages; both confirmations must arrive.
	confirmed := ch.NotifyPublish(make(chan Confirmation, 4))
	if err := ch.Publish("ex", "legacy-a", false, false, msg); err != nil {
		t.Fatalf("legacy publish a: %v", err)
	}
	if err := ch.Publish("ex", "legacy-b", false, false, msg); err != nil {
		t.Fatalf("legacy publish b: %v", err)
	}
	pubs = b.waitForPublish(id, 12)
	if err := b.sendAck(id, 11, false); err != nil {
		t.Fatalf("ack legacy a: %v", err)
	}
	if err := b.sendAck(id, 12, false); err != nil {
		t.Fatalf("ack legacy b: %v", err)
	}
	for want := uint64(11); want <= 12; want++ {
		select {
		case c := <-confirmed:
			if c.DeliveryTag != want || !c.Ack {
				t.Fatalf("legacy confirmation = %+v want tag %d ack", c, want)
			}
		case <-time.After(time.Second):
			t.Fatalf("legacy NotifyPublish lost confirmation %d", want)
		}
	}

	// An ordinary Publish still works and its DeferredConfirmation settles
	// while receipt mode is enabled; it shares the same confirm sequence.
	deferred, err := ch.PublishWithDeferredConfirm("ex", "deferred", true, false, msg)
	if err != nil {
		t.Fatalf("deferred publish: %v", err)
	}
	b.waitForPublish(id, 13)
	if err := b.sendAck(id, 13, false); err != nil {
		t.Fatalf("ack deferred: %v", err)
	}
	if deferred == nil || !deferred.Wait() {
		t.Fatal("DeferredConfirmation did not settle")
	}
}

// testPublishReceiptShutdown covers channel termination before confirmation,
// retained return details on Unknown, no false success, no automatic resend,
// and a new generation after recovery where old receipts/tokens cannot hit
// new publishings.
func testPublishReceiptShutdown(t *testing.T) {
	b, c := startPeer(t)
	ch, id := openReceiptChannel(t, c, 4)
	defer ch.Close()

	msg := Publishing{Headers: Table{"k": "v"}, MessageId: "same-id", Body: []byte("body")}

	// r1: return observed, then the channel terminates before any ack/nack.
	r1, err := ch.PublishWithReceipt("ex", "pending-return", msg)
	if err != nil {
		t.Fatalf("pub1: %v", err)
	}
	pubs := b.waitForPublish(id, 1)
	if err := b.sendReturn(pubs[0], 312, "NO_ROUTE"); err != nil {
		t.Fatalf("return r1: %v", err)
	}
	// r2: no return; just pending.
	r2, err := ch.PublishWithReceipt("ex", "pending", msg)
	if err != nil {
		t.Fatalf("pub2: %v", err)
	}
	pubs = b.waitForPublish(id, 2)

	// The peer closes the channel out from under the pending confirmations.
	if err := b.sendChannelClose(id, 320, "CONNECTION_FORCED"); err != nil {
		t.Fatalf("channel close: %v", err)
	}

	res1 := waitReceipt(t, r1)
	if res1.Status != ReceiptUnknown {
		t.Fatalf("r1 status = %v want unknown", res1.Status)
	}
	if res1.Ack {
		t.Fatalf("Unknown claimed success: %+v", res1)
	}
	if !res1.HasReturn || res1.Return.ReplyCode != 312 {
		t.Fatalf("Unknown dropped observed return details: %+v", res1)
	}
	res2 := waitReceipt(t, r2)
	if res2.Status != ReceiptUnknown || res2.HasReturn || res2.Ack {
		t.Fatalf("r2 unknown result = %+v", res2)
	}
	if res2.Err == nil {
		t.Fatal("Unknown receipt did not carry a termination reason")
	}

	// No automatic resend: the peer saw exactly the two publishes, nothing
	// re-published on channel shutdown.
	if got := len(b.publishes(id)); got != 2 {
		t.Fatalf("shutdown republished messages: broker saw %d publishes", got)
	}

	// Reconnect the channel with recovery-style reset; receipts enabled,
	// generation advances, tags restart at 1, and old tokens never match.
	// The confirm sequence restarts at 1 because resetState closes and resets
	// the confirms; drive that through the public reconnect path.
	if err := ch.Reconnect(); err != nil {
		t.Fatalf("reconnect: %v", err)
	}
	// Reconnect reopened the same channel id.
	pubs = b.waitForPublish(id, 2)

	r3, err := ch.PublishWithReceipt("ex", "gen2", msg)
	if err != nil {
		t.Fatalf("publish gen2: %v", err)
	}
	if r3.DeliveryTag != 1 {
		t.Fatalf("new generation first tag = %d want 1", r3.DeliveryTag)
	}
	if r3.Generation <= res1.Generation {
		t.Fatalf("generation did not advance: old=%d new=%d", res1.Generation, r3.Generation)
	}
	if r3.Token == r1.Token || r3.Token == r2.Token {
		t.Fatal("new publish reused an old token")
	}
	pubs = b.waitForPublish(id, 3)
	// A stale return carrying r1's token must not be correlated to r3.
	if err := b.sendReturnHeaders(id, "ex", "gen2", properties{
		MessageId: "same-id",
		Headers:   Table{PublishReceiptTokenHeader: r1.Token, "k": "v"},
	}, []byte("old-body"), 312, "NO_ROUTE"); err != nil {
		t.Fatalf("stale return: %v", err)
	}
	if err := b.sendAck(id, 1, false); err != nil {
		t.Fatalf("ack gen2: %v", err)
	}
	res3 := waitReceipt(t, r3)
	if res3.Status != ReceiptRouted || res3.HasReturn || res3.Token != r3.Token {
		t.Fatalf("stale return hit new generation: %+v", res3)
	}
	// The old receipt's terminal state is immutable in the old generation.
	if res1Again := waitReceipt(t, r1); res1Again.Status != ReceiptUnknown || res1Again.Generation != res1.Generation {
		t.Fatalf("old receipt changed after recovery: %+v", res1Again)
	}

	// Connection-level termination before confirmation -> Unknown for all
	// pending receipts, again with no resend.
	ch2, id2 := openReceiptChannel(t, c, 4)
	r4, err := ch2.PublishWithReceipt("ex", "conn-pending", msg)
	if err != nil {
		t.Fatalf("pub r4: %v", err)
	}
	pubs = b.waitForPublish(id2, 1)
	b.closeTransport()
	res4 := waitReceipt(t, r4)
	if res4.Status != ReceiptUnknown || res4.Ack {
		t.Fatalf("connection shutdown result = %+v", res4)
	}
	if got := len(b.publishes(id2)); got != 1 {
		t.Fatalf("connection shutdown republished: %d", got)
	}
	<-b.done
	_ = ch2
}

func mustResult(t *testing.T, r *PublishReceipt) PublishReceiptResult {
	t.Helper()
	res, ok := r.Result()
	if !ok {
		t.Fatal("receipt not settled")
	}
	return res
}

// TestPublishReceiptsSnapshotIndependence exercises the snapshot cloning
// without the wire (fast regression cover for the result copy semantics).
func TestPublishReceiptsSnapshotIndependence(t *testing.T) {
	inner := Table{"a": "b"}
	headers := Table{"nested": inner, "list": []any{Table{"c": "d"}, []byte("x")}, "raw": []byte("y")}
	res := PublishReceiptResult{
		Status:    ReceiptReturned,
		HasReturn: true,
		Return:    Return{Headers: headers, Body: []byte("body")},
	}
	cp := res.clone()
	if cp.Return.Headers["nested"].(Table)["a"] != "b" {
		t.Fatal("clone lost nested table")
	}
	cp.Return.Headers["nested"].(Table)["a"] = "mut"
	cp.Return.Headers["list"].([]any)[0].(Table)["c"] = "mut"
	cp.Return.Headers["raw"].([]byte)[0] = 'M'
	cp.Return.Body[0] = 'M'
	if inner["a"] != "b" || headers["list"].([]any)[0].(Table)["c"] != "d" ||
		string(headers["raw"].([]byte)) != "y" || string(res.Return.Body) != "body" {
		t.Fatal("mutating a clone changed the original snapshot")
	}
}

// TestPublishReceiptsConcurrentBounds checks admission under concurrency. The
// in-flight bound must be enforced atomically: at most `maxInFlight` publishes
// may be admitted, and rejected attempts leave no placeholder and consume no
// confirm sequence number.
func TestPublishReceiptsConcurrentBounds(t *testing.T) {
	b, c := startPeer(t)
	ch, id := openReceiptChannel(t, c, 2)
	defer ch.Close()

	var wg sync.WaitGroup
	var success int64
	for i := 0; i < 16; i++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			if _, err := ch.PublishWithReceipt("ex", "k", Publishing{}); err == nil {
				atomic.AddInt64(&success, 1)
			}
		}()
	}
	wg.Wait()
	// At most the in-flight bound may be admitted concurrently.
	got := atomic.LoadInt64(&success)
	if got > 2 {
		t.Fatalf("%d publishes exceeded the in-flight bound of 2", got)
	}
	if got == 0 {
		t.Fatal("no publish admitted")
	}
	// The peer saw exactly the admitted publishes; nothing was written for the
	// rejected ones.
	b.waitForPublish(id, int(got))
	time.Sleep(10 * time.Millisecond)
	if n := len(b.publishes(id)); n != int(got) {
		t.Fatalf("rejected publishes wrote frames: broker saw %d, admitted %d", n, got)
	}
	ch.receipts.m.Lock()
	inFlight := ch.receipts.inFlight
	ch.receipts.m.Unlock()
	if inFlight != int(got) {
		t.Fatalf("in-flight=%d admitted=%d: placeholders leaked", inFlight, got)
	}
}

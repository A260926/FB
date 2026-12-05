// Copyright (c) 2026 VMware, Inc. or its affiliates. All Rights Reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package amqp091

import (
	"context"
	"crypto/rand"
	"encoding/hex"
	"errors"
	"fmt"
	"strconv"
	"sync"
	"sync/atomic"
	"time"
)

// PublishReceiptTokenHeader is the reserved headers key used by
// Channel.PublishWithReceipt to correlate a mandatory publish with the
// basic.return the server sends back.
//
// basic.return frames carry no delivery tag, and a business MessageId may be
// empty or repeated, so neither the return order nor MessageId can identify
// the original publish. Every PublishWithReceipt attempt therefore generates
// a fresh, non-repeating token and places it in this header. The server echoes
// the message properties (including this header) on basic.return, and the
// receipt tracker matches the returned token back to the exact attempt.
//
// Applications must not set this header themselves: PublishWithReceipt
// rejects a Publishing whose Headers already contain the key.
const PublishReceiptTokenHeader = "x-client-publish-token"

// ReceiptStatus is the terminal state of a PublishWithReceipt attempt.
type ReceiptStatus string

const (
	// ReceiptRouted means the publish received a publisher ack and no
	// basic.return was observed: the mandatory message was routed.
	ReceiptRouted ReceiptStatus = "routed"

	// ReceiptReturned means a basic.return carrying this attempt's token was
	// observed and the publish then received its ack or nack. The real
	// confirmation bit is preserved in ReceiptOutcome.Acked and the return
	// details are available in ReceiptOutcome.Return.
	ReceiptReturned ReceiptStatus = "returned"

	// ReceiptNacked means the publish received a basic.nack and no
	// basic.return was observed.
	ReceiptNacked ReceiptStatus = "nacked"

	// ReceiptUnknown means no terminal ack/nack was observed before the
	// channel (or the current confirm generation) ended. This is never a
	// success claim: if a basic.return was seen first, its details are
	// retained in ReceiptOutcome.Return.
	ReceiptUnknown ReceiptStatus = "unknown"
)

// Errors returned by the receipt API. Callers can use errors.Is to match them.
var (
	// ErrPublishReceiptsDisabled is returned by PublishWithReceipt when the
	// channel has not been armed with EnablePublishReceipts.
	ErrPublishReceiptsDisabled = errors.New("amqp091: PublishWithReceipt requires EnablePublishReceipts before publishing")

	// ErrPublishReceiptInFlightFull is returned without writing any frame or
	// consuming a publisher sequence number when the configured maximum number
	// of unsettled receipt publishes is already in flight.
	ErrPublishReceiptInFlightFull = errors.New("amqp091: publish receipt in-flight limit reached")

	// ErrPublishReceiptTokenReserved is returned when the caller's Headers
	// already contain the reserved PublishReceiptTokenHeader.
	ErrPublishReceiptTokenReserved = errors.New("amqp091: headers must not contain the reserved " + PublishReceiptTokenHeader + " header")
)

var receiptTokenCounter atomic.Uint64

// newReceiptToken generates a token that is unique across every actual
// PublishWithReceipt attempt, including across channel/generation resets.
// The monotonic counter guarantees uniqueness even if the random suffix ever
// repeated; the random suffix makes tokens unguessable and avoids relying on
// sequence numbers that restart at 1 after recovery.
func newReceiptToken() string {
	var suffix [12]byte
	if _, err := rand.Read(suffix[:]); err != nil {
		return fmt.Sprintf("cpt-%d-%d", receiptTokenCounter.Add(1), time.Now().UnixNano())
	}
	return "cpt-" + strconv.FormatUint(receiptTokenCounter.Add(1), 10) + "-" + hex.EncodeToString(suffix[:])
}

// ReceiptReturn is an independent snapshot of the basic.return that matched a
// receipt. Its Headers map and Body slice are private copies: mutating the
// value returned by ReceiptOutcome never affects the tracker, other waiters,
// or the legacy NotifyReturn listeners.
type ReceiptReturn struct {
	ReplyCode  uint16
	ReplyText  string
	Exchange   string
	RoutingKey string

	// Message properties echoed by the server.
	ContentType     string
	ContentEncoding string
	DeliveryMode    uint8
	Priority        uint8
	CorrelationId   string
	ReplyTo         string
	Expiration      string
	MessageId       string
	Timestamp       time.Time
	Type            string
	UserId          string
	AppId           string

	Headers Table
	Body    []byte
}

func snapshotReceiptReturn(r *Return) *ReceiptReturn {
	if r == nil {
		return nil
	}
	return &ReceiptReturn{
		ReplyCode:       r.ReplyCode,
		ReplyText:       r.ReplyText,
		Exchange:        r.Exchange,
		RoutingKey:      r.RoutingKey,
		ContentType:     r.ContentType,
		ContentEncoding: r.ContentEncoding,
		DeliveryMode:    r.DeliveryMode,
		Priority:        r.Priority,
		CorrelationId:   r.CorrelationId,
		ReplyTo:         r.ReplyTo,
		Expiration:      r.Expiration,
		MessageId:       r.MessageId,
		Timestamp:       r.Timestamp,
		Type:            r.Type,
		UserId:          r.UserId,
		AppId:           r.AppId,
		Headers:         cloneTableDeep(r.Headers),
		Body:            cloneBytes(r.Body),
	}
}

// ReceiptOutcome is an immutable-at-read-time snapshot of a PublishReceipt's
// terminal state. Each Wait/Outcome call returns a fresh value with freshly
// copied Headers and Body, so the caller may mutate it without affecting any
// other reader.
type ReceiptOutcome struct {
	// Status is the terminal receipt state.
	Status ReceiptStatus

	// Acked preserves the real publisher confirmation bit: true for
	// basic.ack, false for basic.nack. For ReceiptReturned it reflects the
	// confirmation that followed the return; for ReceiptUnknown it is false.
	Acked bool

	// DeliveryTag is the publisher confirm sequence number bound to this
	// attempt inside the channel's publish lock.
	DeliveryTag uint64

	// Generation identifies the confirm generation (sequence restart) the
	// attempt belonged to. Old receipts keep their generation forever; a
	// generation rotation starts fresh tag/token indexes.
	Generation uint64

	// Token is the reserved header value generated for this attempt.
	Token string

	// Return holds the matched basic.return details, or nil when no return
	// was observed. It is retained even when the receipt ultimately settles
	// as ReceiptUnknown because the channel ended before the confirmation.
	Return *ReceiptReturn
}

// PublishReceipt is an awaitable, independent handle for one
// PublishWithReceipt attempt. It is safe for multiple goroutines to call
// Wait concurrently; every waiter observes the same terminal outcome.
//
// Cancelling the context passed to Wait only stops that one wait. It does
// not cancel the protocol ownership: the receipt remains tracked until the
// matching ack/nack or channel termination, and later waiters still receive
// the same terminal state.
type PublishReceipt struct {
	tracker    *publishReceiptTracker
	token      string
	generation uint64
	tag        uint64

	// done is closed exactly once when the receipt settles.
	done chan struct{}

	stateMu sync.Mutex
	settled bool
	status  ReceiptStatus
	acked   bool
	ret     *Return // private deep copy of the matched basic.return
}

// Done returns a channel that is closed once the receipt has settled.
func (r *PublishReceipt) Done() <-chan struct{} {
	return r.done
}

// Wait blocks until the receipt settles or ctx is canceled. When the receipt
// is terminal it returns an independent ReceiptOutcome snapshot and a nil
// error. If ctx ends first, the context error is returned and the receipt
// keeps its protocol ownership; a subsequent Wait (with another context) still
// returns the terminal outcome.
func (r *PublishReceipt) Wait(ctx context.Context) (ReceiptOutcome, error) {
	if ctx == nil {
		ctx = context.Background()
	}
	select {
	case <-ctx.Done():
		return ReceiptOutcome{}, ctx.Err()
	case <-r.done:
		return r.snapshot(), nil
	}
}

// Outcome returns the current snapshot and true when the receipt has settled,
// or a zero ReceiptOutcome and false while still in flight.
func (r *PublishReceipt) Outcome() (ReceiptOutcome, bool) {
	select {
	case <-r.done:
	default:
		return ReceiptOutcome{}, false
	}
	return r.snapshot(), true
}

// Snapshot returns an independent copy of the receipt's current state.
func (r *PublishReceipt) Snapshot() ReceiptOutcome {
	return r.snapshot()
}

func (r *PublishReceipt) snapshot() ReceiptOutcome {
	r.stateMu.Lock()
	defer r.stateMu.Unlock()

	out := ReceiptOutcome{
		Status:      r.status,
		Acked:       r.acked,
		DeliveryTag: r.tag,
		Generation:  r.generation,
		Token:       r.token,
	}
	if r.ret != nil {
		out.Return = snapshotReceiptReturn(r.ret)
	}
	return out
}

// publishReceiptTracker owns the bounded in-flight set and the token/tag
// indexes for the current confirm generation of one Channel. All state is
// guarded by mu. The tracker never blocks the AMQP reader: return/confirm
// correlation is map work and settlement only closes an in-memory channel.
type publishReceiptTracker struct {
	mu sync.Mutex

	armed       bool
	maxInFlight int
	generation  uint64

	// active is the number of bound attempts whose receipt has not settled
	// and whose write succeeded.
	active int

	byTag   map[uint64]*PublishReceipt
	byToken map[string]*PublishReceipt
}

func newPublishReceiptTracker() *publishReceiptTracker {
	return &publishReceiptTracker{
		generation: 1,
		byTag:      make(map[uint64]*PublishReceipt),
		byToken:    make(map[string]*PublishReceipt),
	}
}

// arm enables receipt mode with a positive bound. It is called only after
// Channel.Confirm has succeeded.
func (t *publishReceiptTracker) arm(maxInFlight int) {
	t.mu.Lock()
	defer t.mu.Unlock()
	t.armed = true
	t.maxInFlight = maxInFlight
	if t.byTag == nil {
		t.byTag = make(map[uint64]*PublishReceipt)
	}
	if t.byToken == nil {
		t.byToken = make(map[string]*PublishReceipt)
	}
	if t.generation == 0 {
		t.generation = 1
	}
}

func (t *publishReceiptTracker) isArmed() bool {
	t.mu.Lock()
	defer t.mu.Unlock()
	return t.armed
}

// reserve checks the bound and claims one slot. It must be paired with
// bind (on success) or abort (on a failed write).
func (t *publishReceiptTracker) reserve() error {
	t.mu.Lock()
	defer t.mu.Unlock()
	if !t.armed {
		return ErrPublishReceiptsDisabled
	}
	if t.active >= t.maxInFlight {
		return ErrPublishReceiptInFlightFull
	}
	t.active++
	return nil
}

// bind records the token<->sequence binding for a successfully allocated
// confirm tag. The caller holds the channel publish lock (ch.m), which is the
// same lock that serializes sequence allocation and frame writes with
// generation resets.
func (t *publishReceiptTracker) bind(token string, tag uint64) *PublishReceipt {
	t.mu.Lock()
	defer t.mu.Unlock()
	r := &PublishReceipt{
		tracker:    t,
		token:      token,
		generation: t.generation,
		tag:        tag,
		done:       make(chan struct{}),
		status:     "",
	}
	t.byTag[tag] = r
	t.byToken[token] = r
	return r
}

// abort drops a binding after the frame write failed. The receipt handle has
// not escaped to the caller, so nothing can wait on it.
func (t *publishReceiptTracker) abort(r *PublishReceipt) {
	t.mu.Lock()
	defer t.mu.Unlock()
	if cur, ok := t.byTag[r.tag]; ok && cur == r {
		delete(t.byTag, r.tag)
	}
	if cur, ok := t.byToken[r.token]; ok && cur == r {
		delete(t.byToken, r.token)
	}
	if t.active > 0 {
		t.active--
	}
}

// activeCount is a test/debug helper.
func (t *publishReceiptTracker) activeCount() int {
	t.mu.Lock()
	defer t.mu.Unlock()
	return t.active
}

// empty reports whether no bindings or capacity slots remain. It is a
// test/debug helper; callers must not read the map fields directly.
func (t *publishReceiptTracker) empty() bool {
	t.mu.Lock()
	defer t.mu.Unlock()
	return t.active == 0 && len(t.byTag) == 0 && len(t.byToken) == 0
}

func (t *publishReceiptTracker) generationValue() uint64 {
	t.mu.Lock()
	defer t.mu.Unlock()
	return t.generation
}

// onReturn correlates a decoded basic.return with a receipt via the reserved
// token header. Returns true when the return matched a current-generation
// receipt. Missing, non-string, unknown or stale-generation tokens do not
// match anything; the caller still fans the return out to legacy listeners.
func (t *publishReceiptTracker) onReturn(ret *Return) bool {
	token, _ := ret.Headers[PublishReceiptTokenHeader].(string)
	if token == "" {
		return false
	}

	t.mu.Lock()
	r := t.byToken[token]
	if r == nil {
		t.mu.Unlock()
		return false
	}
	r.stateMu.Lock()
	if !r.settled {
		// Keep a private deep copy so the receipt owns its return data.
		r.ret = cloneReturn(ret)
	}
	r.stateMu.Unlock()
	t.mu.Unlock()
	return true
}

// onConfirm settles receipts covered by a basic.ack/basic.nack frame. With
// multiple=true every current-generation receipt whose tag is <= the frame
// tag is settled with the frame's ack bit. Receipts already settled (for
// example by an earlier single confirmation) are skipped.
func (t *publishReceiptTracker) onConfirm(tag uint64, ack, multiple bool) {
	t.mu.Lock()
	var targets []*PublishReceipt
	if multiple {
		for _, r := range t.byTag {
			if r.tag <= tag {
				targets = append(targets, r)
			}
		}
	} else if r := t.byTag[tag]; r != nil {
		targets = append(targets, r)
	}
	for _, r := range targets {
		t.settleConfirmLocked(r, ack)
	}
	t.mu.Unlock()
}

// settleConfirmLocked settles one receipt. Callers must hold t.mu.
func (t *publishReceiptTracker) settleConfirmLocked(r *PublishReceipt, ack bool) {
	r.stateMu.Lock()
	defer r.stateMu.Unlock()

	if r.settled {
		return
	}
	r.settled = true
	r.acked = ack
	switch {
	case r.ret != nil:
		// RabbitMQ sends basic.return before the confirm for the same
		// mandatory message, so a retained return wins the classification
		// while the real ack bit is preserved separately.
		r.status = ReceiptReturned
	case ack:
		r.status = ReceiptRouted
	default:
		r.status = ReceiptNacked
	}

	delete(t.byTag, r.tag)
	delete(t.byToken, r.token)
	if t.active > 0 {
		t.active--
	}
	close(r.done)
}

// terminateUnknown settles every open receipt as Unknown at final channel
// teardown. Return details already observed are retained. The tracker keeps
// its generation and is not reused after closeResources.
func (t *publishReceiptTracker) terminateUnknown() {
	t.mu.Lock()
	defer t.mu.Unlock()
	t.settleAllUnknownLocked()
}

// rotateGeneration is the hook for the existing automatic-recovery path,
// where confirms reset sequence numbering back to 1 (see Channel.resetState).
// Every receipt from the old generation is settled Unknown with any retained
// return; indexes are replaced with fresh maps and the generation advances,
// so an old token can never match a publish in the new generation.
func (t *publishReceiptTracker) rotateGeneration() uint64 {
	t.mu.Lock()
	defer t.mu.Unlock()
	t.settleAllUnknownLocked()
	t.generation++
	t.byTag = make(map[uint64]*PublishReceipt)
	t.byToken = make(map[string]*PublishReceipt)
	t.active = 0
	return t.generation
}

// settleAllUnknownLocked settles all currently indexed receipts as Unknown.
// Callers must hold t.mu.
func (t *publishReceiptTracker) settleAllUnknownLocked() {
	for _, r := range t.byTag {
		r.stateMu.Lock()
		if !r.settled {
			r.settled = true
			r.status = ReceiptUnknown
			// r.acked stays false; r.ret (if any) is retained.
			close(r.done)
		}
		r.stateMu.Unlock()
	}
	t.byTag = make(map[uint64]*PublishReceipt)
	t.byToken = make(map[string]*PublishReceipt)
	t.active = 0
}

// EnablePublishReceipts explicitly puts the channel into publisher confirm
// mode (Channel.Confirm) and arms the bounded per-publish receipt interface
// with a positive maximum number of unsettled receipt publishes.
//
// maxInFlight must be positive. Once enabled, call PublishWithReceipt for each
// mandatory publish that needs a routed/returned/nacked/unknown receipt. The
// bound applies only to PublishWithReceipt attempts; ordinary Publish and
// PublishWithDeferredConfirm calls share the channel's confirm sequence but
// do not consume receipt slots.
//
// The receipt mode changes the delivery policy for legacy
// Channel.NotifyReturn listeners: when a listener channel has room, returns
// are delivered in order with unchanged content; when it is full, the return
// for that listener is dropped non-blockingly and the drop is counted by
// Channel.ReturnNotifyDropped. Receipt correlation itself never drops a
// return or confirmation and never blocks on application code. See the
// package README for the full convention.
func (ch *Channel) EnablePublishReceipts(maxInFlight int) error {
	if maxInFlight <= 0 {
		return fmt.Errorf("amqp091: EnablePublishReceipts requires a positive maxInFlight, got %d", maxInFlight)
	}
	if err := ch.Confirm(false); err != nil {
		return err
	}
	ch.receipts.arm(maxInFlight)
	return nil
}

// PublishWithReceipt publishes a mandatory message with immediate=false and
// returns an independent awaitable PublishReceipt. It is the bounded,
// per-attempt receipt API:
//
//   - The channel must first be armed with EnablePublishReceipts; otherwise
//     ErrPublishReceiptsDisabled is returned without writing anything.
//   - When the configured in-flight bound is reached,
//     ErrPublishReceiptInFlightFull is returned immediately: no frame is
//     written and no publisher sequence number is consumed.
//   - The caller's Headers (including nested values) and Body are never
//     modified. A fresh token is added to a private deep copy of Headers under
//     the reserved PublishReceiptTokenHeader key; a caller-supplied value for
//     that key is rejected with ErrPublishReceiptTokenReserved.
//   - The token and the confirm delivery tag are bound while holding the
//     channel publish lock, together with sequence allocation and the frame
//     write, so ordinary Publish calls interleaved on the same channel cannot
//     cross-bind tokens and tags.
//   - If the frame write fails after sequence allocation, the sequence is
//     released (mirroring PublishWithDeferredConfirm) and the placeholder
//     receipt is removed; the error is returned to the caller. A local write
//     failure is never reported as a server confirmation.
//
// The receipt settles exactly once: Routed on ack without a return;
// Returned when a token-matched return is followed by ack or nack (the real
// Ack bit, reason, properties and body are preserved); Nacked on nack without
// a return; Unknown if the channel/connection ends or the confirm generation
// resets before the confirmation arrives (return details retained if seen).
// Unknown messages are never automatically republished.
func (ch *Channel) PublishWithReceipt(exchange, routingKey string, msg Publishing) (*PublishReceipt, error) {
	if err := msg.Headers.Validate(); err != nil {
		return nil, err
	}
	if _, reserved := msg.Headers[PublishReceiptTokenHeader]; reserved {
		return nil, ErrPublishReceiptTokenReserved
	}

	// The publish lock serializes sequence allocation, token<->tag binding
	// and the frame write with generation reset/teardown paths that also take
	// ch.m (Channel.resetState and closeResources callers).
	ch.m.Lock()
	defer ch.m.Unlock()

	rc := ch.receipts
	if err := rc.reserve(); err != nil {
		return nil, err
	}

	token := newReceiptToken()
	headers := withReceiptTokenHeader(msg.Headers, token)

	// Receipt mode is only armed after Confirm succeeded, so confirming is
	// true here. Allocate the ordinary confirm sequence so receipt tags share
	// the exact same counter and wire ordering as interleaved Publish calls.
	dc := ch.confirms.publish()
	r := rc.bind(token, dc.DeliveryTag)

	err := ch.send(&basicPublish{
		Exchange:   exchange,
		RoutingKey: routingKey,
		Mandatory:  true, // fixed by the receipt contract
		Immediate:  false,
		Body:       msg.Body,
		Properties: properties{
			Headers:         headers,
			ContentType:     msg.ContentType,
			ContentEncoding: msg.ContentEncoding,
			DeliveryMode:    msg.DeliveryMode,
			Priority:        msg.Priority,
			CorrelationId:   msg.CorrelationId,
			ReplyTo:         msg.ReplyTo,
			Expiration:      msg.Expiration,
			MessageId:       msg.MessageId,
			Timestamp:       msg.Timestamp,
			Type:            msg.Type,
			UserId:          msg.UserId,
			AppId:           msg.AppId,
		},
	})
	if err != nil {
		// Roll back every placeholder: release the confirm sequence exactly
		// as PublishWithDeferredConfirm does, and drop the receipt binding and
		// its capacity slot. The handle r was never returned to a caller.
		ch.confirms.unpublish()
		rc.abort(r)
		return nil, err
	}

	return r, nil
}

// ReturnNotifyDropped reports the cumulative number of legacy
// Channel.NotifyReturn notifications that receipt-mode fan-out dropped
// non-blockingly because the listener's channel buffer was full. The counter
// is per Channel and monotonic; it counts delivery attempts to individual
// listeners (one dropped send per full listener per return).
//
// Drops affect only the legacy listener broadcast: the internal receipt
// correlation still processes every return, so receipt outcomes never lose
// return details because an application stopped reading a NotifyReturn
// channel.
func (ch *Channel) ReturnNotifyDropped() uint64 {
	return ch.returnNotifyDrops.Load()
}

// dispatchReturn routes a decoded basic.return into receipt correlation and
// then to legacy NotifyReturn listeners. It runs on the connection reader
// goroutine and must never block on an application channel.
func (ch *Channel) dispatchReturn(m *basicReturn) {
	ret := newReturn(*m)

	// Internal correlation first, independent of any listener buffer.
	ch.receipts.onReturn(ret)

	ch.notifyM.RLock()
	listeners := ch.returns
	receiptMode := ch.receipts.isArmed()
	if receiptMode {
		// Bounded, non-blocking legacy fan-out. Holding notifyM.RLock for
		// the send prevents closeResources from closing a listener channel
		// concurrently. A full buffer drops this notification for that
		// listener and increments the queryable counter instead of parking
		// the reader or building an unbounded queue.
		for _, c := range listeners {
			select {
			case c <- *ret:
			default:
				ch.returnNotifyDrops.Add(1)
			}
		}
	} else {
		// No receipt mode: preserve the historical behavior, including the
		// bounded blocking broadcast that waits up to notifyTimeout per
		// slow/full listener.
		notifyAll(listeners, *ret)
	}
	ch.notifyM.RUnlock()
}

// withReceiptTokenHeader returns a deep-copied headers table that includes the
// reserved token. The caller's table and any nested values are not touched.
func withReceiptTokenHeader(src Table, token string) Table {
	dst := cloneTableDeep(src)
	if dst == nil {
		dst = make(Table)
	}
	dst[PublishReceiptTokenHeader] = token
	return dst
}

func cloneReturn(r *Return) *Return {
	if r == nil {
		return nil
	}
	cp := *r
	cp.Headers = cloneTableDeep(r.Headers)
	cp.Body = cloneBytes(r.Body)
	return &cp
}

func cloneBytes(b []byte) []byte {
	if b == nil {
		return nil
	}
	cp := make([]byte, len(b))
	copy(cp, b)
	return cp
}

// cloneTableDeep returns a recursive copy of a headers table, cloning nested
// tables, field arrays and byte slices so the published wire properties and
// stored return snapshots never alias caller-owned nested values.
func cloneTableDeep(in Table) Table {
	if in == nil {
		return nil
	}
	out := make(Table, len(in))
	for k, v := range in {
		out[k] = cloneHeaderValue(v)
	}
	return out
}

func cloneHeaderValue(v any) any {
	switch x := v.(type) {
	case Table:
		return cloneTableDeep(x)
	case map[string]any:
		return cloneTableDeep(Table(x))
	case []any:
		cp := make([]any, len(x))
		for i := range x {
			cp[i] = cloneHeaderValue(x[i])
		}
		return cp
	case []byte:
		return cloneBytes(x)
	default:
		return v
	}
}

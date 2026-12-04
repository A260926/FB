// Copyright (c) 2021 VMware, Inc. or its affiliates. All Rights Reserved.
// Copyright (c) 2012-2021, Sean Treadway, SoundCloud Ltd.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package amqp091

import (
	"context"
	"errors"
	"fmt"
	"sync"
	"sync/atomic"
)

// PublishReceiptTokenHeader is the reserved header used to correlate a
// mandatory publishing with the basic.return the server sends back for it.
//
// basic.return carries no delivery tag, and application MessageId values are
// allowed to be empty or duplicated, so neither can be used to identify a
// publishing. PublishWithReceipt instead writes a unique token into this
// header on every publishing attempt and looks the token up in the returned
// content header. A Publishing whose Headers already contain this key is
// rejected before any frame is written.
const PublishReceiptTokenHeader = "x-client-publish-token"

var (
	// ErrPublishReceiptsNotEnabled is returned by PublishWithReceipt when the
	// channel has not been put into receipt mode with EnablePublishReceipts.
	ErrPublishReceiptsNotEnabled = errors.New("amqp: publish receipts are not enabled on this channel")

	// ErrPublishReceiptsFull is returned by PublishWithReceipt when the
	// configured maximum number of in-flight receipts has been reached. The
	// publishing is rejected before any frame is written and before a confirm
	// delivery tag is allocated.
	ErrPublishReceiptsFull = errors.New("amqp: publish receipts in-flight limit reached")

	// ErrPublishReceiptReservedHeader is returned when the caller supplied a
	// Publishing.Headers value that already contains PublishReceiptTokenHeader.
	ErrPublishReceiptReservedHeader = fmt.Errorf("amqp: Publishing.Headers already contains the reserved %q header", PublishReceiptTokenHeader)

	// ErrPublishReceiptsBadLimit is returned when the maximum number of
	// in-flight publish receipts is not a positive integer.
	ErrPublishReceiptsBadLimit = errors.New("amqp: publish receipts max in-flight must be a positive integer")
)

// PublishReceiptStatus describes the terminal state of a publish receipt.
type PublishReceiptStatus uint8

const (
	// PublishReceiptUnknown means the channel or connection ended before the
	// server confirmed the publishing. It is not a successful outcome even if
	// a basic.return was seen; the returned message is still available in the
	// receipt so callers do not have to guess what happened.
	PublishReceiptUnknown PublishReceiptStatus = iota

	// PublishReceiptRouted means the server acknowledged the publishing and no
	// basic.return was observed for it.
	PublishReceiptRouted

	// PublishReceiptReturned means a basic.return was observed for the
	// publishing and the server then acknowledged or negatively acknowledged
	// it. Ack holds the real server acknowledgement bit.
	PublishReceiptReturned

	// PublishReceiptNacked means the server negatively acknowledged the
	// publishing and no basic.return was observed.
	PublishReceiptNacked
)

// ReceiptStatus is an alias for PublishReceiptStatus.
type ReceiptStatus = PublishReceiptStatus

const (
	ReceiptUnknown  = PublishReceiptUnknown
	ReceiptRouted   = PublishReceiptRouted
	ReceiptReturned = PublishReceiptReturned
	ReceiptNacked   = PublishReceiptNacked
)

func (s PublishReceiptStatus) String() string {
	switch s {
	case PublishReceiptRouted:
		return "routed"
	case PublishReceiptReturned:
		return "returned"
	case PublishReceiptNacked:
		return "nacked"
	case PublishReceiptUnknown:
		return "unknown"
	default:
		return fmt.Sprintf("PublishReceiptStatus(%d)", uint8(s))
	}
}

// PublishReceiptResult is an independent snapshot of a receipt's terminal
// state. Every Wait call returns a fresh copy, including fresh copies of
// Return.Headers and Return.Body, so a caller modifying its result cannot
// affect another waiter.
type PublishReceiptResult struct {
	// DeliveryTag is the publisher-confirm sequence number bound to this
	// publishing when it was written.
	DeliveryTag uint64

	// Token is the unique value written to PublishReceiptTokenHeader.
	Token string

	// Generation identifies the channel session (confirm sequence generation)
	// the publishing belonged to. It changes when the channel recovers and
	// restarts delivery tags at 1.
	Generation uint64

	// Status is the terminal outcome.
	Status PublishReceiptStatus

	// Ack is the real server acknowledgement bit. It is true for Routed, the
	// server's ack bit for Returned, false for Nacked, and always false for
	// Unknown.
	Ack bool

	// HasReturn reports whether a basic.return was observed for this
	// publishing. It can be true with Status Unknown when the channel ended
	// after the return but before a confirm.
	HasReturn bool

	// Return holds the last basic.return observed for this publishing when
	// HasReturn is true. Its Headers still contain the reserved token header
	// as returned by the server.
	Return Return

	// Err is the channel or connection termination reason when Status is
	// PublishReceiptUnknown.
	Err error
}

// ReceiptResult is an alias for PublishReceiptResult.
type ReceiptResult = PublishReceiptResult

// PublishReceipt is the future of one PublishWithReceipt attempt.
//
// It settles exactly once: on the matching basic.ack/basic.nack, or when the
// channel or connection terminates. Waiting on a cancelled context stops only
// the individual Wait call; it does not release the in-flight protocol
// ownership of the publishing, and other callers can still wait for the same
// terminal state.
type PublishReceipt struct {
	// DeliveryTag and Token are immutable once the receipt is returned.
	DeliveryTag uint64
	Token       string
	Generation  uint64

	done chan struct{}

	// The fields below are written once before done is closed and are read
	// only after done is closed. The manager's mutex protects the write path.
	settled   bool
	hasReturn bool
	returned  Return
	result    PublishReceiptResult
}

// Done returns a channel that is closed when the receipt reaches its terminal
// state. The receipt settles on the matching confirm or channel termination.
func (r *PublishReceipt) Done() <-chan struct{} {
	return r.done
}

// Acked reports whether the server acknowledged this publishing. It is false
// while pending, for Nacked, and for Unknown. A Returned receipt reports the
// real server ack bit, even though the message was not routed.
func (r *PublishReceipt) Acked() bool {
	select {
	case <-r.done:
	default:
		return false
	}
	return r.result.Ack
}

// Result returns the terminal snapshot if the receipt has settled, without
// blocking.
func (r *PublishReceipt) Result() (PublishReceiptResult, bool) {
	select {
	case <-r.done:
		return r.result.clone(), true
	default:
		return PublishReceiptResult{}, false
	}
}

// Wait blocks until the receipt settles or ctx is cancelled. Cancelling ctx
// returns ctx.Err() but does not settle or release the underlying publishing:
// the receipt still settles later, and subsequent Wait calls observe the same
// terminal state.
func (r *PublishReceipt) Wait(ctx context.Context) (PublishReceiptResult, error) {
	if ctx == nil {
		ctx = context.Background()
	}
	select {
	case <-ctx.Done():
		return PublishReceiptResult{}, ctx.Err()
	case <-r.done:
		return r.result.clone(), nil
	}
}

// WaitContext is an alias for Wait.
func (r *PublishReceipt) WaitContext(ctx context.Context) (PublishReceiptResult, error) {
	return r.Wait(ctx)
}

func (r PublishReceiptResult) clone() PublishReceiptResult {
	c := r
	c.Return = cloneReturn(r.Return)
	return c
}

func cloneReturn(r Return) Return {
	if r.Headers != nil {
		r.Headers = cloneReceiptTable(r.Headers)
	}
	if r.Body != nil {
		r.Body = append([]byte(nil), r.Body...)
	}
	return r
}

func cloneReceiptTable(t Table) Table {
	if t == nil {
		return nil
	}
	c := make(Table, len(t))
	for k, v := range t {
		c[k] = cloneReceiptValue(v)
	}
	return c
}

func cloneReceiptValue(v any) any {
	switch x := v.(type) {
	case Table:
		return cloneReceiptTable(x)
	case []any:
		c := make([]any, len(x))
		for i, e := range x {
			c[i] = cloneReceiptValue(e)
		}
		return c
	case []byte:
		return append([]byte(nil), x...)
	default:
		return v
	}
}

// publishReceiptTokenSeq makes tokens unique process-wide, across channels and
// channel generations.
var publishReceiptTokenSeq atomic.Uint64

func newPublishReceiptToken(generation uint64) string {
	return fmt.Sprintf("%d-%d", generation, publishReceiptTokenSeq.Add(1))
}

// receiptManager owns the bounded set of in-flight receipts for one Channel.
// It is deliberately independent of the NotifyReturn/NotifyPublish listener
// channels: receipt settlement never blocks the connection reader.
type receiptManager struct {
	m sync.Mutex

	enabled     bool
	maxInFlight int
	inFlight    int
	generation  uint64

	byTag   map[uint64]*PublishReceipt
	byToken map[string]*PublishReceipt

	dropped uint64 // old NotifyReturn notifications dropped in receipt mode
}

func newReceiptManager() *receiptManager {
	return &receiptManager{
		byTag:      make(map[uint64]*PublishReceipt),
		byToken:    make(map[string]*PublishReceipt),
		generation: 1,
	}
}

func (m *receiptManager) enable(maxInFlight int) {
	m.m.Lock()
	defer m.m.Unlock()
	m.enabled = true
	m.maxInFlight = maxInFlight
}

func (m *receiptManager) isEnabled() bool {
	m.m.Lock()
	defer m.m.Unlock()
	return m.enabled
}

// admit checks the in-flight bound. Callers must hold the Channel publish
// mutex (ch.m) around admit, register and the frame write so that ordinary
// Publish calls cannot interleave their confirm sequence numbers.
func (m *receiptManager) admit() error {
	m.m.Lock()
	defer m.m.Unlock()
	if !m.enabled {
		return ErrPublishReceiptsNotEnabled
	}
	if m.inFlight >= m.maxInFlight {
		return ErrPublishReceiptsFull
	}
	return nil
}

func (m *receiptManager) register(tag uint64, token string, generation uint64) *PublishReceipt {
	r := &PublishReceipt{
		DeliveryTag: tag,
		Token:       token,
		Generation:  generation,
		done:        make(chan struct{}),
	}
	m.m.Lock()
	defer m.m.Unlock()
	m.byTag[tag] = r
	m.byToken[token] = r
	m.inFlight++
	return r
}

// discard relinquishes a receipt whose frames were not successfully written.
// It releases the admission slot and forgets the tag and token; the receipt
// itself is never returned to the caller, so no terminal state is fabricated
// for a message the server may never have seen.
func (m *receiptManager) discard(tag uint64) {
	m.m.Lock()
	defer m.m.Unlock()
	r, ok := m.byTag[tag]
	if !ok {
		return
	}
	delete(m.byTag, tag)
	delete(m.byToken, r.Token)
	m.inFlight--
}

func (m *receiptManager) generationNo() uint64 {
	m.m.Lock()
	defer m.m.Unlock()
	return m.generation
}

func (m *receiptManager) recordReturn(token string, ret Return) bool {
	m.m.Lock()
	defer m.m.Unlock()
	r, ok := m.byToken[token]
	if !ok || r.settled {
		return false
	}
	r.hasReturn = true
	r.returned = cloneReturn(ret)
	return true
}

// confirm settles receipts covered by one basic.ack or basic.nack. A multiple
// confirmation covers every receipt with a delivery tag at or below the
// confirmed tag. Each receipt settles exactly once.
func (m *receiptManager) confirm(tag uint64, multiple, ack bool) {
	m.m.Lock()
	defer m.m.Unlock()
	for _, r := range m.byTag {
		if r.settled {
			continue
		}
		if multiple {
			if r.DeliveryTag > tag {
				continue
			}
		} else if r.DeliveryTag != tag {
			continue
		}
		m.settleLocked(r, ack, false, nil)
	}
}

// unknownAll settles every still-pending receipt as Unknown when the channel
// or connection ends. Return details, if any were seen, are preserved.
func (m *receiptManager) unknownAll(err error) {
	m.m.Lock()
	defer m.m.Unlock()
	for _, r := range m.byTag {
		if r.settled {
			continue
		}
		m.settleLocked(r, false, true, err)
	}
}

// settleLocked finalizes one receipt. Caller holds m.m.
func (m *receiptManager) settleLocked(r *PublishReceipt, ack, unknown bool, err error) {
	if r.settled {
		return
	}
	res := PublishReceiptResult{
		DeliveryTag: r.DeliveryTag,
		Token:       r.Token,
		Generation:  r.Generation,
		Ack:         false,
		Err:         err,
	}
	switch {
	case unknown:
		res.Status = PublishReceiptUnknown
		res.Ack = false
		if r.hasReturn {
			res.HasReturn = true
			res.Return = cloneReturn(r.returned)
		}
	case r.hasReturn:
		res.Status = PublishReceiptReturned
		res.Ack = ack
		res.HasReturn = true
		res.Return = cloneReturn(r.returned)
	case ack:
		res.Status = PublishReceiptRouted
		res.Ack = true
	default:
		res.Status = PublishReceiptNacked
		res.Ack = false
	}

	r.result = res
	r.settled = true
	delete(m.byTag, r.DeliveryTag)
	delete(m.byToken, r.Token)
	m.inFlight--
	close(r.done)
}

// reset moves the manager to a new confirm generation. Pending receipts are
// settled as Unknown and their tokens/tags are forgotten, so a stale return
// carrying an old token can never be matched to a publishing in the new
// generation. The enabled state and limit are preserved across recovery.
func (m *receiptManager) reset(err error) {
	m.unknownAll(err) // settles and clears maps under m.m
	m.m.Lock()
	m.generation++
	m.m.Unlock()
}

// notifyLegacyReturnNonBlocking delivers a basic.return to the legacy
// NotifyReturn listener channels without ever blocking the connection reader.
// It is only used in receipt mode: a listener whose buffer is full drops this
// notification (counted in DroppedReturnNotifications) instead of creating an
// unbounded background queue or wedging the reader.
func notifyLegacyReturnNonBlocking(ch *Channel, ret Return) {
	ch.notifyM.RLock()
	defer ch.notifyM.RUnlock()
	for _, c := range ch.returns {
		select {
		case c <- ret:
		default:
			ch.receipts.incDropped()
		}
	}
}

// receiptTokenFromHeaders extracts the reserved correlation token from a
// returned content header. It accepts non-string values by rejecting them:
// only the exact token string written by PublishWithReceipt may match.
func receiptTokenFromHeaders(headers Table) (string, bool) {
	if headers == nil {
		return "", false
	}
	token, ok := headers[PublishReceiptTokenHeader].(string)
	if !ok || token == "" {
		return "", false
	}
	return token, true
}

func (m *receiptManager) droppedCount() uint64 {
	m.m.Lock()
	defer m.m.Unlock()
	return m.dropped
}

func (m *receiptManager) incDropped() {
	m.m.Lock()
	m.dropped++
	m.m.Unlock()
}

/*
EnablePublishReceipts puts the channel into confirm mode (if it is not
already there) and enables the bounded per-publishing receipt interface used
by PublishWithReceipt.

maxInFlight must be a positive integer. It caps the number of publishings
whose receipts have not settled yet. When the cap is reached, PublishWithReceipt
rejects the publishing before writing any frame and before allocating a confirm
delivery tag; settled receipts release their slot immediately.

The channel continues to support the existing Publish and
PublishWithDeferredConfirm APIs while receipt mode is enabled, including while
receipt publishes are in flight. Their confirm delivery tags share one
sequence with PublishWithReceipt and never cross-correlate.
*/
func (ch *Channel) EnablePublishReceipts(maxInFlight int) error {
	if maxInFlight <= 0 {
		return ErrPublishReceiptsBadLimit
	}
	if ch.IsClosed() {
		return ErrClosed
	}
	if !ch.confirming.Load() {
		if err := ch.Confirm(false); err != nil {
			return err
		}
	}
	ch.receipts.enable(maxInFlight)
	ch.confirms.enableReceiptMode()
	return nil
}

/*
ConfirmWithPublishReceipts is an alias for EnablePublishReceipts.
*/
func (ch *Channel) ConfirmWithPublishReceipts(maxInFlight int) error {
	return ch.EnablePublishReceipts(maxInFlight)
}

/*
DroppedLegacyNotifications returns how many notifications destined for the
legacy NotifyReturn or NotifyPublish listeners have been dropped because
receipt mode was enabled and the listener's buffer was full.

In receipt mode, internal publish receipt correlation is never dropped or
delayed by a slow or full legacy listener; only those legacy notifications are
subject to non-blocking dropping. The counter is zero when receipt mode has
never been enabled.
*/
func (ch *Channel) DroppedLegacyNotifications() uint64 {
	return ch.receipts.droppedCount() + ch.confirms.legacyDroppedCount()
}

// DroppedReturnNotifications returns only the legacy NotifyReturn drops. See
// DroppedLegacyNotifications for the combined count.
func (ch *Channel) DroppedReturnNotifications() uint64 {
	return ch.receipts.droppedCount()
}

/*
PublishWithReceipt publishes msg with a per-publishing receipt.

It behaves like Publish but always sets mandatory=true and immediate=false, and
returns a PublishReceipt that settles exactly once on the corresponding
basic.ack/basic.nack or on channel/connection termination. Enable receipt mode
with EnablePublishReceipts first; otherwise PublishWithReceipt returns
ErrPublishReceiptsNotEnabled.

A unique token is written into the reserved PublishReceiptTokenHeader of a
copy of msg.Headers. The caller's Publishing is not modified: its Headers,
nested table/array values and Body are left untouched, and its business
MessageId (which may be empty or duplicated) is preserved verbatim. If the
caller's Headers already contain PublishReceiptTokenHeader, the call is
rejected before any sequence is allocated or frame written.

The token and confirm delivery tag are bound while holding the same channel
publish lock used by Publish, so interleaved ordinary publish calls receive
consecutive tags without cross-correlating.

Result semantics:

  - server ack and no return: Routed;
  - return observed, then ack or nack: Returned, with the real Ack bit, return
    reason, properties and body preserved;
  - nack and no return: Nacked;
  - channel or connection ended before a confirm: Unknown. If a return was
    already observed, it is retained in the result, and Ack is false: Unknown
    never claims a successful confirmation.

Waiting with a cancelled context only stops that Wait call. The in-flight slot
is released when the receipt actually settles, and other waiters (including
later ones) observe the same terminal state. Results are independent snapshots.
Unknown publishings are never resent automatically.

A local write error never counts as a server confirmation: the attempt's
admission slot and confirm sequence are released, no receipt is returned, and
no Unknown receipt is fabricated for a message the server may never have seen.
*/
func (ch *Channel) PublishWithReceipt(exchange, key string, msg Publishing) (*PublishReceipt, error) {
	if err := msg.Headers.Validate(); err != nil {
		return nil, err
	}
	if _, present := msg.Headers[PublishReceiptTokenHeader]; present {
		return nil, ErrPublishReceiptReservedHeader
	}
	if !ch.receipts.isEnabled() {
		return nil, ErrPublishReceiptsNotEnabled
	}

	ch.m.Lock()
	defer ch.m.Unlock()

	// The admission check, token generation and tag allocation all happen
	// under the real publish lock. A rejection here writes no frame and does
	// not advance the confirm sequence, and no placeholder is left behind.
	if err := ch.receipts.admit(); err != nil {
		return nil, err
	}
	if !ch.confirming.Load() {
		return nil, ErrPublishReceiptsNotEnabled
	}

	generation := ch.receipts.generationNo()
	token := newPublishReceiptToken(generation)

	dc := ch.confirms.publish()
	tag := dc.DeliveryTag
	receipt := ch.receipts.register(tag, token, generation)

	headers := cloneReceiptTable(msg.Headers)
	if headers == nil {
		headers = make(Table)
	}
	headers[PublishReceiptTokenHeader] = token

	err := ch.send(&basicPublish{
		Exchange:   exchange,
		RoutingKey: key,
		Mandatory:  true,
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
		ch.receipts.discard(tag)
		ch.confirms.unpublish()
		return nil, err
	}

	return receipt, nil
}

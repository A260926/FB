package melody

import (
	"time"

	"github.com/gorilla/websocket"
)

// This file adds the optional keyed (coalescing) broadcast entry point for
// high-frequency device-status pushes.
//
// Semantics per connection:
//
//   - Each call carries a caller-provided business key (for example
//     "device:42:status"). For a given Session, a keyed message that is still
//     waiting in the outbound queue replaces the newest not-yet-written entry
//     with the same key inside the same ordered interval. Only the latest
//     value is written.
//   - Ordinary messages produced by Write/WriteBinary and the regular
//     Broadcast* methods are ordering barriers. Coalescing never crosses a
//     barrier: the sequence keyA=1, keyA=2, commandC, keyA=3 is delivered as
//     keyA=2, commandC, keyA=3.
//   - An entry that has been popped by the write pump and is being written to
//     the network is owned by the writer and can no longer be replaced.
//   - Queue capacity counts the messages actually waiting. A brand-new keyed
//     entry can still hit ErrMessageBufferFull (reported through HandleError);
//     replacing an existing keyed entry uses no extra slot. Close frames are
//     always enqueued and are never coalesced.
//   - Filtering is evaluated independently for every Session; sessions that do
//     not match fn are never enqueued.
//
// Coalescing is best-effort delivery optimization for replaceable state: it
// provides no persistence and no replay across disconnects, by design.

// BroadcastCoalesced broadcasts a text message tagged with businessKey to all
// sessions, coalescing pending same-key state per session.
func (m *Melody) BroadcastCoalesced(businessKey string, msg []byte) error {
	return m.broadcastKeyed(businessKey, envelope{t: websocket.TextMessage, msg: msg})
}

// BroadcastCoalescedFilter broadcasts a coalesced text message only to sessions
// for which fn returns true. Each matching session merges independently.
func (m *Melody) BroadcastCoalescedFilter(businessKey string, msg []byte, fn filterFunc) error {
	return m.broadcastKeyed(businessKey, envelope{t: websocket.TextMessage, msg: msg, filter: fn})
}

// BroadcastBinaryCoalesced is the binary counterpart of BroadcastCoalesced.
func (m *Melody) BroadcastBinaryCoalesced(businessKey string, msg []byte) error {
	return m.broadcastKeyed(businessKey, envelope{t: websocket.BinaryMessage, msg: msg})
}

// BroadcastBinaryCoalescedFilter is the binary filtered counterpart of
// BroadcastCoalescedFilter.
func (m *Melody) BroadcastBinaryCoalescedFilter(businessKey string, msg []byte, fn filterFunc) error {
	return m.broadcastKeyed(businessKey, envelope{t: websocket.BinaryMessage, msg: msg, filter: fn})
}

// BroadcastCoalescedWithDeadline broadcasts a coalesced text message with a
// per-message write deadline. A deadline of 0 uses Config.WriteWait.
func (m *Melody) BroadcastCoalescedWithDeadline(businessKey string, msg []byte, deadline time.Duration) error {
	return m.broadcastKeyed(businessKey, envelope{
		t:         websocket.TextMessage,
		msg:       msg,
		writeWait: deadline,
	})
}

// BroadcastCoalescedFilterWithDeadline is the filtered, deadline-aware variant
// of BroadcastCoalesced.
func (m *Melody) BroadcastCoalescedFilterWithDeadline(businessKey string, msg []byte, deadline time.Duration, fn filterFunc) error {
	return m.broadcastKeyed(businessKey, envelope{
		t:         websocket.TextMessage,
		msg:       msg,
		filter:    fn,
		writeWait: deadline,
	})
}

// BroadcastBinaryCoalescedWithDeadline broadcasts a coalesced binary message
// with a per-message write deadline. A deadline of 0 uses Config.WriteWait.
func (m *Melody) BroadcastBinaryCoalescedWithDeadline(businessKey string, msg []byte, deadline time.Duration) error {
	return m.broadcastKeyed(businessKey, envelope{
		t:         websocket.BinaryMessage,
		msg:       msg,
		writeWait: deadline,
	})
}

// BroadcastBinaryCoalescedFilterWithDeadline is the filtered, deadline-aware
// binary variant of BroadcastCoalesced.
func (m *Melody) BroadcastBinaryCoalescedFilterWithDeadline(businessKey string, msg []byte, deadline time.Duration, fn filterFunc) error {
	return m.broadcastKeyed(businessKey, envelope{
		t:         websocket.BinaryMessage,
		msg:       msg,
		filter:    fn,
		writeWait: deadline,
	})
}

// broadcastKeyed validates the hub state and dispatches a keyed envelope. The
// hub dispatch performs the per-session filter and queue operation; enqueue is
// non-blocking on the network write so slow sessions cannot delay the
// broadcast loop or other sessions.
func (m *Melody) broadcastKeyed(businessKey string, message envelope) error {
	if m.hub.closed() {
		return ErrClosed
	}

	message.key = businessKey
	m.hub.broadcast(message)

	return nil
}

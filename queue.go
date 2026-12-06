package melody

import "sync"

// queueEntry is one ordered unit of work waiting in a Session's write queue.
//
// A keyed entry carries the caller-provided coalescing key. An entry with an
// empty key is an ordinary message (Write/Broadcast/Close/...); such entries
// act as ordering barriers for coalescing intervals.
type queueEntry struct {
	env  envelope
	key  string
	next *queueEntry
}

// writeQueue is the per-session ordered outbound queue used by writePump.
//
// Coalescing rules:
//
//   - A keyed enqueue replaces the payload of the newest still-waiting entry
//     with the same key inside the current ordered interval. The entry keeps
//     its position and identity, so replacement consumes no extra capacity.
//   - Every non-keyed enqueue is a barrier: it is appended in order and ends
//     the current coalescing interval by dropping the key index. A later
//     same-key message therefore cannot merge with an entry that sits before
//     the barrier (A1, A2, C, A3 is delivered as A2, C, A3).
//   - pop removes the head and its key index atomically. Once popped the entry
//     is owned exclusively by the writePump and can no longer be replaced.
//
// Capacity counts entries that are actually waiting (q.size). A first keyed
// enqueue into a full queue fails with ErrMessageBufferFull just like an
// ordinary enqueue; replacing an existing keyed entry never does. Close
// frames bypass the capacity limit because control/close frames must never be
// lost to coalescing or backpressure.
type writeQueue struct {
	mu       sync.Mutex
	wake     chan struct{} // capacity 1; edge-triggered "new work" signal
	capacity int

	head *queueEntry
	tail *queueEntry
	size int // number of entries currently waiting in the queue

	// latest maps a coalescing key to the newest waiting entry for that key
	// within the current ordered interval.
	latest map[string]*queueEntry
}

func newWriteQueue(capacity int) *writeQueue {
	if capacity < 0 {
		capacity = 0
	}

	return &writeQueue{
		capacity: capacity,
		wake:     make(chan struct{}, 1),
		latest:   make(map[string]*queueEntry),
	}
}

// signalLocked wakes a writePump selecting on wake. A pending signal is
// already sufficient, so the send never blocks.
func (q *writeQueue) signalLocked() {
	select {
	case q.wake <- struct{}{}:
	default:
	}
}

// cloneBytes returns an independent copy of b. Queued payloads are copied at
// enqueue time so a caller that reuses or mutates its slice after the call
// cannot corrupt messages waiting in the queue.
func cloneBytes(b []byte) []byte {
	if b == nil {
		return nil
	}

	out := make([]byte, len(b))
	copy(out, b)
	return out
}

func (q *writeQueue) appendLocked(e *queueEntry) {
	if q.tail == nil {
		q.head = e
		q.tail = e
	} else {
		q.tail.next = e
		q.tail = e
	}
	q.size++
}

// enqueueBarrier appends env as an ordinary, non-coalesced message. It is an
// ordering barrier: the current coalescing interval ends here.
func (q *writeQueue) enqueueBarrier(env envelope) error {
	env.msg = cloneBytes(env.msg)
	e := &queueEntry{env: env}

	q.mu.Lock()
	defer q.mu.Unlock()

	if q.size >= q.capacity {
		return ErrMessageBufferFull
	}

	q.appendLocked(e)
	q.latest = make(map[string]*queueEntry)
	q.signalLocked()
	return nil
}

// enqueueKeyed appends env tagged with key, or replaces the payload of the
// existing waiting entry carrying the same key in the current interval.
//
// It reports replaced=true when an existing entry was updated in place. A
// brand-new entry is subject to the queue capacity; replacement is not.
func (q *writeQueue) enqueueKeyed(key string, env envelope) (replaced bool, err error) {
	env.msg = cloneBytes(env.msg)

	q.mu.Lock()
	defer q.mu.Unlock()

	if old := q.latest[key]; old != nil {
		// The old entry is still in the queue (pop unindexes under this same
		// lock), so updating it in place is safe and preserves order.
		old.env = env
		return true, nil
	}

	if q.size >= q.capacity {
		return false, ErrMessageBufferFull
	}

	e := &queueEntry{env: env, key: key}
	q.appendLocked(e)
	q.latest[key] = e
	q.signalLocked()
	return false, nil
}

// enqueueClose appends a mandatory close/control frame. It is never coalesced
// and never rejected for capacity, and it acts as a barrier.
func (q *writeQueue) enqueueClose(env envelope) {
	env.msg = cloneBytes(env.msg)
	e := &queueEntry{env: env}

	q.mu.Lock()
	defer q.mu.Unlock()

	q.appendLocked(e)
	q.latest = make(map[string]*queueEntry)
	q.signalLocked()
}

// pop removes and returns the head entry. It returns (nil, false) when the
// queue is empty. Removing the key index here guarantees that a popped entry
// which is already being written can never be modified by a later enqueue.
func (q *writeQueue) pop() (*queueEntry, bool) {
	q.mu.Lock()
	defer q.mu.Unlock()

	e := q.head
	if e == nil {
		return nil, false
	}

	q.head = e.next
	if q.head == nil {
		q.tail = nil
	}
	e.next = nil
	q.size--

	// Drop the key index for this entry regardless of the key value. The
	// identity check ensures we only remove the mapping that still points at
	// this exact entry; a barrier entry is never present in latest.
	if q.latest[e.key] == e {
		delete(q.latest, e.key)
	}

	return e, true
}

// len reports the number of entries currently waiting in the queue.
func (q *writeQueue) len() int {
	q.mu.Lock()
	defer q.mu.Unlock()

	return q.size
}

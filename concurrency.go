package httprate

import (
	"context"
	"fmt"
	"net/http"
	"sync"
)

// WithConcurrency enables an optional per-key concurrency admission mode for
// the RateLimiter's Handler.
//
// When configured, every request passing through rl.Handler first acquires a
// per-key admission slot: at most maxActive requests for the same key may be
// inside the rate-limiting and business stages at the same time. Once all
// maxActive slots are taken, further requests wait in a FIFO queue bounded by
// maxWaiting; at most maxWaiting requests may wait for a key. A request that
// finds both the active slots and the queue full is rejected immediately with
// HTTP 503 (the rate-limit callback is not invoked and no counter or header
// work happens). With maxWaiting == 0, every request that cannot start at
// once is rejected with 503.
//
// The queue is served strictly in arrival order: a slot released by a
// finishing request is handed to the head waiter before any newly arriving
// request is considered. A waiter whose context is canceled while queued is
// removed from the queue and the Handler returns without writing a response
// or invoking any callback; it never consumes rate-limit quota. Cancellation
// and a slot grant are serialized by the gate's mutex, so exactly one of
// them owns the slot and the slot is released exactly once.
//
// Slots are held for the whole downstream chain — the weighted counter check,
// response headers, the 429/error callbacks and the business handler — and are
// released when the Handler returns, including when the business handler
// panics (the panic still propagates to the caller). A request whose client
// disconnected but whose business handler has not returned keeps its slot.
//
// All Handlers created from the same RateLimiter share one gate and therefore
// share the per-key limits; different keys are independent. Idle per-key
// queue state is removed as soon as its last slot is released and its queue
// drains; no goroutine is created per key or per waiter — waiting requests
// block on a channel owned by their own request goroutine.
//
// WithConcurrency only affects Handler. Direct calls to OnLimit,
// RespondOnLimit or Status keep their original count-based behavior and never
// acquire or release an admission slot.
//
// maxActive must be positive and maxWaiting must be non-negative; otherwise
// NewRateLimiter panics while constructing the limiter.
func WithConcurrency(maxActive, maxWaiting int) Option {
	return func(rl *RateLimiter) {
		if maxActive <= 0 {
			panic(fmt.Sprintf("httprate: WithConcurrency: maxActive must be > 0, got %d", maxActive))
		}
		if maxWaiting < 0 {
			panic(fmt.Sprintf("httprate: WithConcurrency: maxWaiting must be >= 0, got %d", maxWaiting))
		}
		rl.concurrency = newConcurrencyGate(maxActive, maxWaiting)
	}
}

// concurrencyOutcome is the result of a gate acquisition attempt.
type concurrencyOutcome int

const (
	// concurrencyAdmitted means the caller owns a slot and must release it
	// exactly once via concurrencySlot.release.
	concurrencyAdmitted concurrencyOutcome = iota
	// concurrencyFull means active slots and the waiting queue are both full;
	// the caller must answer 503.
	concurrencyFull
	// concurrencyCanceled means the request context ended while the request
	// was queued (or lost the grant/cancel race and the gate released the
	// granted slot on its behalf); the caller must end without a response.
	concurrencyCanceled
)

// concurrencyGate is the shared per-key admission coordinator for one
// RateLimiter. Its mutex only protects the map, queues and counters; it is
// never held while running a KeyFunc, the LimitCounter, a callback or the
// business handler.
type concurrencyGate struct {
	maxActive  int
	maxWaiting int

	mu   sync.Mutex
	keys map[string]*keyConcurrency
}

// keyConcurrency is the admission state for a single rate-limit key.
type keyConcurrency struct {
	key    string
	active int
	queue  []*concurrencyWaiter
}

// concurrencyWaiter is one queued request. grant has capacity 1 and is sent
// exactly once, when the waiter is promoted to an active slot.
type concurrencyWaiter struct {
	grant chan struct{}
	// state is guarded by concurrencyGate.mu.
	state concurrencyWaiterState
}

type concurrencyWaiterState int

const (
	waiterQueued concurrencyWaiterState = iota
	waiterGranted
)

type concurrencySlot struct {
	gate *concurrencyGate
	key  string
}

func newConcurrencyGate(maxActive, maxWaiting int) *concurrencyGate {
	return &concurrencyGate{
		maxActive:  maxActive,
		maxWaiting: maxWaiting,
		keys:       make(map[string]*keyConcurrency),
	}
}

// acquire admits the request for key. On concurrencyAdmitted the returned
// slot must be released exactly once when the downstream chain is done.
func (g *concurrencyGate) acquire(key string, ctx context.Context) (*concurrencySlot, concurrencyOutcome) {
	g.mu.Lock()
	st := g.keys[key]
	if st == nil {
		st = &keyConcurrency{key: key}
		g.keys[key] = st
	}

	// Fast path: a free active slot. While a queue is non-empty the pump
	// invariant keeps active == maxActive (all promotions happen under this
	// lock), so a newly arriving request can never overtake queued waiters.
	if st.active < g.maxActive {
		st.active++
		g.mu.Unlock()
		return &concurrencySlot{gate: g, key: key}, concurrencyAdmitted
	}

	if len(st.queue) >= g.maxWaiting {
		g.mu.Unlock()
		return nil, concurrencyFull
	}

	w := &concurrencyWaiter{grant: make(chan struct{}, 1)}
	st.queue = append(st.queue, w)
	g.mu.Unlock()

	select {
	case <-w.grant:
		// The pump committed the slot under g.mu and removed us from the
		// queue; this request now owns the active slot.
		return &concurrencySlot{gate: g, key: key}, concurrencyAdmitted
	case <-ctx.Done():
		return nil, g.cancelWaiter(key, w)
	}
}

// release returns the slot to the key's pool and pumps the FIFO queue.
func (s *concurrencySlot) release() {
	s.gate.release(s.key)
}

func (g *concurrencyGate) release(key string) {
	g.mu.Lock()
	st := g.keys[key]
	if st == nil {
		// Defensive: a slot always belongs to a key state that exists until
		// its own release drains it, so this cannot happen in correct use.
		g.mu.Unlock()
		return
	}
	g.releaseLocked(st)
	g.mu.Unlock()
}

// releaseLocked decrements the active count and promotes queued waiters while
// slots remain free. If the key is now fully idle its state is reclaimed.
// Caller holds g.mu.
func (g *concurrencyGate) releaseLocked(st *keyConcurrency) {
	st.active--
	g.pumpLocked(st)
	if st.active == 0 && len(st.queue) == 0 {
		delete(g.keys, st.key)
	}
}

// pumpLocked promotes the head waiters in FIFO order until maxActive active
// slots are occupied or the queue is empty. Caller holds g.mu.
func (g *concurrencyGate) pumpLocked(st *keyConcurrency) {
	for st.active < g.maxActive && len(st.queue) > 0 {
		w := st.queue[0]
		st.queue = st.queue[1:]

		w.state = waiterGranted
		st.active++

		// The channel is fresh with capacity 1 and this waiter is granted
		// exactly once, so the send never blocks.
		w.grant <- struct{}{}
	}
}

// cancelWaiter handles a context cancellation observed by a queued waiter.
// The decision between cancellation and grant is serialized with the pump by
// g.mu:
//
//   - If the waiter is still in the queue, cancellation wins: remove it
//     without touching active counts or quota.
//   - If the pump already granted it, the slot is counted as active and the
//     grant signal is buffered. Because this goroutine took the ctx.Done
//     branch of the select, the request will not run the downstream chain;
//     release the granted slot here (and pump successors) so the slot is
//     released exactly once.
func (g *concurrencyGate) cancelWaiter(key string, w *concurrencyWaiter) concurrencyOutcome {
	g.mu.Lock()
	defer g.mu.Unlock()

	st := g.keys[key]
	if st == nil {
		return concurrencyCanceled
	}

	if w.state == waiterQueued {
		for i, queued := range st.queue {
			if queued == w {
				st.queue = append(st.queue[:i], st.queue[i+1:]...)
				break
			}
		}
		if st.active == 0 && len(st.queue) == 0 {
			delete(g.keys, key)
		}
		return concurrencyCanceled
	}

	// Grant won the lock race; this cancellation path owns the granted slot.
	g.releaseLocked(st)
	return concurrencyCanceled
}

// writeConcurrencyQueueFull answers a request rejected because the per-key
// active slots and waiting queue are both exhausted. It deliberately bypasses
// the configured rate-limit handler: admission rejection is not a rate-limit
// decision and must not trigger the 429 callback or rate-limit headers.
func writeConcurrencyQueueFull(w http.ResponseWriter) {
	http.Error(w, http.StatusText(http.StatusServiceUnavailable), http.StatusServiceUnavailable)
}

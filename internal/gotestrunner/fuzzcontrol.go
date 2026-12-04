package gotestrunner

// Keyed fuzzing execution: a FuzzController runs fuzz targets admitted under
// caller-chosen keys, one generation per key at a time. Submitting a new
// target for a key supersedes the key's previous ticket; the retiring
// generation keeps its process slot until its process tree has stopped and
// its output streams have drained, and its late output is never attributed
// to the new generation. It is built on the same `go test -fuzz` execution
// path as RunFuzzTargets (runFuzzTarget), not a second implementation.

import (
	"context"
	"errors"
	"fmt"
	"math"
	"sync"
	"sync/atomic"
)

// FuzzAttempt is the ticket of one admitted generation of a key: what Submit
// returns and Cancel takes. Generations start at 1 per key and increase with
// every accepted submission, including after completion or cancellation.
type FuzzAttempt struct {
	Key        string
	Generation uint64
}

// FuzzAttemptOutcome is one admitted attempt's final state: its ticket, the
// target it ran (copied at admission), the raw outcome of its own run, and
// whether a later generation of its key superseded it.
type FuzzAttemptOutcome struct {
	Attempt    FuzzAttempt
	Target     FuzzTarget
	Outcome    FuzzTargetOutcome
	Superseded bool
}

// FuzzSessionResult is a fuzz session's settled state: every accepted
// attempt's outcome, in global admission order. Rejected submissions are
// absent.
type FuzzSessionResult struct {
	Attempts []FuzzAttemptOutcome
}

var (
	// errFuzzSealed rejects submissions after Wait sealed admission.
	errFuzzSealed = errors.New("fuzz session is sealed")
	// errFuzzParentDone rejects submissions once the session's context ended.
	errFuzzParentDone = errors.New("fuzz session's context is done")
)

// fuzzTaskState is where an admitted attempt is in its life.
type fuzzTaskState int

const (
	fuzzTaskQueued  fuzzTaskState = iota // admitted, waiting for a slot or its key's predecessor
	fuzzTaskRunning                      // holding a process slot, running or retiring
	fuzzTaskDone                         // settled: its outcome is final
)

// fuzzTask is the controller's record of one admitted attempt.
type fuzzTask struct {
	id      FuzzAttempt
	target  FuzzTarget // the value admitted, immune to later caller edits
	ctx     context.Context
	cancel  context.CancelFunc
	retired chan struct{} // closed once the task holds no slot and is final

	state      fuzzTaskState
	barrier    *fuzzTask // the key's previous slot holder this task waits for; nil: none
	superseded bool
	cancelSeen bool // a Cancel for this ticket already succeeded
	outcome    FuzzTargetOutcome

	revoked atomic.Bool // live output is no longer delivered for this ticket
	seq     uint64      // events delivered, under the controller's sinkMu
}

// FuzzController schedules keyed fuzz targets. It is safe for concurrent
// callers. Sink callbacks are invoked serially, outside the controller's
// state lock; they must return promptly and must not call controller methods
// (the controller does not support reentrant callbacks).
type FuzzController struct {
	ctx  context.Context
	cfg  FuzzRunConfig
	sink func(FuzzEvent)
	jobs int

	sinkMu sync.Mutex // serializes sink delivery; revocation waits on it

	mu         sync.Mutex
	sealed     bool
	parentDone bool
	gen        map[string]uint64    // key → last admitted generation
	current    map[string]*fuzzTask // key → latest admitted task
	active     map[string]*fuzzTask // key → task holding a process slot
	order      []*fuzzTask          // every admitted task, in admission order
	queued     []*fuzzTask          // waiting tasks, in admission order
	slots      int                  // process slots in use, retiring tasks included
	quiesced   bool
	done       chan struct{} // closed once sealed and every task is final
}

// StartFuzzSession starts a keyed fuzzing session: targets are admitted with
// Submit, at most cfg.Jobs (resolveFuzzJobs semantics) processes run at a
// time — retiring generations included — and cfg.Total is each target's
// -fuzztime budget (0: go's own default, as for RunFuzzTargets). cfg's
// BuildFlags are copied now; later edits of the caller's slice change
// nothing. A nil sink suppresses live output. The parent context ending
// cancels all admitted work; nothing starts afterwards.
func StartFuzzSession(ctx context.Context, cfg FuzzRunConfig, sink func(FuzzEvent)) *FuzzController { //nolint:gocritic // hugeParam: stable API
	cfg.BuildFlags = append([]string(nil), cfg.BuildFlags...)
	c := &FuzzController{
		ctx:     ctx,
		cfg:     cfg,
		sink:    sink,
		jobs:    resolveFuzzJobs(cfg.Jobs),
		gen:     map[string]uint64{},
		current: map[string]*fuzzTask{},
		active:  map[string]*fuzzTask{},
		done:    make(chan struct{}),
	}
	go c.watchParent()
	return c
}

// Submit admits target under key as the key's next generation and returns
// its ticket. The key and the target's Func and Dir must be nonempty; an
// invalid submission changes nothing. The previous ticket of the key, if
// any, is superseded: a queued one is settled as Skipped, a running one is
// canceled and retires on its slot, a finished one is only marked. Once
// Submit returns, no output callback for that previous ticket is in flight
// or can start again.
func (c *FuzzController) Submit(key string, target FuzzTarget) (FuzzAttempt, error) { //nolint:gocritic // hugeParam: stable API
	switch {
	case key == "":
		return FuzzAttempt{}, errors.New("fuzz target key is empty")
	case target.Func == "":
		return FuzzAttempt{}, fmt.Errorf("fuzz target for key %q has no Func", key)
	case target.Dir == "":
		return FuzzAttempt{}, fmt.Errorf("fuzz target for key %q has no Dir", key)
	}
	c.mu.Lock()
	if c.sealed {
		c.mu.Unlock()
		return FuzzAttempt{}, errFuzzSealed
	}
	if c.parentDone || c.ctx.Err() != nil {
		c.mu.Unlock()
		return FuzzAttempt{}, errFuzzParentDone
	}
	if c.gen[key] == math.MaxUint64 {
		c.mu.Unlock()
		return FuzzAttempt{}, fmt.Errorf("fuzz key %q has no generation left", key)
	}
	gen := c.gen[key] + 1
	c.gen[key] = gen

	ctx, cancel := context.WithCancel(c.ctx)
	t := &fuzzTask{
		id:      FuzzAttempt{Key: key, Generation: gen},
		target:  target,
		ctx:     ctx,
		cancel:  cancel,
		retired: make(chan struct{}),
		state:   fuzzTaskQueued,
		barrier: c.active[key],
	}
	prev := c.current[key]
	c.current[key] = t
	c.order = append(c.order, t)
	c.queued = append(c.queued, t)
	if prev != nil {
		prev.superseded = true
		c.retireLocked(prev)
	}
	c.pumpLocked()
	c.mu.Unlock()
	if prev != nil {
		c.revokeOutput(prev)
	}
	return t.id, nil
}

// Cancel revokes the ticket's output, cancels its work and reports whether
// it did so: it succeeds only for the exact current unfinished ticket of its
// key, and only once. A queued ticket is settled as Skipped and Canceled; a
// running one retires, keeping its genuine raw outcome. Stale, completed or
// already-canceled tickets return false and affect nothing. Once Cancel
// returns true, no output callback for the ticket is in flight or can start
// again.
func (c *FuzzController) Cancel(id FuzzAttempt) bool {
	c.mu.Lock()
	t := c.current[id.Key]
	if t == nil || t.id != id || t.state == fuzzTaskDone || t.cancelSeen {
		c.mu.Unlock()
		return false
	}
	t.cancelSeen = true
	switch t.state {
	case fuzzTaskQueued:
		t.finishLocked(FuzzTargetOutcome{Func: t.target.Func, Skipped: true, Canceled: true})
		c.dequeueLocked(t)
	case fuzzTaskRunning:
		t.cancel()
	}
	c.pumpLocked()
	c.mu.Unlock()
	c.revokeOutput(t)
	return true
}

// Wait seals admission (idempotently — admitted healthy work is not
// stopped), waits for every accepted attempt and all its retiring processes
// and output readers to finish, and returns the session's outcome in global
// admission order. Every call returns an independent snapshot; concurrent
// and repeated calls see equivalent results.
func (c *FuzzController) Wait() FuzzSessionResult {
	c.mu.Lock()
	c.sealed = true
	c.checkQuiescedLocked()
	c.mu.Unlock()
	<-c.done
	c.mu.Lock()
	defer c.mu.Unlock()
	attempts := make([]FuzzAttemptOutcome, len(c.order))
	for i, t := range c.order {
		attempts[i] = FuzzAttemptOutcome{
			Attempt:    t.id,
			Target:     t.target,
			Outcome:    t.outcome,
			Superseded: t.superseded,
		}
		attempts[i].Outcome.NewCrashers = append([]string(nil), t.outcome.NewCrashers...)
	}
	return FuzzSessionResult{Attempts: attempts}
}

// watchParent ends all admitted work when the session's context does: queued
// tasks are canceled where they stand, running ones through their own
// contexts, which derive from the parent's. A session that has already
// quiesced has nothing left to cancel.
func (c *FuzzController) watchParent() {
	select {
	case <-c.ctx.Done():
	case <-c.done:
		return
	}
	c.mu.Lock()
	defer c.mu.Unlock()
	if c.parentDone {
		return
	}
	c.parentDone = true
	for _, t := range c.queued {
		t.finishLocked(FuzzTargetOutcome{Func: t.target.Func, Skipped: true, Canceled: true})
	}
	c.queued = nil
	c.pumpLocked()
}

// retireLocked supersedes prev's work: a queued prev is settled as Skipped
// where it stands, a running one is canceled and retires still holding its
// slot, a finished one is already settled.
func (c *FuzzController) retireLocked(prev *fuzzTask) {
	switch prev.state {
	case fuzzTaskQueued:
		prev.finishLocked(FuzzTargetOutcome{Func: prev.target.Func, Skipped: true})
		c.dequeueLocked(prev)
	case fuzzTaskRunning:
		prev.cancel()
	case fuzzTaskDone:
	}
}

// finishLocked settles a task that never started with outcome and releases
// its waiters.
func (t *fuzzTask) finishLocked(outcome FuzzTargetOutcome) { //nolint:gocritic // hugeParam: stable API
	t.state = fuzzTaskDone
	t.outcome = outcome
	t.cancel()
	close(t.retired)
}

func (c *FuzzController) dequeueLocked(t *fuzzTask) {
	for i, q := range c.queued {
		if q == t {
			c.queued = append(c.queued[:i], c.queued[i+1:]...)
			return
		}
	}
}

// pumpLocked starts queued tasks while a process slot and their key's
// predecessor allow. The queue is admission-ordered; a task whose key's
// predecessor is still retiring is skipped over and never blocks other keys.
func (c *FuzzController) pumpLocked() {
	if !c.parentDone {
		for c.slots < c.jobs {
			var next *fuzzTask
			for _, t := range c.queued {
				if t.barrier == nil || taskRetired(t.barrier) {
					next = t
					break
				}
			}
			if next == nil {
				break
			}
			c.dequeueLocked(next)
			next.state = fuzzTaskRunning
			c.slots++
			c.active[next.id.Key] = next
			go c.run(next)
		}
	}
	c.checkQuiescedLocked()
}

func taskRetired(t *fuzzTask) bool {
	select {
	case <-t.retired:
		return true
	default:
		return false
	}
}

// run executes one admitted task on its slot and settles it: the slot is
// held through the whole retirement — process tree stopped, both streams
// drained, partial lines flushed — and only then released.
func (c *FuzzController) run(t *fuzzTask) {
	outcome := runFuzzTarget(t.ctx, t.target, c.cfg, c.cfg.Total,
		c.eventWriter(t, fuzzStreamStdout), c.eventWriter(t, fuzzStreamStderr), nil)
	c.mu.Lock()
	defer c.mu.Unlock()
	t.outcome = outcome
	t.state = fuzzTaskDone
	c.slots--
	if c.active[t.id.Key] == t {
		delete(c.active, t.id.Key)
	}
	t.cancel()
	close(t.retired)
	c.pumpLocked()
}

// checkQuiescedLocked closes done once a sealed session has nothing queued
// and no slot holder left.
func (c *FuzzController) checkQuiescedLocked() {
	if c.quiesced || !c.sealed || len(c.queued) > 0 || c.slots > 0 {
		return
	}
	c.quiesced = true
	close(c.done)
}

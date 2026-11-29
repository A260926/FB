package gotestrunner

// Keyed fuzzing execution: a FuzzController owns one `go test -fuzz` process
// per key, admits replacement generations over the same key, and reports each
// ticket's own outcome. It shares the real execution path with
// RunFuzzTargets — the same command construction, fixture environment,
// ManagedProcess, output splitting and FuzzTargetOutcome interpretation —
// and only adds admission, replacement and attribution around it. See
// task_support/fuzzcontrol_contract.md for the contract.

import (
	"context"
	"errors"
	"fmt"
	"math"
	"sync"
)

// FuzzAttempt is the identity of one submission: the key it was admitted
// under and that key's generation for it.
type FuzzAttempt struct {
	Key        string
	Generation uint64
}

// FuzzEvent is one line a running attempt produced. Stream is "stdout" or
// "stderr"; Text is the filtered payload without the console label and final
// newline. Sequence increases from 1 across both streams of the attempt.
type FuzzEvent struct {
	Attempt  FuzzAttempt
	Stream   string
	Text     string
	Sequence uint64
}

// FuzzAttemptOutcome is one accepted ticket's terminal record. Outcome is
// that ticket's own raw result — a replacement never rewrites it into the
// successor.
type FuzzAttemptOutcome struct {
	Attempt    FuzzAttempt
	Target     FuzzTarget
	Outcome    FuzzTargetOutcome
	Superseded bool
}

// FuzzSessionResult is the sealed session's snapshot, in global admission
// order.
type FuzzSessionResult struct {
	Attempts []FuzzAttemptOutcome
}

// ErrFuzzKeyExhausted reports a key whose generation counter has no next
// value. It is a submission error, and the submission changes nothing.
var ErrFuzzKeyExhausted = errors.New("fuzz controller: key generation exhausted")

var (
	errFuzzEmptyKey      = errors.New("fuzz controller: key is empty")
	errFuzzInvalidTarget = errors.New("fuzz controller: target Func and Dir must be nonempty")
	errFuzzSealed        = errors.New("fuzz controller: session is sealed")
	errFuzzCanceled      = errors.New("fuzz controller: session canceled")
)

// fuzzAttemptState is one accepted ticket and everything that belongs to it.
// All fields are guarded by FuzzController.mu.
type fuzzAttemptState struct {
	attempt    FuzzAttempt
	target     FuzzTarget
	started    bool
	finished   bool
	running    bool // a process tree is up, or its output is still draining
	superseded bool
	canceled   bool
	live       bool // its events may still be delivered
	seqNo      uint64
	outcome    FuzzTargetOutcome

	processCancel context.CancelFunc
}

// fuzzKeyState is one key's generation counter and current ticket.
type fuzzKeyState struct {
	generation uint64
	current    *fuzzAttemptState
}

// FuzzController schedules fuzz targets by key. Submit replaces a key's
// current attempt with its next generation; Cancel revokes the exact current
// unfinished ticket; Wait seals admission and returns every accepted ticket's
// outcome. It is safe for concurrent callers.
type FuzzController struct {
	ctx  context.Context
	cfg  FuzzRunConfig
	sink func(FuzzEvent)

	mu       sync.Mutex
	keys     map[string]*fuzzKeyState
	attempts []*fuzzAttemptState // global admission order
	pending  []*fuzzAttemptState // queued, in admission order
	admitted int                 // tickets not yet finished; Wait's barrier
	sealed   bool
	finished chan struct{}

	schedule *sync.Cond // admission state changed, or the session is ending

	emitMu sync.Mutex // serializes sink calls; never held with mu
}

// StartFuzzSession constructs a controller and starts its dispatcher. Nothing
// runs until Submit admits a target. A nil sink suppresses live output;
// otherwise the sink is called serially, outside the controller's state lock,
// and must return promptly without calling back into the controller.
func StartFuzzSession(ctx context.Context, cfg FuzzRunConfig, sink func(FuzzEvent)) *FuzzController {
	if ctx == nil {
		ctx = context.Background()
	}
	// Copy the caller's build flags: the controller outlives the call, and a
	// caller reusing its slice must not be able to change a later attempt.
	cfg.BuildFlags = append([]string(nil), cfg.BuildFlags...)
	// Resolve the concurrency once, from the same semantics RunFuzzTargets
	// uses, so a caller mutating cfg afterwards cannot resize a live session.
	cfg.Jobs = resolveFuzzJobs(cfg.Jobs)
	c := &FuzzController{
		ctx:      ctx,
		cfg:      cfg,
		sink:     sink,
		keys:     map[string]*fuzzKeyState{},
		finished: make(chan struct{}),
	}
	c.schedule = sync.NewCond(&c.mu)
	go func() {
		// A parent cancellation wakes the dispatcher and any admission
		// waiters; nothing starts once ctx is done. A session that finished
		// through Wait ends this watcher too.
		select {
		case <-ctx.Done():
			c.mu.Lock()
			c.schedule.Broadcast()
			c.mu.Unlock()
		case <-c.finished:
		}
	}()
	go c.dispatch()
	return c
}

// Submit admits target under key as the key's next generation. It fails for
// an empty key, a target without Func or Dir, a sealed session or a canceled
// parent, and changes nothing then. Replacing a key supersedes its current
// attempt immediately.
func (c *FuzzController) Submit(key string, target FuzzTarget) (FuzzAttempt, error) {
	if key == "" {
		return FuzzAttempt{}, errFuzzEmptyKey
	}
	if target.Func == "" || target.Dir == "" {
		return FuzzAttempt{}, errFuzzInvalidTarget
	}

	c.mu.Lock()
	if c.sealed {
		c.mu.Unlock()
		return FuzzAttempt{}, errFuzzSealed
	}
	if c.ctx.Err() != nil {
		c.mu.Unlock()
		return FuzzAttempt{}, errFuzzCanceled
	}
	ks := c.keys[key]
	if ks == nil {
		ks = &fuzzKeyState{}
		c.keys[key] = ks
	}
	if ks.generation == math.MaxUint64 {
		c.mu.Unlock()
		return FuzzAttempt{}, fmt.Errorf("%w: %q", ErrFuzzKeyExhausted, key)
	}
	ks.generation++
	a := &fuzzAttemptState{
		attempt: FuzzAttempt{Key: key, Generation: ks.generation},
		// Copy the target value at admission.
		target: target,
		live:   true,
	}
	c.attempts = append(c.attempts, a)
	c.admitted++

	// The replacement is effective immediately, whether the previous attempt
	// was queued or running: it can no longer emit, and its outcome is marked
	// superseded even if it had already finished.
	invalidated := false
	if old := ks.current; old != nil {
		old.superseded = true
		if c.retireLocked(old, false) {
			invalidated = true
		}
	}
	ks.current = a
	c.pending = append(c.pending, a)
	c.schedule.Broadcast()
	c.mu.Unlock()

	if invalidated {
		// No callback of the replaced ticket may start or stay in flight
		// past this call.
		c.quiesceEmits()
	}
	return a.attempt, nil
}

// Cancel revokes the exact current unfinished ticket and reports whether it
// did. It succeeds only once, only for the ticket that is current and not
// yet finished; a stale, completed or already-canceled ticket returns false
// and touches no other generation.
func (c *FuzzController) Cancel(attempt FuzzAttempt) bool {
	c.mu.Lock()
	ks := c.keys[attempt.Key]
	if ks == nil || ks.current == nil || ks.current.attempt != attempt {
		c.mu.Unlock()
		return false
	}
	a := ks.current
	if a.finished || a.canceled {
		c.mu.Unlock()
		return false
	}
	a.canceled = true
	c.retireLocked(a, true)
	c.schedule.Broadcast()
	c.mu.Unlock()

	// The ticket is revoked from this moment: no callback of it may start
	// after Cancel returns, and any already in flight must have finished.
	c.quiesceEmits()
	return true
}

// retireLocked stops an attempt's work. A queued one is dropped from the
// queue with its terminal record (Skipped, plus Canceled when canceled); a
// running one is canceled at its process context and its streams retired, its
// worker recording the raw outcome once the tree and readers are gone. It
// reports whether the attempt's event delivery was invalidated.
func (c *FuzzController) retireLocked(a *fuzzAttemptState, canceled bool) bool {
	if a.finished {
		a.live = false
		return false
	}
	a.live = false
	if !a.started {
		c.pending = removeAttempt(c.pending, a)
		a.outcome = FuzzTargetOutcome{Func: a.target.Func, Skipped: true, Canceled: canceled}
		a.finished = true
		c.admitted--
		return true
	}
	// A running attempt is canceled at the process context, which stops the
	// tree; its worker still owns its outcome and marks it finished once the
	// tree is gone and both streams drained.
	if a.processCancel != nil {
		a.processCancel()
	}
	return true
}

// removeAttempt returns list without a, as a fresh slice: callers may still
// hold the previous slice.
func removeAttempt(list []*fuzzAttemptState, a *fuzzAttemptState) []*fuzzAttemptState {
	out := make([]*fuzzAttemptState, 0, len(list))
	for _, x := range list {
		if x != a {
			out = append(out, x)
		}
	}
	return out
}

// quiesceEmits waits out any sink call in flight. Once it returns, an event
// check that starts later sees the retired attempt and drops it.
func (c *FuzzController) quiesceEmits() {
	c.emitMu.Lock()
	c.emitMu.Unlock()
}

// dispatch admits queued tickets one at a time, respecting cfg.Jobs as a cap
// on real processes through their retirement. It exits once every admitted
// ticket finished and nothing more can start: admission is sealed or the
// parent is canceled.
func (c *FuzzController) dispatch() {
	for {
		c.mu.Lock()
		for {
			if c.ctx.Err() != nil {
				c.abortQueuedLocked()
			}
			if c.admitted == 0 && (c.sealed || c.ctx.Err() != nil) {
				c.mu.Unlock()
				return
			}
			if a := c.startableLocked(); a != nil {
				c.startOneLocked(a)
				break
			}
			c.schedule.Wait()
		}
		c.mu.Unlock()
	}
}

// abortQueuedLocked gives every not-yet-started ticket a terminal record once
// the parent is canceled: none of them may start now.
func (c *FuzzController) abortQueuedLocked() {
	for _, a := range c.pending {
		if a.finished || a.started {
			continue
		}
		a.live = false
		a.outcome = FuzzTargetOutcome{Func: a.target.Func, Skipped: true, Canceled: true}
		a.finished = true
		c.admitted--
	}
	c.pending = nil
}

// startableLocked returns the first queued ticket that may start now: its key
// has no running process, and a process slot is free. Queue order is
// admission FIFO across eligible distinct keys.
func (c *FuzzController) startableLocked() *fuzzAttemptState {
	if c.ctx.Err() != nil {
		return nil
	}
	if c.runningLocked() >= c.cfg.Jobs {
		return nil
	}
	for _, a := range c.pending {
		if a.finished || a.superseded || a.canceled || a.started {
			continue
		}
		if c.keyBusyLocked(a.attempt.Key) {
			continue
		}
		return a
	}
	return nil
}

// keyBusyLocked reports whether the key still has a process up or draining.
func (c *FuzzController) keyBusyLocked(key string) bool {
	for _, a := range c.attempts {
		if a.attempt.Key == key && a.running {
			return true
		}
	}
	return false
}

// runningLocked counts process trees still up or draining. A retired
// generation keeps its slot until its tree and output readers are done.
func (c *FuzzController) runningLocked() int {
	n := 0
	for _, a := range c.attempts {
		if a.running {
			n++
		}
	}
	return n
}

// startOneLocked moves a ticket from queued to running and spawns its worker.
// The ticket's own context is created here, under the lock, so a Cancel or a
// replacement arriving before the worker runs still reaches the process.
func (c *FuzzController) startOneLocked(a *fuzzAttemptState) {
	a.started = true
	a.running = true
	ctx, cancel := context.WithCancel(c.ctx)
	a.processCancel = cancel
	c.pending = removeAttempt(c.pending, a)
	c.schedule.Broadcast()
	go c.runAttempt(ctx, a)
}

// runAttempt executes one ticket on the shared go test -fuzz path and then
// records its own raw outcome. Its slot and key stay busy through retirement,
// so a same-key successor cannot start before this one's process tree stopped
// and both output streams drained.
func (c *FuzzController) runAttempt(ctx context.Context, a *fuzzAttemptState) {
	defer func() {
		c.mu.Lock()
		if a.processCancel != nil {
			a.processCancel()
		}
		c.mu.Unlock()
	}()

	outcome := c.runOneAttempt(ctx, a)

	c.mu.Lock()
	a.outcome = outcome
	a.finished = true
	a.running = false
	c.admitted--
	c.schedule.Broadcast()
	// A sealed session with nothing left run finishes the moment its last
	// ticket does; the dispatcher may already have delivered its exit.
	if c.admitted == 0 && c.sealed {
		select {
		case <-c.finished:
		default:
			close(c.finished)
		}
	}
	c.mu.Unlock()
}

// runOneAttempt is the controller's use of the real execution path: the same
// fixture environment, crasher snapshot, command, ManagedProcess and outcome
// interpretation as RunFuzzTargets, with event writers instead of console
// writers and no console diagnostics.
func (c *FuzzController) runOneAttempt(ctx context.Context, a *fuzzAttemptState) FuzzTargetOutcome {
	t := a.target
	cfg := c.cfg

	env, never := cfg.Fixtures.Env(t)
	if never != "" {
		return FuzzTargetOutcome{Func: t.Func, ExitCode: 1}
	}
	before := snapshotCrashers(t)
	cmd := buildFuzzCmd(ctx, t, cfg, cfg.Total)
	stdoutW := &fuzzEventWriter{controller: c, attempt: a, stream: "stdout", label: t.Func}
	stderrW := &fuzzEventWriter{controller: c, attempt: a, stream: "stderr", label: t.Func}
	return runFuzzProcess(ctx, t, cmd, env, before, stdoutW, stderrW, nil)
}

// emitEvent delivers one event of a (possibly retired) attempt. The attempt's
// liveness is checked under the state lock: once it was retired by a
// replacement or a Cancel, a late line is dropped rather than delivered under
// the successor's name. Delivery itself is serialized across the controller
// and runs outside the state lock.
func (c *FuzzController) emitEvent(a *fuzzAttemptState, stream, text string) {
	if c.sink == nil {
		return
	}
	c.emitMu.Lock()
	defer c.emitMu.Unlock()
	c.mu.Lock()
	if !a.live {
		c.mu.Unlock()
		return
	}
	a.seqNo++
	ev := FuzzEvent{Attempt: a.attempt, Stream: stream, Text: text, Sequence: a.seqNo}
	c.mu.Unlock()
	c.sink(ev)
}

// Wait seals admission (idempotently), waits for every accepted attempt and
// every retiring process and output reader, and returns a detached snapshot
// in global admission order. It does not cancel healthy work.
func (c *FuzzController) Wait() FuzzSessionResult {
	c.mu.Lock()
	if !c.sealed {
		c.sealed = true
		c.schedule.Broadcast()
	}
	done := c.finished
	// A session that has nothing left to run is done the moment it seals.
	if c.admitted == 0 {
		select {
		case <-done:
		default:
			close(c.finished)
		}
	}
	c.mu.Unlock()

	<-done

	c.mu.Lock()
	attempts := make([]FuzzAttemptOutcome, 0, len(c.attempts))
	for _, a := range c.attempts {
		outcome := a.outcome
		// Detach the slices a caller could otherwise mutate in place.
		outcome.NewCrashers = append([]string(nil), outcome.NewCrashers...)
		attempts = append(attempts, FuzzAttemptOutcome{
			Attempt:    a.attempt,
			Target:     a.target,
			Outcome:    outcome,
			Superseded: a.superseded,
		})
	}
	c.mu.Unlock()
	return FuzzSessionResult{Attempts: attempts}
}

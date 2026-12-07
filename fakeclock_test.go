package cron

import (
	"sync"
	"time"
)

// fakeClock is a manually driven Clock for deterministic scheduler tests.
// Time stands still until a test calls Advance or Pump; timers never fire on
// their own, so no test has to wait for real wall-clock time.
type fakeClock struct {
	mu     sync.Mutex
	now    time.Time
	timers []*fakeTimer
}

// fakeTimer is a Timer backed by fakeClock.
type fakeTimer struct {
	ch      chan time.Time
	when    time.Time
	stopped bool
	fired   bool
	clock   *fakeClock
}

func newFakeClock(start time.Time) *fakeClock {
	return &fakeClock{now: start}
}

func (fc *fakeClock) Now() time.Time {
	fc.mu.Lock()
	defer fc.mu.Unlock()
	return fc.now
}

// NewTimer registers a timer. A timer already due (d <= 0) is registered like
// any other and is delivered on the next Pump, rather than firing
// spontaneously; tests therefore stay deterministic when a resume queues
// immediately-due catch-ups.
func (fc *fakeClock) NewTimer(d time.Duration) Timer {
	fc.mu.Lock()
	defer fc.mu.Unlock()
	t := &fakeTimer{
		ch:    make(chan time.Time, 1),
		when:  fc.now.Add(d),
		clock: fc,
	}
	fc.timers = append(fc.timers, t)
	return t
}

func (t *fakeTimer) Chan() <-chan time.Time { return t.ch }

func (t *fakeTimer) Stop() bool {
	t.clock.mu.Lock()
	defer t.clock.mu.Unlock()
	wasActive := !t.stopped && !t.fired
	t.stopped = true
	return wasActive
}

func (t *fakeTimer) Reset(d time.Duration) bool {
	t.clock.mu.Lock()
	defer t.clock.mu.Unlock()
	wasActive := !t.stopped && !t.fired
	t.when = t.clock.now.Add(d)
	t.stopped = false
	t.fired = false
	return wasActive
}

// Advance moves the clock forward by d and delivers every timer due at or
// before the new time. Each timer delivers at most once.
func (fc *fakeClock) Advance(d time.Duration) {
	fc.mu.Lock()
	defer fc.mu.Unlock()
	fc.now = fc.now.Add(d)
	fc.fireDueLocked()
}

// Set jumps the clock to an explicit instant without delivering timers. It is
// useful around daylight-saving transitions where moving by an absolute
// duration does not land on the intended local wall time. Follow it with Pump
// to deliver any timers that became due.
func (fc *fakeClock) Set(t time.Time) {
	fc.mu.Lock()
	defer fc.mu.Unlock()
	fc.now = t
}

// Pump delivers timers that are already due without moving the clock. It is
// used after operations (such as Resume) that queue work due immediately.
func (fc *fakeClock) Pump() {
	fc.mu.Lock()
	defer fc.mu.Unlock()
	fc.fireDueLocked()
}

func (fc *fakeClock) fireDueLocked() {
	var live []*fakeTimer
	for _, t := range fc.timers {
		if t.stopped || t.fired {
			continue
		}
		if !t.when.After(fc.now) {
			t.fired = true
			// Mirror the real time package: an overdue timer delivers the
			// time at which it actually fires (the clock's current time),
			// not its originally scheduled instant. This keeps the
			// scheduler's re-armed timers anchored correctly when a Pump
			// processes events that fell due in the past.
			t.ch <- fc.now
		}
		// Keep fired timers around too; their channel may still hold the
		// value the scheduler is about to receive.
		live = append(live, t)
	}
	fc.timers = live
}

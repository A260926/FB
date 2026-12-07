package cron

import "time"

// Clock is the source of wall-clock time and timers used by a Cron instance.
// Production code uses the real clock (see WithClock and New); tests may
// inject a clock whose time only moves when explicitly advanced, allowing
// deterministic schedule tests without real waiting.
type Clock interface {
	// Now returns the current time.
	Now() time.Time

	// NewTimer creates a timer that fires after the given duration, mirroring
	// time.NewTimer. A non-positive duration must fire as soon as possible.
	NewTimer(d time.Duration) Timer
}

// Timer represents a single event returned by Clock.NewTimer. It mirrors the
// subset of *time.Timer that the scheduler relies on.
type Timer interface {
	// Chan returns the channel on which the firing time is delivered.
	Chan() <-chan time.Time

	// Stop prevents the timer from firing. It reports whether the call stops
	// the timer before it was scheduled to fire, like time.Timer.Stop.
	Stop() bool

	// Reset changes the timer to expire after the given duration, mirroring
	// time.Timer.Reset.
	Reset(d time.Duration) bool
}

// realClock implements Clock against the standard time package.
type realClock struct{}

func (realClock) Now() time.Time { return time.Now() }

func (realClock) NewTimer(d time.Duration) Timer {
	return &realTimer{timer: time.NewTimer(d)}
}

// realTimer adapts *time.Timer to the Timer interface.
type realTimer struct {
	timer *time.Timer
}

func (t *realTimer) Chan() <-chan time.Time { return t.timer.C }

func (t *realTimer) Stop() bool { return t.timer.Stop() }

func (t *realTimer) Reset(d time.Duration) bool { return t.timer.Reset(d) }

// WithClock overrides the clock used to read the current time and create
// scheduling timers. It is primarily intended for tests that drive time
// manually; the default real-backed clock needs no option.
func WithClock(clock Clock) Option {
	return func(c *Cron) {
		c.clock = clock
	}
}

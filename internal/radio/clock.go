package radio

import (
	"sync"
	"time"
)

// Timer is the time source used by the engine. *Clock is the production
// implementation; tests substitute a manual clock.
type Timer interface {
	NowMs() int64
}

// Clock is a simulated millisecond clock starting at t=0 with a mutable time
// multiplier. The multiplier changes presentation/demo speed only: the
// simulated offset is anchored on every speed change, so slowing down or
// speeding up never rewrites the order or the logical duration of events.
type Clock struct {
	mu     sync.RWMutex
	offset time.Duration // simulated elapsed time captured at the last anchor
	anchor time.Time     // wall-clock time of the last anchor
	speed  float64
}

// NewClock starts a simulated clock at t=0 with speed 1.
func NewClock() *Clock {
	return &Clock{anchor: time.Now(), speed: 1}
}

// elapsed returns the simulated elapsed time. Called with at least a read lock.
func (c *Clock) elapsed() time.Duration {
	d := time.Since(c.anchor)
	return c.offset + time.Duration(float64(d)*c.speed)
}

// Now returns the simulated instant measured from the Unix epoch plus the
// simulated elapsed time, i.e. it begins near 1970 rather than Go's year-1
// zero time.
func (c *Clock) Now() time.Time {
	c.mu.RLock()
	defer c.mu.RUnlock()
	return time.Unix(0, 0).Add(c.elapsed())
}

// NowMs returns simulated milliseconds since clock start (begins at ~0).
func (c *Clock) NowMs() int64 {
	c.mu.RLock()
	defer c.mu.RUnlock()
	return int64(c.elapsed() / time.Millisecond)
}

// SetSpeed updates the multiplier without jumping the simulated clock.
func (c *Clock) SetSpeed(speed float64) {
	if speed <= 0 {
		speed = 1
	}
	c.mu.Lock()
	defer c.mu.Unlock()
	c.offset = c.elapsed()
	c.anchor = time.Now()
	c.speed = speed
}

// Speed returns the current multiplier.
func (c *Clock) Speed() float64 {
	c.mu.RLock()
	defer c.mu.RUnlock()
	return c.speed
}

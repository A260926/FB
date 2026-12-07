package httprate

import (
	"math"
	"sync"
	"time"

	"github.com/zeebo/xxh3"
)

// NewLocalLimitCounter creates an instance of localCounter,
// which is an in-memory implementation of http.LimitCounter.
//
// All methods are guaranteed to always return nil error.
func NewLocalLimitCounter(windowLength time.Duration) *localCounter {
	return &localCounter{
		windowLength: windowLength,
		counters:     make(map[windowKey]map[uint64]int),
		latest:       make(map[time.Duration]time.Time),
	}
}

var _ LimitCounter = (*localCounter)(nil)
var _ LimitCounterBatcher = (*localCounter)(nil)

// windowKey identifies a counter bucket. Buckets are namespaced by window
// length, so the same key tracked under different window lengths (e.g. a
// per-minute and a per-hour dimension of a MultiRateLimiter) lives in
// independent bucket series and never double-counts.
type windowKey struct {
	length time.Duration
	start  time.Time
}

type localCounter struct {
	windowLength time.Duration
	counters     map[windowKey]map[uint64]int // window -> key hash -> count
	latest       map[time.Duration]time.Time  // window length -> newest window start seen so far
	mu           sync.RWMutex
}

func (c *localCounter) IncrementBy(key string, currentWindow time.Time, amount int) error {
	c.mu.Lock()
	defer c.mu.Unlock()

	c.evict(currentWindow, c.windowLength)
	c.increment(key, windowKey{length: c.windowLength, start: currentWindow}, amount)

	return nil
}

func (c *localCounter) Get(key string, currentWindow, previousWindow time.Time) (int, int, error) {
	c.mu.RLock()
	defer c.mu.RUnlock()

	length := currentWindow.Sub(previousWindow)
	curr, _ := c.counters[windowKey{length: length, start: currentWindow}][limitCounterKey(key)]
	prev, _ := c.counters[windowKey{length: length, start: previousWindow}][limitCounterKey(key)]
	return curr, prev, nil
}

func (c *localCounter) Config(requestLimit int, windowLength time.Duration) {
	c.windowLength = windowLength
}

func (c *localCounter) Increment(key string, currentWindow time.Time) error {
	return c.IncrementBy(key, currentWindow, 1)
}

// CheckAndIncrement implements LimitCounterBatcher: the sliding-window rate of
// every item is computed under a single lock, and only if every item fits its
// limit is any counter incremented — a rejected batch changes nothing.
func (c *localCounter) CheckAndIncrement(now time.Time, items []CheckAndIncrementItem) (CheckAndIncrementResult, error) {
	c.mu.Lock()
	defer c.mu.Unlock()

	res := CheckAndIncrementResult{Rates: make([]float64, len(items)), Rejected: -1}
	for i, item := range items {
		length := item.CurrentWindow.Sub(item.PreviousWindow)
		c.evict(item.CurrentWindow, length)

		hkey := limitCounterKey(item.Key)
		curr, _ := c.counters[windowKey{length: length, start: item.CurrentWindow}][hkey]
		prev, _ := c.counters[windowKey{length: length, start: item.PreviousWindow}][hkey]

		// Same sliding-window weight as RateLimiter.calculateRate.
		rate := float64(curr)
		if length > 0 {
			rate += float64(prev) * (float64(length) - float64(now.Sub(item.CurrentWindow))) / float64(length)
		}
		res.Rates[i] = rate
		if res.Rejected < 0 && int(math.Round(rate))+item.Increment > item.Limit {
			res.Rejected = i
		}
	}

	if res.Rejected >= 0 {
		return res, nil
	}

	for _, item := range items {
		length := item.CurrentWindow.Sub(item.PreviousWindow)
		c.increment(item.Key, windowKey{length: length, start: item.CurrentWindow}, item.Increment)
	}
	return res, nil
}

func (c *localCounter) increment(key string, wk windowKey, amount int) {
	hkey := limitCounterKey(key)
	counts, ok := c.counters[wk]
	if !ok {
		counts = make(map[uint64]int)
		c.counters[wk] = counts
	}
	count, _ := counts[hkey]
	counts[hkey] = count + amount
}

// evict drops buckets of the given window length that no sliding-window rate
// can ask for anymore: with the newest window starting at windowStart, the
// oldest window still queried is its previous window, so anything starting at
// or before windowStart-2*length is dead weight. Must be called with c.mu held.
func (c *localCounter) evict(windowStart time.Time, length time.Duration) {
	if length <= 0 {
		return
	}
	latest, ok := c.latest[length]
	if ok && !windowStart.After(latest) {
		return
	}
	c.latest[length] = windowStart

	horizon := windowStart.Add(-2 * length)
	for wk := range c.counters {
		if wk.length == length && !wk.start.After(horizon) {
			delete(c.counters, wk)
		}
	}
}

func limitCounterKey(key string) uint64 {
	return xxh3.HashString(key)
}

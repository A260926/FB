package httprate

import (
	"context"
	"fmt"
	"math"
	"net/http"
	"strconv"
	"time"
)

// Dimension is a single rate-limit constraint of a MultiRateLimiter: at most
// Limit requests per WindowLength, counted under the key derived by KeyFunc.
//
// If the key depends on the request body, parse the body first and stash the
// key in the request context for KeyFunc to read — KeyFunc must not consume
// the body.
type Dimension struct {
	// Name identifies the dimension in rejection responses. If empty, it
	// defaults to "dimension <index>".
	Name string
	// Limit is the maximum number of requests allowed per WindowLength.
	Limit int
	// WindowLength is the sliding-window length. Must be > 0.
	WindowLength time.Duration
	// KeyFunc derives this dimension's counter key from the request. Required.
	KeyFunc KeyFunc
}

// MultiOption configures a MultiRateLimiter.
type MultiOption func(*MultiRateLimiter)

// WithMultiLimitCounter sets the counter backend of a MultiRateLimiter. The
// counter must implement LimitCounterBatcher, otherwise NewMultiRateLimiter
// returns an error.
func WithMultiLimitCounter(c LimitCounter) MultiOption {
	return func(ml *MultiRateLimiter) {
		ml.counter = c
	}
}

// WithMultiLimitHandler sets the handler called when a request is limited.
// The rejecting dimension is available to it via DimensionRejectionFrom.
func WithMultiLimitHandler(h http.HandlerFunc) MultiOption {
	return func(ml *MultiRateLimiter) {
		ml.onRateLimited = h
	}
}

// WithMultiErrorHandler sets the handler called on key-function and counter
// errors.
func WithMultiErrorHandler(h func(http.ResponseWriter, *http.Request, error)) MultiOption {
	return func(ml *MultiRateLimiter) {
		ml.onError = h
	}
}

// WithMultiResponseHeaders sets custom response headers. If empty, the header
// is omitted.
func WithMultiResponseHeaders(headers ResponseHeaders) MultiOption {
	return func(ml *MultiRateLimiter) {
		ml.headers = headers
	}
}

// withClock installs a controllable clock. It is unexported: used by tests.
func withClock(now func() time.Time) MultiOption {
	return func(ml *MultiRateLimiter) {
		ml.now = now
	}
}

// MultiRateLimiter enforces several rate-limit dimensions — e.g. per-tenant,
// per-client and global — as one atomic admission decision: quota of every
// dimension is consumed only if all dimensions allow the request. Unlike
// chaining several LimitBy middlewares, a request rejected by one dimension
// is never charged against the others.
//
// Each request consumes the weight set with WithIncrement (default 1) once
// per dimension. Dimensions resolving to the same counter key and window are
// merged and charged once, while each of their limits still applies.
//
// The zero value is not usable; build one with NewMultiRateLimiter.
type MultiRateLimiter struct {
	dimensions    []Dimension
	offsets       []time.Duration
	counter       LimitCounter
	batcher       LimitCounterBatcher
	headers       ResponseHeaders
	onRateLimited http.HandlerFunc
	onError       func(http.ResponseWriter, *http.Request, error)
	now           func() time.Time
}

// NewMultiRateLimiter builds a limiter enforcing all of the given dimensions
// atomically. The counter (the in-memory counter unless replaced with
// WithMultiLimitCounter) must implement LimitCounterBatcher; an error is
// returned if it doesn't, since atomicity cannot be emulated on a plain
// LimitCounter without deduct-then-refund.
func NewMultiRateLimiter(dimensions []Dimension, options ...MultiOption) (*MultiRateLimiter, error) {
	if len(dimensions) == 0 {
		return nil, fmt.Errorf("httprate: at least one dimension is required")
	}

	ml := &MultiRateLimiter{
		headers: ResponseHeaders{
			Limit:      "X-RateLimit-Limit",
			Remaining:  "X-RateLimit-Remaining",
			Increment:  "X-RateLimit-Increment",
			Reset:      "X-RateLimit-Reset",
			RetryAfter: "Retry-After",
		},
		now: time.Now,
	}
	for _, opt := range options {
		opt(ml)
	}

	ml.dimensions = make([]Dimension, len(dimensions))
	ml.offsets = make([]time.Duration, len(dimensions))
	for i, dim := range dimensions {
		switch {
		case dim.Limit < 0:
			return nil, fmt.Errorf("httprate: dimension %q: limit must be >= 0", dim.Name)
		case dim.WindowLength <= 0:
			return nil, fmt.Errorf("httprate: dimension %q: window length must be > 0", dim.Name)
		case dim.KeyFunc == nil:
			return nil, fmt.Errorf("httprate: dimension %q: key func is required", dim.Name)
		}
		if dim.Name == "" {
			dim.Name = fmt.Sprintf("dimension %d", i)
		}
		ml.dimensions[i] = dim
	}

	if ml.counter == nil {
		// Align windows to this limiter's start instant, not the wall clock,
		// so resets spread out instead of all snapping to the same instant
		// (see NewRateLimiter). Safe only in-process; custom counters stay
		// wall-clock-aligned.
		start := ml.now().UTC()
		for i, dim := range ml.dimensions {
			ml.offsets[i] = start.Sub(start.Truncate(dim.WindowLength))
		}
		ml.counter = NewLocalLimitCounter(maxWindowLength(ml.dimensions))
	}

	batcher, ok := ml.counter.(LimitCounterBatcher)
	if !ok {
		return nil, fmt.Errorf("httprate: multi-dimensional rate limiting requires a counter implementing httprate.LimitCounterBatcher, but %T does not", ml.counter)
	}
	ml.batcher = batcher

	if ml.onRateLimited == nil {
		ml.onRateLimited = multiOnRateLimited
	}
	if ml.onError == nil {
		ml.onError = onError
	}

	return ml, nil
}

// LimitByDimensions is the middleware entry point for multi-dimensional rate
// limiting — the atomic counterpart of chaining several LimitBy middlewares:
//
//	limit, err := httprate.LimitByDimensions([]httprate.Dimension{
//		{Name: "tenant", Limit: 100, WindowLength: time.Minute, KeyFunc: tenantKey},
//		{Name: "client", Limit: 20, WindowLength: time.Minute, KeyFunc: clientIPKey},
//		{Name: "global", Limit: 10000, WindowLength: time.Minute, KeyFunc: httprate.Key("*")},
//	})
//	if err != nil {
//		log.Fatal(err)
//	}
//	r.Use(limit)
//
// Unlike JoinKeys, which folds several keys into a single shared bucket, each
// dimension here keeps its own limit, window and counter key.
func LimitByDimensions(dimensions []Dimension, options ...MultiOption) (func(next http.Handler) http.Handler, error) {
	ml, err := NewMultiRateLimiter(dimensions, options...)
	if err != nil {
		return nil, err
	}
	return ml.Handler, nil
}

// Handler returns the middleware form of the limiter. It shares its admission
// behavior with the direct-call entry points OnLimit and RespondOnLimit.
func (ml *MultiRateLimiter) Handler(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if ml.RespondOnLimit(w, r) {
			return
		}
		next.ServeHTTP(w, r)
	})
}

// OnLimit checks all dimensions for the request and updates the response
// headers accordingly. If any dimension's limit is reached, it returns true,
// indicating that the request should be halted, and no dimension's quota is
// consumed. Otherwise the request's weight is consumed from every dimension
// and it returns false. This method does not send an HTTP response, so the
// caller must handle the response themselves or use RespondOnLimit instead.
func (ml *MultiRateLimiter) OnLimit(w http.ResponseWriter, r *http.Request) bool {
	limited, _ := ml.admit(w, r)
	return limited
}

// RespondOnLimit checks all dimensions for the request and updates the
// response headers accordingly. If any dimension's limit is reached, it
// automatically sends a 429 response describing the dimension that limited
// the request (see DimensionRejectionFrom) and returns true, signaling the
// caller to halt further request processing.
func (ml *MultiRateLimiter) RespondOnLimit(w http.ResponseWriter, r *http.Request) bool {
	limited, rejection := ml.admit(w, r)
	if limited && rejection != nil {
		ml.onRateLimited(w, r.WithContext(withDimensionRejection(r.Context(), rejection)))
	}
	return limited
}

// Counter returns the limiter's counter backend.
func (ml *MultiRateLimiter) Counter() LimitCounter {
	return ml.counter
}

// mergeKey identifies the consumption unit of one request: dimensions sharing
// key, window length and current window consume the same counter bucket.
type mergeKey struct {
	key    string
	length time.Duration
	window time.Time
}

// dimensionGroup is a set of dimensions merged into one batch item.
type dimensionGroup struct {
	dims []int // dimension indices, in configured order
	item CheckAndIncrementItem
}

// admit is the single admission path shared by Handler, OnLimit and
// RespondOnLimit. It resolves every dimension's key, runs one atomic
// check-and-consume against the counter and sets the rate-limit headers. The
// returned DimensionRejection describes the dimension that limited the
// request, if any.
func (ml *MultiRateLimiter) admit(w http.ResponseWriter, r *http.Request) (bool, *DimensionRejection) {
	now := ml.now().UTC()
	ctx := r.Context()
	increment := getIncrement(ctx)

	// Resolve keys and merge dimensions pointing at the same counter key and
	// window, so they are charged once per request instead of once each.
	groups := make([]dimensionGroup, 0, len(ml.dimensions))
	groupIndex := make(map[mergeKey]int, len(ml.dimensions))
	for i := range ml.dimensions {
		dim := &ml.dimensions[i]
		key, err := dim.KeyFunc(r)
		if err != nil {
			ml.onError(w, r, err)
			return true, nil
		}
		window := ml.currentWindow(i, now)
		mk := mergeKey{key: key, length: dim.WindowLength, window: window}
		if gi, ok := groupIndex[mk]; ok {
			g := &groups[gi]
			g.dims = append(g.dims, i)
			if dim.Limit < g.item.Limit {
				g.item.Limit = dim.Limit
			}
			continue
		}
		groupIndex[mk] = len(groups)
		groups = append(groups, dimensionGroup{
			dims: []int{i},
			item: CheckAndIncrementItem{
				Key:            key,
				Limit:          dim.Limit,
				Increment:      increment,
				CurrentWindow:  window,
				PreviousWindow: window.Add(-dim.WindowLength),
			},
		})
	}

	items := make([]CheckAndIncrementItem, len(groups))
	for i := range groups {
		items[i] = groups[i].item
	}

	res, err := ml.batcher.CheckAndIncrement(now, items)
	if err != nil {
		ml.onError(w, r, err)
		return true, nil
	}
	if res.Rejected >= len(groups) || len(res.Rates) != len(groups) {
		ml.onError(w, r, fmt.Errorf("httprate: counter %T returned a malformed CheckAndIncrementResult", ml.counter))
		return true, nil
	}

	if increment > 1 {
		setHeader(w, ml.headers.Increment, strconv.Itoa(increment))
	}

	if res.Rejected >= 0 {
		g := &groups[res.Rejected]
		rate := int(math.Round(res.Rates[res.Rejected]))

		// The dimension that limited the request is the first one in
		// configured order whose constraint the request would exceed.
		dim := ml.dimensions[g.dims[0]]
		for _, i := range g.dims {
			if rate+increment > ml.dimensions[i].Limit {
				dim = ml.dimensions[i]
				break
			}
		}

		remaining := dim.Limit - rate
		if remaining < 0 {
			remaining = 0
		}
		reset := g.item.CurrentWindow.Add(dim.WindowLength)
		rejection := &DimensionRejection{
			Dimension:  dim.Name,
			Limit:      dim.Limit,
			Remaining:  remaining,
			Reset:      reset,
			RetryAfter: reset.Sub(now),
		}

		setHeader(w, ml.headers.Limit, strconv.Itoa(dim.Limit))
		setHeader(w, ml.headers.Remaining, strconv.Itoa(remaining))
		setHeader(w, ml.headers.Reset, strconv.FormatInt(reset.Unix(), 10))
		setHeader(w, ml.headers.RetryAfter, strconv.Itoa(int(math.Ceil(rejection.RetryAfter.Seconds())))) // RFC 6585
		return true, rejection
	}

	// On success, report the most restrictive dimension.
	var bestDim Dimension
	var bestReset time.Time
	bestRemaining := math.MaxInt
	for gi := range groups {
		rate := int(math.Round(res.Rates[gi]))
		for _, i := range groups[gi].dims {
			if remaining := ml.dimensions[i].Limit - rate - increment; remaining < bestRemaining {
				bestRemaining = remaining
				bestDim = ml.dimensions[i]
				bestReset = groups[gi].item.CurrentWindow.Add(ml.dimensions[i].WindowLength)
			}
		}
	}
	setHeader(w, ml.headers.Limit, strconv.Itoa(bestDim.Limit))
	setHeader(w, ml.headers.Remaining, strconv.Itoa(bestRemaining))
	setHeader(w, ml.headers.Reset, strconv.FormatInt(bestReset.Unix(), 10))
	return false, nil
}

// currentWindow returns the start of the dimension's rate-limit window
// containing t, aligned to the dimension's offset rather than the wall clock.
func (ml *MultiRateLimiter) currentWindow(dim int, t time.Time) time.Time {
	d := &ml.dimensions[dim]
	return t.Add(-ml.offsets[dim]).Truncate(d.WindowLength).Add(ml.offsets[dim])
}

// DimensionRejection describes the dimension that limited a request: the
// first dimension in configured order whose constraint the request exceeded.
type DimensionRejection struct {
	Dimension  string        // name of the dimension
	Limit      int           // its configured limit
	Remaining  int           // its remaining quota (before the rejected request)
	Reset      time.Time     // when its current window resets
	RetryAfter time.Duration // how long until its current window resets
}

// DimensionRejectionFrom returns the dimension that rejected the request. It
// is set on the request passed to the limit handler of a MultiRateLimiter
// (see WithMultiLimitHandler); the second return value is false elsewhere.
func DimensionRejectionFrom(ctx context.Context) (DimensionRejection, bool) {
	rejection, ok := ctx.Value(rejectionKey).(*DimensionRejection)
	if !ok || rejection == nil {
		return DimensionRejection{}, false
	}
	return *rejection, true
}

func withDimensionRejection(ctx context.Context, rejection *DimensionRejection) context.Context {
	return context.WithValue(ctx, rejectionKey, rejection)
}

// multiOnRateLimited is the default limit handler of a MultiRateLimiter: the
// 429 response names the dimension that limited the request, along with its
// remaining quota and retry time.
func multiOnRateLimited(w http.ResponseWriter, r *http.Request) {
	if rejection, ok := DimensionRejectionFrom(r.Context()); ok {
		http.Error(w, fmt.Sprintf("Too Many Requests: limited by dimension %q (%d remaining, retry after %d seconds)",
			rejection.Dimension, rejection.Remaining, int(math.Ceil(rejection.RetryAfter.Seconds()))),
			http.StatusTooManyRequests)
		return
	}
	onRateLimited(w, r)
}

func maxWindowLength(dimensions []Dimension) time.Duration {
	max := dimensions[0].WindowLength
	for _, dim := range dimensions[1:] {
		if dim.WindowLength > max {
			max = dim.WindowLength
		}
	}
	return max
}

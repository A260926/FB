package httprate

import (
	"errors"
	"fmt"
	"net/http"
	"net/http/httptest"
	"strconv"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"
)

// fakeClock is a controllable clock for multi-dimensional limiter tests.
type fakeClock struct {
	mu sync.Mutex
	t  time.Time
}

func newFakeClock(t time.Time) *fakeClock { return &fakeClock{t: t} }

func (c *fakeClock) now() time.Time {
	c.mu.Lock()
	defer c.mu.Unlock()
	return c.t
}

func (c *fakeClock) advance(d time.Duration) {
	c.mu.Lock()
	defer c.mu.Unlock()
	c.t = c.t.Add(d)
}

func headerKey(name string) KeyFunc {
	return func(r *http.Request) (string, error) { return r.Header.Get(name), nil }
}

// plainCounter implements LimitCounter but not LimitCounterBatcher.
type plainCounter struct{}

func (plainCounter) Config(int, time.Duration)                          {}
func (plainCounter) Increment(string, time.Time) error                  { return nil }
func (plainCounter) IncrementBy(string, time.Time, int) error           { return nil }
func (plainCounter) Get(string, time.Time, time.Time) (int, int, error) { return 0, 0, nil }

// spyBatchCounter wraps the in-memory counter and records every batch it is
// asked to check, standing in for an external LimitCounterBatcher
// implementation.
type spyBatchCounter struct {
	*localCounter
	mu    sync.Mutex
	items [][]CheckAndIncrementItem
}

func (s *spyBatchCounter) CheckAndIncrement(now time.Time, items []CheckAndIncrementItem) (CheckAndIncrementResult, error) {
	s.mu.Lock()
	s.items = append(s.items, items)
	s.mu.Unlock()
	return s.localCounter.CheckAndIncrement(now, items)
}

func (s *spyBatchCounter) batchCount() int {
	s.mu.Lock()
	defer s.mu.Unlock()
	return len(s.items)
}

// failingBatchCounter fails CheckAndIncrement with a fixed error, simulating
// a backend read failure.
type failingBatchCounter struct {
	*localCounter
	err error
}

func (f *failingBatchCounter) CheckAndIncrement(time.Time, []CheckAndIncrementItem) (CheckAndIncrementResult, error) {
	return CheckAndIncrementResult{}, f.err
}

func TestMultiRateLimiterValidation(t *testing.T) {
	dim := Dimension{Name: "global", Limit: 1, WindowLength: time.Minute, KeyFunc: Key("*")}

	tests := []struct {
		name    string
		dims    []Dimension
		opts    []MultiOption
		wantErr string
	}{
		{name: "no dimensions", dims: nil, wantErr: "at least one dimension"},
		{name: "zero window", dims: []Dimension{{Name: "a", Limit: 1, WindowLength: 0, KeyFunc: Key("*")}}, wantErr: "window length"},
		{name: "negative window", dims: []Dimension{{Name: "a", Limit: 1, WindowLength: -time.Minute, KeyFunc: Key("*")}}, wantErr: "window length"},
		{name: "negative limit", dims: []Dimension{{Name: "a", Limit: -1, WindowLength: time.Minute, KeyFunc: Key("*")}}, wantErr: "limit"},
		{name: "missing key func", dims: []Dimension{{Name: "a", Limit: 1, WindowLength: time.Minute}}, wantErr: "key func"},
		{
			name:    "counter without batch capability",
			dims:    []Dimension{dim},
			opts:    []MultiOption{WithMultiLimitCounter(plainCounter{})},
			wantErr: "LimitCounterBatcher",
		},
	}
	for _, tt := range tests {
		t.Run(tt.name, func(t *testing.T) {
			if _, err := NewMultiRateLimiter(tt.dims, tt.opts...); err == nil || !strings.Contains(err.Error(), tt.wantErr) {
				t.Errorf("NewMultiRateLimiter() err = %v, want substring %q", err, tt.wantErr)
			}
			if _, err := LimitByDimensions(tt.dims, tt.opts...); err == nil || !strings.Contains(err.Error(), tt.wantErr) {
				t.Errorf("LimitByDimensions() err = %v, want substring %q", err, tt.wantErr)
			}
		})
	}

	t.Run("default dimension name", func(t *testing.T) {
		clock := newFakeClock(time.Unix(1700000000, 0).UTC().Truncate(time.Minute))
		ml, err := NewMultiRateLimiter([]Dimension{
			{Limit: 1, WindowLength: time.Minute, KeyFunc: Key("*")},
		}, withClock(clock.now))
		if err != nil {
			t.Fatal(err)
		}
		handler := ml.Handler(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {}))

		for i, want := range []int{200, 429} {
			recorder := httptest.NewRecorder()
			handler.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))
			if recorder.Code != want {
				t.Fatalf("request %d: status = %d, want %d", i, recorder.Code, want)
			}
		}
		recorder := httptest.NewRecorder()
		handler.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))
		if body := recorder.Body.String(); !strings.Contains(body, `"dimension 0"`) {
			t.Errorf("429 body = %q, want default dimension name", body)
		}
	})
}

// TestMultiDimensionalAtomicAdmission models the service-entry use case —
// per-tenant, per-client and global quotas — and verifies that a request
// rejected by one dimension consumes nothing from any dimension, and that the
// 429 response describes the dimension that limited it.
func TestMultiDimensionalAtomicAdmission(t *testing.T) {
	start := time.Unix(1700000000, 0).UTC().Truncate(time.Minute)
	clock := newFakeClock(start)

	ml, err := NewMultiRateLimiter([]Dimension{
		{Name: "tenant", Limit: 2, WindowLength: time.Minute, KeyFunc: headerKey("X-Tenant")},
		{Name: "client", Limit: 5, WindowLength: time.Minute, KeyFunc: headerKey("X-Client")},
		{Name: "global", Limit: 100, WindowLength: time.Minute, KeyFunc: Key("*")},
	}, withClock(clock.now))
	if err != nil {
		t.Fatal(err)
	}
	handler := ml.Handler(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {}))

	do := func(tenant, client string) *httptest.ResponseRecorder {
		req := httptest.NewRequest("GET", "/", nil)
		req.Header.Set("X-Tenant", tenant)
		req.Header.Set("X-Client", client)
		recorder := httptest.NewRecorder()
		handler.ServeHTTP(recorder, req)
		return recorder
	}

	// Two requests pass. The success headers report the most restrictive
	// dimension (tenant: 2/min).
	for i := 0; i < 2; i++ {
		rec := do("acme", "1.1.1.1")
		if rec.Code != 200 {
			t.Fatalf("request %d: status = %d, want 200", i, rec.Code)
		}
		if got := rec.Header().Get("X-RateLimit-Limit"); got != "2" {
			t.Errorf("request %d: X-RateLimit-Limit = %q, want 2 (tenant)", i, got)
		}
	}

	// The third request exceeds the tenant dimension and is rejected.
	rec := do("acme", "1.1.1.1")
	if rec.Code != 429 {
		t.Fatalf("rejected request: status = %d, want 429", rec.Code)
	}
	if body := rec.Body.String(); !strings.Contains(body, `"tenant"`) {
		t.Errorf("429 body = %q, want it to name the tenant dimension", body)
	}
	if got := rec.Header().Get("X-RateLimit-Limit"); got != "2" {
		t.Errorf("X-RateLimit-Limit = %q, want 2 (tenant)", got)
	}
	if got := rec.Header().Get("X-RateLimit-Remaining"); got != "0" {
		t.Errorf("X-RateLimit-Remaining = %q, want 0", got)
	}
	if got := rec.Header().Get("Retry-After"); got != "60" {
		t.Errorf("Retry-After = %q, want 60", got)
	}
	if got, want := rec.Header().Get("X-RateLimit-Reset"), strconv.FormatInt(start.Add(time.Minute).Unix(), 10); got != want {
		t.Errorf("X-RateLimit-Reset = %q, want %q", got, want)
	}

	// The rejection consumed nothing: no dimension's counter changed.
	currentWindow := start
	previousWindow := start.Add(-time.Minute)
	assertCount := func(key string, want int) {
		t.Helper()
		curr, _, err := ml.Counter().Get(key, currentWindow, previousWindow)
		if err != nil {
			t.Fatal(err)
		}
		if curr != want {
			t.Errorf("counter %q = %d, want %d", key, curr, want)
		}
	}
	assertCount("acme", 2)
	assertCount("1.1.1.1", 2)
	assertCount("*", 2)

	// A different tenant is still admitted, and the shared client/global
	// dimensions now consume their third unit — proving the rejected request
	// had consumed nothing from them.
	if rec := do("other", "1.1.1.1"); rec.Code != 200 {
		t.Fatalf("other tenant: status = %d, want 200", rec.Code)
	}
	assertCount("other", 1)
	assertCount("1.1.1.1", 3)
	assertCount("*", 3)
}

// TestMultiDimensionalSlidingWindowWeight verifies the weighted consumption
// across a window boundary under a controllable clock.
func TestMultiDimensionalSlidingWindowWeight(t *testing.T) {
	start := time.Unix(1700000000, 0).UTC().Truncate(time.Minute)
	clock := newFakeClock(start)

	ml, err := NewMultiRateLimiter([]Dimension{
		{Name: "global", Limit: 100, WindowLength: time.Minute, KeyFunc: Key("*")},
	}, withClock(clock.now))
	if err != nil {
		t.Fatal(err)
	}

	call := func(increment int) (bool, *httptest.ResponseRecorder) {
		req := httptest.NewRequest("GET", "/", nil)
		req = req.WithContext(WithIncrement(req.Context(), increment))
		recorder := httptest.NewRecorder()
		return ml.OnLimit(recorder, req), recorder
	}

	// Consume 60 units in the first window.
	limited, rec := call(60)
	if limited {
		t.Fatal("first request limited, want admitted")
	}
	if got := rec.Header().Get("X-RateLimit-Remaining"); got != "40" {
		t.Errorf("X-RateLimit-Remaining = %q, want 40", got)
	}

	// Half a window later, the previous window weighs 0.5: rate = 60*0.5 = 30.
	clock.advance(90 * time.Second)

	// 30 + 70 = 100 fits exactly.
	limited, rec = call(70)
	if limited {
		t.Fatal("request with weight 70 limited, want admitted (30+70=100 fits)")
	}
	if got := rec.Header().Get("X-RateLimit-Remaining"); got != "0" {
		t.Errorf("X-RateLimit-Remaining = %q, want 0", got)
	}

	// One more unit exceeds the limit: rate = 30 + 70 = 100.
	limited, rec = call(1)
	if !limited {
		t.Fatal("request with weight 1 admitted, want limited (100+1 > 100)")
	}
	if got := rec.Header().Get("X-RateLimit-Remaining"); got != "0" {
		t.Errorf("X-RateLimit-Remaining = %q, want 0", got)
	}
	if got := rec.Header().Get("Retry-After"); got != "30" {
		t.Errorf("Retry-After = %q, want 30 (time until window reset)", got)
	}
}

// TestMultiDimensionalSharedAdmission runs the same request sequence through
// the middleware and through direct OnLimit calls and requires identical
// outcomes, including which dimension is reported on each rejection.
func TestMultiDimensionalSharedAdmission(t *testing.T) {
	start := time.Unix(1700000000, 0).UTC().Truncate(time.Minute)

	// tenant "a" sends 3 requests, then tenant "b" sends 2. The tenant
	// dimension (2/min) rejects the 3rd request of "a"; the global dimension
	// (3/min) rejects the 2nd request of "b".
	tenants := []string{"a", "a", "a", "b", "b"}
	wantCodes := []int{200, 200, 429, 200, 429}
	wantBodies := []string{"", "", `"tenant"`, "", `"global"`}

	run := func(t *testing.T, serve func(*MultiRateLimiter, http.ResponseWriter, *http.Request)) []string {
		clock := newFakeClock(start)
		ml, err := NewMultiRateLimiter([]Dimension{
			{Name: "tenant", Limit: 2, WindowLength: time.Minute, KeyFunc: headerKey("X-Tenant")},
			{Name: "global", Limit: 3, WindowLength: time.Minute, KeyFunc: Key("*")},
		}, withClock(clock.now))
		if err != nil {
			t.Fatal(err)
		}

		bodies := make([]string, len(tenants))
		for i, tenant := range tenants {
			req := httptest.NewRequest("GET", "/", nil)
			req.Header.Set("X-Tenant", tenant)
			recorder := httptest.NewRecorder()
			serve(ml, recorder, req)
			if rec := recorder.Result(); rec.StatusCode != wantCodes[i] {
				t.Errorf("request %d (%s): status = %d, want %d", i, tenant, rec.StatusCode, wantCodes[i])
			}
			bodies[i] = recorder.Body.String()
		}
		return bodies
	}

	viaMiddleware := run(t, func(ml *MultiRateLimiter, w http.ResponseWriter, r *http.Request) {
		ml.Handler(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {})).ServeHTTP(w, r)
	})
	viaDirectCall := run(t, func(ml *MultiRateLimiter, w http.ResponseWriter, r *http.Request) {
		ml.RespondOnLimit(w, r)
	})

	for i := range tenants {
		for _, body := range []string{viaMiddleware[i], viaDirectCall[i]} {
			if wantBodies[i] == "" && body != "" {
				t.Errorf("request %d: body = %q, want empty", i, body)
			}
			if wantBodies[i] != "" && !strings.Contains(body, wantBodies[i]) {
				t.Errorf("request %d: body = %q, want it to name %s", i, body, wantBodies[i])
			}
		}
	}
}

// TestMultiDimensionalConcurrentLastSlot hammers the limiter with concurrent
// requests competing for the last units of quota: exactly `limit` of them may
// pass, and the counter must end up at exactly `limit` — the batch
// check-and-consume is atomic.
func TestMultiDimensionalConcurrentLastSlot(t *testing.T) {
	clock := newFakeClock(time.Unix(1700000000, 0).UTC().Truncate(time.Minute))

	const limit = 5
	ml, err := NewMultiRateLimiter([]Dimension{
		{Name: "tenant", Limit: limit, WindowLength: time.Minute, KeyFunc: Key("acme")},
		{Name: "global", Limit: 1000, WindowLength: time.Minute, KeyFunc: Key("*")},
	}, withClock(clock.now))
	if err != nil {
		t.Fatal(err)
	}

	const goroutines = 20
	var allowed atomic.Int64
	var wg sync.WaitGroup
	for i := 0; i < goroutines; i++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			req := httptest.NewRequest("GET", "/", nil)
			if !ml.OnLimit(httptest.NewRecorder(), req) {
				allowed.Add(1)
			}
		}()
	}
	wg.Wait()

	if got := allowed.Load(); got != limit {
		t.Errorf("admitted %d requests, want exactly %d", got, limit)
	}

	window := clock.now().Truncate(time.Minute)
	curr, _, err := ml.Counter().Get("acme", window, window.Add(-time.Minute))
	if err != nil {
		t.Fatal(err)
	}
	if curr != limit {
		t.Errorf("tenant counter = %d, want %d", curr, limit)
	}
	curr, _, err = ml.Counter().Get("*", window, window.Add(-time.Minute))
	if err != nil {
		t.Fatal(err)
	}
	if curr != limit {
		t.Errorf("global counter = %d, want %d (rejected requests consumed nothing)", curr, limit)
	}
}

// TestMultiDimensionalCounterError verifies that a failing dimension counter
// surfaces through the error handler and consumes nothing anywhere — the
// limiter never falls back to non-atomic increment-then-refund.
func TestMultiDimensionalCounterError(t *testing.T) {
	clock := newFakeClock(time.Unix(1700000000, 0).UTC().Truncate(time.Minute))
	sentinel := errors.New("counter backend is down")
	inner := NewLocalLimitCounter(time.Minute)

	dims := []Dimension{
		{Name: "tenant", Limit: 2, WindowLength: time.Minute, KeyFunc: Key("acme")},
		{Name: "global", Limit: 100, WindowLength: time.Minute, KeyFunc: Key("*")},
	}

	t.Run("default error handler", func(t *testing.T) {
		ml, err := NewMultiRateLimiter(dims, withClock(clock.now),
			WithMultiLimitCounter(&failingBatchCounter{localCounter: inner, err: sentinel}))
		if err != nil {
			t.Fatal(err)
		}
		handler := ml.Handler(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {}))

		recorder := httptest.NewRecorder()
		handler.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))
		if recorder.Code != http.StatusPreconditionRequired {
			t.Errorf("status = %d, want %d", recorder.Code, http.StatusPreconditionRequired)
		}
		if body := recorder.Body.String(); !strings.Contains(body, sentinel.Error()) {
			t.Errorf("body = %q, want it to contain %q", body, sentinel.Error())
		}
	})

	t.Run("custom error handler", func(t *testing.T) {
		var gotErr error
		ml, err := NewMultiRateLimiter(dims, withClock(clock.now),
			WithMultiLimitCounter(&failingBatchCounter{localCounter: inner, err: sentinel}),
			WithMultiErrorHandler(func(w http.ResponseWriter, r *http.Request, err error) {
				gotErr = err
				http.Error(w, "backend error", http.StatusInternalServerError)
			}))
		if err != nil {
			t.Fatal(err)
		}
		handler := ml.Handler(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {}))

		recorder := httptest.NewRecorder()
		handler.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))
		if !errors.Is(gotErr, sentinel) {
			t.Errorf("error handler got %v, want %v", gotErr, sentinel)
		}
		if recorder.Code != http.StatusInternalServerError {
			t.Errorf("status = %d, want %d", recorder.Code, http.StatusInternalServerError)
		}
	})

	// Nothing was consumed from any dimension while the backend failed.
	window := clock.now().Truncate(time.Minute)
	for _, key := range []string{"acme", "*"} {
		curr, _, err := inner.Get(key, window, window.Add(-time.Minute))
		if err != nil {
			t.Fatal(err)
		}
		if curr != 0 {
			t.Errorf("counter %q = %d, want 0 (failed checks consume nothing)", key, curr)
		}
	}
}

// TestMultiDimensionalMergedDimensions verifies that dimensions resolving to
// the same counter key and window are charged once per request, while every
// one of their limits still applies.
func TestMultiDimensionalMergedDimensions(t *testing.T) {
	clock := newFakeClock(time.Unix(1700000000, 0).UTC().Truncate(time.Minute))
	spy := &spyBatchCounter{localCounter: NewLocalLimitCounter(time.Minute)}

	ml, err := NewMultiRateLimiter([]Dimension{
		{Name: "loose", Limit: 10, WindowLength: time.Minute, KeyFunc: Key("shared")},
		{Name: "strict", Limit: 3, WindowLength: time.Minute, KeyFunc: Key("shared")},
	}, withClock(clock.now), WithMultiLimitCounter(spy))
	if err != nil {
		t.Fatal(err)
	}
	handler := ml.Handler(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {}))

	for i := 0; i < 4; i++ {
		recorder := httptest.NewRecorder()
		handler.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))
		if i < 3 && recorder.Code != 200 {
			t.Fatalf("request %d: status = %d, want 200", i, recorder.Code)
		}
		if i == 3 {
			if recorder.Code != 429 {
				t.Fatalf("request %d: status = %d, want 429", i, recorder.Code)
			}
			// The first violated constraint in configured order is reported:
			// "loose" (10) is not exceeded, "strict" (3) is.
			if body := recorder.Body.String(); !strings.Contains(body, `"strict"`) {
				t.Errorf("429 body = %q, want it to name the strict dimension", body)
			}
			if got := recorder.Header().Get("X-RateLimit-Limit"); got != "3" {
				t.Errorf("X-RateLimit-Limit = %q, want 3 (strict)", got)
			}
		}
	}

	// Each request produced a single merged batch item, charged once — not
	// one item per dimension.
	if got := spy.batchCount(); got != 4 {
		t.Fatalf("CheckAndIncrement called %d times, want 4", got)
	}
	for i, items := range spy.items {
		if len(items) != 1 {
			t.Fatalf("batch %d: got %d items, want 1 merged item", i, len(items))
		}
		item := items[0]
		if item.Key != "shared" || item.Increment != 1 || item.Limit != 3 {
			t.Errorf("batch %d: item = %+v, want Key=shared Increment=1 Limit=3 (min of merged limits)", i, item)
		}
	}

	// The shared bucket holds 3, not 6.
	window := clock.now().Truncate(time.Minute)
	curr, _, err := spy.Get("shared", window, window.Add(-time.Minute))
	if err != nil {
		t.Fatal(err)
	}
	if curr != 3 {
		t.Errorf("shared counter = %d, want 3 (merged dimensions charged once)", curr)
	}
}

// TestMultiDimensionalPerDimensionWindows verifies that each dimension keeps
// its own limit and window, tracked independently even when they share a key.
func TestMultiDimensionalPerDimensionWindows(t *testing.T) {
	start := time.Unix(1700000000, 0).UTC().Truncate(time.Hour)
	clock := newFakeClock(start)

	ml, err := NewMultiRateLimiter([]Dimension{
		{Name: "per-minute", Limit: 10, WindowLength: time.Minute, KeyFunc: Key("*")},
		{Name: "per-hour", Limit: 3, WindowLength: time.Hour, KeyFunc: Key("*")},
	}, withClock(clock.now))
	if err != nil {
		t.Fatal(err)
	}
	handler := ml.Handler(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {}))

	do := func() *httptest.ResponseRecorder {
		recorder := httptest.NewRecorder()
		handler.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))
		return recorder
	}

	// Three requests fit both dimensions.
	for i := 0; i < 3; i++ {
		if rec := do(); rec.Code != 200 {
			t.Fatalf("request %d: status = %d, want 200", i, rec.Code)
		}
	}

	// 90s later the per-minute dimension has decayed (rate 3*0.5 = 1.5 -> 2),
	// but the per-hour dimension is still full (rate ~= 3).
	clock.advance(90 * time.Second)
	rec := do()
	if rec.Code != 429 {
		t.Fatalf("request 4: status = %d, want 429", rec.Code)
	}
	if body := rec.Body.String(); !strings.Contains(body, `"per-hour"`) {
		t.Errorf("429 body = %q, want it to name the per-hour dimension", body)
	}
	if got := rec.Header().Get("Retry-After"); got != "3510" {
		t.Errorf("Retry-After = %q, want 3510 (per-hour window reset)", got)
	}

	// The rejected request consumed nothing from either series: the current
	// per-minute window is still empty, the per-hour window still holds 3.
	minuteWindow := clock.now().Truncate(time.Minute)
	curr, _, err := ml.Counter().Get("*", minuteWindow, minuteWindow.Add(-time.Minute))
	if err != nil {
		t.Fatal(err)
	}
	if curr != 0 {
		t.Errorf("per-minute counter = %d, want 0", curr)
	}
	hourWindow := clock.now().Truncate(time.Hour)
	curr, _, err = ml.Counter().Get("*", hourWindow, hourWindow.Add(-time.Hour))
	if err != nil {
		t.Fatal(err)
	}
	if curr != 3 {
		t.Errorf("per-hour counter = %d, want 3", curr)
	}
}

// TestMultiDimensionalWeightedIncrement verifies the request weight set with
// WithIncrement is consumed from every dimension.
func TestMultiDimensionalWeightedIncrement(t *testing.T) {
	clock := newFakeClock(time.Unix(1700000000, 0).UTC().Truncate(time.Minute))

	ml, err := NewMultiRateLimiter([]Dimension{
		{Name: "tenant", Limit: 10, WindowLength: time.Minute, KeyFunc: Key("acme")},
		{Name: "global", Limit: 50, WindowLength: time.Minute, KeyFunc: Key("*")},
	}, withClock(clock.now))
	if err != nil {
		t.Fatal(err)
	}

	req := httptest.NewRequest("GET", "/", nil)
	req = req.WithContext(WithIncrement(req.Context(), 4))
	recorder := httptest.NewRecorder()
	if ml.OnLimit(recorder, req) {
		t.Fatal("request with weight 4 limited, want admitted")
	}

	// Success headers report the most restrictive dimension (tenant).
	if got := recorder.Header().Get("X-RateLimit-Limit"); got != "10" {
		t.Errorf("X-RateLimit-Limit = %q, want 10 (tenant)", got)
	}
	if got := recorder.Header().Get("X-RateLimit-Remaining"); got != "6" {
		t.Errorf("X-RateLimit-Remaining = %q, want 6", got)
	}
	if got := recorder.Header().Get("X-RateLimit-Increment"); got != "4" {
		t.Errorf("X-RateLimit-Increment = %q, want 4", got)
	}

	window := clock.now().Truncate(time.Minute)
	for key, want := range map[string]int{"acme": 4, "*": 4} {
		curr, _, err := ml.Counter().Get(key, window, window.Add(-time.Minute))
		if err != nil {
			t.Fatal(err)
		}
		if curr != want {
			t.Errorf("counter %q = %d, want %d", key, curr, want)
		}
	}
}

// TestMultiDimensionalRejectionContext verifies a custom limit handler can
// read the rejecting dimension from the request context.
func TestMultiDimensionalRejectionContext(t *testing.T) {
	clock := newFakeClock(time.Unix(1700000000, 0).UTC().Truncate(time.Minute))

	ml, err := NewMultiRateLimiter([]Dimension{
		{Name: "tenant", Limit: 1, WindowLength: time.Minute, KeyFunc: Key("acme")},
	}, withClock(clock.now), WithMultiLimitHandler(func(w http.ResponseWriter, r *http.Request) {
		rejection, ok := DimensionRejectionFrom(r.Context())
		if !ok {
			http.Error(w, "missing rejection in context", http.StatusInternalServerError)
			return
		}
		w.WriteHeader(http.StatusTooManyRequests)
		fmt.Fprintf(w, "%s: %d/%d left, retry in %ds",
			rejection.Dimension, rejection.Remaining, rejection.Limit, int(rejection.RetryAfter.Seconds()))
	}))
	if err != nil {
		t.Fatal(err)
	}
	handler := ml.Handler(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {}))

	for i, want := range []int{200, 429} {
		recorder := httptest.NewRecorder()
		handler.ServeHTTP(recorder, httptest.NewRequest("GET", "/", nil))
		if recorder.Code != want {
			t.Fatalf("request %d: status = %d, want %d", i, recorder.Code, want)
		}
		if want == 429 {
			if body := recorder.Body.String(); body != "tenant: 0/1 left, retry in 60s" {
				t.Errorf("429 body = %q, want %q", body, "tenant: 0/1 left, retry in 60s")
			}
		}
	}
}

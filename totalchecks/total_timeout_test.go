package totalchecks

import (
	"context"
	"errors"
	"fmt"
	"io"
	"net/http"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	resty "resty.dev/v3"
)

// roundTripFunc lets a test plug a controllable transport into Resty without
// opening a socket.
type roundTripFunc func(*http.Request) (*http.Response, error)

func (f roundTripFunc) RoundTrip(r *http.Request) (*http.Response, error) { return f(r) }

func newTestClient(rt roundTripFunc) *resty.Client {
	return resty.New().SetTransport(rt)
}

func newResponse(req *http.Request, status int, header http.Header, body io.ReadCloser) *http.Response {
	if header == nil {
		header = make(http.Header)
	}
	return &http.Response{
		StatusCode: status,
		Status:     fmt.Sprintf("%d %s", status, http.StatusText(status)),
		Header:     header,
		Body:       body,
		Request:    req,
	}
}

// blockingBody blocks in Read until the request context is canceled, then
// returns the context error. It records how often it was closed.
type blockingBody struct {
	ctx     context.Context
	started chan struct{}
	once    sync.Once
	closed  atomic.Int32
}

func (b *blockingBody) Read([]byte) (int, error) {
	b.once.Do(func() {
		if b.started != nil {
			close(b.started)
		}
	})
	<-b.ctx.Done()
	return 0, b.ctx.Err()
}

func (b *blockingBody) Close() error { b.closed.Add(1); return nil }

// stringBody is a simple counted in-memory response body.
type stringBody struct {
	r      io.Reader
	closed atomic.Int32
}

func newStringBody(s string) *stringBody {
	return &stringBody{r: strings.NewReader(s)}
}

func (b *stringBody) Read(p []byte) (int, error) { return b.r.Read(p) }
func (b *stringBody) Close() error               { b.closed.Add(1); return nil }

// gatedBody lets a test release a body read at a controlled moment. Until
// released, Read blocks; afterward it serves the payload.
type gatedBody struct {
	ctx     context.Context
	started chan struct{}
	release chan struct{}
	payload string
	off     int
	closed  atomic.Int32
	once    sync.Once
}

func (b *gatedBody) Read(p []byte) (int, error) {
	b.once.Do(func() {
		if b.started != nil {
			close(b.started)
		}
	})
	select {
	case <-b.ctx.Done():
		return 0, b.ctx.Err()
	default:
	}
	if b.off >= len(b.payload) {
		return 0, io.EOF
	}
	if b.release == nil {
		return 0, io.EOF
	}
	select {
	case <-b.release:
	case <-b.ctx.Done():
		return 0, b.ctx.Err()
	}
	n := copy(p, b.payload[b.off:])
	b.off += n
	return n, nil
}

func (b *gatedBody) Close() error { b.closed.Add(1); return nil }

// TestSingleAttemptTimeoutThenRetrySucceeds: total budget 250ms, per-attempt
// 40ms. The first attempt blocks until its per-attempt timeout; because the
// total budget still has time, the existing retry policy runs and the second
// attempt succeeds.
func TestSingleAttemptTimeoutThenRetrySucceeds(t *testing.T) {
	var calls atomic.Int32
	var firstBody *blockingBody
	var secondBody *stringBody

	client := newTestClient(roundTripFunc(func(r *http.Request) (*http.Response, error) {
		n := calls.Add(1)
		if n == 1 {
			firstBody = &blockingBody{ctx: r.Context()}
			return newResponse(r, 503, nil, firstBody), nil
		}
		secondBody = newStringBody(`{"ok":true}`)
		h := make(http.Header)
		h.Set("Content-Type", "application/json")
		return newResponse(r, 200, h, secondBody), nil
	})).
		SetTotalTimeout(250 * time.Millisecond).
		SetTimeout(40 * time.Millisecond).
		SetRetryCount(1).
		SetRetryDelayStrategy(resty.RetryConstantDelayStrategy(5 * time.Millisecond)).
		SetRetryDefaultConditions(false).
		AddRetryConditions(resty.RetryConditionStatus5XX)
	defer client.Close()

	var result struct {
		OK bool `json:"ok"`
	}
	start := time.Now()
	res, err := client.R().SetResult(&result).Get("http://fixture.invalid/retry")
	elapsed := time.Since(start)

	if err != nil {
		t.Fatalf("expected success after retry, got err=%v", err)
	}
	if res.StatusCode() != 200 || !result.OK {
		t.Fatalf("status=%d result=%+v", res.StatusCode(), result)
	}
	if got := calls.Load(); got != 2 {
		t.Fatalf("calls=%d, want 2", got)
	}
	if res.Request.Attempt != 2 {
		t.Fatalf("attempts=%d, want 2", res.Request.Attempt)
	}
	if elapsed < 40*time.Millisecond {
		t.Fatalf("elapsed=%v, first attempt should have hit the 40ms per-attempt timeout", elapsed)
	}
	if elapsed > 250*time.Millisecond {
		t.Fatalf("elapsed=%v exceeded the 250ms total budget", elapsed)
	}
	if firstBody.closed.Load() != 1 || secondBody.closed.Load() != 1 {
		t.Fatalf("closes first=%d second=%d", firstBody.closed.Load(), secondBody.closed.Load())
	}
	t.Logf("PASS first attempt timed out, retry succeeded within budget (elapsed=%v)", elapsed)
}

// TestTotalBudgetExpiresDuringBackoff: the first attempt fails immediately and
// a Retry-After/backoff longer than the remaining budget must not grant
// another attempt. The returned error must match context.DeadlineExceeded.
func TestTotalBudgetExpiresDuringBackoff(t *testing.T) {
	var calls atomic.Int32

	client := newTestClient(roundTripFunc(func(r *http.Request) (*http.Response, error) {
		calls.Add(1)
		h := make(http.Header)
		h.Set("Retry-After", "1")
		return newResponse(r, 503, h, newStringBody("busy")), nil
	})).
		SetTotalTimeout(60 * time.Millisecond).
		SetRetryCount(1).
		SetRetryDefaultConditions(false).
		AddRetryConditions(resty.RetryConditionStatus5XX)
	defer client.Close()

	start := time.Now()
	_, err := client.R().Get("http://fixture.invalid/backoff")
	elapsed := time.Since(start)

	if !errors.Is(err, context.DeadlineExceeded) {
		t.Fatalf("err=%v, want context.DeadlineExceeded", err)
	}
	if got := calls.Load(); got != 1 {
		t.Fatalf("calls=%d, want 1 (budget must expire before a second attempt)", got)
	}
	if elapsed >= time.Second {
		t.Fatalf("elapsed=%v, must not sleep the full Retry-After", elapsed)
	}
	t.Logf("PASS total budget expired during backoff without a second attempt (elapsed=%v)", elapsed)
}

// TestNoBudgetPreservesLegacyBehavior: with TotalTimeout zero, a per-attempt
// timeout still applies and an earlier caller deadline wins.
func TestNoBudgetPreservesLegacyBehavior(t *testing.T) {
	var calls atomic.Int32

	client := newTestClient(roundTripFunc(func(r *http.Request) (*http.Response, error) {
		calls.Add(1)
		<-r.Context().Done()
		return nil, r.Context().Err()
	})).SetTimeout(20 * time.Millisecond)
	defer client.Close()

	_, err := client.R().Get("http://fixture.invalid/legacy")
	if !errors.Is(err, context.DeadlineExceeded) {
		t.Fatalf("err=%v, want context.DeadlineExceeded", err)
	}
	if calls.Load() != 1 {
		t.Fatalf("calls=%d", calls.Load())
	}

	// An earlier caller deadline must still take precedence.
	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Millisecond)
	defer cancel()
	client2 := newTestClient(roundTripFunc(func(r *http.Request) (*http.Response, error) {
		<-r.Context().Done()
		return nil, r.Context().Err()
	})).SetTotalTimeout(100 * time.Millisecond)
	defer client2.Close()
	_, err = client2.R().SetContext(ctx).Get("http://fixture.invalid/caller")
	if !errors.Is(err, context.DeadlineExceeded) {
		t.Fatalf("caller-deadline err=%v, want context.DeadlineExceeded", err)
	}
	t.Log("PASS zero total budget preserved legacy behavior; caller deadline wins")
}

// TestParentCancelWinsOverTotalBudget: a caller cancellation must surface as
// context.Canceled even when a total budget is configured.
func TestParentCancelWinsOverTotalBudget(t *testing.T) {
	var calls atomic.Int32

	client := newTestClient(roundTripFunc(func(r *http.Request) (*http.Response, error) {
		calls.Add(1)
		<-r.Context().Done()
		return nil, r.Context().Err()
	})).SetTotalTimeout(2 * time.Second)
	defer client.Close()

	ctx, cancel := context.WithCancel(context.Background())
	go func() {
		time.Sleep(20 * time.Millisecond)
		cancel()
	}()

	_, err := client.R().SetContext(ctx).Get("http://fixture.invalid/cancel")
	if !errors.Is(err, context.Canceled) {
		t.Fatalf("err=%v, want context.Canceled", err)
	}
	if calls.Load() != 1 {
		t.Fatalf("calls=%d, want 1", calls.Load())
	}
	t.Log("PASS parent cancellation surfaced as context.Canceled")
}

// TestDoNotParseBodyOutlivesExecute: the returned body is readable after
// Execute returns; EOF releases the budget. A blocked read after the budget
// expires follows the request context.
func TestDoNotParseBodyOutlivesExecute(t *testing.T) {
	release := make(chan struct{})
	var body *gatedBody
	var transportCtx context.Context

	client := newTestClient(roundTripFunc(func(r *http.Request) (*http.Response, error) {
		transportCtx = r.Context()
		body = &gatedBody{ctx: r.Context(), release: release, payload: "hello-world"}
		return newResponse(r, 200, nil, body), nil
	})).SetTotalTimeout(150 * time.Millisecond)
	defer client.Close()

	res, rerr := client.R().SetResponseDoNotParse(true).Get("http://fixture.invalid/stream")
	if rerr != nil {
		t.Fatalf("Execute err=%v", rerr)
	}
	if transportCtx.Err() != nil {
		t.Fatalf("budget released before caller read the body: %v", transportCtx.Err())
	}

	// The caller reads the body while its budget is still alive. Release the
	// gated read shortly after it starts blocking; Execute's success must not
	// have ended the budget.
	go func() {
		time.Sleep(30 * time.Millisecond)
		close(release)
	}()
	got, err := io.ReadAll(res.Body)
	if err != nil {
		t.Fatalf("read while budget alive: err=%v", err)
	}
	if string(got) != "hello-world" {
		t.Fatalf("got=%q", got)
	}
	// io.ReadAll hits EOF, which releases the budget. Resty does not close a
	// do-not-parse body itself; the caller still owns Close.
	if !errors.Is(transportCtx.Err(), context.Canceled) {
		t.Fatalf("EOF did not release budget, ctx err=%v", transportCtx.Err())
	}
	if err := res.Body.Close(); err != nil {
		t.Fatalf("close err=%v", err)
	}
	if body.closed.Load() != 1 {
		t.Fatalf("body closes=%d, want 1", body.closed.Load())
	}
	t.Log("PASS do-not-parse body readable after Execute; EOF released the budget")
}

// TestDoNotParseBlockedReadFollowsBudget: a body read that is still blocked
// when the total budget expires must return the context deadline error.
func TestDoNotParseBlockedReadFollowsBudget(t *testing.T) {
	var transportCtx context.Context

	client := newTestClient(roundTripFunc(func(r *http.Request) (*http.Response, error) {
		transportCtx = r.Context()
		return newResponse(r, 200, nil, &blockingBody{ctx: r.Context()}), nil
	})).SetTotalTimeout(60 * time.Millisecond)
	defer client.Close()

	res, err := client.R().SetResponseDoNotParse(true).Get("http://fixture.invalid/blocked-read")
	if err != nil {
		t.Fatalf("Execute err=%v", err)
	}

	// The body read blocks until the budget expires, then returns the
	// context deadline error.
	readDone := make(chan error, 1)
	go func() {
		_, rerr := res.Body.Read(make([]byte, 8))
		readDone <- rerr
	}()
	select {
	case rerr := <-readDone:
		if !errors.Is(rerr, context.DeadlineExceeded) {
			t.Fatalf("read err=%v, want context.DeadlineExceeded", rerr)
		}
	case <-time.After(5 * time.Second):
		t.Fatal("blocked read did not follow the total budget")
	}
	if err := res.Body.Close(); err != nil {
		t.Fatalf("close err=%v", err)
	}
	if transportCtx.Err() == nil {
		t.Fatal("budget context should be released after expiry")
	}
	t.Log("PASS a blocked post-Execute read followed the total budget")
}

// TestEarlyCloseReleasesBudget: closing a do-not-parse body early releases the
// budget; the parent context remains usable for other requests.
func TestEarlyCloseReleasesBudget(t *testing.T) {
	var firstCtx context.Context
	client := newTestClient(roundTripFunc(func(r *http.Request) (*http.Response, error) {
		firstCtx = r.Context()
		return newResponse(r, 200, nil, newStringBody("abcdef")), nil
	})).SetTotalTimeout(2 * time.Second)
	defer client.Close()

	parent, cancel := context.WithCancel(context.Background())
	defer cancel()

	res, err := client.R().SetContext(parent).SetResponseDoNotParse(true).Get("http://fixture.invalid/early-close")
	if err != nil {
		t.Fatalf("Execute err=%v", err)
	}
	if err := res.Body.Close(); err != nil {
		t.Fatalf("close err=%v", err)
	}
	if !errors.Is(firstCtx.Err(), context.Canceled) {
		t.Fatalf("early Close did not release the budget context: %v", firstCtx.Err())
	}

	// The parent context is untouched by the budget release, so a sibling
	// request can still run under it.
	c2 := newTestClient(roundTripFunc(func(r *http.Request) (*http.Response, error) {
		return newResponse(r, 200, nil, newStringBody("x")), nil
	})).SetTotalTimeout(time.Second)
	defer c2.Close()
	if _, err := c2.R().SetContext(parent).SetResponseDoNotParse(true).Get("http://fixture.invalid/sibling"); err != nil {
		t.Fatalf("sibling request err=%v", err)
	}
	if parent.Err() != nil {
		t.Fatalf("parent context canceled by child budget release: %v", parent.Err())
	}
	t.Log("PASS early Close released the budget and left the parent context intact")
}

// TestCloneCopiesConfigButNotRunningDeadline: a clone keeps TotalTimeout but
// gets its own deadline/canceler, so two requests do not share cancellation.
func TestCloneCopiesConfigButNotRunningDeadline(t *testing.T) {
	client := newTestClient(roundTripFunc(func(r *http.Request) (*http.Response, error) {
		return newResponse(r, 200, nil, newStringBody(r.URL.Path)), nil
	})).SetTotalTimeout(3 * time.Second)
	defer client.Close()

	base := client.R().SetResponseDoNotParse(true)
	if base.TotalTimeout != 3*time.Second {
		t.Fatalf("client total budget not inherited: %v", base.TotalTimeout)
	}

	clone := base.Clone(context.Background())
	if clone.TotalTimeout != base.TotalTimeout {
		t.Fatalf("clone total=%v, base=%v", clone.TotalTimeout, base.TotalTimeout)
	}

	// Run two clones concurrently, each with its own short total budget. Their
	// deadlines and cancelers are independent, so one expiring must not abort
	// the other.
	var wg sync.WaitGroup
	errs := make([]error, 2)
	bodies := make([]string, 2)
	for i := 0; i < 2; i++ {
		wg.Add(1)
		go func(i int) {
			defer wg.Done()
			req := clone.Clone(context.Background()).SetTotalTimeout(150 * time.Millisecond)
			res, err := req.SetResponseDoNotParse(true).Get("http://fixture.invalid/clone")
			if err != nil {
				errs[i] = err
				return
			}
			data, rerr := io.ReadAll(res.Body)
			if rerr != nil {
				errs[i] = rerr
				return
			}
			bodies[i] = string(data)
		}(i)
	}
	wg.Wait()
	for i := range errs {
		if errs[i] != nil {
			t.Fatalf("clone %d err=%v", i, errs[i])
		}
		if bodies[i] != "/clone" {
			t.Fatalf("clone %d body=%q", i, bodies[i])
		}
	}
	t.Log("PASS clone copied TotalTimeout and two clones ran independently")
}

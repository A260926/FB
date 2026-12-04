// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: © 2015 LabStack LLC and Echo contributors

package echo

import (
	"context"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/stretchr/testify/assert"
	"github.com/stretchr/testify/require"
)

// pageTestRenderer is a Renderer whose templates are plain functions. It also
// records how often and how concurrently it is invoked, so tests can prove all
// rendering happens on the request's main execution path.
type pageTestRenderer struct {
	mu        sync.Mutex
	templates map[string]func(io.Writer, any) error
	calls     map[string]int
	active    int
	peak      int
}

func newPageTestRenderer() *pageTestRenderer {
	return &pageTestRenderer{
		templates: make(map[string]func(io.Writer, any) error),
		calls:     make(map[string]int),
	}
}

func (r *pageTestRenderer) add(name string, body string) {
	r.templates[name] = func(w io.Writer, _ any) error {
		_, err := io.WriteString(w, body)
		return err
	}
}

func (r *pageTestRenderer) addFunc(name string, fn func(io.Writer, any) error) {
	r.templates[name] = fn
}

func (r *pageTestRenderer) Render(_ *Context, w io.Writer, name string, data any) error {
	r.mu.Lock()
	r.calls[name]++
	r.active++
	if r.active > r.peak {
		r.peak = r.active
	}
	fn := r.templates[name]
	r.mu.Unlock()

	var err error
	if fn != nil {
		err = fn(w, data)
	}

	r.mu.Lock()
	r.active--
	r.mu.Unlock()
	return err
}

func (r *pageTestRenderer) callCount(name string) int {
	r.mu.Lock()
	defer r.mu.Unlock()
	return r.calls[name]
}

func (r *pageTestRenderer) totalCalls() int {
	r.mu.Lock()
	defer r.mu.Unlock()
	total := 0
	for _, n := range r.calls {
		total += n
	}
	return total
}

// flushRecorder wraps an http.ResponseWriter and records every flush. It can
// fail Writes or Flushes to simulate a broken connection. It also keeps a
// lock-protected copy of the written body so tests can inspect it while the
// serving goroutine is still writing (the inner recorder is not concurrency
// safe on its own).
type flushRecorder struct {
	http.ResponseWriter
	mu             sync.Mutex
	body           strings.Builder
	writes         int
	flushCount     int
	writeErr       error
	flushErr       error
	failWriteAfter int // when > 0, writes after the first N successful ones fail
	failFlushAfter int // when > 0, flushes after the first N successful ones fail
	onFirstFlush   func()
	flushedOnce    chan struct{}
	onceClosed     bool
}

func newFlushRecorder(inner http.ResponseWriter) *flushRecorder {
	return &flushRecorder{
		ResponseWriter: inner,
		flushedOnce:    make(chan struct{}),
	}
}

func (w *flushRecorder) Write(b []byte) (int, error) {
	w.mu.Lock()
	w.writes++
	// When failWriteAfter is set, only writes past that count fail; otherwise a
	// non-nil writeErr fails every write.
	fail := (w.failWriteAfter > 0 && w.writes > w.failWriteAfter) ||
		(w.failWriteAfter == 0 && w.writeErr != nil)
	err := w.writeErr
	if !fail {
		w.body.Write(b)
	}
	w.mu.Unlock()
	if fail {
		if err == nil {
			err = errTestConnectionBroken
		}
		return 0, err
	}
	return w.ResponseWriter.Write(b)
}

// snapshot returns a copy of everything written so far and is safe to call
// while the serving goroutine is still streaming.
func (w *flushRecorder) snapshot() string {
	w.mu.Lock()
	defer w.mu.Unlock()
	return w.body.String()
}

// Flush keeps the plain http.Flusher contract; ResponseController prefers
// FlushError when both exist.
func (w *flushRecorder) Flush() {
	_ = w.FlushError()
}

func (w *flushRecorder) FlushError() error {
	w.mu.Lock()
	w.flushCount++
	first := w.flushCount == 1
	// When failFlushAfter is set, only flushes past that count fail; otherwise
	// a non-nil flushErr fails every flush.
	fail := (w.failFlushAfter > 0 && w.flushCount > w.failFlushAfter) ||
		(w.failFlushAfter == 0 && w.flushErr != nil)
	err := w.flushErr
	hook := w.onFirstFlush
	w.mu.Unlock()

	if fail {
		return err
	}
	if f, ok := w.ResponseWriter.(interface{ FlushError() error }); ok {
		if err := f.FlushError(); err != nil {
			return err
		}
	} else if f, ok := w.ResponseWriter.(http.Flusher); ok {
		f.Flush()
	}
	if first && hook != nil {
		hook()
	}
	if first {
		w.mu.Lock()
		if !w.onceClosed {
			w.onceClosed = true
			close(w.flushedOnce)
		}
		w.mu.Unlock()
	}
	return nil
}

func (w *flushRecorder) flushes() int {
	w.mu.Lock()
	defer w.mu.Unlock()
	return w.flushCount
}

// failingFlushWriter only supports flushing with an error.
type failingFlushWriter struct {
	header http.Header
	err    error
}

func newFailingFlushWriter(err error) *failingFlushWriter {
	return &failingFlushWriter{header: make(http.Header), err: err}
}

func (w *failingFlushWriter) Header() http.Header { return w.header }

func (w *failingFlushWriter) Write([]byte) (int, error) {
	return 0, errors.New("unexpected write")
}

func (w *failingFlushWriter) WriteHeader(int) {}

func (w *failingFlushWriter) FlushError() error { return w.err }

func newPageEcho(r Renderer) *Echo {
	e := New()
	e.Renderer = r
	return e
}

var errTestConnectionBroken = errors.New("test connection broken")

func newPageRequest(method string) (*http.Request, context.CancelFunc) {
	ctx, cancel := context.WithCancel(context.Background())
	req := httptest.NewRequest(method, "/page", nil).WithContext(ctx)
	return req, cancel
}

func TestRenderPage_InvalidConfig_ReturnsBeforeAnyExecution(t *testing.T) {
	r := newPageTestRenderer()
	r.add("shell", "shell")
	e := newPageEcho(r)

	boom := errors.New("renderer must not be called")
	r.addFunc("boom", func(io.Writer, any) error { panic(boom) })

	valid := func() PageRenderOptions {
		return PageRenderOptions{
			Status:            http.StatusOK,
			ShellTemplate:     "shell",
			Fragments:         []PageFragment{{Template: "boom", Prepare: func(context.Context) (any, error) { return nil, nil }}},
			ConcurrencyWindow: 1,
			MaxFragmentBytes:  1024,
		}
	}

	cases := []struct {
		name   string
		mutate func(*PageRenderOptions)
	}{
		{"zero window", func(o *PageRenderOptions) { o.ConcurrencyWindow = 0 }},
		{"negative window", func(o *PageRenderOptions) { o.ConcurrencyWindow = -2 }},
		{"zero byte limit", func(o *PageRenderOptions) { o.MaxFragmentBytes = 0 }},
		{"negative byte limit", func(o *PageRenderOptions) { o.MaxFragmentBytes = -1 }},
		{"nil prepare", func(o *PageRenderOptions) { o.Fragments[0].Prepare = nil }},
	}
	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			rec := httptest.NewRecorder()
			req := httptest.NewRequest(http.MethodGet, "/page", nil)
			c := e.NewContext(req, rec)

			opts := valid()
			tc.mutate(&opts)
			err := c.RenderPage(opts)

			assert.ErrorIs(t, err, ErrPageRenderInvalidConfig)
			assert.False(t, c.Response().(*Response).Committed, "no status may be written")
			assert.Equal(t, "", rec.Body.String(), "no body may be written")
			assert.False(t, rec.Flushed)
			assert.Equal(t, 0, r.totalCalls(), "no template may execute")
		})
	}
}

func TestRenderPage_RendererNotRegistered(t *testing.T) {
	e := New()
	rec := httptest.NewRecorder()
	req := httptest.NewRequest(http.MethodGet, "/page", nil)
	c := e.NewContext(req, rec)

	err := c.RenderPage(PageRenderOptions{
		Status:            http.StatusOK,
		ShellTemplate:     "shell",
		ConcurrencyWindow: 1,
		MaxFragmentBytes:  16,
	})
	assert.ErrorIs(t, err, ErrRendererNotRegistered)
	assert.False(t, rec.Flushed)
}

func TestRenderPage_ZeroStatusDefaultsTo200(t *testing.T) {
	r := newPageTestRenderer()
	r.add("shell", "S")
	e := newPageEcho(r)

	rec := httptest.NewRecorder()
	c := e.NewContext(httptest.NewRequest(http.MethodGet, "/page", nil), newFlushRecorder(rec))

	require.NoError(t, c.RenderPage(PageRenderOptions{
		Status:            0, // zero means "use the net/http implicit 200 OK"
		ShellTemplate:     "shell",
		Fragments:         nil,
		ConcurrencyWindow: 1,
		MaxFragmentBytes:  16,
	}))
	assert.Equal(t, http.StatusOK, rec.Code)
	assert.Equal(t, "S", rec.Body.String())
}

func TestRenderPage_ShellFlushedBeforeAnyFragmentCompletes(t *testing.T) {
	r := newPageTestRenderer()
	r.add("shell", "<shell>")
	r.add("frag", "<frag>")
	e := newPageEcho(r)

	rec := httptest.NewRecorder()
	fr := newFlushRecorder(rec)
	req := httptest.NewRequest(http.MethodGet, "/page", nil)
	c := e.NewContext(req, fr)

	fr.onFirstFlush = func() {} // hook slot; flush itself closes flushedOnce
	started := make(chan struct{}, 1)
	err := c.RenderPage(PageRenderOptions{
		Status:        http.StatusOK,
		ShellTemplate: "shell",
		Fragments: []PageFragment{{
			Template: "frag",
			Prepare: func(ctx context.Context) (any, error) {
				select {
				case started <- struct{}{}:
				default:
				}
				// The fragment cannot finish until the shell flush has reached
				// the client, proving the first paint does not wait for it.
				select {
				case <-fr.flushedOnce:
				case <-ctx.Done():
					return nil, ctx.Err()
				}
				return "data", nil
			},
		}},
		ConcurrencyWindow: 1,
		MaxFragmentBytes:  1024,
	})

	require.NoError(t, err)
	select {
	case <-started:
	default:
		t.Fatal("fragment preparation never started")
	}
	assert.Equal(t, "<shell><frag>", rec.Body.String())
	assert.GreaterOrEqual(t, fr.flushes(), 2, "shell and fragment each flush")
}

func TestRenderPage_FragmentsSentInOrder_EachFlushed(t *testing.T) {
	r := newPageTestRenderer()
	r.add("shell", "S|")
	r.add("f1", "1|")
	r.add("f2", "2|")
	r.add("f3", "3|")
	e := newPageEcho(r)

	rec := httptest.NewRecorder()
	fr := newFlushRecorder(rec)
	req, cancel := newPageRequest(http.MethodGet)
	defer cancel()
	c := e.NewContext(req, fr)

	// Later fragments finish before the first one.
	releaseFirst := make(chan struct{})
	secondDone := make(chan struct{}, 2)
	prepare := func(name string, block bool) func(context.Context) (any, error) {
		return func(ctx context.Context) (any, error) {
			if block {
				select {
				case <-releaseFirst:
				case <-ctx.Done():
					return nil, ctx.Err()
				}
			} else {
				secondDone <- struct{}{}
			}
			return name, nil
		}
	}

	done := make(chan error, 1)
	go func() {
		done <- c.RenderPage(PageRenderOptions{
			Status:        http.StatusAccepted,
			ShellTemplate: "shell",
			Fragments: []PageFragment{
				{Template: "f1", Prepare: prepare("f1", true)},
				{Template: "f2", Prepare: prepare("f2", false)},
				{Template: "f3", Prepare: prepare("f3", false)},
			},
			ConcurrencyWindow: 3,
			MaxFragmentBytes:  1024,
		})
	}()

	// Both later fragments must finish before fragment 1 is released.
	for range 2 {
		select {
		case <-secondDone:
		case <-time.After(2 * time.Second):
			t.Fatal("later fragments did not finish in time")
		}
	}
	// Only the shell may be on the wire while fragment 1 is pending.
	assert.Equal(t, "S|", fr.snapshot())
	close(releaseFirst)

	select {
	case err := <-done:
		require.NoError(t, err)
	case <-time.After(2 * time.Second):
		t.Fatal("RenderPage did not finish")
	}

	assert.Equal(t, "S|1|2|3|", rec.Body.String(), "HTML order must follow declaration, not completion")
	assert.Equal(t, http.StatusAccepted, rec.Code)
	// Shell flush plus one flush per fragment.
	assert.Equal(t, 4, fr.flushes())
	assert.Equal(t, 1, r.callCount("f1"))
	assert.Equal(t, 1, r.callCount("f2"))
	assert.Equal(t, 1, r.callCount("f3"))
}

func TestRenderPage_ConcurrencyWindowCoversStartedNotSent(t *testing.T) {
	r := newPageTestRenderer()
	r.add("shell", "S")
	r.add("f1", "1")
	r.add("f2", "2")
	r.add("f3", "3")
	e := newPageEcho(r)

	rec := httptest.NewRecorder()
	req, cancel := newPageRequest(http.MethodGet)
	defer cancel()
	c := e.NewContext(req, newFlushRecorder(rec))

	firstStarted := make(chan struct{})
	secondStarted := make(chan struct{})
	thirdStarted := make(chan struct{}, 1)
	releaseFirst := make(chan struct{})

	opts := PageRenderOptions{
		Status:        http.StatusOK,
		ShellTemplate: "shell",
		Fragments: []PageFragment{
			{
				Template: "f1",
				Prepare: func(ctx context.Context) (any, error) {
					close(firstStarted)
					select {
					case <-releaseFirst:
					case <-ctx.Done():
						return nil, ctx.Err()
					}
					return nil, nil
				},
			},
			{
				Template: "f2",
				Prepare: func(context.Context) (any, error) {
					close(secondStarted)
					return nil, nil
				},
			},
			{
				Template: "f3",
				Prepare: func(context.Context) (any, error) {
					thirdStarted <- struct{}{}
					return nil, nil
				},
			},
		},
		ConcurrencyWindow: 2,
		MaxFragmentBytes:  1024,
	}

	done := make(chan error, 1)
	go func() { done <- c.RenderPage(opts) }()

	select {
	case <-firstStarted:
	case <-time.After(2 * time.Second):
		t.Fatal("fragment 1 never started")
	}
	select {
	case <-secondStarted:
	case <-time.After(2 * time.Second):
		t.Fatal("fragment 2 never started")
	}

	// Window is 2: fragment 1 is still waiting and fragment 2 is already done.
	// Fragment 3 must not have started even though a free CPU "slot" exists.
	select {
	case <-thirdStarted:
		t.Fatal("fragment 3 started while fragments 1 and 2 still occupied the window")
	case <-time.After(50 * time.Millisecond):
	}

	close(releaseFirst)
	select {
	case err := <-done:
		require.NoError(t, err)
	case <-time.After(2 * time.Second):
		t.Fatal("RenderPage did not finish")
	}
	select {
	case <-thirdStarted:
	case <-time.After(2 * time.Second):
		t.Fatal("fragment 3 never started after fragment 1 was sent")
	}
	assert.Equal(t, "S123", rec.Body.String())
}

func TestRenderPage_RendererRunsOnlyOnMainPathAndNeverConcurrently(t *testing.T) {
	r := newPageTestRenderer()
	r.add("shell", "S")
	for _, name := range []string{"f1", "f2", "f3", "f4"} {
		r.add(name, name)
	}
	e := newPageEcho(r)

	rec := httptest.NewRecorder()
	req, cancel := newPageRequest(http.MethodGet)
	defer cancel()
	c := e.NewContext(req, newFlushRecorder(rec))

	var fragments []PageFragment
	for _, name := range []string{"f1", "f2", "f3", "f4"} {
		n := name
		fragments = append(fragments, PageFragment{
			Template: n,
			Prepare:  func(context.Context) (any, error) { return n, nil },
		})
	}

	require.NoError(t, c.RenderPage(PageRenderOptions{
		Status:            http.StatusOK,
		ShellTemplate:     "shell",
		Fragments:         fragments,
		ConcurrencyWindow: 4,
		MaxFragmentBytes:  1024,
	}))

	// Shell + 4 fragments rendered, never two at the same time.
	assert.Equal(t, 5, r.totalCalls())
	assert.Equal(t, 1, r.peak, "Renderer must not be invoked concurrently")
}

func TestRenderPage_FragmentPrepareError_KeepsPriorContentAndStops(t *testing.T) {
	r := newPageTestRenderer()
	r.add("shell", "S|")
	r.add("f1", "1|")
	r.add("f2", "2|")
	prepareErr := errors.New("prepare boom")
	e := newPageEcho(r)

	errorHandlerCalls := atomic.Int32{}
	e.HTTPErrorHandler = func(*Context, error) {
		errorHandlerCalls.Add(1)
	}

	rec := httptest.NewRecorder()
	req, cancel := newPageRequest(http.MethodGet)
	defer cancel()
	c := e.NewContext(req, newFlushRecorder(rec))

	thirdStarted := make(chan struct{}, 1)
	err := c.RenderPage(PageRenderOptions{
		Status:        http.StatusOK,
		ShellTemplate: "shell",
		Fragments: []PageFragment{
			{Template: "f1", Prepare: func(context.Context) (any, error) { return nil, nil }},
			{Template: "f2", Prepare: func(context.Context) (any, error) { return nil, prepareErr }},
			{Template: "f3", Prepare: func(context.Context) (any, error) {
				thirdStarted <- struct{}{}
				return nil, nil
			}},
		},
		ConcurrencyWindow: 1,
		MaxFragmentBytes:  1024,
	})

	assert.ErrorIs(t, err, prepareErr)
	assert.Equal(t, "S|1|", rec.Body.String(), "only complete content before the failure is kept")
	assert.Equal(t, int32(0), errorHandlerCalls.Load(), "committed response must not re-enter the error handler")
	select {
	case <-thirdStarted:
		t.Fatal("fragment after the failing one must not start")
	default:
	}
}

func TestRenderPage_TemplatePartialWriteDoesNotLeak(t *testing.T) {
	r := newPageTestRenderer()
	r.add("shell", "S|")
	templateErr := errors.New("template boom")
	r.addFunc("broken", func(w io.Writer, _ any) error {
		_, _ = io.WriteString(w, "HALF-WRITTEN-")
		return templateErr
	})
	e := newPageEcho(r)

	errorHandlerCalls := atomic.Int32{}
	e.HTTPErrorHandler = func(*Context, error) { errorHandlerCalls.Add(1) }

	rec := httptest.NewRecorder()
	req, cancel := newPageRequest(http.MethodGet)
	defer cancel()
	c := e.NewContext(req, newFlushRecorder(rec))

	err := c.RenderPage(PageRenderOptions{
		Status:        http.StatusOK,
		ShellTemplate: "shell",
		Fragments: []PageFragment{{
			Template: "broken",
			Prepare:  func(context.Context) (any, error) { return nil, nil },
		}},
		ConcurrencyWindow: 1,
		MaxFragmentBytes:  1024,
	})

	assert.ErrorIs(t, err, templateErr)
	assert.Equal(t, "S|", rec.Body.String(), "half-written fragment HTML must stay in its buffer")
	assert.NotContains(t, rec.Body.String(), "HALF-WRITTEN")
	assert.Equal(t, int32(0), errorHandlerCalls.Load())
}

func TestRenderPage_FragmentExceedingByteLimitIsRejected(t *testing.T) {
	r := newPageTestRenderer()
	r.add("shell", "S|")
	r.add("big", strings.Repeat("x", 64))
	e := newPageEcho(r)

	rec := httptest.NewRecorder()
	req, cancel := newPageRequest(http.MethodGet)
	defer cancel()
	c := e.NewContext(req, newFlushRecorder(rec))

	err := c.RenderPage(PageRenderOptions{
		Status:        http.StatusOK,
		ShellTemplate: "shell",
		Fragments: []PageFragment{{
			Template: "big",
			Prepare:  func(context.Context) (any, error) { return nil, nil },
		}},
		ConcurrencyWindow: 1,
		MaxFragmentBytes:  8,
	})

	assert.ErrorIs(t, err, ErrFragmentTooLarge)
	assert.Equal(t, "S|", rec.Body.String())
}

func TestRenderPage_RendererSwallowingLimitErrorStillRejectsFragment(t *testing.T) {
	e := New()
	// A misbehaving renderer keeps writing past the limit and returns nil
	// instead of propagating the writer's error. The capped buffer must still
	// make RenderPage reject the fragment.
	e.Renderer = rendererFunc(func(_ *Context, w io.Writer, name string, _ any) error {
		switch name {
		case "shell":
			_, _ = io.WriteString(w, "S|")
		case "big":
			_, _ = io.WriteString(w, strings.Repeat("y", 32))
		}
		return nil
	})

	rec := httptest.NewRecorder()
	req, cancel := newPageRequest(http.MethodGet)
	defer cancel()
	c := e.NewContext(req, newFlushRecorder(rec))

	err := c.RenderPage(PageRenderOptions{
		Status:        http.StatusOK,
		ShellTemplate: "shell",
		Fragments: []PageFragment{{
			Template: "big",
			Prepare:  func(context.Context) (any, error) { return nil, nil },
		}},
		ConcurrencyWindow: 1,
		MaxFragmentBytes:  8,
	})

	assert.ErrorIs(t, err, ErrFragmentTooLarge)
	assert.Equal(t, "S|", rec.Body.String(), "truncated fragment must never be sent")
}

// rendererFunc adapts a plain function to the Renderer interface.
type rendererFunc func(c *Context, w io.Writer, name string, data any) error

func (f rendererFunc) Render(c *Context, w io.Writer, name string, data any) error {
	return f(c, w, name, data)
}

func TestRenderPage_ShellFailureGoesThroughErrorHandler(t *testing.T) {
	r := newPageTestRenderer()
	shellErr := errors.New("shell boom")
	r.addFunc("broken-shell", func(io.Writer, any) error { return shellErr })
	r.add("frag", "f")
	e := newPageEcho(r)

	var handled error
	e.HTTPErrorHandler = func(_ *Context, err error) { handled = err }

	prepareStarted := make(chan struct{}, 1)
	e.GET("/page", func(c *Context) error {
		return c.RenderPage(PageRenderOptions{
			Status:        http.StatusInternalServerError,
			ShellTemplate: "broken-shell",
			Fragments: []PageFragment{{
				Template: "frag",
				Prepare: func(context.Context) (any, error) {
					prepareStarted <- struct{}{}
					return nil, nil
				},
			}},
			ConcurrencyWindow: 1,
			MaxFragmentBytes:  1024,
		})
	})

	rec := httptest.NewRecorder()
	e.ServeHTTP(rec, httptest.NewRequest(http.MethodGet, "/page", nil))

	assert.ErrorIs(t, handled, shellErr, "pre-commit error must use the normal error exit")
	assert.Equal(t, "", rec.Body.String())
	assert.False(t, rec.Flushed)
	select {
	case <-prepareStarted:
		t.Fatal("fragment preparation must not start when the shell failed")
	default:
	}
}

func TestRenderPage_ConnectionWriteFailure_StopsAndReturnsError(t *testing.T) {
	r := newPageTestRenderer()
	r.add("shell", "S|")
	r.add("f1", "1|")
	r.add("f2", "2|")
	e := newPageEcho(r)

	errorHandlerCalls := atomic.Int32{}
	e.HTTPErrorHandler = func(*Context, error) { errorHandlerCalls.Add(1) }

	rec := httptest.NewRecorder()
	fr := newFlushRecorder(rec)
	req, cancel := newPageRequest(http.MethodGet)
	defer cancel()
	c := e.NewContext(req, fr)

	secondStarted := make(chan struct{}, 1)
	// The shell write succeeds; the first fragment write hits a dead connection.
	fr.failWriteAfter = 1
	err := c.RenderPage(PageRenderOptions{
		Status:        http.StatusOK,
		ShellTemplate: "shell",
		Fragments: []PageFragment{
			{Template: "f1", Prepare: func(context.Context) (any, error) { return nil, nil }},
			{Template: "f2", Prepare: func(context.Context) (any, error) {
				secondStarted <- struct{}{}
				return nil, nil
			}},
		},
		ConcurrencyWindow: 1,
		MaxFragmentBytes:  1024,
	})

	assert.ErrorIs(t, err, errPageWriteFailed)
	assert.Equal(t, "S|", rec.Body.String(), "the fragment that failed its write is not sent")
	assert.Equal(t, int32(0), errorHandlerCalls.Load())
	select {
	case <-secondStarted:
		t.Fatal("no new fragment may start after the connection write failed")
	default:
	}
}

func TestRenderPage_ConnectionFlushFailure_StopsAndReturnsError(t *testing.T) {
	r := newPageTestRenderer()
	r.add("shell", "S|")
	r.add("f1", "1|")
	e := newPageEcho(r)

	flushErr := errors.New("flush failed")
	rec := httptest.NewRecorder()
	fr := newFlushRecorder(rec)
	// The shell flush succeeds; the fragment flush is what fails.
	fr.failFlushAfter = 1
	fr.flushErr = flushErr
	req, cancel := newPageRequest(http.MethodGet)
	defer cancel()
	c := e.NewContext(req, fr)

	err := c.RenderPage(PageRenderOptions{
		Status:        http.StatusOK,
		ShellTemplate: "shell",
		Fragments: []PageFragment{{
			Template: "f1",
			Prepare:  func(context.Context) (any, error) { return nil, nil },
		}},
		ConcurrencyWindow: 1,
		MaxFragmentBytes:  1024,
	})

	assert.ErrorIs(t, err, errPageWriteFailed)
	assert.ErrorIs(t, err, flushErr)
	// The fragment bytes were written but could not be flushed; the shell is the
	// only content the client was guaranteed to have received.
	assert.Equal(t, "S|1|", rec.Body.String())
}

func TestRenderPage_FlushErrorPropagatesTransportError(t *testing.T) {
	e := New()
	flushErr := errors.New("broken pipe")
	res := NewResponse(newFailingFlushWriter(flushErr), e.Logger)
	req, cancel := newPageRequest(http.MethodGet)
	defer cancel()
	c := e.NewContext(req, res)

	err := c.flushResponse()
	assert.ErrorIs(t, err, flushErr)
}

func TestRenderPage_BrowserCancel_StopsStartsAndCancelsInFlight(t *testing.T) {
	r := newPageTestRenderer()
	r.add("shell", "S|")
	r.add("f1", "1|")
	r.add("f2", "2|")
	e := newPageEcho(r)

	rec := httptest.NewRecorder()
	req, cancel := newPageRequest(http.MethodGet)
	fr := newFlushRecorder(rec)
	c := e.NewContext(req, fr)

	cancelObserved := make(chan error, 1)
	prepareStarted := make(chan struct{})
	releaseLate := make(chan struct{})
	secondStarted := make(chan struct{}, 1)
	serveDone := make(chan struct{})

	go func() {
		defer close(serveDone)
		_ = c.RenderPage(PageRenderOptions{
			Status:        http.StatusOK,
			ShellTemplate: "shell",
			Fragments: []PageFragment{
				{
					Template: "f1",
					Prepare: func(ctx context.Context) (any, error) {
						close(prepareStarted)
						// Ignores cancellation for a while: the request must
						// still end without waiting for this Prepare. When it
						// is finally released it records that its context was
						// cancelled.
						<-releaseLate
						cancelObserved <- ctx.Err()
						return "late", nil
					},
				},
				{Template: "f2", Prepare: func(context.Context) (any, error) {
					secondStarted <- struct{}{}
					return nil, nil
				}},
			},
			ConcurrencyWindow: 1,
			MaxFragmentBytes:  1024,
		})
	}()

	// Wait until the shell has been flushed and the in-flight preparation has
	// actually started, then cancel like a browser going away.
	require.Eventually(t, func() bool { return fr.snapshot() == "S|" }, time.Second, 5*time.Millisecond)
	select {
	case <-prepareStarted:
	case <-time.After(2 * time.Second):
		t.Fatal("in-flight preparation never started")
	}
	cancel()

	// The request must end while the preparation is still blocked, without
	// waiting for it to notice the cancellation.
	select {
	case <-serveDone:
	case <-time.After(2 * time.Second):
		t.Fatal("request did not end while an in-flight preparation ignored cancellation")
	}

	// Releasing the preparation now lets it observe the cancellation it was
	// handed; its late result is buffered and never reaches the Renderer.
	before := r.callCount("f1")
	close(releaseLate)
	select {
	case err := <-cancelObserved:
		assert.ErrorIs(t, err, context.Canceled, "in-flight preparation context was cancelled")
	case <-time.After(2 * time.Second):
		t.Fatal("in-flight preparation did not report its cancelled context")
	}
	select {
	case <-secondStarted:
		t.Fatal("fragment 2 must not start after cancellation")
	default:
	}

	// Give the late result a moment to prove it never reaches the Renderer.
	time.Sleep(50 * time.Millisecond)
	assert.Equal(t, before, r.callCount("f1"), "late result must not render after cancellation")
	assert.Equal(t, "S|", fr.snapshot())
}

func TestRenderPage_LateResultDoesNotTouchReusedContext(t *testing.T) {
	r := newPageTestRenderer()
	r.add("shell", "S|")
	r.add("f1", "1|")
	e := newPageEcho(r)

	releaseLate := make(chan struct{})
	e.GET("/page", func(c *Context) error {
		return c.RenderPage(PageRenderOptions{
			Status:        http.StatusOK,
			ShellTemplate: "shell",
			Fragments: []PageFragment{{
				Template: "f1",
				Prepare: func(ctx context.Context) (any, error) {
					<-ctx.Done()
					<-releaseLate // deliberately ignores cancellation
					return "late", nil
				},
			}},
			ConcurrencyWindow: 1,
			MaxFragmentBytes:  1024,
		})
	})
	// A separate route exercises a freshly pooled Context with a normal,
	// cancellation-free preparation.
	e.GET("/page2", func(c *Context) error {
		return c.RenderPage(PageRenderOptions{
			Status:        http.StatusOK,
			ShellTemplate: "shell",
			Fragments: []PageFragment{{
				Template: "f1",
				Prepare:  func(context.Context) (any, error) { return "ok", nil },
			}},
			ConcurrencyWindow: 1,
			MaxFragmentBytes:  1024,
		})
	})

	// First request: cancel while the prepare is stuck.
	req1, cancel1 := newPageRequest(http.MethodGet)
	rec1 := newFlushRecorder(httptest.NewRecorder())
	serveDone := make(chan struct{})
	go func() {
		e.ServeHTTP(rec1, req1)
		close(serveDone)
	}()
	require.Eventually(t, func() bool { return rec1.snapshot() == "S|" }, time.Second, 5*time.Millisecond)
	cancel1()
	select {
	case <-serveDone:
	case <-time.After(2 * time.Second):
		t.Fatal("request must end while a preparation ignores cancellation")
	}

	// A second request reuses a pooled Context immediately. The zombie
	// preparation from request 1 must not interfere with it.
	rec2 := httptest.NewRecorder()
	e.ServeHTTP(rec2, httptest.NewRequest(http.MethodGet, "/page2", nil))
	require.Equal(t, "S|1|", rec2.Body.String())

	// Now release the zombie preparation; its buffered result must never render.
	before := r.totalCalls()
	close(releaseLate)
	time.Sleep(50 * time.Millisecond)
	assert.Equal(t, before, r.totalCalls(), "late result after context reuse must never render")
}

func TestRenderPage_AutoHEAD_StatusAndShellHeadersOnly(t *testing.T) {
	r := newPageTestRenderer()
	r.add("shell", "SHELL-CONTENT")
	r.add("frag", "FRAG")
	e := NewWithConfig(Config{
		Renderer: r,
		Router:   NewRouter(RouterConfig{AutoHandleHEAD: true}),
	})

	prepareStarted := make(chan struct{}, 1)
	var getCommitted bool
	var getSize int64
	e.GET("/page", func(c *Context) error {
		err := c.RenderPage(PageRenderOptions{
			Status:        http.StatusCreated,
			ShellTemplate: "shell",
			Fragments: []PageFragment{{
				Template: "frag",
				Prepare: func(context.Context) (any, error) {
					prepareStarted <- struct{}{}
					return nil, nil
				},
			}},
			ConcurrencyWindow: 1,
			MaxFragmentBytes:  1024,
		})
		if resp, uErr := UnwrapResponse(c.Response()); uErr == nil {
			getCommitted = resp.Committed
			getSize = resp.Size
		}
		return err
	})

	// HEAD: status and shell headers, no body and no fabricated Content-Length.
	headRec := httptest.NewRecorder()
	e.ServeHTTP(headRec, httptest.NewRequest(http.MethodHead, "/page", nil))

	assert.Equal(t, http.StatusCreated, headRec.Code)
	assert.Equal(t, "", headRec.Body.String())
	assert.Equal(t, "", headRec.Header().Get(HeaderContentLength), "streamed pages cannot advertise a full-page length")
	assert.Equal(t, MIMETextHTMLCharsetUTF8, headRec.Header().Get(HeaderContentType))
	select {
	case <-prepareStarted:
		t.Fatal("HEAD must not run fragment preparation")
	default:
	}

	// GET on the same route still streams everything and tracks real bytes in
	// the response callbacks (Committed and Size reflect what was sent).
	getRec := httptest.NewRecorder()
	e.ServeHTTP(getRec, httptest.NewRequest(http.MethodGet, "/page", nil))
	assert.Equal(t, http.StatusCreated, getRec.Code)
	assert.Equal(t, "SHELL-CONTENTFRAG", getRec.Body.String())
	assert.True(t, getRec.Flushed)
	assert.True(t, getCommitted)
	assert.Equal(t, int64(len("SHELL-CONTENTFRAG")), getSize)

	// A second HEAD still reports no body and no derived Content-Length.
	headRec2 := httptest.NewRecorder()
	e.ServeHTTP(headRec2, httptest.NewRequest(http.MethodHead, "/page", nil))
	assert.Equal(t, http.StatusCreated, headRec2.Code)
	assert.Equal(t, "", headRec2.Body.String())
	assert.Equal(t, "", headRec2.Header().Get(HeaderContentLength))
}

func TestLimitedBuffer_RejectsOversizedAndPartialWrites(t *testing.T) {
	buf := newLimitedBuffer(4)

	n, err := buf.Write([]byte("ab"))
	require.NoError(t, err)
	assert.Equal(t, 2, n)

	// A write crossing the limit is rejected entirely beyond the in-budget
	// prefix and every later write fails as well.
	n, err = buf.Write([]byte("cdef"))
	assert.ErrorIs(t, err, errPageLimitExceeded)
	assert.Equal(t, 0, n)
	assert.Equal(t, 4, buf.Len())
	assert.Equal(t, "abcd", string(buf.Bytes()))

	n, err = buf.Write([]byte("z"))
	assert.ErrorIs(t, err, errPageLimitExceeded)
	assert.Equal(t, 0, n)
	assert.Equal(t, "abcd", string(buf.Bytes()))
}

func TestRenderPage_CommittedSizeAndAfterCallbacksReflectSentBytes(t *testing.T) {
	r := newPageTestRenderer()
	r.add("shell", "S|")
	r.add("f1", "1|")
	r.add("f2", "2|")
	e := newPageEcho(r)

	rec := httptest.NewRecorder()
	c := e.NewContext(httptest.NewRequest(http.MethodGet, "/page", nil), rec)

	afterCalls := atomic.Int32{}
	resp := c.Response().(*Response)
	resp.After(func() { afterCalls.Add(1) })

	require.NoError(t, c.RenderPage(PageRenderOptions{
		Status:        http.StatusOK,
		ShellTemplate: "shell",
		Fragments: []PageFragment{
			{Template: "f1", Prepare: func(context.Context) (any, error) { return nil, nil }},
			{Template: "f2", Prepare: func(context.Context) (any, error) { return nil, nil }},
		},
		ConcurrencyWindow: 2,
		MaxFragmentBytes:  1024,
	}))

	expected := "S|1|2|"
	assert.True(t, resp.Committed)
	assert.Equal(t, int64(len(expected)), resp.Size)
	assert.Equal(t, expected, rec.Body.String())
	assert.Equal(t, int32(3), afterCalls.Load(), "one After callback per Write")
}

func TestRenderPage_PrepareFunctionsReceiveCancellableContext(t *testing.T) {
	r := newPageTestRenderer()
	r.add("shell", "S")
	r.add("f1", "1")
	e := newPageEcho(r)

	rec := httptest.NewRecorder()
	fr := newFlushRecorder(rec)
	req, cancel := newPageRequest(http.MethodGet)
	c := e.NewContext(req, fr)

	prepareErr := errors.New("prepare cancelled")
	release := make(chan struct{})
	done := make(chan error, 1)
	go func() {
		done <- c.RenderPage(PageRenderOptions{
			Status:        http.StatusOK,
			ShellTemplate: "shell",
			Fragments: []PageFragment{{
				Template: "f1",
				Prepare: func(ctx context.Context) (any, error) {
					<-release
					return nil, prepareErr
				},
			}},
			ConcurrencyWindow: 1,
			MaxFragmentBytes:  1024,
		})
	}()

	require.Eventually(t, func() bool { return fr.snapshot() == "S" }, time.Second, 5*time.Millisecond)
	cancel()
	close(release)

	select {
	case err := <-done:
		// Cancellation wins: the request ends with the cancellation cause
		// rather than waiting for the preparation's own error.
		assert.ErrorIs(t, err, errPageWriteFailed)
		assert.ErrorIs(t, err, context.Canceled)
	case <-time.After(2 * time.Second):
		t.Fatal("RenderPage did not return")
	}
	assert.Equal(t, "S", fr.snapshot())
}

func TestRenderPage_EmptyFragmentList_StreamsShellOnly(t *testing.T) {
	r := newPageTestRenderer()
	r.add("shell", "S")
	e := newPageEcho(r)

	rec := httptest.NewRecorder()
	fr := newFlushRecorder(rec)
	c := e.NewContext(httptest.NewRequest(http.MethodGet, "/page", nil), fr)

	require.NoError(t, c.RenderPage(PageRenderOptions{
		Status:            http.StatusTeapot,
		ShellTemplate:     "shell",
		Fragments:         nil,
		ConcurrencyWindow: 1,
		MaxFragmentBytes:  16,
	}))
	assert.Equal(t, http.StatusTeapot, rec.Code)
	assert.Equal(t, "S", rec.Body.String())
	assert.Equal(t, 1, fr.flushes())
}

func TestRenderPage_FullServerFlowWithRaceSafeReuse(t *testing.T) {
	r := newPageTestRenderer()
	r.add("shell", "S|")
	r.add("f1", "1|")
	r.add("f2", "2|")
	e := newPageEcho(r)
	e.GET("/page", func(c *Context) error {
		return c.RenderPage(PageRenderOptions{
			Status:        http.StatusOK,
			ShellTemplate: "shell",
			Fragments: []PageFragment{
				{Template: "f1", Prepare: func(context.Context) (any, error) { return nil, nil }},
				{Template: "f2", Prepare: func(context.Context) (any, error) { return nil, nil }},
			},
			ConcurrencyWindow: 2,
			MaxFragmentBytes:  1024,
		})
	})

	for range 5 {
		rec := httptest.NewRecorder()
		e.ServeHTTP(rec, httptest.NewRequest(http.MethodGet, "/page", nil))
		assert.Equal(t, "S|1|2|", rec.Body.String())
		assert.Equal(t, http.StatusOK, rec.Code)
	}
}

func TestRenderPage_FlushRecorderContractSanity(t *testing.T) {
	// Guard against accidental deadlocks in the test helper itself.
	rec := httptest.NewRecorder()
	fr := newFlushRecorder(rec)
	var sawFirstFlush atomic.Bool
	fr.onFirstFlush = func() { sawFirstFlush.Store(true) }
	fr.Flush()
	fr.Flush()
	assert.Equal(t, 2, fr.flushes())
	assert.True(t, sawFirstFlush.Load())
	assert.True(t, rec.Flushed)
	select {
	case <-fr.flushedOnce:
	default:
		t.Fatal("flushedOnce must be closed by the first flush")
	}
}

func TestRenderPage_PrepareDataReachesTemplate(t *testing.T) {
	r := newPageTestRenderer()
	r.add("shell", "S")
	r.addFunc("frag", func(w io.Writer, data any) error {
		_, err := fmt.Fprintf(w, "data=%v", data)
		return err
	})
	e := newPageEcho(r)
	rec := httptest.NewRecorder()
	c := e.NewContext(httptest.NewRequest(http.MethodGet, "/page", nil), newFlushRecorder(rec))

	require.NoError(t, c.RenderPage(PageRenderOptions{
		Status:        http.StatusOK,
		ShellTemplate: "shell",
		Fragments: []PageFragment{{
			Template: "frag",
			Prepare:  func(context.Context) (any, error) { return 42, nil },
		}},
		ConcurrencyWindow: 1,
		MaxFragmentBytes:  1024,
	}))
	assert.Equal(t, "Sdata=42", rec.Body.String())
}

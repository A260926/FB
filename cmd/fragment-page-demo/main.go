// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: © 2015 LabStack LLC and Echo contributors

// Command fragment-page-demo exercises Echo's streamed RenderPage entry point
// against an in-process httptest server. Every scenario is driven by channels
// and asserted without touching a real socket, so `go run ./cmd/fragment-page-demo`
// exits non-zero when any of the streaming guarantees is violated.
//
// The scenarios cover:
//   - the shell being flushed before any fragment finishes (Flush timing),
//   - a first fragment that waits while later fragments finish first,
//   - the concurrency window covering started-but-not-yet-sent fragments
//     (start count),
//   - HTML sent in declaration order regardless of completion order,
//   - a request cancelled while a preparation ignores it, whose result
//     arrives late and must never touch the Renderer or a reused Context,
//   - a template writing half its output and then failing, which must not
//     leak the partial HTML,
//   - the global error handler being used for shell failures but not for
//     post-commit fragment failures (error exit),
//   - automatic HEAD responses carrying status and shell headers only.
package main

import (
	"context"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/http/httptest"
	"os"
	"strings"
	"sync"
	"sync/atomic"
	"time"

	"github.com/labstack/echo/v5"
)

// demoRenderer is a minimal registered Renderer: named templates are plain
// functions so the demo can also model a template that fails mid-execution.
type demoRenderer struct {
	mu        sync.Mutex
	templates map[string]func(io.Writer, any) error
	calls     map[string]int
}

func newDemoRenderer() *demoRenderer {
	return &demoRenderer{
		templates: make(map[string]func(io.Writer, any) error),
		calls:     make(map[string]int),
	}
}

func (r *demoRenderer) add(name, body string) {
	r.templates[name] = func(w io.Writer, _ any) error {
		_, err := io.WriteString(w, body)
		return err
	}
}

func (r *demoRenderer) addFunc(name string, fn func(io.Writer, any) error) {
	r.templates[name] = fn
}

func (r *demoRenderer) Render(_ *echo.Context, w io.Writer, name string, data any) error {
	r.mu.Lock()
	r.calls[name]++
	fn := r.templates[name]
	r.mu.Unlock()
	if fn == nil {
		return fmt.Errorf("unknown template %q", name)
	}
	return fn(w, data)
}

func (r *demoRenderer) callsOf(name string) int {
	r.mu.Lock()
	defer r.mu.Unlock()
	return r.calls[name]
}

// recordingWriter records flushes and keeps a lock-protected body snapshot so
// the test goroutine can inspect output while the handler is still streaming.
type recordingWriter struct {
	*httptest.ResponseRecorder
	mu       sync.Mutex
	body     strings.Builder
	flushes  int
	writeErr error
	flushErr error
}

func newRecordingWriter() *recordingWriter {
	return &recordingWriter{ResponseRecorder: httptest.NewRecorder()}
}

func (w *recordingWriter) Write(b []byte) (int, error) {
	w.mu.Lock()
	err := w.writeErr
	if err == nil {
		w.body.Write(b)
	}
	w.mu.Unlock()
	if err != nil {
		return 0, err
	}
	return w.ResponseRecorder.Write(b)
}

// Flush keeps the plain http.Flusher contract for middleware.
func (w *recordingWriter) Flush() {
	_ = w.FlushError()
}

// FlushError is what http.NewResponseController picks up, allowing flush
// failures to be reported as errors instead of being swallowed.
func (w *recordingWriter) FlushError() error {
	w.mu.Lock()
	w.flushes++
	err := w.flushErr
	w.mu.Unlock()
	if err != nil {
		return err
	}
	w.ResponseRecorder.Flush()
	return nil
}

func (w *recordingWriter) snapshot() string {
	w.mu.Lock()
	defer w.mu.Unlock()
	return w.body.String()
}

func (w *recordingWriter) flushCount() int {
	w.mu.Lock()
	defer w.mu.Unlock()
	return w.flushes
}

// scenario bundles the shared assertion machinery.
type scenario struct {
	name     string
	failures []string
}

func (s *scenario) check(cond bool, format string, args ...any) {
	if !cond {
		s.failures = append(s.failures, fmt.Sprintf(format, args...))
	}
}

func (s *scenario) checkErrIs(got, want error, what string) {
	if !errors.Is(got, want) {
		s.failures = append(s.failures, fmt.Sprintf("%s: expected error chain containing %v, got %v", what, want, got))
	}
}

func main() {
	var allFailures []string

	for _, run := range []func(*demoRenderer) *scenario{
		scenarioFlushTimingAndWindow,
		scenarioCancellationLateResultAndReuse,
		scenarioPartialTemplateWrite,
		scenarioShellFailureErrorExit,
		scenarioAutoHead,
	} {
		// A fresh renderer per scenario makes call counts independent.
		r := newDemoRenderer()
		s := run(r)
		if len(s.failures) == 0 {
			fmt.Printf("PASS  %s\n", s.name)
			continue
		}
		fmt.Printf("FAIL  %s\n", s.name)
		for _, f := range s.failures {
			fmt.Printf("        - %s\n", f)
		}
		allFailures = append(allFailures, s.name)
	}

	if len(allFailures) != 0 {
		fmt.Printf("\n%d scenario(s) failed: %s\n", len(allFailures), strings.Join(allFailures, ", "))
		os.Exit(1)
	}
	fmt.Println("\nall fragment-page demo assertions passed")
}

// scenarioFlushTimingAndWindow proves:
//   - the shell is flushed while fragment 1 is still waiting (Flush timing),
//   - fragments 2 and 3 can finish before fragment 1 (later-first completion),
//   - with a window of 2, fragment 3 never starts while 1 is pending and 2 is
//     already done (start count / window covers started-not-sent fragments),
//   - output and flushes follow declaration order.
func scenarioFlushTimingAndWindow(r *demoRenderer) *scenario {
	s := &scenario{name: "flush timing, concurrency window and ordered output"}
	r.add("shell", "[shell]")
	r.add("f1", "[frag-1]")
	r.add("f2", "[frag-2]")
	r.add("f3", "[frag-3]")

	e := echo.New()
	e.Renderer = r

	releaseFirst := make(chan struct{})
	firstStarted := make(chan struct{})
	secondStarted := make(chan struct{})
	secondDone := make(chan struct{}, 2)
	thirdStarted := make(chan struct{}, 1)
	var starts atomic.Int32

	prepare := func(name string, block bool) echo.PageFragment {
		return echo.PageFragment{
			Template: name,
			Prepare: func(ctx context.Context) (any, error) {
				starts.Add(1)
				switch name {
				case "f1":
					close(firstStarted)
					select {
					case <-releaseFirst:
					case <-ctx.Done():
						return nil, ctx.Err()
					}
				case "f2":
					close(secondStarted)
					secondDone <- struct{}{}
				case "f3":
					thirdStarted <- struct{}{}
				}
				return name, nil
			},
		}
	}

	e.GET("/page", func(c *echo.Context) error {
		return c.RenderPage(echo.PageRenderOptions{
			Status:        http.StatusOK,
			ShellTemplate: "shell",
			Fragments: []echo.PageFragment{
				prepare("f1", true),
				prepare("f2", false),
				prepare("f3", false),
			},
			ConcurrencyWindow: 2,
			MaxFragmentBytes:  4096,
		})
	})

	w := newRecordingWriter()
	serveDone := make(chan struct{})
	go func() {
		e.ServeHTTP(w, httptest.NewRequest(http.MethodGet, "/page", nil))
		close(serveDone)
	}()

	waitFor(s, firstStarted, "fragment 1 start")
	waitFor(s, secondStarted, "fragment 2 start")

	// Window is 2: fragment 1 waits, fragment 2 is done. Fragment 3 must not
	// have started even though no preparation is computing anymore.
	select {
	case <-thirdStarted:
		s.check(false, "fragment 3 started while the window was held by pending fragment 1 and finished fragment 2")
	case <-time.After(80 * time.Millisecond):
		s.check(true, "")
	}
	s.check(starts.Load() == 2, "expected exactly 2 started fragments before release, got %d", starts.Load())

	// Only the shell may be on the wire, and it must already be flushed.
	s.check(w.snapshot() == "[shell]", "body before fragment 1 release = %q, want [shell]", w.snapshot())
	s.check(w.flushCount() >= 1, "shell must be flushed before any fragment is sent (flushes=%d)", w.flushCount())

	close(releaseFirst)
	waitFor(s, serveDone, "request completion")

	// Fragment 3 only starts after fragment 1 has been sent and freed a slot.
	select {
	case <-thirdStarted:
		s.check(true, "")
	case <-time.After(2 * time.Second):
		s.check(false, "fragment 3 never started after fragment 1 was sent")
	}
	s.check(w.snapshot() == "[shell][frag-1][frag-2][frag-3]",
		"output order = %q, want declaration order", w.snapshot())
	s.check(w.flushCount() == 4, "expected one flush per shell+fragment, got %d", w.flushCount())
	return s
}

// scenarioCancellationLateResultAndReuse proves:
//   - cancelling the request stops new fragments and cancels in-flight work,
//   - the request ends while a preparation temporarily ignores cancellation,
//   - the preparation's late result never reaches the Renderer, the response
//     writer or the pooled Context,
//   - a subsequent request reusing a pooled Context still works.
func scenarioCancellationLateResultAndReuse(r *demoRenderer) *scenario {
	s := &scenario{name: "cancellation, late result and Context reuse isolation"}
	r.add("shell", "[shell]")
	r.add("f1", "[frag-1]")
	r.add("normal", "[normal]")

	e := echo.New()
	e.Renderer = r

	releaseLate := make(chan struct{})
	latePrepareStarted := make(chan struct{})
	secondStarted := make(chan struct{}, 1)

	e.GET("/slow", func(c *echo.Context) error {
		return c.RenderPage(echo.PageRenderOptions{
			Status:        http.StatusOK,
			ShellTemplate: "shell",
			Fragments: []echo.PageFragment{
				{
					Template: "f1",
					Prepare: func(ctx context.Context) (any, error) {
						close(latePrepareStarted)
						<-releaseLate // deliberately ignores cancellation for a while
						return "late", nil
					},
				},
				{
					Template: "normal",
					Prepare: func(context.Context) (any, error) {
						secondStarted <- struct{}{}
						return nil, nil
					},
				},
			},
			ConcurrencyWindow: 1,
			MaxFragmentBytes:  4096,
		})
	})
	e.GET("/fast", func(c *echo.Context) error {
		return c.RenderPage(echo.PageRenderOptions{
			Status:        http.StatusOK,
			ShellTemplate: "shell",
			Fragments: []echo.PageFragment{{
				Template: "normal",
				Prepare:  func(context.Context) (any, error) { return "ok", nil },
			}},
			ConcurrencyWindow: 1,
			MaxFragmentBytes:  4096,
		})
	})

	ctx, cancel := context.WithCancel(context.Background())
	req := httptest.NewRequest(http.MethodGet, "/slow", nil).WithContext(ctx)
	w := newRecordingWriter()
	serveDone := make(chan struct{})
	go func() {
		e.ServeHTTP(w, req)
		close(serveDone)
	}()

	waitFor(s, latePrepareStarted, "late preparation start")
	deadlineWait(s, func() bool { return w.snapshot() == "[shell]" }, 2*time.Second,
		"shell flush before cancellation")
	cancel()

	select {
	case <-serveDone:
		s.check(true, "")
	case <-time.After(2 * time.Second):
		s.check(false, "request did not end while a preparation ignored cancellation")
	}
	select {
	case <-secondStarted:
		s.check(false, "second fragment must not start after cancellation")
	default:
		s.check(true, "")
	}
	s.check(w.snapshot() == "[shell]", "body after cancel = %q, want shell only", w.snapshot())

	// A second request reuses a pooled Context immediately and must be unaffected.
	w2 := newRecordingWriter()
	e.ServeHTTP(w2, httptest.NewRequest(http.MethodGet, "/fast", nil))
	s.check(w2.snapshot() == "[shell][normal]", "reused-context request body = %q", w2.snapshot())

	renderCallsBeforeRelease := r.callsOf("f1")
	close(releaseLate)
	// Give the late result time to prove it is dropped instead of rendered.
	time.Sleep(80 * time.Millisecond)
	s.check(r.callsOf("f1") == renderCallsBeforeRelease,
		"late result reached the Renderer after the Context was reused")
	s.check(w.snapshot() == "[shell]", "late result changed the cancelled response body")
	return s
}

// scenarioPartialTemplateWrite proves a template that emits partial output and
// then fails leaves everything in the fragment's private buffer: no partial
// HTML is sent, later fragments are skipped and the error is returned without
// building a replacement error page.
func scenarioPartialTemplateWrite(r *demoRenderer) *scenario {
	s := &scenario{name: "template partial write then error"}
	r.add("shell", "[shell]")
	templateErr := errors.New("template exploded halfway")
	r.addFunc("broken", func(w io.Writer, _ any) error {
		_, _ = io.WriteString(w, "PARTIAL-OUTPUT-")
		return templateErr
	})
	r.add("after", "[never-sent]")

	var errorHandlerCalls atomic.Int32
	var errorHandlerWroteBody atomic.Int32
	e := echo.New()
	e.Renderer = r
	// Mirror the default error handler's contract: it may be entered with a
	// returned post-commit error, but once the response is committed it must
	// not generate another body (no replacement error page).
	e.HTTPErrorHandler = func(c *echo.Context, err error) {
		errorHandlerCalls.Add(1)
		if r, unwrapErr := echo.UnwrapResponse(c.Response()); unwrapErr == nil && r.Committed {
			return
		}
		errorHandlerWroteBody.Add(1)
		_ = c.JSON(http.StatusInternalServerError, map[string]string{"message": err.Error()})
	}

	var handlerErr error
	afterStarted := make(chan struct{}, 1)
	e.GET("/page", func(c *echo.Context) error {
		handlerErr = c.RenderPage(echo.PageRenderOptions{
			Status:        http.StatusOK,
			ShellTemplate: "shell",
			Fragments: []echo.PageFragment{
				{Template: "broken", Prepare: func(context.Context) (any, error) { return nil, nil }},
				{Template: "after", Prepare: func(context.Context) (any, error) {
					afterStarted <- struct{}{}
					return nil, nil
				}},
			},
			ConcurrencyWindow: 1,
			MaxFragmentBytes:  4096,
		})
		// The post-commit error is available for logging; returning it lets the
		// framework call the error handler, which stays silent because the
		// response is already committed.
		return handlerErr
	})

	w := newRecordingWriter()
	e.ServeHTTP(w, httptest.NewRequest(http.MethodGet, "/page", nil))

	s.checkErrIs(handlerErr, templateErr, "fragment template error")
	s.check(w.snapshot() == "[shell]", "body = %q, want shell only with no partial HTML", w.snapshot())
	s.check(!strings.Contains(w.snapshot(), "PARTIAL-OUTPUT"), "partial fragment HTML leaked to the connection")
	s.check(errorHandlerWroteBody.Load() == 0,
		"the global error handler generated a replacement body after the shell was committed")
	select {
	case <-afterStarted:
		s.check(false, "fragment after the failing one was started")
	default:
		s.check(true, "")
	}
	return s
}

// scenarioShellFailureErrorExit proves a shell template failure happens before
// any bytes are committed, so the regular global error handler owns the
// response and fragment preparation never starts.
func scenarioShellFailureErrorExit(r *demoRenderer) *scenario {
	s := &scenario{name: "shell failure uses the normal error exit"}
	shellErr := errors.New("shell template unavailable")
	r.addFunc("broken-shell", func(io.Writer, any) error { return shellErr })
	r.add("frag", "[frag]")

	var handled error
	e := echo.New()
	e.Renderer = r
	e.HTTPErrorHandler = func(_ *echo.Context, err error) { handled = err }

	prepareStarted := make(chan struct{}, 1)
	e.GET("/page", func(c *echo.Context) error {
		return c.RenderPage(echo.PageRenderOptions{
			Status:        http.StatusInternalServerError,
			ShellTemplate: "broken-shell",
			Fragments: []echo.PageFragment{{
				Template: "frag",
				Prepare: func(context.Context) (any, error) {
					prepareStarted <- struct{}{}
					return nil, nil
				},
			}},
			ConcurrencyWindow: 1,
			MaxFragmentBytes:  4096,
		})
	})

	w := newRecordingWriter()
	e.ServeHTTP(w, httptest.NewRequest(http.MethodGet, "/page", nil))

	s.checkErrIs(handled, shellErr, "global error handler input")
	s.check(w.snapshot() == "", "shell failure must leave the response body empty, got %q", w.snapshot())
	s.check(w.flushCount() == 0, "nothing must be flushed on shell failure")
	select {
	case <-prepareStarted:
		s.check(false, "fragment preparation started despite shell failure")
	default:
		s.check(true, "")
	}
	return s
}

// scenarioAutoHead proves the automatic HEAD route returns the configured
// status and shell headers without preparing fragments, sending a body or
// fabricating a full-page Content-Length, while GET still streams normally.
func scenarioAutoHead(r *demoRenderer) *scenario {
	s := &scenario{name: "automatic HEAD exposes shell status and headers only"}
	r.add("shell", "[shell-content]")
	r.add("frag", "[frag-content]")

	e := echo.NewWithConfig(echo.Config{
		Renderer: r,
		Router:   echo.NewRouter(echo.RouterConfig{AutoHandleHEAD: true}),
	})

	prepareStarted := make(chan struct{}, 1)
	e.GET("/page", func(c *echo.Context) error {
		return c.RenderPage(echo.PageRenderOptions{
			Status:        http.StatusAccepted,
			ShellTemplate: "shell",
			Fragments: []echo.PageFragment{{
				Template: "frag",
				Prepare: func(context.Context) (any, error) {
					prepareStarted <- struct{}{}
					return nil, nil
				},
			}},
			ConcurrencyWindow: 1,
			MaxFragmentBytes:  4096,
		})
	})

	head := newRecordingWriter()
	e.ServeHTTP(head, httptest.NewRequest(http.MethodHead, "/page", nil))
	s.check(head.Code == http.StatusAccepted, "HEAD status = %d, want 202", head.Code)
	s.check(head.snapshot() == "", "HEAD must not send a body, got %q", head.snapshot())
	s.check(head.Header().Get(echo.HeaderContentLength) == "",
		"HEAD must not fabricate Content-Length, got %q", head.Header().Get(echo.HeaderContentLength))
	s.check(head.Header().Get(echo.HeaderContentType) == echo.MIMETextHTMLCharsetUTF8,
		"HEAD must keep the shell Content-Type, got %q", head.Header().Get(echo.HeaderContentType))
	select {
	case <-prepareStarted:
		s.check(false, "HEAD must not start fragment preparation")
	default:
		s.check(true, "")
	}

	get := newRecordingWriter()
	e.ServeHTTP(get, httptest.NewRequest(http.MethodGet, "/page", nil))
	s.check(get.Code == http.StatusAccepted, "GET status = %d, want 202", get.Code)
	s.check(get.snapshot() == "[shell-content][frag-content]",
		"GET body = %q, want fully streamed page", get.snapshot())
	s.check(get.flushCount() == 2, "GET should flush shell and fragment once each, got %d", get.flushCount())
	return s
}

func waitFor(s *scenario, ch <-chan struct{}, what string) {
	select {
	case <-ch:
	case <-time.After(2 * time.Second):
		s.check(false, "timed out waiting for %s", what)
	}
}

func deadlineWait(s *scenario, cond func() bool, deadline time.Duration, what string) {
	expired := time.Now().Add(deadline)
	for time.Now().Before(expired) {
		if cond() {
			return
		}
		time.Sleep(5 * time.Millisecond)
	}
	s.check(false, "timed out waiting for %s", what)
}

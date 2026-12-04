// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: © 2015 LabStack LLC and Echo contributors

package echo

import (
	"bytes"
	stdContext "context"
	"errors"
	"net/http"
)

// PageFragment describes one independently prepared section of a streamed page.
//
// The Prepare function runs outside the request's main execution path, so it
// must not touch the pooled Echo Context or the response writer. It only
// receives a context.Context that is cancelled when the request goes away or
// the page rendering is aborted. The data it returns is handed to the
// registered Renderer together with Template.
type PageFragment struct {
	// Template is the template name passed to the registered Renderer.
	Template string

	// Prepare produces the data for the template. It runs in its own goroutine
	// and must honor the passed context where possible. Prepare must not use the
	// Echo Context, the response writer or any other request-scoped object.
	Prepare func(ctx stdContext.Context) (any, error)
}

// PageRenderOptions controls a RenderPage call.
type PageRenderOptions struct {
	// Status is the HTTP status code sent together with the shell.
	Status int

	// ShellTemplate is the template name used to render the page shell.
	ShellTemplate string

	// ShellData is the data passed to the shell template.
	ShellData any

	// Fragments are the page sections. Their data may be prepared concurrently,
	// but the rendered HTML is always sent in this order.
	Fragments []PageFragment

	// ConcurrencyWindow bounds the number of fragments that have started but
	// whose output has not been fully sent yet. It must be positive.
	ConcurrencyWindow int

	// MaxFragmentBytes is the maximum number of bytes a single rendered
	// fragment may occupy. It must be positive.
	MaxFragmentBytes int64
}

var (
	// ErrPageRenderInvalidConfig is returned when RenderPage is called with an
	// invalid configuration, before any template is executed or fragment
	// preparation starts.
	ErrPageRenderInvalidConfig = errors.New("echo: invalid RenderPage configuration")

	// ErrFragmentTooLarge wraps the limit error returned by RenderPage when a
	// rendered fragment exceeds PageRenderOptions.MaxFragmentBytes.
	ErrFragmentTooLarge = errors.New("echo: rendered fragment exceeds the byte limit")
)

// errPageLimitExceeded is returned by limitedBuffer when a fragment renders
// more output than its per-fragment byte budget allows.
var errPageLimitExceeded = errors.New("echo: fragment output limit exceeded")

// errPageWriteFailed marks an aborted page render whose cause was a failed
// Write or Flush on the underlying connection. It is wrapped into the error
// RenderPage returns after the response has already been committed.
var errPageWriteFailed = errors.New("echo: writing streamed page response failed")

// RenderPage streams a page made of an immediately sent shell followed by
// independently prepared fragments.
//
// The shell is rendered first and, on success, written and flushed before any
// fragment output is produced. Fragment data is then prepared concurrently
// (bounded by opts.ConcurrencyWindow), while the rendered HTML is written and
// flushed strictly in declaration order. Every fragment is rendered into its
// own byte-capped buffer first, so a template that fails halfway through or
// exceeds the limit never leaks partial HTML to the connection.
//
// All Renderer calls and all response writes happen on the request's main
// execution path. Fragment Prepare functions never receive the pooled Echo
// Context or the response writer.
//
// If the shell cannot be rendered, nothing is written and the error is
// returned for the usual error handling path. Once the shell has been sent,
// a fragment failure stops the rendering: previously sent content is kept,
// later fragments are not sent and the error is returned to the caller for
// logging only, without re-entering the global error handler.
//
// For automatic HEAD requests only the status code and shell headers are
// sent. Fragment preparation and body writes are skipped and no
// Content-Length is fabricated.
func (c *Context) RenderPage(opts PageRenderOptions) error {
	if err := opts.validate(); err != nil {
		return err
	}
	if c.echo.Renderer == nil {
		return ErrRendererNotRegistered
	}

	// Automatic HEAD requests expose the shell status and headers only. The
	// buffered head writer discards body bytes and suppresses the flush, so no
	// body is sent, fragment preparation is skipped and no Content-Length is
	// fabricated from the shell alone.
	if headWriter, isHead := c.Response().(*headResponseWriter); isHead {
		shell := new(bytes.Buffer)
		if err := c.echo.Renderer.Render(c, shell, opts.ShellTemplate, opts.ShellData); err != nil {
			return err
		}
		headWriter.suppressDerivedContentLength = true
		c.writeContentType(MIMETextHTMLCharsetUTF8)
		c.Response().WriteHeader(opts.effectiveStatus())
		return nil
	}

	// Render the shell off the connection: a shell template error must leave
	// the response untouched so the normal error handler can deal with it.
	shell := new(bytes.Buffer)
	if err := c.echo.Renderer.Render(c, shell, opts.ShellTemplate, opts.ShellData); err != nil {
		return err
	}

	c.writeContentType(MIMETextHTMLCharsetUTF8)
	c.Response().WriteHeader(opts.effectiveStatus())
	if _, err := c.Response().Write(shell.Bytes()); err != nil {
		// Headers are already committed: this error is for logging only, the
		// default error handler sees a committed response and stays silent.
		return errors.Join(errPageWriteFailed, err)
	}
	if err := c.flushResponse(); err != nil {
		return errors.Join(errPageWriteFailed, err)
	}

	return c.streamFragments(opts)
}

// validate checks the numeric configuration before any template execution or
// fragment preparation can happen. Only the concurrency window and the
// per-fragment byte limit are required to be positive.
func (o PageRenderOptions) validate() error {
	if o.ConcurrencyWindow <= 0 || o.MaxFragmentBytes <= 0 {
		return ErrPageRenderInvalidConfig
	}
	for i := range o.Fragments {
		if o.Fragments[i].Prepare == nil {
			return ErrPageRenderInvalidConfig
		}
	}
	return nil
}

// effectiveStatus returns the status to commit, treating a zero value as the
// net/http implicit 200 OK the same way a normal Echo write does.
func (o PageRenderOptions) effectiveStatus() int {
	if o.Status == 0 {
		return http.StatusOK
	}
	return o.Status
}

// fragmentResult is the data one worker goroutine hands back for one
// fragment. It never carries rendered HTML: the Renderer is only invoked on
// the request's main execution path.
type fragmentResult struct {
	data any
	err  error
}

// streamFragments prepares fragment data concurrently and sends the rendered
// fragments in declaration order. Once this function runs the shell is already
// committed, so returned errors must not be routed through the global error
// handler. A Prepare that ignores cancellation never holds up the request: its
// late result is buffered and discarded.
func (c *Context) streamFragments(opts PageRenderOptions) error {
	fragments := opts.Fragments
	results := make([]chan fragmentResult, len(fragments))
	for i := range results {
		// The single-slot buffer means a Prepare that finishes late never
		// blocks on the main goroutine that has already stopped listening.
		results[i] = make(chan fragmentResult, 1)
	}

	ctx, cancel := stdContext.WithCancel(c.requestContext())
	defer cancel()

	// semaphore counts fragments whose Prepare has started and whose output
	// has not been fully sent yet. A slot is only released after the fragment
	// is rendered and sent (or the rendering is aborted), so the window covers
	// started-but-not-yet-sent fragments rather than just running functions.
	semaphore := make(chan struct{}, opts.ConcurrencyWindow)

	var streamErr error
	fail := func(err error) {
		if streamErr == nil {
			streamErr = err
		}
		cancel()
	}

	start := func(index int) {
		select {
		case semaphore <- struct{}{}:
		case <-ctx.Done():
			// The rendering is aborting: do not consume a slot and do not
			// start another Prepare.
			return
		}
		go func() {
			// Only the user-supplied Prepare runs off the main path: no
			// Renderer, no pooled Echo Context and no response writer are
			// reachable from here. The buffered result channel means this
			// goroutine never blocks on the main loop, even when its result
			// arrives after the request has ended. The app remains responsible
			// for making a cancellation-ignoring Prepare exit eventually.
			data, err := fragments[index].Prepare(ctx)
			results[index] <- fragmentResult{data: data, err: err}
		}()
	}

	// sent is both the number of delivered fragments and the index of the
	// oldest fragment that has started but not been sent yet.
	sent := 0
	next := 0
	for sent < len(fragments) {
		for next < len(fragments) && len(semaphore) < cap(semaphore) && ctx.Err() == nil {
			start(next)
			next++
		}

		select {
		case <-ctx.Done():
			// Cancellation already recorded the cause; do not start anything new.
		case result := <-results[sent]:
			<-semaphore
			if ctx.Err() != nil {
				// The render was aborted while this result was in flight: its
				// content must never reach the connection, even though the
				// select happened to pick this case over ctx.Done.
				break
			}
			if result.err != nil {
				fail(result.err)
				break
			}
			// Render on the request's main execution path into an independent,
			// byte-capped buffer. A template that writes half its output and
			// then fails, or crosses the limit, leaves everything in this
			// buffer, so no partial fragment reaches the connection.
			buf := newLimitedBuffer(opts.MaxFragmentBytes)
			renderErr := c.echo.Renderer.Render(c, buf, fragments[sent].Template, result.data)
			if renderErr != nil {
				if errors.Is(renderErr, errPageLimitExceeded) {
					renderErr = errors.Join(ErrFragmentTooLarge, renderErr)
				}
				fail(renderErr)
				break
			}
			// A limit hit truncates the fragment even if a renderer wrongly
			// ignores the writer error: the half-written output must not ship.
			if buf.closed || int64(buf.Len()) > opts.MaxFragmentBytes {
				fail(ErrFragmentTooLarge)
				break
			}
			if _, err := c.Response().Write(buf.Bytes()); err != nil {
				fail(errors.Join(errPageWriteFailed, err))
				break
			}
			if err := c.flushResponse(); err != nil {
				fail(errors.Join(errPageWriteFailed, err))
				break
			}
			sent++
		}

		if ctx.Err() != nil {
			break
		}
	}

	// Capture the abort cause before cancel() runs (the deferred cancel would
	// otherwise make ctx.Err() report cancellation on every success path).
	completed := sent == len(fragments)
	abortErr := ctx.Err()
	cancel()
	// Do not wait for Prepare functions that ignore cancellation: that would
	// hold up the request. Their late results land in the buffered channels and
	// are discarded without ever reaching the Renderer, the response writer or
	// the pooled Context. Making such functions exit eventually is the app's
	// responsibility; goroutines are never force-killed.

	if streamErr != nil {
		return streamErr
	}
	if !completed {
		// The request context ended (e.g. the browser disconnected) or the
		// rendering was aborted before every fragment was sent.
		return errors.Join(errPageWriteFailed, abortErr)
	}
	return nil
}

// requestContext returns the request context, or a background context when the
// context is used outside of an HTTP request (e.g. unit tests).
func (c *Context) requestContext() stdContext.Context {
	if c.request != nil {
		return c.request.Context()
	}
	return stdContext.Background()
}

// flushResponse flushes the current response writer and reports transport
// errors. ResponseController resolves to Response.FlushError for the standard
// Echo writer and to the wrapped writer's flush method otherwise, so an
// unsupported writer still panics through the usual Echo path while real
// Write/Flush failures are returned and can abort the streaming.
func (c *Context) flushResponse() error {
	return http.NewResponseController(c.Response()).Flush()
}

// limitedBuffer is an io.Writer that captures output up to a hard byte limit.
// A write that would cross the limit is rejected with errPageLimitExceeded and
// nothing beyond the limit is retained, so oversized or half-written output
// can never be sent.
type limitedBuffer struct {
	buf    bytes.Buffer
	limit  int64
	closed bool
}

func newLimitedBuffer(limit int64) *limitedBuffer {
	return &limitedBuffer{limit: limit}
}

func (b *limitedBuffer) Write(p []byte) (int, error) {
	if b.closed {
		return 0, errPageLimitExceeded
	}
	if int64(b.buf.Len())+int64(len(p)) > b.limit {
		b.closed = true
		// Keep only the in-budget prefix so the buffer never grows past limit.
		remaining := b.limit - int64(b.buf.Len())
		if remaining > 0 {
			b.buf.Write(p[:remaining]) //nolint:revive // bytes.Buffer.Write never errors
		}
		return 0, errPageLimitExceeded
	}
	return b.buf.Write(p)
}

func (b *limitedBuffer) Len() int {
	return b.buf.Len()
}

func (b *limitedBuffer) Bytes() []byte {
	return b.buf.Bytes()
}

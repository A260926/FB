package rest_test

import (
	"bytes"
	"compress/gzip"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"math"
	"net/http"
	"net/http/httptest"
	"sync"
	"testing"
	"time"

	"github.com/ant0ine/go-json-rest/rest"
)

// Expected NDJSON payloads for two {"step": n} values. Each record is the
// compact JSON document followed by exactly one LF.
const (
	streamLine1 = `{"step":1}` + "\n"
	streamLine2 = `{"step":2}` + "\n"
	streamTwo   = streamLine1 + streamLine2
	ndjsonCT    = "application/x-ndjson; charset=utf-8"
)

var errStreamBoom = errors.New("stream test: underlying writer boom")

// observableWriter is an http.ResponseWriter with a Flush hook and
// configurable write faults. It records every write and flush so that write
// boundaries and flush timing can be asserted deterministically.
type observableWriter struct {
	mu sync.Mutex

	header http.Header
	code   int
	body   bytes.Buffer

	writeCalls  int
	flushCalls  int
	flushSignal chan struct{}
	calls       []observedWrite

	// Fault injection.
	shortWrite   bool // each successful Write returns n = len(p)-1 with nil error
	writeErr     error
	failFromCall int // 1-based Write call from which writeErr is returned
}

type observedWrite struct {
	call    int
	n       int
	err     error
	payload []byte
}

func newObservableWriter() *observableWriter {
	return &observableWriter{
		header:      http.Header{},
		flushSignal: make(chan struct{}, 256),
	}
}

func (w *observableWriter) Header() http.Header { return w.header }

func (w *observableWriter) WriteHeader(code int) {
	w.mu.Lock()
	defer w.mu.Unlock()
	w.code = code
}

func (w *observableWriter) Write(p []byte) (int, error) {
	w.mu.Lock()
	defer w.mu.Unlock()

	call := w.writeCalls + 1
	w.writeCalls = call

	n := len(p)
	var err error
	switch {
	case w.failFromCall > 0 && call >= w.failFromCall:
		err = w.writeErr
		n = 0
	case w.writeErr != nil:
		err = w.writeErr
		n = 0
	case w.shortWrite && n > 0:
		n--
	}
	if err == nil {
		w.body.Write(p[:n])
	}
	w.calls = append(w.calls, observedWrite{call: call, n: n, err: err, payload: append([]byte(nil), p...)})
	return n, err
}

func (w *observableWriter) Flush() {
	w.mu.Lock()
	w.flushCalls++
	w.mu.Unlock()
	// Non-blocking signal: tests wait on this channel for flush barriers.
	select {
	case w.flushSignal <- struct{}{}:
	default:
	}
}

func (w *observableWriter) snapshotBody() []byte {
	w.mu.Lock()
	defer w.mu.Unlock()
	return append([]byte(nil), w.body.Bytes()...)
}

func (w *observableWriter) headerValue(key string) string {
	w.mu.Lock()
	defer w.mu.Unlock()
	return w.header.Get(key)
}

func (w *observableWriter) statusCode() int {
	w.mu.Lock()
	defer w.mu.Unlock()
	return w.code
}

func (w *observableWriter) counts() (writes, flushes int) {
	w.mu.Lock()
	defer w.mu.Unlock()
	return w.writeCalls, w.flushCalls
}

func (w *observableWriter) waitFlush(t *testing.T) {
	t.Helper()
	select {
	case <-w.flushSignal:
	case <-time.After(10 * time.Second):
		t.Fatal("timed out waiting for Flush")
	}
}

// streamRun captures the outcome of the WriteJsonStream call made by the
// test handler and the request Env populated by RecorderMiddleware.
type streamRun struct {
	hasInterface bool
	err          error
	env          map[string]interface{}
}

// newStreamAPI builds a real Api.MakeHandler() chain. An outermost
// pass-through observer records r.Env (mirroring the baseline observation
// harness), then the supplied middlewares, then an App that invokes
// WriteJsonStream on the writer it received.
func newStreamAPI(t *testing.T, middlewares []rest.Middleware, ctx context.Context, values <-chan interface{}) (*rest.Api, *streamRun) {
	t.Helper()

	run := &streamRun{}
	api := rest.NewApi()
	api.Use(rest.MiddlewareSimple(func(h rest.HandlerFunc) rest.HandlerFunc {
		return func(w rest.ResponseWriter, r *rest.Request) {
			h(w, r)
			run.env = r.Env
		}
	}))
	api.Use(middlewares...)

	api.SetApp(rest.AppSimple(func(w rest.ResponseWriter, r *rest.Request) {
		sw, ok := w.(rest.JsonStreamWriter)
		run.hasInterface = ok
		if !ok {
			run.err = &streamMissingInterfaceError{writer: w}
			return
		}
		run.err = sw.WriteJsonStream(ctx, values)
	}))

	return api, run
}

type streamMissingInterfaceError struct{ writer rest.ResponseWriter }

func (e *streamMissingInterfaceError) Error() string {
	return "writer " + fmt.Sprintf("%T", e.writer) + " does not implement rest.JsonStreamWriter"
}

func streamRequest(target string, gzip bool) *http.Request {
	req := httptest.NewRequest(http.MethodGet, target, nil)
	if gzip {
		req.Header.Set("Accept-Encoding", "gzip")
	}
	return req
}

// gunzipAll decompresses b. For a truncated gzip prefix (flush barrier), the
// returned data is still usable while err is io.ErrUnexpectedEOF.
func gunzipAll(t *testing.T, b []byte) ([]byte, error) {
	t.Helper()
	zr, err := gzip.NewReader(bytes.NewReader(b))
	if err != nil {
		return nil, err
	}
	out, readErr := io.ReadAll(zr)
	_ = zr.Close()
	return out, readErr
}

func bufferedSteps() chan interface{} {
	values := make(chan interface{}, 2)
	values <- map[string]int{"step": 1}
	values <- map[string]int{"step": 2}
	close(values)
	return values
}

// TestJsonStreamBaseNDJSON verifies the base response writer emits two
// independent compact NDJSON records with the right media type and flushes
// once per record through the real Api.MakeHandler() path.
func TestJsonStreamBaseNDJSON(t *testing.T) {
	api, run := newStreamAPI(t, nil, context.Background(), bufferedSteps())
	ow := newObservableWriter()

	api.MakeHandler().ServeHTTP(ow, streamRequest("/progress", false))

	if !run.hasInterface {
		t.Fatal("the base ResponseWriter must implement rest.JsonStreamWriter")
	}
	if run.err != nil {
		t.Fatalf("WriteJsonStream returned unexpected error: %v", run.err)
	}
	if ct := ow.headerValue("Content-Type"); ct != ndjsonCT {
		t.Fatalf("Content-Type = %q, want %q", ct, ndjsonCT)
	}
	if code := ow.statusCode(); code != http.StatusOK {
		t.Fatalf("status = %d, want 200", code)
	}
	if body := ow.snapshotBody(); string(body) != streamTwo {
		t.Fatalf("body = %q, want %q", body, streamTwo)
	}
	if writes, flushes := ow.counts(); flushes != 2 {
		t.Fatalf("flushes = %d, want 2 (one per record); writes=%d", flushes, writes)
	}
}

// TestJsonStreamCompactWithJsonIndent proves JsonIndentMiddleware does not
// reformat stream records: both lines stay compact even though ordinary
// WriteJson would be MarshalIndent'ed.
func TestJsonStreamCompactWithJsonIndent(t *testing.T) {
	api, run := newStreamAPI(t, []rest.Middleware{&rest.JsonIndentMiddleware{}}, context.Background(), bufferedSteps())
	ow := newObservableWriter()

	api.MakeHandler().ServeHTTP(ow, streamRequest("/progress", false))

	if run.err != nil {
		t.Fatalf("WriteJsonStream error: %v", run.err)
	}
	if !run.hasInterface {
		t.Fatal("JsonIndent-wrapped writer must implement rest.JsonStreamWriter")
	}
	body := ow.snapshotBody()
	if string(body) != streamTwo {
		t.Fatalf("indented stack produced non-compact stream body: %q", body)
	}
	if bytes.Contains(body, []byte("\n  ")) {
		t.Fatalf("stream records must not contain indentation newlines: %q", body)
	}
	if ct := ow.headerValue("Content-Type"); ct != ndjsonCT {
		t.Fatalf("Content-Type = %q, want %q", ct, ndjsonCT)
	}
}

// TestJsonStreamMiddlewarePermutations runs every relative order of
// RecorderMiddleware, GzipMiddleware and JsonIndentMiddleware through the
// real handler path and checks the NDJSON payload, gzip completeness and
// the exact BYTES_WRITTEN semantics at the recorder's position.
func TestJsonStreamMiddlewarePermutations(t *testing.T) {
	orders := [][]rest.Middleware{
		{&rest.RecorderMiddleware{}, &rest.GzipMiddleware{}, &rest.JsonIndentMiddleware{}},
		{&rest.RecorderMiddleware{}, &rest.JsonIndentMiddleware{}, &rest.GzipMiddleware{}},
		{&rest.GzipMiddleware{}, &rest.RecorderMiddleware{}, &rest.JsonIndentMiddleware{}},
		{&rest.GzipMiddleware{}, &rest.JsonIndentMiddleware{}, &rest.RecorderMiddleware{}},
		{&rest.JsonIndentMiddleware{}, &rest.RecorderMiddleware{}, &rest.GzipMiddleware{}},
		{&rest.JsonIndentMiddleware{}, &rest.GzipMiddleware{}, &rest.RecorderMiddleware{}},
	}

	for _, order := range orders {
		name := middlewareOrderName(order)
		t.Run(name, func(t *testing.T) {
			// Fresh middleware instances per order where state could matter.
			mws := []rest.Middleware{
				&rest.RecorderMiddleware{},
				&rest.GzipMiddleware{},
				&rest.JsonIndentMiddleware{},
			}
			// Reorder the fresh instances according to `order` by type.
			mws = reorderByTypes(mws, order)

			api, run := newStreamAPI(t, mws, context.Background(), bufferedSteps())
			ow := newObservableWriter()
			api.MakeHandler().ServeHTTP(ow, streamRequest("/progress", true))

			if !run.hasInterface {
				t.Fatalf("%s: handler writer does not implement JsonStreamWriter", name)
			}
			if run.err != nil {
				t.Fatalf("%s: stream error: %v", name, run.err)
			}
			if ct := ow.headerValue("Content-Type"); ct != ndjsonCT {
				t.Fatalf("%s: Content-Type = %q, want %q", name, ct, ndjsonCT)
			}
			if code := ow.statusCode(); code != http.StatusOK {
				t.Fatalf("%s: status = %d", name, code)
			}
			if flushes := mustFlushCount(ow); flushes != 2 {
				t.Fatalf("%s: flushes = %d, want 2", name, flushes)
			}

			body := ow.snapshotBody()
			decoded, err := gunzipAll(t, body)
			if err != nil {
				t.Fatalf("%s: final gzip body is not complete: %v (wire=%d bytes)", name, err, len(body))
			}
			if string(decoded) != streamTwo {
				t.Fatalf("%s: decoded body = %q, want %q", name, decoded, streamTwo)
			}

			ri, gi := indexOfMiddleware(order, &rest.RecorderMiddleware{}), indexOfMiddleware(order, &rest.GzipMiddleware{})
			bytesWritten, _ := run.env["BYTES_WRITTEN"].(int64)
			statusCode, _ := run.env["STATUS_CODE"].(int)
			if statusCode != http.StatusOK {
				t.Fatalf("%s: STATUS_CODE env = %d", name, statusCode)
			}

			plainBytes := int64(len(streamTwo))
			var wantBytes int64
			switch {
			case ri < gi:
				// Recorder is closer to the connection than gzip: it counts
				// the compressed bytes it accepted, including the gzip
				// trailer written when GzipMiddleware closes its writer on
				// the normal channel close.
				wantBytes = int64(ow.body.Len())
			default:
				// Recorder sits on the handler side of gzip: the counts it
				// receives are the plain NDJSON record bytes handed to the
				// gzip writer (gzip.Write returns the consumed input length).
				wantBytes = plainBytes
			}
			if bytesWritten != wantBytes {
				t.Fatalf("%s: BYTES_WRITTEN = %d, want %d (recorderIndex=%d gzipIndex=%d wireBytes=%d)",
					name, bytesWritten, wantBytes, ri, gi, ow.body.Len())
			}
			t.Logf("%s: OK decoded=%q BYTES_WRITTEN=%d wire=%d", name, decoded, bytesWritten, ow.body.Len())
		})
	}
}

// TestJsonStreamBarrierFirstRecordVisible uses a channel barrier and an
// observable Flush writer to prove the first complete record (and, with
// gzip, a decompressible first gzip line) is visible before the second value
// is produced or the channel closed.
func TestJsonStreamBarrierFirstRecordVisible(t *testing.T) {
	cases := []struct {
		name        string
		middlewares []rest.Middleware
		gzip        bool
	}{
		{name: "plain-base"},
		{name: "gzip-recorder-outside", middlewares: []rest.Middleware{&rest.RecorderMiddleware{}, &rest.GzipMiddleware{}}, gzip: true},
		{name: "gzip-recorder-inside", middlewares: []rest.Middleware{&rest.GzipMiddleware{}, &rest.RecorderMiddleware{}}, gzip: true},
		{name: "gzip-indent-recorder-order", middlewares: []rest.Middleware{&rest.RecorderMiddleware{}, &rest.JsonIndentMiddleware{}, &rest.GzipMiddleware{}}, gzip: true},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			values := make(chan interface{})
			ctx, cancel := context.WithCancel(context.Background())
			defer cancel()

			api, run := newStreamAPI(t, tc.middlewares, ctx, values)
			ow := newObservableWriter()
			req := streamRequest("/progress", tc.gzip)

			done := make(chan struct{})
			go func() {
				api.MakeHandler().ServeHTTP(ow, req)
				close(done)
			}()

			// Barrier: produce only the first step. The unbuffered send
			// completes once the stream loop has received the value.
			values <- map[string]int{"step": 1}
			ow.waitFlush(t)

			snapshot := ow.snapshotBody()
			if tc.gzip {
				first, err := gunzipAll(t, snapshot)
				if string(first) != streamLine1 {
					t.Fatalf("mid-stream gzip first line = %q (err=%v), want %q", first, err, streamLine1)
				}
				// The gzip footer has not been written yet, so the reader
				// reports ErrUnexpectedEOF after delivering the full line.
				if err != nil && !errors.Is(err, io.ErrUnexpectedEOF) {
					t.Fatalf("mid-stream gzip read error = %v, want io.ErrUnexpectedEOF", err)
				}
			} else {
				if string(snapshot) != streamLine1 {
					t.Fatalf("mid-stream body = %q, want first line %q", snapshot, streamLine1)
				}
			}
			if ct := ow.headerValue("Content-Type"); ct != ndjsonCT {
				t.Fatalf("mid-stream Content-Type = %q, want %q", ct, ndjsonCT)
			}
			if bytes.Contains(snapshot, []byte(`"step":2`)) {
				t.Fatal("second record visible before it was produced")
			}

			// Now produce the second value and close the caller channel.
			values <- map[string]int{"step": 2}
			close(values)

			select {
			case <-done:
			case <-time.After(10 * time.Second):
				t.Fatal("ServeHTTP did not return after channel close")
			}
			if run.err != nil {
				t.Fatalf("stream error after normal close: %v", run.err)
			}

			final := ow.snapshotBody()
			if tc.gzip {
				full, err := gunzipAll(t, final)
				if err != nil {
					t.Fatalf("final gzip body incomplete: %v", err)
				}
				if string(full) != streamTwo {
					t.Fatalf("final decoded = %q, want %q", full, streamTwo)
				}
			} else if string(final) != streamTwo {
				t.Fatalf("final body = %q, want %q", final, streamTwo)
			}
		})
	}
}

// TestJsonStreamCancelWhileWaiting proves cancellation while blocked on the
// next value returns the context error, stops consuming, leaves the caller
// channel open, and (with gzip) leaves a truncated gzip body without the
// trailer because the middleware skips its Close on abort.
func TestJsonStreamCancelWhileWaiting(t *testing.T) {
	cases := []struct {
		name        string
		middlewares []rest.Middleware
		gzip        bool
	}{
		{name: "plain-base"},
		{name: "gzip-recorder-outside", middlewares: []rest.Middleware{&rest.RecorderMiddleware{}, &rest.GzipMiddleware{}}, gzip: true},
		{name: "gzip-recorder-inside", middlewares: []rest.Middleware{&rest.GzipMiddleware{}, &rest.RecorderMiddleware{}}, gzip: true},
	}

	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			// Buffered so the test can probe channel ownership after return.
			values := make(chan interface{}, 2)
			ctx, cancel := context.WithCancel(context.Background())

			api, run := newStreamAPI(t, tc.middlewares, ctx, values)
			ow := newObservableWriter()
			req := streamRequest("/progress", tc.gzip)

			done := make(chan struct{})
			go func() {
				api.MakeHandler().ServeHTTP(ow, req)
				close(done)
			}()

			values <- map[string]int{"step": 1}
			ow.waitFlush(t)
			writesAtBarrier, _ := ow.counts()

			cancel()
			select {
			case <-done:
			case <-time.After(10 * time.Second):
				t.Fatal("ServeHTTP did not return after ctx cancellation")
			}

			if !errors.Is(run.err, context.Canceled) {
				t.Fatalf("stream error = %v, want context.Canceled", run.err)
			}

			writesAfter, _ := ow.counts()
			if writesAfter != writesAtBarrier {
				t.Fatalf("underlying writes grew after abort unwinding: %d -> %d (gzip trailer must not be appended)",
					writesAtBarrier, writesAfter)
			}

			// The method must not have closed or drained the caller channel.
			if len(values) != 0 {
				t.Fatalf("channel len = %d after first record consumed", len(values))
			}
			values <- map[string]int{"step": 2} // panics if the channel was closed
			if len(values) != 1 {
				t.Fatal("channel did not accept the post-cancellation probe value")
			}
			if v := <-values; v != nil {
				_ = v
			}

			body := ow.snapshotBody()
			if tc.gzip {
				first, err := gunzipAll(t, body)
				if string(first) != streamLine1 {
					t.Fatalf("after cancel gzip decoded = %q (err=%v), want only %q", first, err, streamLine1)
				}
				if !errors.Is(err, io.ErrUnexpectedEOF) {
					t.Fatalf("after cancel gzip must be trailer-less/truncated, read err=%v", err)
				}
			} else if string(body) != streamLine1 {
				t.Fatalf("after cancel body = %q, want only first line %q", body, streamLine1)
			}
		})
	}
}

// TestJsonStreamCancelBeforeStart verifies a already-canceled context stops
// before any header, status or body write, even through Recorder+Gzip.
func TestJsonStreamCancelBeforeStart(t *testing.T) {
	ctx, cancel := context.WithCancel(context.Background())
	cancel()

	api, run := newStreamAPI(t,
		[]rest.Middleware{&rest.RecorderMiddleware{}, &rest.GzipMiddleware{}},
		ctx, make(chan interface{}))
	ow := newObservableWriter()

	api.MakeHandler().ServeHTTP(ow, streamRequest("/progress", true))

	if !errors.Is(run.err, context.Canceled) {
		t.Fatalf("error = %v, want context.Canceled", run.err)
	}
	if writes, flushes := ow.counts(); writes != 0 || flushes != 0 {
		t.Fatalf("writer touched after pre-cancel: writes=%d flushes=%d", writes, flushes)
	}
	if code := ow.statusCode(); code != 0 {
		t.Fatalf("status written = %d, want 0 (no WriteHeader)", code)
	}
	if ct := ow.headerValue("Content-Type"); ct != "" {
		t.Fatalf("Content-Type set to %q before commit", ct)
	}
	if got := run.env["STATUS_CODE"]; got != 0 {
		t.Fatalf("Recorder STATUS_CODE = %v, want 0", got)
	}
	if got := run.env["BYTES_WRITTEN"].(int64); got != 0 {
		t.Fatalf("Recorder BYTES_WRITTEN = %d, want 0", got)
	}
}

// TestJsonStreamEmptyChannel verifies an immediately closed channel produces
// no status or body (the stream commits only on the first encoded record).
func TestJsonStreamEmptyChannel(t *testing.T) {
	values := make(chan interface{})
	close(values)

	for _, tc := range []struct {
		name        string
		middlewares []rest.Middleware
		gzip        bool
	}{
		{name: "plain-base"},
		{name: "recorder-gzip", middlewares: []rest.Middleware{&rest.RecorderMiddleware{}, &rest.GzipMiddleware{}}, gzip: true},
	} {
		t.Run(tc.name, func(t *testing.T) {
			api, run := newStreamAPI(t, tc.middlewares, context.Background(), values)
			ow := newObservableWriter()
			api.MakeHandler().ServeHTTP(ow, streamRequest("/progress", tc.gzip))

			if run.err != nil {
				t.Fatalf("empty stream error: %v", run.err)
			}
			if body := ow.snapshotBody(); len(body) != 0 {
				t.Fatalf("empty stream wrote body %q", body)
			}
			if writes, flushes := ow.counts(); writes != 0 || flushes != 0 {
				t.Fatalf("empty stream touched writer: writes=%d flushes=%d", writes, flushes)
			}
			if code := ow.statusCode(); code != 0 {
				t.Fatalf("empty stream wrote status %d", code)
			}
			if ct := ow.headerValue("Content-Type"); ct != "" {
				t.Fatalf("empty stream set Content-Type %q", ct)
			}
		})
	}
}

// TestJsonStreamFirstEncodeFailure commits nothing: the bad first value is
// encoded before any header or write.
func TestJsonStreamFirstEncodeFailure(t *testing.T) {
	values := make(chan interface{}, 1)
	values <- make(chan int) // encoding/json cannot marshal channels
	close(values)

	api, run := newStreamAPI(t,
		[]rest.Middleware{&rest.RecorderMiddleware{}, &rest.GzipMiddleware{}},
		context.Background(), values)
	ow := newObservableWriter()
	api.MakeHandler().ServeHTTP(ow, streamRequest("/progress", true))

	if run.err == nil {
		t.Fatal("expected encoding error for channel value")
	}
	var unsupportedType *json.UnsupportedTypeError
	if !errors.As(run.err, &unsupportedType) {
		t.Fatalf("error = %T %v, want *json.UnsupportedTypeError", run.err, run.err)
	}
	if writes, _ := ow.counts(); writes != 0 {
		t.Fatalf("first encode failure must not write, got %d writes", writes)
	}
	if body := ow.snapshotBody(); len(body) != 0 {
		t.Fatalf("first encode failure wrote body %q", body)
	}
	if code := ow.statusCode(); code != 0 {
		t.Fatalf("first encode failure committed status %d", code)
	}
	if ct := ow.headerValue("Content-Type"); ct != "" {
		t.Fatalf("first encode failure set Content-Type %q", ct)
	}
}

// TestJsonStreamSecondEncodeFailureKeepsFirstRecord checks that a later
// encoding failure returns the original error without appending an error
// document, and that gzip still closes a complete body over the records
// already sent.
func TestJsonStreamSecondEncodeFailureKeepsFirstRecord(t *testing.T) {
	for _, tc := range []struct {
		name        string
		middlewares []rest.Middleware
		gzip        bool
	}{
		{name: "plain-base"},
		{name: "gzip-recorder-outside", middlewares: []rest.Middleware{&rest.RecorderMiddleware{}, &rest.GzipMiddleware{}}, gzip: true},
	} {
		t.Run(tc.name, func(t *testing.T) {
			values := make(chan interface{}, 2)
			values <- map[string]int{"step": 1}
			values <- math.NaN() // json.Marshal fails on NaN
			close(values)

			api, run := newStreamAPI(t, tc.middlewares, context.Background(), values)
			ow := newObservableWriter()
			api.MakeHandler().ServeHTTP(ow, streamRequest("/progress", tc.gzip))

			var unsupported *json.UnsupportedValueError
			if !errors.As(run.err, &unsupported) {
				t.Fatalf("expected original json encoding error, got %T %v", run.err, run.err)
			}
			if flushes := mustFlushCount(ow); flushes != 1 {
				t.Fatalf("flushes = %d, want exactly 1 (only the good record)", flushes)
			}

			body := ow.snapshotBody()
			if tc.gzip {
				first, err := gunzipAll(t, body)
				if err != nil {
					t.Fatalf("gzip body over prior records must finalize cleanly: %v", err)
				}
				if string(first) != streamLine1 {
					t.Fatalf("gzip body = %q, want only %q", first, streamLine1)
				}
				if got := run.env["BYTES_WRITTEN"].(int64); got != int64(len(body)) {
					t.Fatalf("BYTES_WRITTEN = %d, want compressed wire bytes %d (trailer included)", got, len(body))
				}
			} else if string(body) != streamLine1 {
				t.Fatalf("body = %q, want exactly the first complete record", body)
			}
			if bytes.Contains(body, []byte("Error")) || bytes.Contains(body, []byte("NaN")) {
				t.Fatalf("no error JSON or bad value must be appended: %q", body)
			}
		})
	}
}

// TestJsonStreamWriteErrorReturnsOriginal checks the writer boundary: the
// exact underlying error is returned, no flush is attempted after the failed
// write and no error document is appended.
func TestJsonStreamWriteErrorReturnsOriginal(t *testing.T) {
	values := bufferedStepsOne()
	ow := newObservableWriter()
	ow.writeErr = errStreamBoom

	api, run := newStreamAPI(t, []rest.Middleware{&rest.RecorderMiddleware{}}, context.Background(), values)
	api.MakeHandler().ServeHTTP(ow, streamRequest("/progress", false))

	if !errors.Is(run.err, errStreamBoom) {
		t.Fatalf("error = %v, want errors.Is %v", run.err, errStreamBoom)
	}
	if run.err != errStreamBoom {
		t.Fatalf("returned error must be the original writer error, got %T %v", run.err, run.err)
	}
	if _, flushes := ow.counts(); flushes != 0 {
		t.Fatalf("Flush must not run after a failed write, got %d flushes", flushes)
	}
	if body := ow.snapshotBody(); len(body) != 0 {
		t.Fatalf("failed write must not leave buffered payload: %q", body)
	}
}

// TestJsonStreamShortWriteReturnsErrShortWrite verifies the io.Writer
// contract violation (short count with nil error) is reported as
// io.ErrShortWrite.
func TestJsonStreamShortWriteReturnsErrShortWrite(t *testing.T) {
	values := bufferedStepsOne()
	ow := newObservableWriter()
	ow.shortWrite = true

	api, run := newStreamAPI(t, nil, context.Background(), values)
	api.MakeHandler().ServeHTTP(ow, streamRequest("/progress", false))

	if !errors.Is(run.err, io.ErrShortWrite) {
		t.Fatalf("error = %v, want io.ErrShortWrite", run.err)
	}
}

// TestJsonStreamGzipWriteErrorBoundary drives a failing underlying writer
// through the real Recorder+Gzip chain and checks the fault propagates and
// the write boundary stops at the failure path.
func TestJsonStreamGzipWriteErrorBoundary(t *testing.T) {
	values := bufferedStepsOne()
	ow := newObservableWriter()
	ow.failFromCall = 1
	ow.writeErr = errStreamBoom

	api, run := newStreamAPI(t,
		[]rest.Middleware{&rest.RecorderMiddleware{}, &rest.GzipMiddleware{}},
		context.Background(), values)
	api.MakeHandler().ServeHTTP(ow, streamRequest("/progress", true))

	if !errors.Is(run.err, errStreamBoom) {
		t.Fatalf("stream error = %v, want %v", run.err, errStreamBoom)
	}
	writes, flushes := ow.counts()
	if flushes != 0 {
		t.Fatalf("core Flush after record must not run on write error, flushes=%d", flushes)
	}
	if writes == 0 {
		t.Fatal("expected the failing gzip write path to attempt underlying writes")
	}
	// ServeHTTP has fully unwound the middleware chain (including the gzip
	// defer). The abort flag suppresses gzip.Close; assert the faulting
	// writer's last recorded call is one of the failure-path calls by
	// checking the call log ends with the injected error.
	ow.mu.Lock()
	last := ow.calls[len(ow.calls)-1]
	ow.mu.Unlock()
	if !errors.Is(last.err, errStreamBoom) {
		t.Fatalf("last underlying write call error = %v, want %v (a gzip trailer close would add a later call)", last.err, errStreamBoom)
	}
	t.Logf("gzip write-failure boundary: %d underlying write attempts, last err=%v", writes, last.err)
}

// TestJsonStreamJSONPRejected verifies callback JSONP requests never become
// NDJSON: the call fails with an error satisfying errors.Is(http.ErrNotSupported)
// before the channel is read or the response committed, in every relative
// position of JsonpMiddleware in the stack.
func TestJsonStreamJSONPRejected(t *testing.T) {
	orders := [][]rest.Middleware{
		{&rest.JsonpMiddleware{}},
		{&rest.JsonpMiddleware{}, &rest.RecorderMiddleware{}, &rest.GzipMiddleware{}},
		{&rest.RecorderMiddleware{}, &rest.GzipMiddleware{}, &rest.JsonpMiddleware{}},
		{&rest.JsonpMiddleware{}, &rest.JsonIndentMiddleware{}},
	}

	for i, mws := range orders {
		t.Run(fmt.Sprintf("%s#%d", middlewareOrderName(mws), i), func(t *testing.T) {
			values := make(chan interface{}, 1)
			values <- map[string]int{"step": 1}

			api, run := newStreamAPI(t, mws, context.Background(), values)
			ow := newObservableWriter()
			req := streamRequest("/progress?callback=cb", true)

			api.MakeHandler().ServeHTTP(ow, req)

			if !run.hasInterface {
				t.Fatal("handler writer must expose JsonStreamWriter through the built-in chain")
			}
			if !errors.Is(run.err, http.ErrNotSupported) {
				t.Fatalf("stream error = %v, want errors.Is(http.ErrNotSupported)", run.err)
			}
			if writes, flushes := ow.counts(); writes != 0 || flushes != 0 {
				t.Fatalf("JSONP rejection must not write/flush: writes=%d flushes=%d", writes, flushes)
			}
			if code := ow.statusCode(); code != 0 {
				t.Fatalf("JSONP rejection must not commit status, got %d", code)
			}
			if ct := ow.headerValue("Content-Type"); ct != "" {
				t.Fatalf("JSONP rejection must not set Content-Type, got %q", ct)
			}
			if body := ow.snapshotBody(); len(body) != 0 {
				t.Fatalf("JSONP rejection must not write body, got %q", body)
			}

			// The caller-owned channel must be untouched and open.
			select {
			case v, ok := <-values:
				if !ok {
					t.Fatal("WriteJsonStream closed the caller channel")
				}
				if m, _ := v.(map[string]int); m["step"] != 1 {
					t.Fatalf("channel value consumed/altered: %v", v)
				}
			case <-time.After(time.Second):
				t.Fatal("WriteJsonStream consumed the caller's channel before rejecting")
			}
		})
	}
}

// TestJsonStreamJSONPWithoutCallbackPassesThrough verifies the JSONP
// middleware is transparent when no callback parameter is present, including
// with indent and recorder around the stream.
func TestJsonStreamJSONPWithoutCallbackPassesThrough(t *testing.T) {
	api, run := newStreamAPI(t,
		[]rest.Middleware{&rest.JsonpMiddleware{}, &rest.RecorderMiddleware{}, &rest.JsonIndentMiddleware{}},
		context.Background(), bufferedSteps())
	ow := newObservableWriter()

	api.MakeHandler().ServeHTTP(ow, streamRequest("/progress", false))

	if run.err != nil {
		t.Fatalf("no-callback JSONP must pass through: %v", run.err)
	}
	if body := ow.snapshotBody(); string(body) != streamTwo {
		t.Fatalf("body = %q, want compact NDJSON %q", body, streamTwo)
	}
	if ct := ow.headerValue("Content-Type"); ct != ndjsonCT {
		t.Fatalf("Content-Type = %q, want %q (must not be text/javascript)", ct, ndjsonCT)
	}
}

// TestJSONPRegularWriteJsonStillWorks guards the existing JSONP behavior
// next to the new rejection path.
func TestJSONPRegularWriteJsonStillWorks(t *testing.T) {
	api := rest.NewApi()
	api.Use(&rest.JsonpMiddleware{})
	api.SetApp(rest.AppSimple(func(w rest.ResponseWriter, r *rest.Request) {
		if err := w.WriteJson(map[string]int{"step": 1}); err != nil {
			t.Fatal(err)
		}
	}))
	rec := httptest.NewRecorder()
	api.MakeHandler().ServeHTTP(rec, httptest.NewRequest(http.MethodGet, "/progress?callback=cb", nil))

	if rec.Code != http.StatusOK {
		t.Fatalf("code = %d", rec.Code)
	}
	if want := "/**/cb({\"step\":1})"; rec.Body.String() != want {
		t.Fatalf("body = %q, want %q", rec.Body.String(), want)
	}
	if ct := rec.Header().Get("Content-Type"); !bytes.HasPrefix([]byte(ct), []byte("text/javascript")) {
		t.Fatalf("Content-Type = %q, want text/javascript", ct)
	}
}

// customNonStreamWriter is a user-defined ResponseWriter wrapper that does
// not implement JsonStreamWriter. It proves the interface stays optional and
// existing WriteJson usage keeps working with custom writers.
type customNonStreamWriter struct {
	rest.ResponseWriter
}

func TestCustomWriterWithoutStreamInterfaceFallsBackToWriteJson(t *testing.T) {
	api := rest.NewApi()
	api.Use(rest.MiddlewareSimple(func(h rest.HandlerFunc) rest.HandlerFunc {
		return func(w rest.ResponseWriter, r *rest.Request) {
			h(&customNonStreamWriter{ResponseWriter: w}, r)
		}
	}))
	api.SetApp(rest.AppSimple(func(w rest.ResponseWriter, r *rest.Request) {
		if _, ok := w.(rest.JsonStreamWriter); ok {
			t.Fatal("custom wrapper must not implement JsonStreamWriter")
		}
		if err := w.WriteJson(map[string]int{"step": 1}); err != nil {
			t.Fatalf("WriteJson on custom writer failed: %v", err)
		}
	}))
	rec := httptest.NewRecorder()
	api.MakeHandler().ServeHTTP(rec, httptest.NewRequest(http.MethodGet, "/step", nil))

	if rec.Code != http.StatusOK {
		t.Fatalf("code = %d", rec.Code)
	}
	if want := `{"step":1}`; rec.Body.String() != want {
		t.Fatalf("body = %q, want %q", rec.Body.String(), want)
	}
	if ct := rec.Header().Get("Content-Type"); !bytes.HasPrefix([]byte(ct), []byte("application/json")) {
		t.Fatalf("Content-Type = %q, want application/json", ct)
	}
}

// bufferedStepsOne returns a channel carrying exactly the first step.
func bufferedStepsOne() chan interface{} {
	values := make(chan interface{}, 1)
	values <- map[string]int{"step": 1}
	close(values)
	return values
}

func mustFlushCount(w *observableWriter) int {
	_, flushes := w.counts()
	return flushes
}

func middlewareOrderName(mws []rest.Middleware) string {
	parts := make([]string, 0, len(mws))
	for _, mw := range mws {
		switch mw.(type) {
		case *rest.RecorderMiddleware:
			parts = append(parts, "Recorder")
		case *rest.GzipMiddleware:
			parts = append(parts, "Gzip")
		case *rest.JsonIndentMiddleware:
			parts = append(parts, "JsonIndent")
		case *rest.JsonpMiddleware:
			parts = append(parts, "Jsonp")
		default:
			parts = append(parts, fmt.Sprintf("%T", mw))
		}
	}
	return joinStrings(parts, "+")
}

func joinStrings(parts []string, sep string) string {
	out := ""
	for i, p := range parts {
		if i > 0 {
			out += sep
		}
		out += p
	}
	return out
}

// middlewareTypeKey returns a stable key for a middleware concrete type.
func middlewareTypeKey(mw rest.Middleware) string {
	return fmt.Sprintf("%T", mw)
}

// indexOfMiddleware reports the index of the middleware with the same
// concrete type as prototype in the supplied order slice.
func indexOfMiddleware(order []rest.Middleware, prototype rest.Middleware) int {
	key := middlewareTypeKey(prototype)
	for i, mw := range order {
		if middlewareTypeKey(mw) == key {
			return i
		}
	}
	return -1
}

// reorderByTypes takes the fresh canonical trio and returns the instances
// ordered according to the prototype order slice (types only).
func reorderByTypes(fresh []rest.Middleware, order []rest.Middleware) []rest.Middleware {
	byType := map[string]rest.Middleware{}
	for _, mw := range fresh {
		byType[middlewareTypeKey(mw)] = mw
	}
	out := make([]rest.Middleware, 0, len(order))
	for _, mw := range order {
		key := middlewareTypeKey(mw)
		if inst, ok := byType[key]; ok {
			out = append(out, inst)
			delete(byType, key)
		}
	}
	return out
}

// TestJsonStreamViaRouter exercises the full production wiring documented in
// the package doc: Api + MakeRouter route + the Recorder/Gzip/JsonIndent
// stack, reached through Api.MakeHandler(), with a gzip client.
func TestJsonStreamViaRouter(t *testing.T) {
	var env map[string]interface{}
	api := rest.NewApi()
	api.Use(rest.MiddlewareSimple(func(h rest.HandlerFunc) rest.HandlerFunc {
		return func(w rest.ResponseWriter, r *rest.Request) {
			h(w, r)
			env = r.Env
		}
	}))
	api.Use(&rest.RecorderMiddleware{}, &rest.GzipMiddleware{}, &rest.JsonIndentMiddleware{})

	router, err := rest.MakeRouter(rest.Get("/progress", func(w rest.ResponseWriter, r *rest.Request) {
		sw, ok := w.(rest.JsonStreamWriter)
		if !ok {
			t.Fatalf("router handler writer %T does not implement rest.JsonStreamWriter", w)
		}
		values := make(chan interface{}, 2)
		values <- map[string]int{"step": 1}
		values <- map[string]int{"step": 2}
		close(values)
		if err := sw.WriteJsonStream(r.Context(), values); err != nil {
			t.Fatalf("WriteJsonStream: %v", err)
		}
	}))
	if err != nil {
		t.Fatal(err)
	}
	api.SetApp(router)

	rec := httptest.NewRecorder()
	req := httptest.NewRequest(http.MethodGet, "/progress", nil)
	req.Header.Set("Accept-Encoding", "gzip")
	api.MakeHandler().ServeHTTP(rec, req)

	if rec.Code != http.StatusOK {
		t.Fatalf("status = %d, want 200", rec.Code)
	}
	if ct := rec.Header().Get("Content-Type"); ct != ndjsonCT {
		t.Fatalf("Content-Type = %q, want %q", ct, ndjsonCT)
	}
	if ce := rec.Header().Get("Content-Encoding"); ce != "gzip" {
		t.Fatalf("Content-Encoding = %q, want gzip", ce)
	}
	decoded, err := gunzipAll(t, rec.Body.Bytes())
	if err != nil {
		t.Fatalf("final router gzip body incomplete: %v", err)
	}
	if string(decoded) != streamTwo {
		t.Fatalf("decoded body = %q, want %q", decoded, streamTwo)
	}
	// Recorder precedes Gzip in Use order, so it sits outside gzip on the
	// connection side and counts the complete compressed wire body, trailer
	// included.
	if got := env["BYTES_WRITTEN"].(int64); got != int64(rec.Body.Len()) {
		t.Fatalf("BYTES_WRITTEN = %d, want wire bytes %d", got, rec.Body.Len())
	}
	if got := env["STATUS_CODE"].(int); got != http.StatusOK {
		t.Fatalf("STATUS_CODE = %d, want 200", got)
	}
}

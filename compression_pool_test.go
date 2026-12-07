package handlers

import (
	"bytes"
	"compress/flate"
	"compress/gzip"
	"context"
	"errors"
	"io"
	"net/http"
	"net/http/httptest"
	"runtime"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/gorilla/handlers/task_support/taskcheck"
)

// waitFor spins until cond holds. It reports a taskcheck failure on timeout
// and returns false so the caller can abandon the phase cleanly.
func waitFor(c *taskcheck.C, cond func() bool, what string) bool {
	deadline := time.Now().Add(4 * time.Second)
	for !cond() {
		if time.Now().After(deadline) {
			c.Check(false, "timed out waiting for %s", what)
			return false
		}
		runtime.Gosched()
	}
	return true
}

func newPoolRequest(path, encoding string) *http.Request {
	r := httptest.NewRequest(http.MethodGet, path, nil)
	if encoding != "" {
		r.Header.Set(acceptEncoding, encoding)
	}
	return r
}

// asyncServe runs one request in its own goroutine and returns its recorder
// plus a completion channel.
func asyncServe(h http.Handler, r *http.Request) (*httptest.ResponseRecorder, chan struct{}) {
	w := httptest.NewRecorder()
	done := make(chan struct{})
	go func() {
		defer close(done)
		h.ServeHTTP(w, r)
	}()
	return w, done
}

func syncServe(h http.Handler, r *http.Request) *httptest.ResponseRecorder {
	w := httptest.NewRecorder()
	h.ServeHTTP(w, r)
	return w
}

func decodePoolPayload(c *taskcheck.C, encoding string, buf *bytes.Buffer) []byte {
	// Snapshot first: a *bytes.Buffer passed to a reader gets consumed, and
	// a response may be decoded more than once in these tests.
	snapshot := bytes.NewReader(buf.Bytes())
	switch encoding {
	case "gzip":
		z, err := gzip.NewReader(snapshot)
		c.Check(err == nil, "gzip reader: %v", err)
		if err != nil {
			return nil
		}
		out, err := io.ReadAll(z)
		c.Check(err == nil, "gzip decode: %v", err)
		c.Check(z.Close() == nil, "gzip reader close")
		return out
	case "deflate":
		out, err := io.ReadAll(flate.NewReader(snapshot))
		c.Check(err == nil, "deflate decode: %v", err)
		return out
	default:
		return buf.Bytes()
	}
}

func drainStrings(ch chan string, n int) []string {
	out := make([]string, 0, n)
	for i := 0; i < n; i++ {
		out = append(out, <-ch)
	}
	return out
}

// TestPoolAdmission covers the shared concurrency budget, FIFO granting,
// cancellation of the queue head, and identity/Upgrade bypasses.
func TestPoolAdmission(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// Constructor validation.
		_, err := NewCompressionPool(0, 1)
		c.Check(err != nil, "maxActive=0 must be rejected")
		_, err = NewCompressionPool(-3, 0)
		c.Check(err != nil, "negative maxActive must be rejected")
		_, err = NewCompressionPool(1, -1)
		c.Check(err != nil, "negative maxIdle must be rejected")
		pool, err := NewCompressionPool(2, 2)
		c.Check(err == nil, "valid constructor: %v", err)

		release := make(chan struct{})
		entered := make(chan string, 8)
		app := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			entered <- r.URL.Path
			// Bypassed (identity/Upgrade) requests run synchronously on the
			// test goroutine, so only pooled requests wait on the gate.
			if r.URL.Path != "/id" && r.URL.Path != "/up" {
				<-release
			}
			_, _ = io.WriteString(w, "body-"+r.URL.Path)
		})
		hGzip := pool.Handler(app, gzip.BestSpeed)
		hDeflate := pool.Handler(app, flate.BestCompression)

		// Two different encodings/levels on two handlers share one budget.
		wa, ad := asyncServe(hGzip, newPoolRequest("/a", "gzip"))
		if !waitFor(c, func() bool { return pool.Stats().Active == 1 }, "first admission") {
			return
		}
		wb, bd := asyncServe(hDeflate, newPoolRequest("/b", "deflate"))
		if !waitFor(c, func() bool { return pool.Stats().Active == 2 }, "second admission") {
			return
		}
		s := pool.Stats()
		c.Check(s.Active == 2 && s.Waiting == 0, "shared budget saturated: %+v", s)

		// A third request must queue.
		wc, cd := asyncServe(hGzip, newPoolRequest("/c", "gzip"))
		if !waitFor(c, func() bool { return pool.Stats().Waiting == 1 }, "first waiter") {
			return
		}

		// identity requests bypass the saturated pool and are not compressed.
		idRec := syncServe(hGzip, newPoolRequest("/id", ""))
		c.Check(idRec.Body.String() == "body-/id", "identity body passed through: %q", idRec.Body.String())
		c.Check(idRec.Header().Get("Content-Encoding") == "", "identity must not be encoded")
		c.Check(idRec.Header().Get("Vary") == acceptEncoding, "identity still sets Vary: %q", idRec.Header().Get("Vary"))

		// Upgrade requests bypass the pool and the compressor as well.
		upReq := newPoolRequest("/up", "gzip")
		upReq.Header.Set("Upgrade", "websocket")
		upRec := syncServe(hGzip, upReq)
		c.Check(upRec.Header().Get("Content-Encoding") == "", "upgrade must not be encoded")
		c.Check(upRec.Body.String() == "body-/up", "upgrade body passed through")

		s = pool.Stats()
		c.Check(s.Active == 2 && s.Waiting == 1, "bypasses neither hold slots nor queue: %+v", s)

		// A fourth request lines up behind the third.
		wd, dd := asyncServe(hDeflate, newPoolRequest("/d", "deflate"))
		if !waitFor(c, func() bool { return pool.Stats().Waiting == 2 }, "second waiter") {
			return
		}

		close(release)
		for _, done := range []chan struct{}{ad, bd, cd, dd} {
			if !waitFor(c, func() bool {
				select {
				case <-done:
					return true
				default:
					return false
				}
			}, "request completion") {
				return
			}
		}

		// All six applications (four pooled, two bypassed) ran; the two
		// bypasses executed while the pool was saturated.
		ran := map[string]bool{}
		for i := 0; i < 6; i++ {
			ran[<-entered] = true
		}
		for _, path := range []string{"/a", "/b", "/c", "/d", "/id", "/up"} {
			c.Check(ran[path], "application %s ran", path)
		}

		c.Check(string(decodePoolPayload(c, "gzip", wa.Body)) == "body-/a", "a decoded body")
		c.Check(string(decodePoolPayload(c, "deflate", wb.Body)) == "body-/b", "b decoded body")
		c.Check(string(decodePoolPayload(c, "gzip", wc.Body)) == "body-/c", "c decoded body")
		c.Check(string(decodePoolPayload(c, "deflate", wd.Body)) == "body-/d", "d decoded body")

		s = pool.Stats()
		c.Check(s.Active == 0 && s.Waiting == 0, "slots released: %+v", s)
		// Four pooled admissions are accounted for exactly once each as
		// either a fresh creation or a reuse; the idle pool fills to its
		// pool-wide cap. The Created/Reused split itself depends on the
		// order in which the active goroutines happen to finish.
		c.Check(s.Idle == 2, "idle pool reached its cap: %+v", s)
		c.Check(s.Created+s.Reused == 4 && s.Created >= 2 && s.Reused >= 1, "every admission created or reused once: %+v", s)

		// Cancelling the head of the queue must free everyone behind it.
		pool2, err := NewCompressionPool(1, 1)
		c.Check(err == nil, "second pool constructor: %v", err)
		rel2 := make(chan struct{})
		entered2 := make(chan string, 4)
		var bRan int32
		app2 := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			entered2 <- r.URL.Path
			if r.URL.Path == "/a" {
				<-rel2
			}
			if r.URL.Path == "/b" {
				atomic.StoreInt32(&bRan, 1)
			}
			_, _ = io.WriteString(w, r.URL.Path)
		})
		h2 := pool2.Handler(app2, gzip.BestSpeed)

		_, ad2 := asyncServe(h2, newPoolRequest("/a", "gzip"))
		if !waitFor(c, func() bool { return pool2.Stats().Active == 1 }, "active holder") {
			return
		}
		cancelCtx, cancel := context.WithCancel(context.Background())
		defer cancel()
		bReq := newPoolRequest("/b", "gzip").WithContext(cancelCtx)
		wb2, bd2 := asyncServe(h2, bReq)
		if !waitFor(c, func() bool { return pool2.Stats().Waiting == 1 }, "cancellable waiter") {
			return
		}
		_, cd2 := asyncServe(h2, newPoolRequest("/c", "gzip"))
		if !waitFor(c, func() bool { return pool2.Stats().Waiting == 2 }, "second queued waiter") {
			return
		}

		cancel()
		if !waitFor(c, func() bool {
			select {
			case <-bd2:
				return true
			default:
				return false
			}
		}, "cancelled waiter exit") {
			return
		}
		c.Check(wb2.Body.Len() == 0 && len(wb2.Header()) == 0, "cancelled waiter wrote no response")
		c.Check(atomic.LoadInt32(&bRan) == 0, "cancelled waiter never ran the application")
		s = pool2.Stats()
		// b left the queue; c is still waiting for the slot a holds.
		c.Check(s.Active == 1 && s.Waiting == 1, "cancellation released only its queue slot: %+v", s)

		close(rel2)
		for _, done := range []chan struct{}{ad2, cd2} {
			if !waitFor(c, func() bool {
				select {
				case <-done:
					return true
				default:
					return false
				}
			}, "post-cancel completion") {
				return
			}
		}
		order2 := drainStrings(entered2, 2)
		c.Check(order2[0] == "/a" && order2[1] == "/c", "queue continued after head cancellation: %v", order2)

		s = pool2.Stats()
		c.Check(s.Active == 0 && s.Waiting == 0 && s.Idle == 1, "final accounting: %+v", s)
		c.Check(s.Created == 1 && s.Reused == 1, "cancelled request created nothing: %+v", s)

		// Deterministic FIFO: waiters are parked on a per-request barrier so
		// only one can run at a time; the second waiter must stay queued
		// until the first one has fully finished.
		pool3, err := NewCompressionPool(1, 0)
		c.Check(err == nil, "fifo pool constructor: %v", err)
		gates := map[string]chan struct{}{
			"/a": make(chan struct{}),
			"/b": make(chan struct{}),
			"/c": make(chan struct{}),
		}
		var orderMu sync.Mutex
		var order []string
		fifoApp := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			orderMu.Lock()
			order = append(order, r.URL.Path)
			orderMu.Unlock()
			<-gates[r.URL.Path]
			_, _ = io.WriteString(w, r.URL.Path)
		})
		h3 := pool3.Handler(fifoApp, gzip.BestSpeed)

		_, fa := asyncServe(h3, newPoolRequest("/a", "gzip"))
		if !waitFor(c, func() bool { return pool3.Stats().Active == 1 }, "fifo first active") {
			return
		}
		_, fb := asyncServe(h3, newPoolRequest("/b", "gzip"))
		if !waitFor(c, func() bool { return pool3.Stats().Waiting == 1 }, "fifo first waiter") {
			return
		}
		_, fc := asyncServe(h3, newPoolRequest("/c", "gzip"))
		if !waitFor(c, func() bool { return pool3.Stats().Waiting == 2 }, "fifo second waiter") {
			return
		}

		snapshot := func() []string {
			orderMu.Lock()
			defer orderMu.Unlock()
			return append([]string(nil), order...)
		}

		// Finish A; B must be the only request granted next. Wait on the
		// application-entry order itself rather than on pool stats, which
		// flip before B's goroutine reaches its first line.
		close(gates["/a"])
		if !waitFor(c, func() bool {
			select {
			case <-fa:
			default:
				return false
			}
			return len(snapshot()) == 2
		}, "fifo handoff to b") {
			return
		}
		got := snapshot()
		c.Check(got[0] == "/a" && got[1] == "/b", "b admitted before c: %v", got)

		close(gates["/b"])
		if !waitFor(c, func() bool {
			select {
			case <-fb:
			default:
				return false
			}
			return pool3.Stats().Active == 1 && pool3.Stats().Waiting == 0
		}, "fifo handoff to c") {
			return
		}
		close(gates["/c"])
		if !waitFor(c, func() bool {
			select {
			case <-fc:
				return true
			default:
				return false
			}
		}, "fifo final completion") {
			return
		}
		got = snapshot()
		c.Check(len(got) == 3 && got[0] == "/a" && got[1] == "/b" && got[2] == "/c", "strict FIFO order: %v", got)
		c.Check(pool3.Stats().Active == 0 && pool3.Stats().Waiting == 0, "fifo slots released")
	})
}

// TestPoolReuse covers idle matching by encoding and normalized level, the
// pool-wide idle cap, maxIdle=0 retention behavior, and state isolation
// between responses sharing one encoder.
func TestPoolReuse(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		echo := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			_, _ = io.WriteString(w, "payload-"+r.URL.Path)
		})

		// Basic reuse: same encoding and level, distinct response contents.
		pool, err := NewCompressionPool(1, 1)
		c.Check(err == nil, "pool constructor: %v", err)
		h := pool.Handler(echo, gzip.BestSpeed)

		w1 := syncServe(h, newPoolRequest("/one", "gzip"))
		c.Check(string(decodePoolPayload(c, "gzip", w1.Body)) == "payload-/one", "first response content")
		s := pool.Stats()
		c.Check(s.Idle == 1 && s.Created == 1 && s.Reused == 0, "first encoder retained: %+v", s)

		w2 := syncServe(h, newPoolRequest("/two", "gzip"))
		c.Check(string(decodePoolPayload(c, "gzip", w2.Body)) == "payload-/two", "reused encoder has fresh content")
		s = pool.Stats()
		c.Check(s.Created == 1 && s.Reused == 1 && s.Idle == 1, "second request reused encoder: %+v", s)

		// The previous recorder is untouched by the second response, and no
		// bytes from the second response leaked into the first one.
		c.Check(string(decodePoolPayload(c, "gzip", w1.Body)) == "payload-/one", "old writer reference isolated")
		c.Check(!bytes.Contains(w2.Body.Bytes(), []byte("payload-/one")), "no previous payload in new compressed stream")

		// Encoding and level isolation with normalized invalid levels.
		pool2, err := NewCompressionPool(2, 4)
		c.Check(err == nil, "isolation pool constructor: %v", err)
		hGzip1 := pool2.Handler(echo, gzip.BestSpeed)
		hDeflate1 := pool2.Handler(echo, flate.BestSpeed)
		hGzip6 := pool2.Handler(echo, gzip.BestCompression)
		hInvalid := pool2.Handler(echo, 9999) // falls back to DefaultCompression
		hDefault := pool2.Handler(echo, gzip.DefaultCompression)

		syncServe(hGzip1, newPoolRequest("/g1", "gzip"))
		s = pool2.Stats()
		c.Check(s.Created == 1 && s.Idle == 1, "gzip encoder created: %+v", s)

		syncServe(hDeflate1, newPoolRequest("/d1", "deflate"))
		s = pool2.Stats()
		c.Check(s.Created == 2 && s.Reused == 0 && s.Idle == 2, "deflate cannot reuse gzip: %+v", s)

		syncServe(hGzip1, newPoolRequest("/g1b", "gzip"))
		s = pool2.Stats()
		c.Check(s.Created == 2 && s.Reused == 1, "matching gzip reused: %+v", s)

		syncServe(hGzip6, newPoolRequest("/g6", "gzip"))
		s = pool2.Stats()
		c.Check(s.Created == 3 && s.Idle == 3, "different level is a different key: %+v", s)

		invalidRec := syncServe(hInvalid, newPoolRequest("/invalid", "gzip"))
		c.Check(string(decodePoolPayload(c, "gzip", invalidRec.Body)) == "payload-/invalid", "invalid level still compresses")
		s = pool2.Stats()
		c.Check(s.Created == 4 && s.Idle == 4, "normalized default level gets its own key: %+v", s)

		syncServe(hDefault, newPoolRequest("/default", "gzip"))
		s = pool2.Stats()
		c.Check(s.Created == 4 && s.Reused == 2 && s.Idle == 4, "default and invalid levels share one encoder: %+v", s)

		// maxIdle is a pool-wide cap: a second key is dropped when full.
		pool3, err := NewCompressionPool(2, 1)
		c.Check(err == nil, "cap pool constructor: %v", err)
		p3Gzip := pool3.Handler(echo, gzip.BestSpeed)
		p3Deflate := pool3.Handler(echo, flate.BestSpeed)
		syncServe(p3Gzip, newPoolRequest("/g", "gzip"))
		s = pool3.Stats()
		c.Check(s.Idle == 1, "first idle retained: %+v", s)
		syncServe(p3Deflate, newPoolRequest("/d", "deflate"))
		s = pool3.Stats()
		c.Check(s.Idle == 1 && s.Created == 2, "idle cap rejects extra encoder: %+v", s)
		syncServe(p3Gzip, newPoolRequest("/g2", "gzip"))
		s = pool3.Stats()
		c.Check(s.Reused == 1, "retained key still reusable: %+v", s)
		syncServe(p3Deflate, newPoolRequest("/d2", "deflate"))
		s = pool3.Stats()
		c.Check(s.Created == 3 && s.Idle == 1, "uncached key is rebuilt and dropped: %+v", s)

		// maxIdle=0 keeps no idle encoders but still bounds concurrency.
		pool4, err := NewCompressionPool(1, 0)
		c.Check(err == nil, "no-retention pool constructor: %v", err)
		h4 := pool4.Handler(echo, gzip.BestSpeed)
		syncServe(h4, newPoolRequest("/x", "gzip"))
		syncServe(h4, newPoolRequest("/y", "gzip"))
		s = pool4.Stats()
		c.Check(s.Idle == 0 && s.Created == 2 && s.Reused == 0, "nothing retained with maxIdle=0: %+v", s)

		gate := make(chan struct{})
		blocking := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			<-gate
			_, _ = io.WriteString(w, "held")
		})
		hb := pool4.Handler(blocking, gzip.BestSpeed)
		_, d1 := asyncServe(hb, newPoolRequest("/hold", "gzip"))
		if !waitFor(c, func() bool { return pool4.Stats().Active == 1 }, "no-retention active slot") {
			return
		}
		_, d2 := asyncServe(hb, newPoolRequest("/wait", "gzip"))
		if !waitFor(c, func() bool { return pool4.Stats().Waiting == 1 }, "no-retention queueing") {
			return
		}
		c.Check(pool4.Stats().Active == 1, "concurrency still bounded with maxIdle=0")
		close(gate)
		if !waitFor(c, func() bool {
			select {
			case <-d1:
			default:
				return false
			}
			select {
			case <-d2:
				return true
			default:
				return false
			}
		}, "no-retention drain") {
			return
		}
		c.Check(pool4.Stats().Active == 0 && pool4.Stats().Waiting == 0, "no-retention slots released")
	})
}

// failResponseWriter is a ResponseWriter whose underlying writes can be made
// to fail, short-write, or be driven through Flush/ReadFrom.
type failResponseWriter struct {
	header     http.Header
	fail       bool
	short      bool
	flushCount int
	buf        bytes.Buffer
}

func (f *failResponseWriter) Header() http.Header {
	if f.header == nil {
		f.header = http.Header{}
	}
	return f.header
}

func (f *failResponseWriter) WriteHeader(int) {}

func (f *failResponseWriter) Write(b []byte) (int, error) {
	if f.fail {
		return 0, errors.New("synthetic underlying write failure")
	}
	if f.short {
		n := 1
		if len(b) == 0 {
			n = 0
		}
		_, _ = f.buf.Write(b[:n])
		return n, nil
	}
	return f.buf.Write(b)
}

func (f *failResponseWriter) Flush() {
	f.flushCount++
}

// ReadFrom keeps the io.ReaderFrom capability so httpsnoop routes io.Copy
// through the pool's ReadFrom hook.
func (f *failResponseWriter) ReadFrom(r io.Reader) (int64, error) {
	return f.buf.ReadFrom(r)
}

// errAfterReader yields a few successful reads and then fails.
type errAfterReader struct{ remaining int }

func (e *errAfterReader) Read(p []byte) (int, error) {
	if e.remaining <= 0 {
		return 0, io.ErrUnexpectedEOF
	}
	e.remaining--
	return copy(p, []byte("read-from-failure")), nil
}

// newFailurePool gives each failure scenario a clean pool whose Created
// counter starts at zero, so discard accounting is unambiguous.
func newFailurePool(c *taskcheck.C) (*CompressionPool, http.Handler) {
	pool, err := NewCompressionPool(1, 2)
	c.Check(err == nil, "failure pool constructor: %v", err)
	echo := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		_, _ = io.WriteString(w, "healthy-"+r.URL.Path)
	})
	return pool, pool.Handler(echo, gzip.BestSpeed)
}

// TestPoolFailure covers tail-only Close failures, Flush/ReadFrom failures,
// short writes without errors, panic propagation, and continued pool use
// after each failure.
func TestPoolFailure(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// 1. Only the final Close fails: every application write succeeds.
		pool, h := newFailurePool(c)
		fw := &failResponseWriter{}
		tailApp := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			n, err := io.WriteString(w, "tail-only-failure")
			c.Check(err == nil && n == len("tail-only-failure"), "app writes succeed before Close: n=%d err=%v", n, err)
			fw.fail = true
		})
		ht := pool.Handler(tailApp, gzip.BestSpeed)
		req := newPoolRequest("/tail", "gzip")
		ht.ServeHTTP(fw, req)
		s := pool.Stats()
		c.Check(s.Active == 0 && s.Idle == 0, "tail failure released slot and dropped encoder: %+v", s)

		healthy := syncServe(h, newPoolRequest("/after-tail", "gzip"))
		c.Check(string(decodePoolPayload(c, "gzip", healthy.Body)) == "healthy-/after-tail", "pool serves after tail failure")
		s = pool.Stats()
		c.Check(s.Created == 2, "failed encoder was rebuilt rather than reused: %+v", s)

		// 2. Flush path failure discards the encoder while keeping Flusher.
		pool, h = newFailurePool(c)
		fw = &failResponseWriter{}
		flushApp := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			if _, ok := w.(http.Flusher); !ok {
				c.Check(false, "wrapped writer lost http.Flusher")
			}
			_, _ = io.WriteString(w, repeat("flush-block", 8))
			fw.fail = true
			w.(http.Flusher).Flush()
		})
		pool.Handler(flushApp, gzip.BestSpeed).ServeHTTP(fw, newPoolRequest("/flush", "gzip"))
		c.Check(fw.flushCount == 1, "underlying Flush still invoked once")
		s = pool.Stats()
		c.Check(s.Active == 0 && s.Idle == 0, "flush failure dropped encoder: %+v", s)
		healthy = syncServe(h, newPoolRequest("/after-flush", "gzip"))
		c.Check(string(decodePoolPayload(c, "gzip", healthy.Body)) == "healthy-/after-flush", "pool serves after flush failure")
		c.Check(pool.Stats().Created == 2, "flush-failed encoder rebuilt: %+v", pool.Stats())

		// 3. ReadFrom (io.Copy) failure discards the encoder.
		pool, h = newFailurePool(c)
		fw = &failResponseWriter{}
		rfApp := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			if _, ok := w.(io.ReaderFrom); !ok {
				c.Check(false, "wrapped writer lost io.ReaderFrom")
			}
			n, err := io.Copy(w, &errAfterReader{remaining: 3})
			c.Check(err != nil, "ReadFrom surfaced reader error")
			c.Check(n > 0, "ReadFrom copied bytes before failing: %d", n)
		})
		pool.Handler(rfApp, gzip.BestSpeed).ServeHTTP(fw, newPoolRequest("/rf", "gzip"))
		s = pool.Stats()
		c.Check(s.Active == 0 && s.Idle == 0, "read-from failure dropped encoder: %+v", s)
		healthy = syncServe(h, newPoolRequest("/after-rf", "gzip"))
		c.Check(string(decodePoolPayload(c, "gzip", healthy.Body)) == "healthy-/after-rf", "pool serves after read-from failure")
		c.Check(pool.Stats().Created == 2, "read-from-failed encoder rebuilt: %+v", pool.Stats())

		// 4. Short write with a nil error is still a failure, even ignored.
		pool, h = newFailurePool(c)
		fw = &failResponseWriter{short: true}
		shortApp := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			// The application ignores the error, but the pool must still
			// notice the short write and retire the encoder.
			_, _ = w.Write([]byte("ignored-short-write"))
		})
		pool.Handler(shortApp, gzip.BestSpeed).ServeHTTP(fw, newPoolRequest("/short", "gzip"))
		s = pool.Stats()
		c.Check(s.Active == 0 && s.Idle == 0, "short write dropped encoder: %+v", s)
		healthy = syncServe(h, newPoolRequest("/after-short", "gzip"))
		c.Check(string(decodePoolPayload(c, "gzip", healthy.Body)) == "healthy-/after-short", "pool serves after short write")
		c.Check(pool.Stats().Created == 2, "short-write encoder rebuilt: %+v", pool.Stats())

		// 5. Application panic propagates unchanged, frees the slot and
		//    discards the encoder; the pool stays usable afterwards.
		pool, h = newFailurePool(c)
		panicApp := http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			panic("kaboom")
		})
		ph := pool.Handler(panicApp, gzip.BestSpeed)
		func() {
			defer func() {
				c.Check(recover() == "kaboom", "panic propagated unchanged")
			}()
			ph.ServeHTTP(httptest.NewRecorder(), newPoolRequest("/panic", "gzip"))
			c.Check(false, "panic should have propagated")
		}()
		s = pool.Stats()
		c.Check(s.Active == 0 && s.Idle == 0, "panic released slot and dropped encoder: %+v", s)
		healthy = syncServe(h, newPoolRequest("/after-panic", "gzip"))
		c.Check(string(decodePoolPayload(c, "gzip", healthy.Body)) == "healthy-/after-panic", "pool serves after panic")
		c.Check(pool.Stats().Created == 2, "panic encoder rebuilt: %+v", pool.Stats())
	})
}

func repeat(s string, n int) string {
	out := make([]byte, 0, len(s)*n)
	for i := 0; i < n; i++ {
		out = append(out, s...)
	}
	return string(out)
}

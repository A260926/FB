// Copyright 2013 The Gorilla Authors. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package handlers

import (
	"compress/flate"
	"compress/gzip"
	"context"
	"errors"
	"io"
	"net/http"
	"strings"
	"sync"

	"github.com/felixge/httpsnoop"
)

const (
	poolGzipEncoding  = "gzip"
	poolFlateEncoding = "deflate"
)

// CompressionPoolStats is a concurrency-safe point-in-time snapshot of a
// CompressionPool.
type CompressionPoolStats struct {
	// Active is the number of encoders currently held by in-flight requests.
	Active int
	// Waiting is the number of requests queued for a free encoder.
	Waiting int
	// Idle is the number of encoders retained for reuse.
	Idle int
	// Created counts encoders that were actually constructed.
	Created uint64
	// Reused counts the number of times an existing encoder was handed out
	// instead of constructing a new one.
	Reused uint64
}

// poolKey identifies the exact encoder configuration an idle entry or a
// waiter needs. Levels are normalized before they reach this type.
type poolKey struct {
	encoding string
	level    int
}

// CompressionPool bounds the number of gzip/deflate response encoders that
// are active at the same time. Every handler returned by the pool shares the
// same budget, regardless of encoding or compression level.
type CompressionPool struct {
	mu        sync.Mutex
	maxActive int
	maxIdle   int
	active    int
	idle      []*pooledEncoder
	queue     []*poolWaiter
	created   uint64
	reused    uint64
}

// poolWaiter is one FIFO queue entry. After grant the encoder (which may be
// nil to signal "build a fresh one") is published via pe and ch is closed.
type poolWaiter struct {
	key poolKey
	ch  chan struct{}
	pe  *pooledEncoder
}

// pooledEncoder wraps one gzip/deflate writer together with the key it can
// only be reused under.
type pooledEncoder struct {
	encoding   string
	level      int
	compressor io.WriteCloser
}

// reset re-initializes the output destination and the compression state so
// that nothing from a previous response (payload, sticky error, writer
// reference) leaks into the next one.
func (pe *pooledEncoder) reset(w io.Writer) {
	pe.compressor.(interface{ Reset(io.Writer) }).Reset(w)
}

// poolCompressWriter sits between the compressor and the live
// ResponseWriter. It records every failure, including a short write that
// reports no error; once marked, the owning encoder is never pooled again,
// even when the application ignores the returned error.
type poolCompressWriter struct {
	w      io.Writer
	failed bool
}

func (pw *poolCompressWriter) Write(b []byte) (int, error) {
	n, err := pw.w.Write(b)
	if err != nil || n != len(b) {
		pw.failed = true
		if err == nil {
			err = io.ErrShortWrite
		}
	}
	return n, err
}

// poolResponseWriter mirrors compressResponseWriter, but every data path
// records failures on the poolCompressWriter that owns the encoder.
type poolResponseWriter struct {
	w          http.ResponseWriter
	pw         *poolCompressWriter
	compressor io.WriteCloser
}

func (cw *poolResponseWriter) WriteHeader(c int) {
	cw.w.Header().Del("Content-Length")
	cw.w.WriteHeader(c)
}

func (cw *poolResponseWriter) Write(b []byte) (int, error) {
	h := cw.w.Header()
	if h.Get("Content-Type") == "" {
		h.Set("Content-Type", http.DetectContentType(b))
	}
	h.Del("Content-Length")

	n, err := cw.compressor.Write(b)
	if err != nil {
		cw.pw.failed = true
	}
	return n, err
}

func (cw *poolResponseWriter) ReadFrom(r io.Reader) (int64, error) {
	n, err := io.Copy(cw.compressor, r)
	if err != nil {
		cw.pw.failed = true
	}
	return n, err
}

func (cw *poolResponseWriter) Flush() {
	// Flush compressed data if compressor supports it.
	if f, ok := cw.compressor.(flusher); ok {
		if err := f.Flush(); err != nil {
			cw.pw.failed = true
		}
	}
	// Flush HTTP response.
	if f, ok := cw.w.(http.Flusher); ok {
		f.Flush()
	}
}

// NewCompressionPool creates a pool that allows at most maxActive encoders to
// be active concurrently and retains at most maxIdle idle encoders. A
// maxIdle of zero still bounds concurrency but keeps no idle encoders.
func NewCompressionPool(maxActive, maxIdle int) (*CompressionPool, error) {
	if maxActive <= 0 {
		return nil, errors.New("handlers: NewCompressionPool: maxActive must be greater than zero")
	}
	if maxIdle < 0 {
		return nil, errors.New("handlers: NewCompressionPool: maxIdle must not be negative")
	}
	return &CompressionPool{
		maxActive: maxActive,
		maxIdle:   maxIdle,
	}, nil
}

// Stats returns a concurrency-safe snapshot of the pool counters.
func (p *CompressionPool) Stats() CompressionPoolStats {
	p.mu.Lock()
	defer p.mu.Unlock()
	return CompressionPoolStats{
		Active:  p.active,
		Waiting: len(p.queue),
		Idle:    len(p.idle),
		Created: p.created,
		Reused:  p.reused,
	}
}

// normalizeLevel mirrors the level fallback used by CompressHandlerLevel.
func normalizeLevel(level int) int {
	if level < gzip.DefaultCompression || level > gzip.BestCompression {
		return gzip.DefaultCompression
	}
	return level
}

// Handler wraps h with gzip/deflate compression backed by the pool. It keeps
// the encoding selection, invalid-level fallback, Upgrade bypass, Vary header
// and streaming behavior of CompressHandlerLevel.
func (p *CompressionPool) Handler(h http.Handler, level int) http.Handler {
	level = normalizeLevel(level)

	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		// Detect what encoding to use without touching the ResponseWriter:
		// a request that ends up waiting must leave no trace if it is
		// cancelled before being admitted.
		var encoding string
		for _, curEnc := range strings.Split(r.Header.Get(acceptEncoding), ",") {
			curEnc = strings.TrimSpace(curEnc)
			if curEnc == poolGzipEncoding || curEnc == poolFlateEncoding {
				encoding = curEnc
				break
			}
		}

		// identity requests and Upgrade connections neither consume pool
		// capacity nor wait behind compressed traffic.
		if encoding == "" || r.Header.Get("Upgrade") != "" {
			// Always add Accept-Encoding to Vary to prevent intermediate
			// caches corruption, matching CompressHandlerLevel.
			w.Header().Add("Vary", acceptEncoding)
			h.ServeHTTP(w, r)
			return
		}

		key := poolKey{encoding: encoding, level: level}
		pe, granted := p.acquire(r.Context(), key)
		if !granted {
			// Cancelled while queued: the application must not run and no
			// response header or body may be written.
			return
		}
		if pe == nil {
			pe = p.makeEncoder(encoding, level)
		}

		// The slot is held from here until the application has returned, the
		// encoder has been Closed and cleanup has finished -- it is never
		// released after the last Write alone.
		completed := false
		defer func() {
			if rec := recover(); rec != nil {
				// Reclaim the slot, discard the encoder and propagate the
				// original panic unchanged.
				p.release(pe, true)
				panic(rec)
			}
			if !completed {
				// Defensive: any exit that did not run the normal cleanup
				// still frees exactly one slot and drops the encoder.
				p.release(pe, true)
			}
		}()

		pw := &poolCompressWriter{w: w}
		// Re-initialize the output end and the coding state for this response.
		pe.reset(pw)

		w.Header().Add("Vary", acceptEncoding)
		w.Header().Set("Content-Encoding", encoding)
		r.Header.Del(acceptEncoding)

		cw := &poolResponseWriter{
			w:          w,
			pw:         pw,
			compressor: pe.compressor,
		}

		wrapped := httpsnoop.Wrap(w, httpsnoop.Hooks{
			Write: func(httpsnoop.WriteFunc) httpsnoop.WriteFunc {
				return cw.Write
			},
			WriteHeader: func(httpsnoop.WriteHeaderFunc) httpsnoop.WriteHeaderFunc {
				return cw.WriteHeader
			},
			Flush: func(httpsnoop.FlushFunc) httpsnoop.FlushFunc {
				return cw.Flush
			},
			ReadFrom: func(httpsnoop.ReadFromFunc) httpsnoop.ReadFromFunc {
				return cw.ReadFrom
			},
		})

		h.ServeHTTP(wrapped, r)

		// Close exactly once on the normal path; its error (and any error
		// recorded by the data paths) decides whether the encoder survives.
		closeErr := pe.compressor.Close()
		completed = true
		p.release(pe, closeErr != nil || pw.failed)
	})
}

// makeEncoder constructs a fresh encoder for the given (encoding, level)
// pair and accounts for its creation.
func (p *CompressionPool) makeEncoder(encoding string, level int) *pooledEncoder {
	var compressor io.WriteCloser
	if encoding == poolGzipEncoding {
		compressor, _ = gzip.NewWriterLevel(io.Discard, level)
	} else {
		compressor, _ = flate.NewWriter(io.Discard, level)
	}
	pe := &pooledEncoder{
		encoding:   encoding,
		level:      level,
		compressor: compressor,
	}

	p.mu.Lock()
	p.created++
	p.mu.Unlock()
	return pe
}

// acquire checks out an encoder matching key, or returns nil meaning the
// caller must construct a fresh one against a slot it already owns. The
// second result is false when the request gave up while queued because its
// context ended; in that case the application is never called and no slot is
// held.
func (p *CompressionPool) acquire(ctx context.Context, key poolKey) (*pooledEncoder, bool) {
	p.mu.Lock()
	// A waiter already in line has priority: an idle encoder or a free slot
	// must never let a newcomer jump the FIFO queue.
	if len(p.queue) == 0 {
		if pe := p.takeIdleLocked(key); pe != nil {
			p.reused++
			p.active++
			p.mu.Unlock()
			return pe, true
		}
		if p.active < p.maxActive {
			p.active++
			p.mu.Unlock()
			return nil, true
		}
	}

	w := &poolWaiter{key: key, ch: make(chan struct{})}
	p.queue = append(p.queue, w)
	p.mu.Unlock()

	select {
	case <-w.ch:
		// The grant won; pe is a reusable encoder or nil (build a fresh one).
		return w.pe, true
	case <-ctx.Done():
		p.mu.Lock()
		for i, qw := range p.queue {
			if qw == w {
				// Cancellation won: leave the queue without holding a slot
				// and without touching the ResponseWriter.
				p.queue = append(p.queue[:i], p.queue[i+1:]...)
				p.mu.Unlock()
				return nil, false
			}
		}
		p.mu.Unlock()
		// A grant raced the cancellation and already dequeued us; the slot
		// is ours and must be released exactly once later.
		<-w.ch
		return w.pe, true
	}
}

// release returns one slot. When the encoder stayed healthy and the idle
// budget allows, it is retained under its (encoding, level) key; otherwise it
// is discarded. The head of the FIFO queue is then granted the free slot.
func (p *CompressionPool) release(pe *pooledEncoder, failed bool) {
	p.mu.Lock()
	defer p.mu.Unlock()

	p.active--
	if !failed && p.maxIdle > 0 && len(p.idle) < p.maxIdle {
		p.idle = append(p.idle, pe)
	}
	p.grantLocked()
}

// grantLocked advances the FIFO queue while slots are available. A waiter is
// satisfied with an idle encoder matching its key when one exists; otherwise
// it receives nil and builds a fresh encoder. The application and its writers
// are never invoked while the pool lock is held.
func (p *CompressionPool) grantLocked() {
	for p.active < p.maxActive && len(p.queue) > 0 {
		w := p.queue[0]
		p.queue = p.queue[1:]

		var pe *pooledEncoder
		if idler := p.takeIdleLocked(w.key); idler != nil {
			pe = idler
			p.reused++
		}
		p.active++
		w.pe = pe
		close(w.ch)
	}
}

// takeIdleLocked removes and returns an idle encoder matching key, if any.
func (p *CompressionPool) takeIdleLocked(key poolKey) *pooledEncoder {
	for i, pe := range p.idle {
		if pe.encoding == key.encoding && pe.level == key.level {
			p.idle = append(p.idle[:i], p.idle[i+1:]...)
			return pe
		}
	}
	return nil
}

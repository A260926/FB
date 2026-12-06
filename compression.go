// Copyright 2017 The Gorilla WebSocket Authors. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package websocket

import (
	"compress/flate"
	"errors"
	"io"
	"strings"
	"sync"
)

const (
	minCompressionLevel     = -2 // flate.HuffmanOnly not defined in Go < 1.6
	maxCompressionLevel     = flate.BestCompression
	defaultCompressionLevel = 1

	// maxContextTakeoverHistory is the size of the LZ77 sliding window retained
	// by each direction of a connection when context takeover is enabled. The
	// window size is 32KiB, corresponding to the 15 bit window negotiated for
	// permessage-deflate.
	maxContextTakeoverHistory = 1 << 15
)

var (
	flateWriterPools [maxCompressionLevel - minCompressionLevel + 1]sync.Pool
	flateReaderPool  = sync.Pool{New: func() interface{} {
		return flate.NewReader(nil)
	}}
)

func decompressNoContextTakeover(r io.Reader) io.ReadCloser {
	const tail =
	// Add four bytes as specified in RFC
	"\x00\x00\xff\xff" +
		// Add final block to squelch unexpected EOF error from flate reader.
		"\x01\x00\x00\xff\xff"

	fr, _ := flateReaderPool.Get().(io.ReadCloser)
	mr := io.MultiReader(r, strings.NewReader(tail))
	if err := fr.(flate.Resetter).Reset(mr, nil); err != nil {
		// Reset never fails, but handle error in case that changes.
		fr = flate.NewReader(mr)
	}
	return &flateReadWrapper{fr}
}

func isValidCompressionLevel(level int) bool {
	return minCompressionLevel <= level && level <= maxCompressionLevel
}

func compressNoContextTakeover(w io.WriteCloser, level int) io.WriteCloser {
	p := &flateWriterPools[level-minCompressionLevel]
	tw := &truncWriter{w: w}
	fw, _ := p.Get().(*flate.Writer)
	if fw == nil {
		fw, _ = flate.NewWriter(tw, level)
	} else {
		fw.Reset(tw)
	}
	return &flateWriteWrapper{fw: fw, tw: tw, p: p}
}

// truncWriter is an io.Writer that writes all but the last four bytes of the
// stream to another io.Writer.
type truncWriter struct {
	w io.WriteCloser
	n int
	p [4]byte
}

func (w *truncWriter) Write(p []byte) (int, error) {
	n := 0

	// fill buffer first for simplicity.
	if w.n < len(w.p) {
		n = copy(w.p[w.n:], p)
		p = p[n:]
		w.n += n
		if len(p) == 0 {
			return n, nil
		}
	}

	m := len(p)
	if m > len(w.p) {
		m = len(w.p)
	}

	if nn, err := w.w.Write(w.p[:m]); err != nil {
		return n + nn, err
	}

	copy(w.p[:], w.p[m:])
	copy(w.p[len(w.p)-m:], p[len(p)-m:])
	nn, err := w.w.Write(p[:len(p)-m])
	return n + nn, err
}

type flateWriteWrapper struct {
	fw *flate.Writer
	tw *truncWriter
	p  *sync.Pool
}

func (w *flateWriteWrapper) Write(p []byte) (int, error) {
	if w.fw == nil {
		return 0, errWriteClosed
	}
	return w.fw.Write(p)
}

func (w *flateWriteWrapper) Close() error {
	if w.fw == nil {
		return errWriteClosed
	}
	err1 := w.fw.Flush()
	w.p.Put(w.fw)
	w.fw = nil
	if w.tw.p != [4]byte{0, 0, 0xff, 0xff} {
		return errors.New("websocket: internal error, unexpected bytes at end of flate stream")
	}
	err2 := w.tw.w.Close()
	if err1 != nil {
		return err1
	}
	return err2
}

type flateReadWrapper struct {
	fr io.ReadCloser
}

func (r *flateReadWrapper) Read(p []byte) (int, error) {
	if r.fr == nil {
		return 0, io.ErrClosedPipe
	}
	n, err := r.fr.Read(p)
	if err == io.EOF {
		// Preemptively place the reader back in the pool. This helps with
		// scenarios where the application does not call NextReader() soon after
		// this final read.
		r.Close()
	}
	return n, err
}

func (r *flateReadWrapper) Close() error {
	if r.fr == nil {
		return io.ErrClosedPipe
	}
	err := r.fr.Close()
	flateReaderPool.Put(r.fr)
	r.fr = nil
	return err
}

// appendWindow appends data to the retained sliding window, keeping at most
// maxContextTakeoverHistory bytes (the 15 bit window negotiated for
// permessage-deflate).
func appendWindow(history *[]byte, data []byte) {
	if len(data) == 0 {
		return
	}
	// Bound the initial allocation even for very large messages; the
	// resulting window never exceeds maxContextTakeoverHistory.
	capacity := len(*history) + len(data)
	if capacity > 2*maxContextTakeoverHistory {
		capacity = 2 * maxContextTakeoverHistory
	}
	h := make([]byte, 0, capacity)
	h = append(h, *history...)
	h = append(h, data...)
	if len(h) > maxContextTakeoverHistory {
		// Copy into an exactly sized slice so the discarded prefix's backing
		// array is not retained.
		window := make([]byte, maxContextTakeoverHistory)
		copy(window, h[len(h)-maxContextTakeoverHistory:])
		h = window
	}
	*history = h
}

// contextTakeoverWriter compresses messages while retaining a sliding window
// of the uncompressed data across messages (RFC 7692 "context takeover").
//
// Each message is compressed as an independent deflate stream whose initial
// dictionary is the tail of the data compressed by previous messages on this
// connection. This is interoperable with peers that keep a single continuous
// deflate stream: a fresh writer primed with the same window produces a stream
// that decodes identically whether it is appended to the retained context or
// decoded on its own with the retained context as a preset dictionary.
//
// A contextTakeoverWriter is used for exactly one message.
type contextTakeoverWriter struct {
	history *[]byte
	fw      *flate.Writer
	tw      *truncWriter
	payload []byte // uncompressed bytes written to this message
}

func newContextTakeoverWriter(w io.WriteCloser, level int, history *[]byte) *contextTakeoverWriter {
	dict := snapshotHistory(*history)
	ctw := &contextTakeoverWriter{history: history}
	ctw.tw = &truncWriter{w: w}
	fw, err := flate.NewWriterDict(ctw.tw, level, dict)
	if err != nil {
		// SetCompressionLevel has already validated the level. Fall back to
		// the default level if flate rejects the value anyway.
		fw, _ = flate.NewWriterDict(ctw.tw, defaultCompressionLevel, dict)
	}
	ctw.fw = fw
	return ctw
}

// snapshotHistory returns a private copy of the retained window so that a
// writer is unaffected by messages that finish while it is still open.
func snapshotHistory(history []byte) []byte {
	if len(history) == 0 {
		return nil
	}
	dict := make([]byte, len(history))
	copy(dict, history)
	return dict
}

func (w *contextTakeoverWriter) Write(p []byte) (int, error) {
	if w.fw == nil {
		return 0, errWriteClosed
	}
	n, err := w.fw.Write(p)
	// flate.Writer reports a short write only on error, but keep the bytes
	// that were accepted so the retained window matches the compressed
	// stream exactly.
	w.payload = append(w.payload, p[:n]...)
	return n, err
}

func (w *contextTakeoverWriter) Close() error {
	if w.fw == nil {
		return errWriteClosed
	}
	// Flush instead of closing: Close would append the final deflate block,
	// while RFC 7692 expects the message stream to remain open. Flush leaves
	// the stream resumable and emits a trailing empty stored block, whose
	// final four bytes truncWriter removes.
	err1 := w.fw.Flush()
	w.fw = nil
	if err1 != nil {
		_ = w.tw.w.Close()
		return err1
	}
	if w.tw.p != [4]byte{0, 0, 0xff, 0xff} {
		_ = w.tw.w.Close()
		return errors.New("websocket: internal error, unexpected bytes at end of flate stream")
	}
	// Advance the retained window with this message's uncompressed bytes.
	// Write copied the accepted bytes into payload, so the window is
	// independent of any later reuse of the caller's slice.
	appendWindow(w.history, w.payload)
	return w.tw.w.Close()
}

// contextTakeoverReader decompresses messages that may reference data from
// previous messages in the same direction. It records the uncompressed bytes
// it produces so that a subsequent message can be decoded.
type contextTakeoverReader struct {
	history  *[]byte
	fr       io.ReadCloser
	consumed []byte
	finished bool
}

func newContextTakeoverReader(r io.Reader, history *[]byte) *contextTakeoverReader {
	const tail =
	// Add four bytes as specified in RFC.
	"\x00\x00\xff\xff" +
		// Add final block to squelch unexpected EOF error from flate reader.
		"\x01\x00\x00\xff\xff"

	dict := snapshotHistory(*history)
	fr := flate.NewReaderDict(io.MultiReader(r, strings.NewReader(tail)), dict)
	return &contextTakeoverReader{history: history, fr: fr}
}

func (r *contextTakeoverReader) Read(p []byte) (int, error) {
	if r.fr == nil {
		return 0, io.ErrClosedPipe
	}
	n, err := r.fr.Read(p)
	if n > 0 {
		r.consumed = append(r.consumed, p[:n]...)
	}
	if err == io.EOF {
		// The application consumed the whole message. Record it immediately so
		// the next reader sees the history even if Close is called later.
		r.finish()
	}
	return n, err
}

func (r *contextTakeoverReader) finish() {
	if r.finished {
		return
	}
	r.finished = true
	appendWindow(r.history, r.consumed)
	if r.fr != nil {
		_ = r.fr.Close()
		r.fr = nil
	}
}

// Close consumes the remainder of the compressed message before releasing the
// reader. Applications may stop reading a message early and call NextReader;
// draining here advances the receiver's history through the full message so
// later messages that reference it still decode correctly.
func (r *contextTakeoverReader) Close() error {
	if r.finished {
		return nil
	}
	if r.fr == nil {
		r.finished = true
		return io.ErrClosedPipe
	}

	var err error
	buf := make([]byte, 4096)
	for {
		_, err = r.Read(buf)
		if err == io.EOF {
			// Read already finished the message and recorded its history.
			return nil
		}
		if err != nil {
			// A corrupt message must not extend the history, and the error
			// becomes the connection's permanent read error.
			r.finished = true
			if r.fr != nil {
				_ = r.fr.Close()
				r.fr = nil
			}
			return err
		}
	}
}

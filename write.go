//go:build !js

package websocket

import (
	"bufio"
	"compress/flate"
	"context"
	"crypto/rand"
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"net"
	"time"

	"github.com/coder/websocket/internal/bpool"
	"github.com/coder/websocket/internal/errd"
	"github.com/coder/websocket/internal/util"
)

// Writer returns a writer bounded by the context that will write
// a WebSocket message of type dataType to the connection.
//
// You must close the writer once you have written the entire message.
//
// Only one writer can be open at a time, multiple calls will block until the previous writer
// is closed.
func (c *Conn) Writer(ctx context.Context, typ MessageType) (io.WriteCloser, error) {
	w, err := c.writer(ctx, typ)
	if err != nil {
		return nil, fmt.Errorf("failed to get writer: %w", err)
	}
	return w, nil
}

// BufferedMessageWriter is a streaming WebSocket message writer returned by
// Conn.BufferedWriter.
//
// Like io.WriteCloser, bytes are written incrementally and Close must be
// called once the whole message has been written. In addition, Flush forces
// all accepted but not yet delivered bytes to be sent as frames without
// ending the message.
//
// Only one message writer (Writer or BufferedWriter) can be open at a time;
// a second call blocks until the previous writer is closed.
type BufferedMessageWriter interface {
	io.WriteCloser

	// Flush immediately delivers the bytes accepted so far as WebSocket
	// frames. It does not send the final frame and the message stays open.
	//
	// Before the compression threshold has been reached, Flush also fixes
	// the compression decision for the rest of the message: the cached
	// prefix (if any) is sent as plaintext and every later write, however
	// large, is sent as plaintext continuation frames. Once permessage-deflate
	// has been engaged (the accumulated message length crossed the threshold
	// or the writer was created without a negotiated compressor), the
	// decision cannot change.
	//
	// When compression is active, Flush performs a real flate flush so the
	// compressed output reaches the connection, while keeping the flate
	// writer and its cross-message context-takeover dictionary alive.
	//
	// Flush with no pending content does not emit an empty data frame.
	Flush() error
}

// BufferedWriter returns a BufferedMessageWriter bounded by ctx that writes
// a WebSocket message of type dataType to the connection.
//
// It differs from Writer in how the permessage-deflate decision is made:
//
//   - Writer decides whether to compress from the very first Write only:
//     compression is enabled when that first write is itself at least
//     c.flateThreshold bytes and starts the message. This preserves the
//     library's historical, immediately streaming behavior, but a caller
//     that splits one logical message into a small first chunk followed by
//     a large chunk (for example 2 bytes then 16 bytes) gets a different
//     compression choice than a single 18-byte Write.
//
//   - BufferedWriter makes the decision from the accumulated length of the
//     message. Before the first data frame is emitted it holds at most
//     c.flateThreshold accepted bytes in a bounded prefix cache. When a
//     write makes the cumulative length reach the threshold, the cached
//     prefix and the new bytes are fed into the same negotiated compression
//     stream and the first frame is sent with RSV1 set. If the message is
//     closed before the threshold is reached, the cached bytes are sent as
//     a single plaintext frame. An explicit Flush before the threshold
//     delivers the prefix as plaintext and commits the whole message to
//     plaintext, so the choice can never change mid-message.
//
// When compression was not negotiated, no threshold accumulation happens
// and writes are framed exactly like the ordinary Writer.
//
// The prefix cache is bounded by the threshold: the crossing write is fed
// through to the compressor directly instead of buffering the entire
// message, so an unbounded message buffer is never allocated.
//
// You must close the writer once you have written the entire message.
func (c *Conn) BufferedWriter(ctx context.Context, typ MessageType) (BufferedMessageWriter, error) {
	err := c.msgWriter.resetBuffered(ctx, typ)
	if err != nil {
		return nil, fmt.Errorf("failed to get buffered writer: %w", err)
	}
	return c.msgWriter, nil
}

// Write writes a message to the connection.
//
// See the Writer method if you want to stream a message.
//
// If compression is disabled or the compression threshold is not met, then it
// will write the message in a single frame.
func (c *Conn) Write(ctx context.Context, typ MessageType, p []byte) error {
	_, err := c.write(ctx, typ, p)
	if err != nil {
		return fmt.Errorf("failed to write msg: %w", err)
	}
	return nil
}

type msgWriter struct {
	c *Conn

	mu      *mu
	writeMu *mu
	closed  bool

	ctx    context.Context
	opcode opcode
	flate  bool

	trimWriter  *trimLastFourBytesWriter
	flateWriter *flate.Writer

	// Buffered-mode state used by Conn.BufferedWriter. The ordinary Writer
	// path leaves buffered=false and keeps its first-Write compression
	// decision unchanged.
	buffered bool

	// prefix holds accepted bytes accumulated before the compression
	// decision is made. It is bounded by c.flateThreshold: once a write
	// crosses the threshold the prefix and that write are fed to the
	// compressor and prefix is released.
	prefix []byte

	// bufPlain is set when an explicit Flush happens before the threshold
	// was reached (or when compression is not negotiated, in which case
	// writes never enter the prefix phase). It locks the whole message to
	// plaintext frames.
	bufPlain bool

	// bufCompDirty reports that bytes have been written to the flate
	// stream since the last flate Flush, so a repeated Flush with no new
	// input does not emit redundant sync-marker frames.
	bufCompDirty bool
}

func newMsgWriter(c *Conn) *msgWriter {
	mw := &msgWriter{
		c:       c,
		mu:      newMu(c),
		writeMu: newMu(c),
	}
	return mw
}

func (mw *msgWriter) ensureFlate() {
	if mw.trimWriter == nil {
		mw.trimWriter = &trimLastFourBytesWriter{
			w: util.WriterFunc(mw.write),
		}
	}

	if mw.flateWriter == nil {
		mw.flateWriter = getFlateWriter(mw.trimWriter)
	}
	mw.flate = true
}

func (mw *msgWriter) flateContextTakeover() bool {
	if mw.c.client {
		return !mw.c.copts.clientNoContextTakeover
	}
	return !mw.c.copts.serverNoContextTakeover
}

func (c *Conn) writer(ctx context.Context, typ MessageType) (io.WriteCloser, error) {
	err := c.msgWriter.reset(ctx, typ)
	if err != nil {
		return nil, err
	}
	return c.msgWriter, nil
}

func (c *Conn) write(ctx context.Context, typ MessageType, p []byte) (int, error) {
	err := c.msgWriter.reset(ctx, typ)
	if err != nil {
		return 0, err
	}
	defer c.msgWriter.mu.unlock()

	if !c.flate() || len(p) < c.flateThreshold {
		return c.writeFrame(ctx, true, false, c.msgWriter.opcode, p)
	}

	return c.msgWriter.writeCompressedFrame(ctx, p)
}

func (mw *msgWriter) reset(ctx context.Context, typ MessageType) error {
	err := mw.mu.lock(ctx)
	if err != nil {
		return err
	}

	mw.ctx = ctx
	mw.opcode = opcode(typ)
	mw.flate = false
	mw.closed = false

	// The legacy Writer and the one-shot Write entry keep their original
	// first-Write compression behavior.
	mw.buffered = false
	mw.bufPlain = false
	mw.bufCompDirty = false
	mw.prefix = nil

	mw.trimWriter.reset()

	return nil
}

// resetBuffered prepares the shared message writer for the
// Conn.BufferedWriter path. It takes the same whole-message lock as reset
// so the two writer entries remain mutually exclusive and share the
// connection's single compression context and locks.
func (mw *msgWriter) resetBuffered(ctx context.Context, typ MessageType) error {
	err := mw.mu.lock(ctx)
	if err != nil {
		return err
	}

	mw.ctx = ctx
	mw.opcode = opcode(typ)
	mw.flate = false
	mw.closed = false

	mw.buffered = true
	mw.bufPlain = false
	mw.bufCompDirty = false
	mw.prefix = nil

	mw.trimWriter.reset()

	return nil
}

func (mw *msgWriter) putFlateWriter() {
	if mw.flateWriter != nil {
		putFlateWriter(mw.flateWriter)
		mw.flateWriter = nil
	}
}

// writeCompressedFrame compresses and writes p as a single frame.
func (mw *msgWriter) writeCompressedFrame(ctx context.Context, p []byte) (int, error) {
	err := mw.writeMu.lock(mw.ctx)
	if err != nil {
		return 0, fmt.Errorf("failed to write: %w", err)
	}
	defer mw.writeMu.unlock()

	if mw.closed {
		return 0, errors.New("cannot use closed writer")
	}

	mw.ensureFlate()

	buf := bpool.Get()
	defer bpool.Put(buf)

	// Buffer compressed output so we can write as
	// a single frame instead of chunked frames.
	origWriter := mw.trimWriter.w
	mw.trimWriter.w = buf
	defer func() {
		mw.trimWriter.w = origWriter
	}()

	_, err = mw.flateWriter.Write(p)
	if err != nil {
		return 0, fmt.Errorf("failed to compress: %w", err)
	}

	err = mw.flateWriter.Flush()
	if err != nil {
		return 0, fmt.Errorf("failed to flush compression: %w", err)
	}

	mw.trimWriter.reset()

	if !mw.flateContextTakeover() {
		mw.putFlateWriter()
	}

	mw.closed = true

	_, err = mw.c.writeFrame(ctx, true, true, mw.opcode, buf.Bytes())
	if err != nil {
		return 0, err
	}
	return len(p), nil
}

// Write writes the given bytes to the WebSocket connection.
func (mw *msgWriter) Write(p []byte) (_ int, err error) {
	err = mw.writeMu.lock(mw.ctx)
	if err != nil {
		return 0, fmt.Errorf("failed to write: %w", err)
	}
	defer mw.writeMu.unlock()

	if mw.closed {
		return 0, errors.New("cannot use closed writer")
	}

	defer func() {
		if err != nil {
			err = fmt.Errorf("failed to write: %w", err)
		}
	}()

	if mw.buffered {
		return mw.writeBuffered(p)
	}

	if mw.c.flate() {
		// Only enables flate if the length crosses the
		// threshold on the first frame
		if mw.opcode != opContinuation && len(p) >= mw.c.flateThreshold {
			mw.ensureFlate()
		}
	}

	if mw.flate {
		return mw.flateWriter.Write(p)
	}

	return mw.write(p)
}

// writeBuffered implements the Conn.BufferedWriter path.
//
// The compression decision is based on the cumulative length accepted
// before the first frame: writes that stay below c.flateThreshold are held
// in mw.prefix; the write that reaches the threshold compresses the cached
// prefix together with the new bytes through the one shared flate stream.
func (mw *msgWriter) writeBuffered(p []byte) (int, error) {
	// Compression has already been engaged: stream through the same flate
	// writer so the message keeps one continuous deflate context.
	if mw.flate {
		n, err := mw.flateWriter.Write(p)
		if err == nil {
			mw.bufCompDirty = true
		}
		return n, err
	}

	// An explicit Flush before the threshold locked this message to
	// plaintext; every chunk is framed immediately as a continuation.
	if mw.bufPlain {
		return mw.write(p)
	}

	// No compression was negotiated: there is no threshold to accumulate
	// for, so preserve the normal streaming behavior of the legacy Writer.
	if !mw.c.flate() {
		return mw.write(p)
	}

	// Still in the bounded prefix-cache phase. The cache stays strictly
	// below the threshold because the crossing write is handled directly
	// below instead of being appended.
	if len(mw.prefix)+len(p) < mw.c.flateThreshold {
		mw.prefix = append(mw.prefix, p...)
		return len(p), nil
	}

	// The cumulative message length reaches the threshold: enable the
	// negotiated compressor and feed the cached prefix and the new input
	// into the same compression stream, in order.
	mw.ensureFlate()

	if len(mw.prefix) > 0 {
		if _, err := mw.flateWriter.Write(mw.prefix); err != nil {
			return 0, err
		}
		// The prefix has been accepted by the compressor; release it so
		// it can never be framed or compressed a second time.
		mw.prefix = mw.prefix[:0]
	}

	n, err := mw.flateWriter.Write(p)
	if err != nil {
		return n, err
	}
	mw.bufCompDirty = true

	// Emit the first compressed frame now. The first frame uses the
	// message's initial opcode (text/binary) and writeFrame sets RSV1 on
	// it; afterwards mw.write advances the opcode to continuation.
	if err := mw.flushFlate(); err != nil {
		return n, err
	}
	mw.bufCompDirty = false

	return len(p), nil
}

// Flush implements BufferedMessageWriter. It is also present on the shared
// msgWriter returned by the legacy Writer entry; in that mode it only pushes
// already framed bytes to the connection and never changes the legacy
// first-Write compression decision.
func (mw *msgWriter) Flush() (err error) {
	if !mw.buffered {
		return mw.flushLegacy()
	}
	return mw.flushBuffered()
}

func (mw *msgWriter) flushLegacy() error {
	err := mw.writeMu.lock(mw.ctx)
	if err != nil {
		return fmt.Errorf("failed to flush: %w", err)
	}
	defer mw.writeMu.unlock()

	if mw.closed {
		return errors.New("cannot use closed writer")
	}

	if err := mw.c.flushWriteBuf(mw.ctx); err != nil {
		return fmt.Errorf("failed to flush write buffer: %w", err)
	}
	return nil
}

func (mw *msgWriter) flushBuffered() (err error) {
	defer errd.Wrap(&err, "failed to flush writer")

	err = mw.writeMu.lock(mw.ctx)
	if err != nil {
		return err
	}
	defer mw.writeMu.unlock()

	if mw.closed {
		return errors.New("cannot use closed writer")
	}

	switch {
	case mw.flate:
		// Compression is active. A real flate flush pushes all pending
		// compressed output through the trim writer into non-final frames.
		// The flate writer is neither reset nor returned to the pool here,
		// so the cross-message context-takeover dictionary survives.
		// Skip the compressor flush when no new input arrived since the
		// last flush: an idle flate.Flush would emit another sync marker
		// and could create redundant frames.
		if mw.bufCompDirty {
			if err := mw.flushFlate(); err != nil {
				return err
			}
			mw.bufCompDirty = false
		}
		if err := mw.c.flushWriteBuf(mw.ctx); err != nil {
			return fmt.Errorf("failed to flush write buffer: %w", err)
		}
		return nil

	case !mw.bufPlain && mw.c.flate():
		// Pre-threshold explicit flush: deliver the cached prefix (if any)
		// as the first plaintext frame and commit the entire message to
		// plaintext. A flush with no pending prefix only records the
		// commitment and creates no empty data frame.
		mw.bufPlain = true
		if len(mw.prefix) > 0 {
			if _, err := mw.write(mw.prefix); err != nil {
				return err
			}
			mw.prefix = mw.prefix[:0]
		}
		if err := mw.c.flushWriteBuf(mw.ctx); err != nil {
			return fmt.Errorf("failed to flush write buffer: %w", err)
		}
		return nil

	default:
		// Plaintext streaming: compression is not negotiated or the
		// message was already committed to plaintext. Writes were already
		// framed; just push the buffered frame bytes to the connection.
		if err := mw.c.flushWriteBuf(mw.ctx); err != nil {
			return fmt.Errorf("failed to flush write buffer: %w", err)
		}
		return nil
	}
}

// flushFlate flushes the active flate writer so its output is handed to the
// trim writer and emitted as WebSocket frames. The last four bytes of the
// compressed stream (the permessage-deflate sync marker) are held back by
// the trim writer and stripped from the wire, as in the legacy path.
func (mw *msgWriter) flushFlate() error {
	if err := mw.flateWriter.Flush(); err != nil {
		return fmt.Errorf("failed to flush compression: %w", err)
	}
	return nil
}

func (mw *msgWriter) write(p []byte) (int, error) {
	n, err := mw.c.writeFrame(mw.ctx, false, mw.flate, mw.opcode, p)
	if err != nil {
		return n, fmt.Errorf("failed to write data frame: %w", err)
	}
	mw.opcode = opContinuation
	return n, nil
}

// Close flushes the frame to the connection.
func (mw *msgWriter) Close() (err error) {
	defer errd.Wrap(&err, "failed to close writer")

	err = mw.writeMu.lock(mw.ctx)
	if err != nil {
		return err
	}
	defer mw.writeMu.unlock()

	if mw.closed {
		return errors.New("writer already closed")
	}
	mw.closed = true

	// Buffered path, still in the prefix-cache decision phase: the
	// threshold was never reached and no early Flush committed plaintext.
	// Send the cached bytes as one final plaintext frame (the opcode is
	// still the message's initial text/binary opcode because no frame has
	// been emitted yet). An empty prefix closes an empty message with an
	// empty final frame.
	if mw.buffered && !mw.flate && !mw.bufPlain {
		prefix := mw.prefix
		mw.prefix = nil
		_, err = mw.c.writeFrame(mw.ctx, true, false, mw.opcode, prefix)
		if err != nil {
			return fmt.Errorf("failed to write fin frame: %w", err)
		}
		mw.mu.unlock()
		return nil
	}

	if mw.flate {
		err = mw.flateWriter.Flush()
		if err != nil {
			return fmt.Errorf("failed to flush flate: %w", err)
		}
	}

	_, err = mw.c.writeFrame(mw.ctx, true, mw.flate, mw.opcode, nil)
	if err != nil {
		return fmt.Errorf("failed to write fin frame: %w", err)
	}

	if mw.flate && !mw.flateContextTakeover() {
		mw.putFlateWriter()
	}
	mw.mu.unlock()
	return nil
}

func (mw *msgWriter) close() {
	if mw.c.client {
		mw.c.writeFrameMu.forceLock()
		putBufioWriter(mw.c.bw)
	}

	mw.writeMu.forceLock()
	mw.putFlateWriter()
}

func (c *Conn) writeControl(ctx context.Context, opcode opcode, p []byte) error {
	ctx, cancel := context.WithTimeout(ctx, time.Second*5)
	defer cancel()

	_, err := c.writeFrame(ctx, true, false, opcode, p)
	if err != nil {
		return fmt.Errorf("failed to write control frame %v: %w", opcode, err)
	}
	return nil
}

// flushWriteBuf pushes the buffered frame bytes to the underlying
// connection. All access to c.bw happens under writeFrameMu (see
// writeFrame), so this takes the same lock to stay safe against concurrent
// control frames such as Ping. It never writes a WebSocket frame itself.
func (c *Conn) flushWriteBuf(ctx context.Context) error {
	if err := c.writeFrameMu.lock(ctx); err != nil {
		return err
	}
	defer c.writeFrameMu.unlock()

	select {
	case <-c.closed:
		return net.ErrClosed
	default:
	}

	return c.bw.Flush()
}

// writeFrame handles all writes to the connection.
func (c *Conn) writeFrame(ctx context.Context, fin bool, flate bool, opcode opcode, p []byte) (_ int, err error) {
	err = c.writeFrameMu.lock(ctx)
	if err != nil {
		return 0, err
	}
	defer c.writeFrameMu.unlock()

	defer func() {
		if c.isClosed() && opcode == opClose {
			err = nil
		}
		if err != nil {
			if ctx.Err() != nil {
				err = ctx.Err()
			} else if c.isClosed() {
				err = net.ErrClosed
			}
			err = fmt.Errorf("failed to write frame: %w", err)
		}
	}()

	c.closeStateMu.Lock()
	closeSentErr := c.closeSentErr
	c.closeStateMu.Unlock()
	if closeSentErr != nil {
		return 0, net.ErrClosed
	}

	select {
	case <-c.closed:
		return 0, net.ErrClosed
	default:
	}
	if c.setupWriteTimeout(ctx) {
		defer c.clearWriteTimeout()
	}

	c.writeHeader.fin = fin
	c.writeHeader.opcode = opcode
	c.writeHeader.payloadLength = int64(len(p))

	if c.client {
		c.writeHeader.masked = true
		_, err = io.ReadFull(rand.Reader, c.writeHeaderBuf[:4])
		if err != nil {
			return 0, fmt.Errorf("failed to generate masking key: %w", err)
		}
		c.writeHeader.maskKey = binary.LittleEndian.Uint32(c.writeHeaderBuf[:])
	}

	c.writeHeader.rsv1 = false
	if flate && (opcode == opText || opcode == opBinary) {
		c.writeHeader.rsv1 = true
	}

	err = writeFrameHeader(c.writeHeader, c.bw, c.writeHeaderBuf[:])
	if err != nil {
		return 0, err
	}

	n, err := c.writeFramePayload(p)
	if err != nil {
		return n, err
	}

	if c.writeHeader.fin {
		err = c.bw.Flush()
		if err != nil {
			return n, fmt.Errorf("failed to flush: %w", err)
		}
	}

	if opcode == opClose {
		c.closeStateMu.Lock()
		c.closeSentErr = fmt.Errorf("sent close frame: %w", net.ErrClosed)
		closeReceived := c.closeReceivedErr != nil
		c.closeStateMu.Unlock()

		if closeReceived && !c.casClosing() {
			c.writeFrameMu.unlock()
			_ = c.close()
		}
	}

	return n, nil
}

func (c *Conn) writeFramePayload(p []byte) (n int, err error) {
	defer errd.Wrap(&err, "failed to write frame payload")

	if !c.writeHeader.masked {
		return c.bw.Write(p)
	}

	maskKey := c.writeHeader.maskKey
	for len(p) > 0 {
		// If the buffer is full, we need to flush.
		if c.bw.Available() == 0 {
			err = c.bw.Flush()
			if err != nil {
				return n, err
			}
		}

		// Start of next write in the buffer.
		i := c.bw.Buffered()

		j := min(len(p), c.bw.Available())

		_, err := c.bw.Write(p[:j])
		if err != nil {
			return n, err
		}

		maskKey = mask(c.writeBuf[i:c.bw.Buffered()], maskKey)

		p = p[j:]
		n += j
	}

	return n, nil
}

// extractBufioWriterBuf grabs the []byte backing a *bufio.Writer
// and returns it.
func extractBufioWriterBuf(bw *bufio.Writer, w io.Writer) []byte {
	var writeBuf []byte
	bw.Reset(util.WriterFunc(func(p2 []byte) (int, error) {
		writeBuf = p2[:cap(p2)]
		return len(p2), nil
	}))

	bw.WriteByte(0)
	bw.Flush()

	bw.Reset(w)

	return writeBuf
}

func (c *Conn) writeError(code StatusCode, err error) {
	// A truncated reason is not reported, because the caller returns err.
	ce, _ := wireCloseError(code, err.Error())
	c.writeClose(ce)
}

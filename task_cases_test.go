package websocket

import (
	"bufio"
	"bytes"
	"compress/flate"
	"context"
	"errors"
	"fmt"
	"io"
	"net"
	"testing"
	"time"

	"github.com/coder/websocket/task_support/taskcheck"
)

// This file exercises the BufferedWriter path added for the task:
// cumulative-length compression decision, bounded prefix caching, early and
// repeated Flush semantics, both permessage-deflate contexts, Ping/Pong
// interleaving, failure/lock behavior and compatibility with the legacy
// Writer entry. All assertions are recorded through taskcheck so run.sh can
// verify that each group executed real checks.

const taskTestTimeout = 10 * time.Second

type taskFrame struct {
	fin     bool
	rsv1    bool
	opcode  opcode
	payload []byte
}

// taskReadFrame reads exactly one WebSocket frame from the raw peer.
func taskReadFrame(peer net.Conn, r *bufio.Reader, d time.Duration) (taskFrame, error) {
	_ = peer.SetReadDeadline(time.Now().Add(d))
	h, err := readFrameHeader(r, make([]byte, 8))
	if err != nil {
		return taskFrame{}, err
	}
	p := make([]byte, h.payloadLength)
	if h.payloadLength > 0 {
		if _, err := io.ReadFull(r, p); err != nil {
			return taskFrame{}, err
		}
	}
	if h.masked {
		mask(p, h.maskKey)
	}
	return taskFrame{fin: h.fin, rsv1: h.rsv1, opcode: h.opcode, payload: p}, nil
}

// taskReadMessage reads frames until the final frame of one data message.
// Control frames (ping/pong/close) are collected too.
func taskReadMessage(peer net.Conn, r *bufio.Reader) ([]taskFrame, error) {
	var frames []taskFrame
	for i := 0; i < 128; i++ {
		f, err := taskReadFrame(peer, r, taskTestTimeout)
		if err != nil {
			return frames, err
		}
		frames = append(frames, f)
		if f.fin && (f.opcode == opText || f.opcode == opBinary || f.opcode == opContinuation) {
			return frames, nil
		}
	}
	return frames, fmt.Errorf("task: too many frames in one message")
}

func taskDataPayload(frames []taskFrame) []byte {
	var b bytes.Buffer
	for _, f := range frames {
		if f.opcode == opText || f.opcode == opBinary || f.opcode == opContinuation {
			b.Write(f.payload)
		}
	}
	return b.Bytes()
}

// taskInflateFrames reconstructs the message payload from the frame sequence.
// The sender strips the terminal permessage-deflate sync marker, so add the
// required tail back exactly like msgReader does. The flate reader then
// reports io.ErrUnexpectedEOF at the synthetic end; the library maps that to
// io.EOF for a finished compressed message (see msgReader.Read), so treat it
// as a successful decompression once all bytes are returned.
func taskInflateFrames(frames []taskFrame) ([]byte, error) {
	raw := taskDataPayload(frames)
	raw = append(raw, deflateMessageTail...)
	fr := flate.NewReader(bytes.NewReader(raw))
	data, err := io.ReadAll(fr)
	if err != nil && !errors.Is(err, io.ErrUnexpectedEOF) {
		return data, err
	}
	return data, nil
}

// taskFramesEqual compares the wire-visible frame sequence (boundaries,
// flags, opcodes and payloads) of two runs.
func taskFramesEqual(a, b []taskFrame) bool {
	if len(a) != len(b) {
		return false
	}
	for i := range a {
		if a[i].fin != b[i].fin || a[i].rsv1 != b[i].rsv1 || a[i].opcode != b[i].opcode ||
			!bytes.Equal(a[i].payload, b[i].payload) {
			return false
		}
	}
	return true
}

// taskNewRawServer builds a server-role Conn over one end of a net.Pipe and
// returns the raw peer plus a buffered reader for direct frame inspection.
// Frames written by c are unmasked (server role).
func taskNewRawServer(t *testing.T, threshold int, copts *compressionOptions, bwSize int) (*Conn, net.Conn, *bufio.Reader) {
	t.Helper()
	local, peer := net.Pipe()
	var bw *bufio.Writer
	if bwSize > 0 {
		bw = bufio.NewWriterSize(local, bwSize)
	} else {
		bw = bufio.NewWriter(local)
	}
	c := newConn(connConfig{
		rwc:            local,
		client:         false,
		copts:          copts,
		flateThreshold: threshold,
		br:             bufio.NewReader(local),
		bw:             bw,
	})
	t.Cleanup(func() {
		_ = c.CloseNow()
		_ = peer.Close()
		_ = local.Close()
	})
	return c, peer, bufio.NewReader(peer)
}

// taskNewPipePair builds two real Conns (server + masked client) over a
// net.Pipe with identical negotiated compression options, so the client can
// use Conn.Read to fully decompress and validate round trips.
func taskNewPipePair(t *testing.T, threshold int, mode CompressionMode) (srv, cli *Conn) {
	t.Helper()
	srvRaw, cliRaw := net.Pipe()
	var copts *compressionOptions
	if mode != CompressionDisabled {
		copts = mode.opts()
	}
	srv = newConn(connConfig{
		rwc: srvRaw, client: false, copts: copts, flateThreshold: threshold,
		br: bufio.NewReader(srvRaw), bw: bufio.NewWriter(srvRaw),
	})
	cli = newConn(connConfig{
		rwc: cliRaw, client: true, copts: copts, flateThreshold: threshold,
		br: bufio.NewReader(cliRaw), bw: bufio.NewWriter(cliRaw),
	})
	t.Cleanup(func() {
		_ = srv.CloseNow()
		_ = cli.CloseNow()
	})
	return srv, cli
}

func taskWaitErr(t *testing.T, ch <-chan error, what string) error {
	t.Helper()
	select {
	case err := <-ch:
		return err
	case <-time.After(taskTestTimeout):
		t.Errorf("task: timed out waiting for %s", what)
		return fmt.Errorf("timeout waiting for %s", what)
	}
}

// taskCheck records the assertion through taskcheck and returns the condition
// so a scenario can skip dependent checks after a failure.
func taskCheck(c *taskcheck.C, ok bool, message string, args ...interface{}) bool {
	c.Check(ok, message, args...)
	return ok
}

// taskMaskedPong writes a masked pong frame to the raw peer (the peer acts as
// a WebSocket client when talking to the server-role Conn).
func taskWriteMaskedPong(peer net.Conn, payload []byte) error {
	key := uint32(0x01020304)
	masked := append([]byte(nil), payload...)
	mask(masked, key)
	bw := bufio.NewWriter(peer)
	h := header{fin: true, opcode: opPong, masked: true, maskKey: key, payloadLength: int64(len(masked))}
	if err := writeFrameHeader(h, bw, make([]byte, 8)); err != nil {
		return err
	}
	if _, err := bw.Write(masked); err != nil {
		return err
	}
	return bw.Flush()
}

// TestTaskNormal covers the core decision matrix: the 2+16 split that used
// to disagree with one 18-byte write, below-threshold plain close, empty
// message close, uncompressed streaming and legacy Writer compatibility.
func TestTaskNormal(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		noCtx := CompressionNoContextTakeover.opts()

		want18 := append([]byte("aa"), bytes.Repeat([]byte("b"), 16)...)
		c.Check(len(want18) == 18, "fixture length is 18, got %d", len(want18))

		// ------------------------------------------------------------------
		// N1: 2 bytes then 16 bytes through BufferedWriter at threshold 8
		// must choose compression exactly like a single 18-byte write and
		// produce a real RSV1 first frame with a valid decompressible body.
		// ------------------------------------------------------------------
		c1, p1, r1 := taskNewRawServer(t, 8, noCtx, 0)
		ctx1, cancel1 := context.WithTimeout(context.Background(), taskTestTimeout)
		w1, err := c1.BufferedWriter(ctx1, MessageText)
		c.Check(err == nil, "N1 BufferedWriter: %v", err)
		done1 := make(chan error, 1)
		go func() {
			_, e1 := w1.Write([]byte("aa"))
			if e1 == nil {
				_, e1 = w1.Write(bytes.Repeat([]byte("b"), 16))
			}
			if e1 == nil {
				e1 = w1.Close()
			}
			done1 <- e1
		}()
		frames1, ferr1 := taskReadMessage(p1, r1)
		c.Check(ferr1 == nil, "N1 read frames: %v", ferr1)
		closeErr1 := taskWaitErr(t, done1, "N1 writer close")
		c.Check(closeErr1 == nil, "N1 writer close: %v", closeErr1)

		if taskCheck(c, len(frames1) >= 2, "N1 expected fragmented frame sequence, got %d", len(frames1)) {
			c.Check(frames1[0].rsv1, "N1 first frame must set RSV1 for cumulative %d bytes >= threshold 8", len(want18))
			c.Check(frames1[0].opcode == opText, "N1 first frame opcode must be text, got %v", frames1[0].opcode)
			c.Check(!frames1[0].fin, "N1 first compressed frame must be non-final (streamed), fin=%v", frames1[0].fin)
			for i, f := range frames1[1:] {
				c.Check(!f.rsv1, "N1 RSV1 must only be on the first frame; frame %d rsv1=%v", i+1, f.rsv1)
			}
			last := frames1[len(frames1)-1]
			c.Check(last.fin, "N1 last frame must be final")
			got1, derr := taskInflateFrames(frames1)
			c.Check(derr == nil, "N1 decompress: %v", derr)
			c.Check(bytes.Equal(got1, want18), "N1 decompressed payload mismatch: got %q want %q", got1, want18)
		}
		c.Check(len(c1.msgWriter.prefix) == 0, "N1 prefix cache must be consumed after threshold crossing, len=%d", len(c1.msgWriter.prefix))
		cancel1()
		_ = c1.CloseNow()
		_ = p1.Close()

		// ------------------------------------------------------------------
		// N2: the same 18 bytes via the legacy one-shot Conn.Write at the
		// same threshold must also compress (reference behavior).
		// ------------------------------------------------------------------
		c2, p2, r2 := taskNewRawServer(t, 8, noCtx, 0)
		ctx2, cancel2 := context.WithTimeout(context.Background(), taskTestTimeout)
		done2 := make(chan error, 1)
		go func() {
			e := c2.Write(ctx2, MessageText, want18)
			done2 <- e
		}()
		frames2, ferr2 := taskReadMessage(p2, r2)
		c.Check(ferr2 == nil, "N2 read frames: %v", ferr2)
		c.Check(taskWaitErr(t, done2, "N2 Write") == nil, "N2 one-shot Write error")
		if taskCheck(c, len(frames2) == 1, "N2 one-shot compressed message is one frame, got %d", len(frames2)) {
			c.Check(frames2[0].rsv1, "N2 one-shot frame must set RSV1")
			c.Check(frames2[0].fin, "N2 one-shot frame must be final")
			got2, derr := taskInflateFrames(frames2)
			c.Check(derr == nil && bytes.Equal(got2, want18), "N2 roundtrip mismatch: err=%v got=%q", derr, got2)
		}
		cancel2()
		_ = c2.CloseNow()
		_ = p2.Close()

		// ------------------------------------------------------------------
		// N3: writes totaling below the threshold then Close send exactly
		// one final plaintext text frame carrying the whole prefix.
		// ------------------------------------------------------------------
		c3, p3, r3 := taskNewRawServer(t, 128, noCtx, 0)
		ctx3, cancel3 := context.WithTimeout(context.Background(), taskTestTimeout)
		w3, err := c3.BufferedWriter(ctx3, MessageText)
		c.Check(err == nil, "N3 BufferedWriter: %v", err)
		done3 := make(chan error, 1)
		go func() {
			_, e := w3.Write([]byte("he"))
			if e == nil {
				_, e = w3.Write([]byte("llo"))
			}
			if e == nil {
				e = w3.Close()
			}
			done3 <- e
		}()
		frames3, ferr3 := taskReadMessage(p3, r3)
		c.Check(ferr3 == nil, "N3 read frames: %v", ferr3)
		c.Check(taskWaitErr(t, done3, "N3 close") == nil, "N3 close error")
		if taskCheck(c, len(frames3) == 1, "N3 below-threshold close must be a single frame, got %d", len(frames3)) {
			f := frames3[0]
			c.Check(f.fin && !f.rsv1, "N3 frame must be final plaintext (fin=%v rsv1=%v)", f.fin, f.rsv1)
			c.Check(f.opcode == opText, "N3 frame opcode text, got %v", f.opcode)
			c.Check(string(f.payload) == "hello", "N3 payload=%q", f.payload)
		}
		cancel3()
		_ = c3.CloseNow()
		_ = p3.Close()

		// ------------------------------------------------------------------
		// N4: Close with zero writes still correctly ends an empty message
		// with one empty final text frame and no compression.
		// ------------------------------------------------------------------
		c4, p4, r4 := taskNewRawServer(t, 8, noCtx, 0)
		ctx4, cancel4 := context.WithTimeout(context.Background(), taskTestTimeout)
		w4, err := c4.BufferedWriter(ctx4, MessageText)
		c.Check(err == nil, "N4 BufferedWriter: %v", err)
		done4 := make(chan error, 1)
		go func() { done4 <- w4.Close() }()
		frames4, ferr4 := taskReadMessage(p4, r4)
		c.Check(ferr4 == nil, "N4 read frames: %v", ferr4)
		c.Check(taskWaitErr(t, done4, "N4 close") == nil, "N4 close error")
		if taskCheck(c, len(frames4) == 1, "N4 empty close must be one frame, got %d", len(frames4)) {
			f := frames4[0]
			c.Check(f.fin && !f.rsv1 && f.opcode == opText && len(f.payload) == 0,
				"N4 empty frame wrong: fin=%v rsv1=%v op=%v len=%d", f.fin, f.rsv1, f.opcode, len(f.payload))
		}
		cancel4()
		_ = c4.CloseNow()
		_ = p4.Close()

		// ------------------------------------------------------------------
		// N5: no negotiated compression -> no threshold accumulation; each
		// Write is framed immediately (legacy streaming shape), RSV1 never
		// set even for a large write past any threshold value.
		// ------------------------------------------------------------------
		c5, p5, r5 := taskNewRawServer(t, 8, nil, 0)
		ctx5, cancel5 := context.WithTimeout(context.Background(), taskTestTimeout)
		w5, err := c5.BufferedWriter(ctx5, MessageText)
		c.Check(err == nil, "N5 BufferedWriter: %v", err)
		done5 := make(chan error, 1)
		go func() {
			_, e := w5.Write([]byte("ab"))
			if e == nil {
				_, e = w5.Write([]byte("cd"))
			}
			if e == nil {
				e = w5.Flush()
			}
			if e == nil {
				e = w5.Close()
			}
			done5 <- e
		}()
		frames5, ferr5 := taskReadMessage(p5, r5)
		c.Check(ferr5 == nil, "N5 read frames: %v", ferr5)
		c.Check(taskWaitErr(t, done5, "N5 writer") == nil, "N5 writer error")
		if taskCheck(c, len(frames5) == 3, "N5 uncompressed chunked stream expects 3 frames, got %d: %+v", len(frames5), frames5) {
			c.Check(!frames5[0].rsv1 && frames5[0].opcode == opText && string(frames5[0].payload) == "ab" && !frames5[0].fin,
				"N5 frame1 wrong: %+v", frames5[0])
			c.Check(!frames5[1].rsv1 && frames5[1].opcode == opContinuation && string(frames5[1].payload) == "cd" && !frames5[1].fin,
				"N5 frame2 wrong: %+v", frames5[1])
			c.Check(frames5[2].fin && frames5[2].opcode == opContinuation && len(frames5[2].payload) == 0,
				"N5 final frame wrong: %+v", frames5[2])
			c.Check(string(taskDataPayload(frames5)) == "abcd", "N5 reassembled payload=%q", taskDataPayload(frames5))
		}
		cancel5()
		_ = c5.CloseNow()
		_ = p5.Close()

		// Large write with compression disabled must stay plain.
		c5b, p5b, r5b := taskNewRawServer(t, 1, nil, 0)
		ctx5b, cancel5b := context.WithTimeout(context.Background(), taskTestTimeout)
		big := bytes.Repeat([]byte("z"), 5000)
		done5b := make(chan error, 1)
		go func() {
			w, e := c5b.BufferedWriter(ctx5b, MessageBinary)
			if e != nil {
				done5b <- e
				return
			}
			_, e = w.Write(big)
			if e == nil {
				e = w.Close()
			}
			done5b <- e
		}()
		frames5b, ferr5b := taskReadMessage(p5b, r5b)
		c.Check(ferr5b == nil, "N5b read frames: %v", ferr5b)
		c.Check(taskWaitErr(t, done5b, "N5b writer") == nil, "N5b writer error")
		if taskCheck(c, len(frames5b) >= 1, "N5b frames") {
			c.Check(!frames5b[0].rsv1, "N5b compression disabled must never set RSV1")
			c.Check(bytes.Equal(taskDataPayload(frames5b), big), "N5b plain payload must pass through unchanged")
		}
		cancel5b()
		_ = c5b.CloseNow()
		_ = p5b.Close()

		// ------------------------------------------------------------------
		// N6: legacy Writer keeps its historical first-Write decision.
		// A small first chunk followed by a large chunk stays plain (the
		// behavior the new entry fixes), while a single large first write
		// still compresses. The old entry must keep working unchanged.
		// ------------------------------------------------------------------
		c6, p6, r6 := taskNewRawServer(t, 8, noCtx, 0)
		ctx6, cancel6 := context.WithTimeout(context.Background(), taskTestTimeout)
		lw6, err := c6.Writer(ctx6, MessageText)
		c.Check(err == nil, "N6 legacy Writer: %v", err)
		done6 := make(chan error, 1)
		go func() {
			_, e := lw6.Write([]byte("aa"))
			if e == nil {
				_, e = lw6.Write(bytes.Repeat([]byte("b"), 16))
			}
			if e == nil {
				e = lw6.Close()
			}
			done6 <- e
		}()
		frames6, ferr6 := taskReadMessage(p6, r6)
		c.Check(ferr6 == nil, "N6 read frames: %v", ferr6)
		c.Check(taskWaitErr(t, done6, "N6 legacy writer") == nil, "N6 legacy writer error")
		if taskCheck(c, len(frames6) == 3, "N6 legacy split expects 3 plain frames, got %d", len(frames6)) {
			for i, f := range frames6 {
				c.Check(!f.rsv1, "N6 legacy first-write decision stays plain; frame %d rsv1=%v", i, f.rsv1)
			}
			c.Check(string(taskDataPayload(frames6)) == string(want18), "N6 legacy payload=%q", taskDataPayload(frames6))
		}
		cancel6()
		_ = c6.CloseNow()
		_ = p6.Close()

		c6b, p6b, r6b := taskNewRawServer(t, 8, noCtx, 0)
		ctx6b, cancel6b := context.WithTimeout(context.Background(), taskTestTimeout)
		lw6b, err := c6b.Writer(ctx6b, MessageText)
		c.Check(err == nil, "N6b legacy Writer: %v", err)
		done6b := make(chan error, 1)
		go func() {
			_, e := lw6b.Write(want18)
			if e == nil {
				e = lw6b.Close()
			}
			done6b <- e
		}()
		frames6b, ferr6b := taskReadMessage(p6b, r6b)
		c.Check(ferr6b == nil, "N6b read frames: %v", ferr6b)
		c.Check(taskWaitErr(t, done6b, "N6b legacy writer") == nil, "N6b legacy writer error")
		if taskCheck(c, len(frames6b) >= 1, "N6b frames") {
			c.Check(frames6b[0].rsv1, "N6b legacy large first write must compress (RSV1)")
			got, derr := taskInflateFrames(frames6b)
			c.Check(derr == nil && bytes.Equal(got, want18), "N6b legacy compressed roundtrip: err=%v", derr)
		}
		cancel6b()
		_ = c6b.CloseNow()
		_ = p6b.Close()
	})
}

// TestTaskInteraction covers Flush-driven delivery and commitment, repeated
// Flush, threshold boundary chunking, both compression contexts with
// dictionary/recycling behavior, and Ping/Pong interleaving while data is
// still in the prefix cache.
func TestTaskInteraction(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		noCtx := CompressionNoContextTakeover.opts()
		takeover := CompressionContextTakeover.opts()
		want18 := append([]byte("aa"), bytes.Repeat([]byte("b"), 16)...)

		// ------------------------------------------------------------------
		// I0: threshold boundary with split chunks. Cumulative length exactly
		// equal to the threshold (2+3=5 at threshold 5) must enable
		// compression; one byte under (2+2=4) closes as one plain frame.
		// ------------------------------------------------------------------
		c0a, p0a, r0a := taskNewRawServer(t, 5, noCtx, 0)
		ctx0a, cancel0a := context.WithTimeout(context.Background(), taskTestTimeout)
		w0a, err := c0a.BufferedWriter(ctx0a, MessageText)
		c.Check(err == nil, "I0a BufferedWriter: %v", err)
		done0a := make(chan error, 1)
		go func() {
			_, e := w0a.Write([]byte("ab"))
			if e == nil {
				_, e = w0a.Write([]byte("cde")) // cumulative exactly 5
			}
			if e == nil {
				e = w0a.Close()
			}
			done0a <- e
		}()
		frames0a, ferr0a := taskReadMessage(p0a, r0a)
		c.Check(ferr0a == nil, "I0a read frames: %v", ferr0a)
		c.Check(taskWaitErr(t, done0a, "I0a writer") == nil, "I0a writer error")
		if taskCheck(c, len(frames0a) >= 1, "I0a frames") {
			c.Check(frames0a[0].rsv1, "I0a cumulative == threshold must compress (RSV1)")
			got0a, derr0a := taskInflateFrames(frames0a)
			c.Check(derr0a == nil && string(got0a) == "abcde", "I0a roundtrip: err=%v got=%q", derr0a, got0a)
		}
		cancel0a()
		_ = c0a.CloseNow()
		_ = p0a.Close()

		c0b, p0b, r0b := taskNewRawServer(t, 5, noCtx, 0)
		ctx0b, cancel0b := context.WithTimeout(context.Background(), taskTestTimeout)
		w0b, err := c0b.BufferedWriter(ctx0b, MessageText)
		c.Check(err == nil, "I0b BufferedWriter: %v", err)
		done0b := make(chan error, 1)
		go func() {
			_, e := w0b.Write([]byte("ab"))
			if e == nil {
				_, e = w0b.Write([]byte("cd")) // cumulative 4 < 5
			}
			if e == nil {
				e = w0b.Close()
			}
			done0b <- e
		}()
		frames0b, ferr0b := taskReadMessage(p0b, r0b)
		c.Check(ferr0b == nil, "I0b read frames: %v", ferr0b)
		c.Check(taskWaitErr(t, done0b, "I0b writer") == nil, "I0b writer error")
		if taskCheck(c, len(frames0b) == 1, "I0b below threshold closes as one frame, got %d", len(frames0b)) {
			f := frames0b[0]
			c.Check(f.fin && !f.rsv1 && f.opcode == opText && string(f.payload) == "abcd",
				"I0b plain final frame wrong: %+v", f)
		}
		cancel0b()
		_ = c0b.CloseNow()
		_ = p0b.Close()

		// ------------------------------------------------------------------
		// I1: early Flush below the threshold delivers the prefix as a
		// plaintext first frame and commits the WHOLE message to plaintext;
		// later large writes must not switch to RSV1 mid-message. The first
		// frame is read before Close to prove Flush delivers promptly.
		// ------------------------------------------------------------------
		c1, p1, r1 := taskNewRawServer(t, 8, noCtx, 0)
		ctx1, cancel1 := context.WithTimeout(context.Background(), taskTestTimeout)
		w1, err := c1.BufferedWriter(ctx1, MessageText)
		c.Check(err == nil, "I1 BufferedWriter: %v", err)
		done1 := make(chan error, 1)
		go func() {
			_, e := w1.Write([]byte("aa"))
			if e == nil {
				e = w1.Flush()
			}
			if e == nil {
				_, e = w1.Write(bytes.Repeat([]byte("b"), 16))
			}
			if e == nil {
				_, e = w1.Write([]byte("cc"))
			}
			if e == nil {
				e = w1.Close()
			}
			done1 <- e
		}()
		f1, ferr := taskReadFrame(p1, r1, 5*time.Second)
		c.Check(ferr == nil, "I1 read flushed first frame: %v", ferr)
		c.Check(!f1.rsv1 && f1.opcode == opText && !f1.fin && string(f1.payload) == "aa",
			"I1 early-flush first frame wrong: %+v", f1)
		rest1, ferr := taskReadMessage(p1, r1)
		c.Check(ferr == nil, "I1 read remaining frames: %v", ferr)
		c.Check(taskWaitErr(t, done1, "I1 writer") == nil, "I1 writer error")
		all1 := append([]taskFrame{f1}, rest1...)
		for i, f := range all1 {
			c.Check(!f.rsv1, "I1 message committed plain; frame %d unexpectedly RSV1", i)
		}
		c.Check(len(all1) == 4, "I1 expects 4 frames (prefix + 2 chunks + fin), got %d", len(all1))
		c.Check(all1[len(all1)-1].fin, "I1 last frame final")
		c.Check(string(taskDataPayload(all1)) == "aa"+string(bytes.Repeat([]byte("b"), 16))+"cc",
			"I1 reassembled payload=%q", taskDataPayload(all1))
		cancel1()
		_ = c1.CloseNow()
		_ = p1.Close()

		// ------------------------------------------------------------------
		// I2: repeated Flush with no pending content must not create extra
		// frames; the first Flush commits and emits the prefix, later
		// Flushes only push the buffer.
		// ------------------------------------------------------------------
		c2, p2, r2 := taskNewRawServer(t, 8, noCtx, 0)
		ctx2, cancel2 := context.WithTimeout(context.Background(), taskTestTimeout)
		w2, err := c2.BufferedWriter(ctx2, MessageText)
		c.Check(err == nil, "I2 BufferedWriter: %v", err)
		done2 := make(chan error, 1)
		go func() {
			_, e := w2.Write([]byte("abc"))
			if e == nil {
				e = w2.Flush()
			}
			if e == nil {
				e = w2.Flush()
			}
			if e == nil {
				e = w2.Flush()
			}
			if e == nil {
				_, e = w2.Write([]byte("de"))
			}
			if e == nil {
				e = w2.Flush()
			}
			if e == nil {
				e = w2.Close()
			}
			done2 <- e
		}()
		frames2, ferr2 := taskReadMessage(p2, r2)
		c.Check(ferr2 == nil, "I2 read frames: %v", ferr2)
		c.Check(taskWaitErr(t, done2, "I2 writer") == nil, "I2 writer error")
		if taskCheck(c, len(frames2) == 3, "I2 repeated Flush must not add frames; got %d frames", len(frames2)) {
			c.Check(string(frames2[0].payload) == "abc" && !frames2[0].fin, "I2 frame1=%+v", frames2[0])
			c.Check(string(frames2[1].payload) == "de" && frames2[1].opcode == opContinuation, "I2 frame2=%+v", frames2[1])
			c.Check(frames2[2].fin && len(frames2[2].payload) == 0, "I2 final frame=%+v", frames2[2])
			c.Check(string(taskDataPayload(frames2)) == "abcde", "I2 payload=%q", taskDataPayload(frames2))
		}
		cancel2()
		_ = c2.CloseNow()
		_ = p2.Close()

		// ------------------------------------------------------------------
		// I3: with compression active, Flush really flushes the compressor;
		// repeated Flush without new input must not emit redundant sync
		// marker frames. ContextTakeover keeps the flate writer alive.
		// ------------------------------------------------------------------
		c3, p3, r3 := taskNewRawServer(t, 8, takeover, 0)
		ctx3, cancel3 := context.WithTimeout(context.Background(), taskTestTimeout)
		w3, err := c3.BufferedWriter(ctx3, MessageText)
		c.Check(err == nil, "I3 BufferedWriter: %v", err)
		done3 := make(chan error, 1)
		go func() {
			_, e := w3.Write(want18) // crosses threshold immediately
			if e == nil {
				e = w3.Flush()
			}
			if e == nil {
				e = w3.Flush()
			}
			if e == nil {
				e = w3.Close()
			}
			done3 <- e
		}()
		frames3, ferr3 := taskReadMessage(p3, r3)
		c.Check(ferr3 == nil, "I3 read frames: %v", ferr3)
		c.Check(taskWaitErr(t, done3, "I3 writer") == nil, "I3 writer error")
		if taskCheck(c, len(frames3) >= 2, "I3 compressed stream produced frames, got %d", len(frames3)) {
			c.Check(frames3[0].rsv1 && frames3[0].opcode == opText, "I3 first frame RSV1 text")
			for _, f := range frames3[1:] {
				c.Check(!f.rsv1, "I3 later frames have RSV1 clear")
			}
			last3 := frames3[len(frames3)-1]
			c.Check(last3.fin, "I3 final frame marked fin")
			got3, derr := taskInflateFrames(frames3)
			c.Check(derr == nil && bytes.Equal(got3, want18), "I3 decompress: err=%v got=%q", derr, got3)
		}
		c.Check(c3.msgWriter.flateWriter != nil, "I3 ContextTakeover must retain the flate writer/dictionary after Close")
		cancel3()
		_ = c3.CloseNow()
		_ = p3.Close()

		// I3b: the same crossing write + Close WITHOUT the two idle Flush
		// calls must produce the identical wire frame sequence, proving
		// repeated Flush with no new input adds no frames or markers.
		c3b, p3b, r3b := taskNewRawServer(t, 8, takeover, 0)
		ctx3b, cancel3b := context.WithTimeout(context.Background(), taskTestTimeout)
		w3b, err := c3b.BufferedWriter(ctx3b, MessageText)
		c.Check(err == nil, "I3b BufferedWriter: %v", err)
		done3b := make(chan error, 1)
		go func() {
			_, e := w3b.Write(want18)
			if e == nil {
				e = w3b.Close()
			}
			done3b <- e
		}()
		frames3b, ferr3b := taskReadMessage(p3b, r3b)
		c.Check(ferr3b == nil, "I3b read frames: %v", ferr3b)
		c.Check(taskWaitErr(t, done3b, "I3b writer") == nil, "I3b writer error")
		c.Check(taskFramesEqual(frames3, frames3b),
			"I3 repeated idle Flush changed the frame sequence: flushed=%d frames baseline=%d", len(frames3), len(frames3b))
		cancel3b()
		_ = c3b.CloseNow()
		_ = p3b.Close()

		// ------------------------------------------------------------------
		// I4: both negotiated contexts over real Conns with a reading peer.
		// Sequence per mode: compressed msg1 (prefix chunks cross threshold),
		// short plain msg2 below threshold, compressed msg3 sharing msg1's
		// pattern. Verifies content round trips, compressor recycling for
		// NoContextTakeover and shared dictionary retention across messages
		// for ContextTakeover; plaintext msg2 must not disturb it.
		// ------------------------------------------------------------------
		for _, mode := range []CompressionMode{CompressionContextTakeover, CompressionNoContextTakeover} {
			modeName := "context-takeover"
			if mode == CompressionNoContextTakeover {
				modeName = "no-context-takeover"
			}
			srv, cli := taskNewPipePair(t, 16, mode)
			ctx4, cancel4 := context.WithTimeout(context.Background(), taskTestTimeout*3)
			msgCh := make(chan []byte, 8)
			readErrCh := make(chan error, 1)
			collectorDone := make(chan struct{})
			go func() {
				defer close(collectorDone)
				for {
					typ, b, e := cli.Read(ctx4)
					if e != nil {
						readErrCh <- e
						return
					}
					if typ == MessageText {
						msgCh <- append([]byte(nil), b...)
					}
				}
			}()

			c.Check(srv.copts != nil, "I4/%s copts negotiated", modeName)
			if mode == CompressionContextTakeover {
				c.Check(!srv.copts.serverNoContextTakeover, "I4/%s server takeover flag false", modeName)
			} else {
				c.Check(srv.copts.serverNoContextTakeover, "I4/%s server no-takeover flag true", modeName)
			}

			msg1 := bytes.Repeat([]byte("context-dict-"), 20) // 260 bytes
			msg2 := []byte("plain-short-msg")                 // 15 bytes < 16 threshold
			msg3 := bytes.Repeat([]byte("context-dict-"), 24) // 312 bytes, shared pattern

			type msgCase struct {
				want   []byte
				chunks [][]byte
			}
			// Chunks are contiguous slices of want so the reassembled
			// message is exactly want; the small leading chunks stay in
			// the prefix cache until the crossing chunk.
			cases := []msgCase{
				{msg1, [][]byte{msg1[:5], msg1[5:10], msg1[10:110], msg1[110:]}},
				{msg2, [][]byte{msg2}},
				{msg3, [][]byte{msg3[:7], msg3[7:13], msg3[13:140], msg3[140:]}},
			}

			var retainedFW *flate.Writer
			for i, mc := range cases {
				wdone := make(chan error, 1)
				go func(chunks [][]byte) {
					w, e := srv.BufferedWriter(ctx4, MessageText)
					if e != nil {
						wdone <- e
						return
					}
					for _, ch := range chunks {
						if _, e = w.Write(ch); e != nil {
							wdone <- e
							return
						}
					}
					wdone <- w.Close()
				}(mc.chunks)

				var got []byte
				select {
				case got = <-msgCh:
				case rerr := <-readErrCh:
					c.Check(false, "I4/%s msg%d client Read error: %v", modeName, i+1, rerr)
				case <-time.After(taskTestTimeout):
					c.Check(false, "I4/%s msg%d client did not receive message", modeName, i+1)
				}
				c.Check(taskWaitErr(t, wdone, fmt.Sprintf("I4/%s msg%d writer", modeName, i+1)) == nil,
					"I4/%s msg%d writer error", modeName, i+1)
				c.Check(bytes.Equal(got, mc.want), "I4/%s msg%d roundtrip mismatch: got %d bytes want %d",
					modeName, i+1, len(got), len(mc.want))

				fw := srv.msgWriter.flateWriter
				switch mode {
				case CompressionContextTakeover:
					c.Check(fw != nil, "I4/%s msg%d compressor retained", modeName, i+1)
					if i == 0 {
						retainedFW = fw
					} else if retainedFW != nil {
						c.Check(fw == retainedFW, "I4/%s msg%d reuses the same compressor/dictionary", modeName, i+1)
					}
				case CompressionNoContextTakeover:
					c.Check(fw == nil, "I4/%s msg%d compressor recycled after close (got %v)", modeName, i+1, fw != nil)
				}
			}

			cancel4()
			_ = srv.CloseNow()
			_ = cli.CloseNow()
			select {
			case <-collectorDone:
			case <-time.After(2 * time.Second):
			}
		}

		// ------------------------------------------------------------------
		// I5: Ping/Pong round trip succeeds while the message prefix is
		// still cached (no data frame emitted yet) over real Conns.
		// ------------------------------------------------------------------
		s5, cl5 := taskNewPipePair(t, 16, CompressionContextTakeover)
		ctx5, cancel5 := context.WithTimeout(context.Background(), taskTestTimeout*3)
		msgCh5 := make(chan []byte, 4)
		go func() {
			for {
				typ, b, e := cl5.Read(ctx5)
				if e != nil {
					return
				}
				if typ == MessageText {
					msgCh5 <- append([]byte(nil), b...)
				}
			}
		}()
		srvReadDone5 := make(chan struct{})
		go func() {
			defer close(srvReadDone5)
			for {
				if _, _, e := s5.Read(ctx5); e != nil {
					return
				}
			}
		}()

		prefix5 := []byte("ping-prefix-5") // 13 < threshold 16, stays cached
		tail5 := bytes.Repeat([]byte("x"), 60)
		want5 := append(append([]byte(nil), prefix5...), tail5...)

		w5, err := s5.BufferedWriter(ctx5, MessageText)
		c.Check(err == nil, "I5 BufferedWriter: %v", err)
		_, err = w5.Write(prefix5)
		c.Check(err == nil, "I5 prefix write: %v", err)

		pingCtx5, pingCancel5 := context.WithTimeout(ctx5, 5*time.Second)
		pingErr := s5.Ping(pingCtx5)
		pingCancel5()
		c.Check(pingErr == nil, "I5 Ping/Pong must work while prefix is cached: %v", pingErr)

		_, err = w5.Write(tail5) // cumulative 73 crosses threshold
		c.Check(err == nil, "I5 crossing write after ping: %v", err)
		c.Check(w5.Close() == nil, "I5 close after ping: %v", err)
		select {
		case got5 := <-msgCh5:
			c.Check(bytes.Equal(got5, want5), "I5 message after interleaved ping mismatch: got %d bytes", len(got5))
		case <-time.After(taskTestTimeout):
			c.Check(false, "I5 client did not receive message after ping")
		}
		cancel5()
		_ = s5.CloseNow()
		_ = cl5.CloseNow()
		select {
		case <-srvReadDone5:
		case <-time.After(2 * time.Second):
		}

		// ------------------------------------------------------------------
		// I6: raw frame ordering — while the prefix is cached the very first
		// wire frame must be the Ping; the consumer answers a masked Pong
		// and the buffered message afterwards decodes correctly.
		// ------------------------------------------------------------------
		c6, p6, r6 := taskNewRawServer(t, 8, takeover, 0)
		ctx6, cancel6 := context.WithTimeout(context.Background(), taskTestTimeout*3)
		srvReadDone6 := make(chan struct{})
		go func() {
			defer close(srvReadDone6)
			for {
				if _, _, e := c6.Read(ctx6); e != nil {
					return
				}
			}
		}()

		type recResult struct {
			frames []taskFrame
			order  []opcode
			err    error
		}
		recCh6 := make(chan recResult, 1)
		go func() {
			var frames []taskFrame
			var order []opcode
			for {
				f, err := taskReadFrame(p6, r6, 5*time.Second)
				if err != nil {
					recCh6 <- recResult{frames, order, err}
					return
				}
				frames = append(frames, f)
				order = append(order, f.opcode)
				if f.opcode == opPing {
					if werr := taskWriteMaskedPong(p6, f.payload); werr != nil {
						recCh6 <- recResult{frames, order, werr}
						return
					}
				}
				if f.fin && (f.opcode == opText || f.opcode == opBinary || f.opcode == opContinuation) {
					recCh6 <- recResult{frames, order, nil}
					return
				}
			}
		}()

		w6, err := c6.BufferedWriter(ctx6, MessageText)
		c.Check(err == nil, "I6 BufferedWriter: %v", err)
		_, err = w6.Write([]byte("aa")) // cached, no frame
		c.Check(err == nil, "I6 prefix write: %v", err)
		pingCtx6, pingCancel6 := context.WithTimeout(ctx6, 5*time.Second)
		pingErr6 := c6.Ping(pingCtx6)
		pingCancel6()
		c.Check(pingErr6 == nil, "I6 raw Ping/Pong while cached: %v", pingErr6)
		_, err = w6.Write(want18[2:]) // 16 b's; cumulative 18 crosses
		c.Check(err == nil, "I6 crossing write: %v", err)
		c.Check(w6.Close() == nil, "I6 close: %v", err)

		var rec6 recResult
		select {
		case rec6 = <-recCh6:
		case <-time.After(taskTestTimeout):
			c.Check(false, "I6 frame consumer timed out")
		}
		c.Check(rec6.err == nil, "I6 consumer: %v", rec6.err)
		if len(rec6.order) > 0 {
			c.Check(rec6.order[0] == opPing, "I6 first wire frame must be Ping while prefix cached; order=%v", rec6.order)
		} else {
			c.Check(false, "I6 consumer recorded no frames")
		}
		got6, derr6 := taskInflateFrames(rec6.frames)
		c.Check(derr6 == nil && bytes.Equal(got6, want18), "I6 post-ping message roundtrip: err=%v got=%q", derr6, got6)
		cancel6()
		_ = c6.CloseNow()
		_ = p6.Close()
		select {
		case <-srvReadDone6:
		case <-time.After(2 * time.Second):
		}
	})
}

// TestTaskFailure covers error paths and the library's locking/state
// conventions: failed writes return errors, per-operation write locks are
// released, Flush/Close do not deadlock, and closed writers reject use.
func TestTaskFailure(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		noCtx := CompressionNoContextTakeover.opts()

		// ------------------------------------------------------------------
		// F1: the peer is gone while the threshold-crossing compressed write
		// is in flight (tiny bufio so the frame hits the broken pipe). The
		// Write must fail, writeMu must be released, and Flush/Close must
		// return errors promptly instead of deadlocking or leaking locks.
		// ------------------------------------------------------------------
		c1, p1, _ := taskNewRawServer(t, 8, noCtx, 16)
		_ = p1.Close() // peer vanished: writes to c1's end fail
		ctx1, cancel1 := context.WithTimeout(context.Background(), taskTestTimeout)
		defer cancel1()

		w1, err := c1.BufferedWriter(ctx1, MessageText)
		c.Check(err == nil, "F1 BufferedWriter after peer close (no I/O yet): %v", err)
		n1, err := w1.Write([]byte("aa"))
		c.Check(err == nil && n1 == 2, "F1 prefix bytes accepted into cache: n=%d err=%v", n1, err)
		_, err = w1.Write(bytes.Repeat([]byte("b"), 16))
		c.Check(err != nil, "F1 threshold-crossing write must fail on broken pipe, got nil")

		c.Check(c1.msgWriter.writeMu.tryLock(), "F1 writeMu must be released after failed Write")
		c1.msgWriter.writeMu.unlock()

		flushCh1 := make(chan error, 1)
		go func() { flushCh1 <- w1.Flush() }()
		ferr1 := taskWaitErr(t, flushCh1, "F1 Flush")
		c.Check(ferr1 != nil, "F1 Flush after write failure must return error, got nil")
		c.Check(c1.msgWriter.writeMu.tryLock(), "F1 writeMu must be released after Flush")
		c1.msgWriter.writeMu.unlock()

		closeCh1 := make(chan error, 1)
		go func() { closeCh1 <- w1.Close() }()
		cerr1 := taskWaitErr(t, closeCh1, "F1 Close")
		c.Check(cerr1 != nil, "F1 Close after failure must return error, got nil")
		c.Check(c1.msgWriter.writeMu.tryLock(), "F1 writeMu must be released after Close")
		c1.msgWriter.writeMu.unlock()
		c.Check(len(c1.msgWriter.prefix) == 0, "F1 consumed prefix must not be retained for a second send")

		_ = c1.CloseNow()
		c.Check(c1.isClosed(), "F1 CloseNow marks connection closed")

		// A new writer on the dead connection cannot acquire the lifetime
		// lock through the closed channel and must fail fast.
		bgCtx := context.Background()
		w1b, err := c1.BufferedWriter(bgCtx, MessageText)
		c.Check(err != nil && w1b == nil, "F1 new BufferedWriter on closed conn must fail: w=%v err=%v", w1b, err)

		// ------------------------------------------------------------------
		// F2: early-Flush plaintext delivery against a broken peer fails
		// from the buffer flush; the prefix frame is attempted once and the
		// subsequent Close still returns without hanging.
		// ------------------------------------------------------------------
		c2, p2, _ := taskNewRawServer(t, 8, noCtx, 0)
		_ = p2.Close()
		ctx2, cancel2 := context.WithTimeout(context.Background(), taskTestTimeout)
		defer cancel2()

		w2, err := c2.BufferedWriter(ctx2, MessageText)
		c.Check(err == nil, "F2 BufferedWriter: %v", err)
		_, err = w2.Write([]byte("aa"))
		c.Check(err == nil, "F2 prefix write: %v", err)
		flushCh2 := make(chan error, 1)
		go func() { flushCh2 <- w2.Flush() }()
		ferr2 := taskWaitErr(t, flushCh2, "F2 early Flush")
		c.Check(ferr2 != nil, "F2 early Flush must fail on broken pipe, got nil")
		c.Check(c2.msgWriter.writeMu.tryLock(), "F2 writeMu released after failed Flush")
		c2.msgWriter.writeMu.unlock()

		closeCh2 := make(chan error, 1)
		go func() { closeCh2 <- w2.Close() }()
		cerr2 := taskWaitErr(t, closeCh2, "F2 Close")
		c.Check(cerr2 != nil, "F2 Close must report the broken connection, got nil")
		c.Check(c2.msgWriter.writeMu.tryLock(), "F2 writeMu released after Close")
		c2.msgWriter.writeMu.unlock()
		_ = c2.CloseNow()

		// ------------------------------------------------------------------
		// F3: on a healthy connection, use after Close is rejected by
		// Write/Flush and a second Close reports "already closed"; the
		// consumer still reads the complete final frame sequence.
		// ------------------------------------------------------------------
		c3, p3, r3 := taskNewRawServer(t, 8, noCtx, 0)
		ctx3, cancel3 := context.WithTimeout(context.Background(), taskTestTimeout)
		defer cancel3()
		w3, err := c3.BufferedWriter(ctx3, MessageText)
		c.Check(err == nil, "F3 BufferedWriter: %v", err)
		_, err = w3.Write([]byte("done"))
		c.Check(err == nil, "F3 write: %v", err)
		closeCh3 := make(chan error, 1)
		go func() { closeCh3 <- w3.Close() }()
		frames3, ferr3 := taskReadMessage(p3, r3)
		c.Check(ferr3 == nil, "F3 consumer frames: %v", ferr3)
		c.Check(taskWaitErr(t, closeCh3, "F3 Close") == nil, "F3 first Close must succeed")
		c.Check(len(frames3) >= 1 && frames3[len(frames3)-1].fin, "F3 final frame observed")

		_, err = w3.Write([]byte("x"))
		c.Check(err != nil, "F3 Write after Close must error, got nil")
		c.Check(w3.Flush() != nil, "F3 Flush after Close must error, got nil")
		c.Check(w3.Close() != nil, "F3 double Close must error, got nil")

		// The lifetime lock was released by the successful Close: a fresh
		// BufferedWriter on the same healthy conn can be acquired (the
		// previous message is fully closed).
		w3b, err := c3.BufferedWriter(ctx3, MessageText)
		c.Check(err == nil && w3b != nil, "F3 new writer after Close acquires lifetime lock: %v", err)
		closeCh3b := make(chan error, 1)
		go func() { closeCh3b <- w3b.Close() }()
		_, ferr3b := taskReadMessage(p3, r3)
		c.Check(ferr3b == nil, "F3 second empty message frames: %v", ferr3b)
		c.Check(taskWaitErr(t, closeCh3b, "F3 second Close") == nil, "F3 second Close")
		cancel3()
		_ = c3.CloseNow()
		_ = p3.Close()
	})
}

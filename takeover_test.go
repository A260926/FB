// Copyright 2026 The Gorilla WebSocket Authors. All rights reserved.
// Use of this source code is governed by a BSD-style
// license that can be found in the LICENSE file.

package websocket

import (
	"bufio"
	"bytes"
	"compress/flate"
	"encoding/binary"
	"io"
	"net"
	"net/http"
	"strings"
	"testing"
	"time"

	"github.com/gorilla/websocket/task_support/taskcheck"
)

// ---------------------------------------------------------------------------
// Test helpers: wire inspection and in-memory handshakes.
// ---------------------------------------------------------------------------

// rawFrame is a parsed frame from a captured byte stream.
type rawFrame struct {
	fin     bool
	rsv1    bool
	opcode  int
	payload []byte
	masked  bool
}

// readWireFrames parses a captured server-to-client byte stream into frames.
func readWireFrames(t *testing.T, b []byte) []rawFrame {
	t.Helper()
	var frames []rawFrame
	for len(b) > 0 {
		if len(b) < 2 {
			t.Fatalf("truncated frame header: %d bytes", len(b))
		}
		f := rawFrame{fin: b[0]&finalBit != 0, rsv1: b[0]&rsv1Bit != 0, opcode: int(b[0] & 0xf)}
		n := int(b[1] & 0x7f)
		pos := 2
		f.masked = b[1]&maskBit != 0
		switch n {
		case 126:
			n = int(binary.BigEndian.Uint16(b[2:]))
			pos = 4
		case 127:
			n = int(binary.BigEndian.Uint64(b[2:]))
			pos = 10
		}
		if f.masked {
			pos += 4
		}
		if pos+n > len(b) {
			t.Fatalf("truncated frame payload: need %d have %d", pos+n, len(b))
		}
		f.payload = append([]byte(nil), b[pos:pos+n]...)
		frames = append(frames, f)
		b = b[pos+n:]
	}
	return frames
}

// appendFrame encodes an unmasked, unfragmented frame.
func appendFrame(buf *bytes.Buffer, fin, rsv1 bool, opcode int, payload []byte) {
	b0 := byte(opcode)
	if fin {
		b0 |= finalBit
	}
	if rsv1 {
		b0 |= rsv1Bit
	}
	buf.WriteByte(b0)
	switch {
	case len(payload) > 65535:
		buf.WriteByte(127)
		binary.Write(buf, binary.BigEndian, uint64(len(payload)))
	case len(payload) > 125:
		buf.WriteByte(126)
		binary.Write(buf, binary.BigEndian, uint16(len(payload)))
	default:
		buf.WriteByte(byte(len(payload)))
	}
	buf.Write(payload)
}

// messagesFromFrames groups frames into data messages, concatenating
// continuation frames. It ignores control frames.
func messagesFromFrames(frames []rawFrame) [][]byte {
	var msgs [][]byte
	for _, f := range frames {
		if f.opcode != continuationFrame && f.opcode != TextMessage && f.opcode != BinaryMessage {
			continue
		}
		if f.opcode != continuationFrame {
			msgs = append(msgs, nil)
		}
		msgs[len(msgs)-1] = append(msgs[len(msgs)-1], f.payload...)
	}
	return msgs
}

// randomPayload builds a length-n byte slice that has little internal
// repetition but is deterministic.
func randomPayload(seed uint32, n int) []byte {
	p := make([]byte, n)
	for i := range p {
		seed = seed*1664525 + 1013904223
		p[i] = byte(seed >> 24)
	}
	return p
}

// decodeMessagesWithFlate independently decodes a sequence of per-message
// deflate segments using only compress/flate and the preceding plaintext as
// the preset dictionary. It does not use the package's decompressor, so it
// cross-checks the wire format against a plain standard library reader.
func decodeMessagesWithFlate(t *testing.T, segments [][]byte, history []byte) [][]byte {
	t.Helper()
	var out [][]byte
	for i, seg := range segments {
		var rb bytes.Buffer
		rb.Write(seg)
		// RFC 7692: the final four bytes were removed by the sender; restore
		// them and add a final block so flate can reach EOF.
		rb.Write([]byte{0, 0, 0xff, 0xff, 0x01, 0, 0, 0xff, 0xff})
		var dr io.ReadCloser
		if len(history) == 0 {
			dr = flate.NewReader(&rb)
		} else {
			dr = flate.NewReaderDict(&rb, history)
		}
		got, err := io.ReadAll(dr)
		dr.Close()
		if err != nil {
			t.Fatalf("standard library cannot decode message %d: %v", i, err)
		}
		out = append(out, got)
		appendWindow(&history, got)
	}
	return out
}

// encodeWithFlate compresses messages the way a context-takeover peer would:
// each message is a fresh flate stream primed with the preceding plaintext as
// a preset dictionary. Only the standard library is used. The result is used
// as an inbound wire stream so the package's reader is checked against a
// foreign producer.
func encodeWithFlate(t *testing.T, history []byte, messages [][]byte) [][]byte {
	t.Helper()
	var segs [][]byte
	for _, msg := range messages {
		var b bytes.Buffer
		var fw *flate.Writer
		var err error
		if len(history) == 0 {
			fw, err = flate.NewWriter(&b, flate.BestSpeed)
		} else {
			fw, err = flate.NewWriterDict(&b, flate.BestSpeed, history)
		}
		if err != nil {
			t.Fatalf("flate writer: %v", err)
		}
		if _, err := fw.Write(msg); err != nil {
			t.Fatalf("flate write: %v", err)
		}
		if err := fw.Flush(); err != nil {
			t.Fatalf("flate flush: %v", err)
		}
		seg := b.Bytes()
		if !bytes.Equal(seg[len(seg)-4:], []byte{0, 0, 0xff, 0xff}) {
			t.Fatalf("flate did not end a message with an empty stored block")
		}
		segs = append(segs, append([]byte(nil), seg[:len(seg)-4]...))
		fw.Close()
		appendWindow(&history, msg)
	}
	return segs
}

// pipeDialer performs the client handshake over net.Pipe so no listening
// socket is required. The peer side is driven by respond, which receives the
// request and returns the response header lines (without the status line).
func pipeDialer(t *testing.T, d Dialer, respond func(req *http.Request) []string) (*Conn, *http.Response, error) {
	t.Helper()
	clientConn, peerConn := net.Pipe()
	go func() {
		defer peerConn.Close()
		req, err := http.ReadRequest(bufioReader(peerConn))
		if err != nil {
			return
		}
		lines := []string{
			"HTTP/1.1 101 Switching Protocols",
			"Upgrade: websocket",
			"Connection: Upgrade",
			"Sec-WebSocket-Accept: " + computeAcceptKey(req.Header.Get("Sec-WebSocket-Key")),
		}
		lines = append(lines, respond(req)...)
		lines = append(lines, "", "")
		peerConn.Write([]byte(joinLines(lines)))
		// Keep the peer alive until the client closes; reads on a closed
		// client connection simply error.
		io.Copy(io.Discard, peerConn)
	}()
	d.NetDial = func(network, addr string) (net.Conn, error) { return clientConn, nil }
	d.HandshakeTimeout = 5 * time.Second
	conn, resp, err := d.Dial("ws://example.com/", nil)
	if conn != nil {
		// The peer goroutine above holds the other end open.
	}
	if err != nil {
		clientConn.Close()
	}
	return conn, resp, err
}

func bufioReader(c net.Conn) *bufio.Reader { return bufio.NewReader(c) }

func joinLines(lines []string) string {
	var b bytes.Buffer
	for _, l := range lines {
		b.WriteString(l)
		b.WriteString("\r\n")
	}
	return b.String()
}

// testUpgraderConn performs Upgrader.Upgrade against an in-memory hijackable
// ResponseWriter and returns the resulting connection plus the captured
// response bytes.
func testUpgraderConn(t *testing.T, u Upgrader, requestExtensions string) (*Conn, string) {
	t.Helper()
	client, server := net.Pipe()
	brw := bufio.NewReadWriter(bufio.NewReaderSize(server, 1024), bufio.NewWriterSize(server, 1024))
	rw := &hijackableRW{header: http.Header{}, conn: server, brw: brw}

	req, err := http.NewRequest(http.MethodGet, "http://example.com/", nil)
	if err != nil {
		t.Fatal(err)
	}
	req.Header.Set("Connection", "Upgrade")
	req.Header.Set("Upgrade", "websocket")
	req.Header.Set("Sec-WebSocket-Version", "13")
	req.Header.Set("Sec-WebSocket-Key", "dGhlIHNhbXBsZSBub25jZQ==")
	if requestExtensions != "" {
		req.Header.Set("Sec-WebSocket-Extensions", requestExtensions)
	}

	respCh := make(chan string, 1)
	go func() {
		buf := make([]byte, 4096)
		n, _ := client.Read(buf)
		respCh <- string(buf[:n])
	}()

	conn, err := u.Upgrade(rw, req, nil)
	if err != nil {
		client.Close()
		server.Close()
		<-respCh
		t.Fatalf("upgrade: %v", err)
	}
	resp := <-respCh
	client.Close()
	server.Close()
	return conn, resp
}

// hijackableRW is a minimal http.ResponseWriter that supports Hijack.
type hijackableRW struct {
	header http.Header
	conn   net.Conn
	brw    *bufio.ReadWriter
}

func (h *hijackableRW) Header() http.Header         { return h.header }
func (h *hijackableRW) Write(p []byte) (int, error) { return len(p), nil }
func (h *hijackableRW) WriteHeader(int)             {}
func (h *hijackableRW) Hijack() (net.Conn, *bufio.ReadWriter, error) {
	return h.conn, h.brw, nil
}

// newWireWriter returns a server Conn whose writes are captured in a buffer.
func newWireWriter(t *testing.T) (*Conn, *bytes.Buffer) {
	t.Helper()
	var buf bytes.Buffer
	conn := newTestConn(nil, &buf, true)
	conn.newCompressionWriter = compressNoContextTakeover
	conn.newDecompressionReader = decompressNoContextTakeover
	conn.writeContextTakeover = true
	return conn, &buf
}

// newWireReader returns a client Conn reading a captured inbound stream with
// read context takeover enabled.
func newWireReader(r io.Reader) *Conn {
	c := newTestConn(r, io.Discard, false)
	c.newCompressionWriter = compressNoContextTakeover
	c.newDecompressionReader = decompressNoContextTakeover
	c.readContextTakeover = true
	return c
}

// ---------------------------------------------------------------------------
// Group 1: negotiation, per direction, old and new modes.
// ---------------------------------------------------------------------------

func TestTakeoverNegotiation(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// The new client offers plain permessage-deflate (no reset parameters)
		// and the server in takeover mode echoes none, so both directions take
		// over.
		conn, _, err := pipeDialer(t, Dialer{
			EnableCompression:     true,
			EnableContextTakeover: true,
		}, func(req *http.Request) []string {
			c.Check(req.Header.Get("Sec-WebSocket-Extensions") == "permessage-deflate",
				"client takeover request is plain permessage-deflate, got %q", req.Header.Get("Sec-WebSocket-Extensions"))
			return []string{"Sec-WebSocket-Extensions: permessage-deflate"}
		})
		c.Check(err == nil, "client dial failed: %v", err)
		if err == nil {
			c.Check(conn.readContextTakeover, "read direction should take over when no reset parameter")
			c.Check(conn.writeContextTakeover, "write direction should take over when no reset parameter")
			conn.Close()
		}

		// A takeover client accepts a response that requires only one direction
		// to reset, and keeps takeover for the other direction. This table
		// pins each direction mapping.
		cases := []struct {
			name          string
			response      string
			readTakeover  bool
			writeTakeover bool
		}{
			{"both reset", "permessage-deflate; server_no_context_takeover; client_no_context_takeover", false, false},
			{"neither", "permessage-deflate", true, true},
			{"server resets", "permessage-deflate; server_no_context_takeover", false, true},
			{"client resets", "permessage-deflate; client_no_context_takeover", true, false},
		}
		for _, tc := range cases {
			conn, _, err := pipeDialer(t, Dialer{
				EnableCompression:     true,
				EnableContextTakeover: true,
			}, func(*http.Request) []string {
				return []string{"Sec-WebSocket-Extensions: " + tc.response}
			})
			c.Check(err == nil, "%s: client rejected a valid response: %v", tc.name, err)
			if err != nil {
				continue
			}
			c.Check(conn.readContextTakeover == tc.readTakeover,
				"%s: read takeover = %v, want %v", tc.name, conn.readContextTakeover, tc.readTakeover)
			c.Check(conn.writeContextTakeover == tc.writeTakeover,
				"%s: write takeover = %v, want %v", tc.name, conn.writeContextTakeover, tc.writeTakeover)
			conn.Close()
		}

		// The legacy client (EnableContextTakeover false) still requires both
		// directions to reset. A response missing either parameter must be
		// rejected.
		for _, response := range []string{
			"permessage-deflate",
			"permessage-deflate; server_no_context_takeover",
			"permessage-deflate; client_no_context_takeover",
		} {
			_, _, err := pipeDialer(t, Dialer{EnableCompression: true}, func(*http.Request) []string {
				return []string{"Sec-WebSocket-Extensions: " + response}
			})
			c.Check(err == errInvalidCompression,
				"legacy client should reject %q, got %v", response, err)
		}
		// ... and accepts the full both-reset response.
		conn, _, err = pipeDialer(t, Dialer{EnableCompression: true}, func(req *http.Request) []string {
			c.Check(req.Header.Get("Sec-WebSocket-Extensions") ==
				"permessage-deflate; server_no_context_takeover; client_no_context_takeover",
				"legacy client request should demand both resets, got %q", req.Header.Get("Sec-WebSocket-Extensions"))
			return []string{"Sec-WebSocket-Extensions: permessage-deflate; server_no_context_takeover; client_no_context_takeover"}
		})
		c.Check(err == nil, "legacy client rejected both-reset response: %v", err)
		if err == nil {
			c.Check(!conn.readContextTakeover && !conn.writeContextTakeover,
				"legacy client must reset both directions")
			conn.Close()
		}

		// Server in takeover mode: each direction follows whether the peer sent
		// the corresponding reset parameter, and any such parameter is echoed
		// in the response.
		serverCases := []struct {
			name          string
			request       string
			wantResponse  string
			readTakeover  bool // client direction (server read)
			writeTakeover bool // server direction (server write)
		}{
			{"neither", "permessage-deflate", "permessage-deflate", true, true},
			{"server resets", "permessage-deflate; server_no_context_takeover",
				"permessage-deflate; server_no_context_takeover", true, false},
			{"client resets", "permessage-deflate; client_no_context_takeover",
				"permessage-deflate; client_no_context_takeover", false, true},
			{"both reset", "permessage-deflate; server_no_context_takeover; client_no_context_takeover",
				"permessage-deflate; client_no_context_takeover; server_no_context_takeover", false, false},
		}
		for _, tc := range serverCases {
			conn, resp := testUpgraderConn(t, Upgrader{
				EnableCompression:     true,
				EnableContextTakeover: true,
			}, tc.request)
			c.Check(conn.readContextTakeover == tc.readTakeover,
				"%s: server read takeover = %v, want %v", tc.name, conn.readContextTakeover, tc.readTakeover)
			c.Check(conn.writeContextTakeover == tc.writeTakeover,
				"%s: server write takeover = %v, want %v", tc.name, conn.writeContextTakeover, tc.writeTakeover)
			c.Check(containsExtension(resp, tc.wantResponse),
				"%s: response should carry %q, got %q", tc.name, tc.wantResponse, extensionLine(resp))
			conn.Close()
		}

		// Legacy server (EnableContextTakeover false) still responds with both
		// reset parameters regardless of what the client asked for.
		conn, upgradeResp := testUpgraderConn(t, Upgrader{EnableCompression: true},
			"permessage-deflate")
		c.Check(!conn.readContextTakeover && !conn.writeContextTakeover,
			"legacy server must reset both directions")
		c.Check(containsExtension(upgradeResp, "permessage-deflate; server_no_context_takeover; client_no_context_takeover"),
			"legacy server response should demand both resets, got %q", extensionLine(upgradeResp))
		conn.Close()

		// EnableContextTakeover without EnableCompression must not negotiate
		// anything.
		conn, upgradeResp = testUpgraderConn(t, Upgrader{EnableContextTakeover: true},
			"permessage-deflate; server_no_context_takeover; client_no_context_takeover")
		c.Check(conn.newCompressionWriter == nil, "context takeover without compression must not set a compression writer")
		c.Check(extensionLine(upgradeResp) == "", "context takeover without compression must not send an extension, got %q", extensionLine(upgradeResp))
		conn.Close()

		// A client-side connection applies takeover identically when it is the
		// one writing masked frames; the flag is not tied to the server role.
		clientConn, clientWire := newMaskedWireWriter(t)
		c.Check(clientConn.writeContextTakeover, "client write takeover flag")
		maskedPayload := randomPayload(61, 2500)
		for i := 0; i < 3; i++ {
			c.Check(clientConn.WriteMessage(BinaryMessage, maskedPayload) == nil, "masked write %d", i)
		}
		maskedFrames := readWireFrames(t, clientWire.Bytes())
		c.Check(maskedFrames[0].masked, "client frames must be masked")
		maskedMsgs := messagesFromFrames(maskedFrames)
		c.Check(len(maskedMsgs) == 3, "masked: expected 3 messages, got %d", len(maskedMsgs))
		if len(maskedMsgs) == 3 {
			c.Check(len(maskedMsgs[1]) < len(maskedMsgs[0])/10,
				"masked client message should reference earlier history: %d vs %d", len(maskedMsgs[1]), len(maskedMsgs[0]))
		}
		// Decode the masked frames the way a server would: unmask in place
		// using the frame key, then decompress with the independent reader.
		unmasked := unmaskFrames(clientWire.Bytes(), maskedFrames)
		decodedMasked := decodeMessagesWithFlate(t, messagesFromFrames(readWireFrames(t, unmasked)), nil)
		for i := range decodedMasked {
			c.Check(bytes.Equal(decodedMasked[i], maskedPayload), "masked message %d payload", i)
		}
	})
}

// extensionLine returns the value of the Sec-WebSocket-Extensions response
// header, or "" if absent.
func extensionLine(resp string) string {
	for _, line := range bytes.Split([]byte(resp), []byte("\r\n")) {
		s := string(line)
		if len(s) > len("Sec-WebSocket-Extensions:") &&
			bytes.EqualFold([]byte(s[:len("Sec-WebSocket-Extensions:")]), []byte("Sec-WebSocket-Extensions:")) {
			return strings.TrimSpace(s[len("Sec-WebSocket-Extensions:"):])
		}
	}
	return ""
}

func containsExtension(resp, want string) bool {
	return extensionLine(resp) == want
}

// newMaskedWireWriter returns a client Conn (masked frames) capturing its
// output, with write context takeover enabled.
func newMaskedWireWriter(t *testing.T) (*Conn, *bytes.Buffer) {
	t.Helper()
	var buf bytes.Buffer
	conn := newTestConn(nil, &buf, false)
	conn.newCompressionWriter = compressNoContextTakeover
	conn.newDecompressionReader = decompressNoContextTakeover
	conn.writeContextTakeover = true
	return conn, &buf
}

// unmaskFrames returns a copy of the wire bytes with each masked frame's
// payload unmasked. Input frames must have been parsed by readWireFrames.
func unmaskFrames(wire []byte, frames []rawFrame) []byte {
	var out bytes.Buffer
	pos := 0
	for _, f := range frames {
		start := pos
		pos += 2
		if wire[start+1]&0x7f == 126 {
			pos += 2
		} else if wire[start+1]&0x7f == 127 {
			pos += 8
		}
		key := [4]byte{}
		if f.masked {
			copy(key[:], wire[pos:pos+4])
			pos += 4
		}
		out.Write(wire[start:pos])
		payload := append([]byte(nil), wire[pos:pos+len(f.payload)]...)
		if f.masked {
			maskBytes(key, 0, payload)
		}
		out.Write(payload)
		pos += len(f.payload)
	}
	return out.Bytes()
}

// ---------------------------------------------------------------------------
// Group 2: actual use on a message stream.
// ---------------------------------------------------------------------------

func TestTakeoverStream(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// --- Writer: a later identical message must reference earlier history.
		const msgLen = 3000
		payload := randomPayload(7, msgLen)
		wconn, wire := newWireWriter(t)
		for i := 0; i < 4; i++ {
			c.Check(wconn.WriteMessage(BinaryMessage, payload) == nil, "write message %d", i)
		}
		frames := readWireFrames(t, wire.Bytes())
		msgs := messagesFromFrames(frames)
		c.Check(len(msgs) == 4, "expected 4 messages, got %d", len(msgs))
		if len(msgs) == 4 {
			c.Check(len(msgs[0]) > msgLen, "first message should be at least as large as its payload, got %d", len(msgs[0]))
			// A later message that references the previous history compresses
			// to a tiny fraction of the first message.
			c.Check(len(msgs[1]) < len(msgs[0])/10,
				"second message should reference earlier history: %d vs %d", len(msgs[1]), len(msgs[0]))
			c.Check(len(msgs[3]) < len(msgs[0])/10,
				"fourth message should reference earlier history: %d vs %d", len(msgs[3]), len(msgs[0]))
		}
		// Every data message's first frame carries RSV1.
		c.Check(countRSV1FirstFrames(frames) == 4, "each compressed message should set RSV1 on its first frame")

		// --- Independent standard-library decode of the captured wire stream.
		// This proves the bytes are genuine permessage-deflate with history,
		// not just that our own decoder understands them.
		decoded := decodeMessagesWithFlate(t, msgs, nil)
		c.Check(len(decoded) == 4, "standard library decoded %d messages", len(decoded))
		for i := range decoded {
			c.Check(bytes.Equal(decoded[i], payload), "standard library decoded message %d incorrectly", i)
		}

		// --- Reader: decode a foreign stream produced only with compress/flate.
		// Message 2 repeats message 0's content at a non-trivial distance
		// within the 32KiB window.
		inA := randomPayload(11, 2000)
		inB := randomPayload(13, 60)       // short, unrelated
		inC := append([]byte(nil), inA...) // references inA at distance 2060
		segs := encodeWithFlate(t, nil, [][]byte{inA, inB, inC})
		var inbound bytes.Buffer
		for _, s := range segs {
			appendFrame(&inbound, true, true, BinaryMessage, s)
		}
		rconn := newWireReader(bytes.NewReader(inbound.Bytes()))
		for i, want := range [][]byte{inA, inB, inC} {
			mt, got, err := rconn.ReadMessage()
			c.Check(err == nil, "read foreign message %d: %v", i, err)
			c.Check(mt == BinaryMessage, "read foreign message %d type %d", i, mt)
			c.Check(bytes.Equal(got, want), "read foreign message %d payload mismatch (len %d vs %d)", i, len(got), len(want))
		}

		// --- Per-connection, per-direction window is capped at 32KiB, and
		// history never leaks between connections.
		big := randomPayload(17, 40000) // > 32KiB
		c1, _ := newWireWriter(t)
		c1.WriteMessage(BinaryMessage, big)
		c.Check(len(c1.writeHistory) == maxContextTakeoverHistory,
			"write history should be capped at %d, got %d", maxContextTakeoverHistory, len(c1.writeHistory))
		c.Check(bytes.Equal(c1.writeHistory, big[len(big)-maxContextTakeoverHistory:]),
			"retained write history should be the trailing window of the payload")
		c2, _ := newWireWriter(t)
		c2.WriteMessage(BinaryMessage, []byte("other connection"))
		c.Check(!bytes.Contains(c2.writeHistory, big[:64]),
			"a new connection's history must not contain another connection's plaintext")

		// Reading in one connection must not seed another connection's read
		// history.
		rA := newWireReader(bytes.NewReader(inbound.Bytes()))
		for i := 0; i < 3; i++ {
			if _, _, err := rA.ReadMessage(); err != nil {
				c.Check(false, "prime read history: %v", err)
			}
		}
		c.Check(len(rA.readHistory) > 0, "read history should be populated")
		rB := newWireReader(bytes.NewReader(inbound.Bytes()))
		_ = rB
		c.Check(len(rB.readHistory) == 0, "a fresh connection must start with empty read history")

		// --- Fragmented message with an interleaved Ping/Pong: the dictionary
		// advances over the whole message and control frames are handled.
		fragA := randomPayload(19, 5000)
		fragB := append([]byte(nil), fragA...)
		// Compress fragA as one continuous message, then split it across a
		// data frame + a continuation frame, inserting a Ping in between.
		wf, wbuf := newWireWriter(t)
		wf.WriteMessage(BinaryMessage, fragA)
		wf.WriteMessage(BinaryMessage, fragB)
		fframes := readWireFrames(t, wbuf.Bytes())
		c.Check(countRSV1FirstFrames(fframes) == 2, "fragmented source should be two compressed messages")

		// Build a wire stream manually: a compressed message split into
		// multiple frames with a Ping between two of them, followed by a
		// second (history-dependent) message.
		var spl bytes.Buffer
		var raw bytes.Buffer
		splitConn := newTestConn(nil, &raw, true)
		splitConn.newCompressionWriter = compressNoContextTakeover
		splitConn.writeContextTakeover = true
		// Make the message large enough to span multiple frames.
		largeA := randomPayload(23, 12000)
		splitConn.WriteMessage(BinaryMessage, largeA)
		splitConn.WriteMessage(BinaryMessage, largeA)
		sf := readWireFrames(t, raw.Bytes())
		// Frames for message 1 occupy sf[0..k-1] (opcode Binary then continuations).
		msg1Frames := 0
		for i, f := range sf {
			if i > 0 && f.opcode != continuationFrame {
				break
			}
			msg1Frames++
		}
		c.Check(msg1Frames > 1, "test setup: message should be fragmented, got %d frames", msg1Frames)
		// Write all frames of message 1, injecting a Ping after the first.
		writeRawFrame(&spl, sf[0].fin, sf[0].rsv1, sf[0].opcode, sf[0].payload)
		var pongBuf bytes.Buffer
		appendFrame(&pongBuf, true, false, PingMessage, []byte("frag-ping"))
		spl.Write(pongBuf.Bytes())
		for _, f := range sf[1:msg1Frames] {
			writeRawFrame(&spl, f.fin, f.rsv1, f.opcode, f.payload)
		}
		for _, f := range sf[msg1Frames:] {
			writeRawFrame(&spl, f.fin, f.rsv1, f.opcode, f.payload)
		}
		pinged := newWireReader(bytes.NewReader(spl.Bytes()))
		pongs := 0
		pinged.SetPingHandler(func(appData string) error {
			pongs++
			return nil
		})
		c.Check(pongs == 0, "no ping handled yet")
		mt, m1, err := pinged.ReadMessage()
		c.Check(err == nil && bytes.Equal(m1, largeA) && mt == BinaryMessage,
			"fragmented message with ping: err=%v len=%d", err, len(m1))
		c.Check(pongs == 1, "interleaved ping should be handled while reading the message, got %d pongs", pongs)
		mt, m2, err := pinged.ReadMessage()
		c.Check(err == nil && bytes.Equal(m2, largeA) && mt == BinaryMessage,
			"dependent message after interleaved ping: err=%v len=%d", err, len(m2))

		// --- Partial read then NextReader: the rest of the compressed payload
		// must still advance history so the next dependent message decodes.
		partialSrc := newTestConn(nil, io.Discard, true)
		var partialWire bytes.Buffer
		partialSrc.conn = fakeNetConn{Writer: &partialWire}
		partialSrc.newCompressionWriter = compressNoContextTakeover
		partialSrc.writeContextTakeover = true
		// First message is long and random; the second repeats it.
		partA := randomPayload(29, 18000)
		partialSrc.WriteMessage(BinaryMessage, partA)
		partialSrc.WriteMessage(BinaryMessage, partA)
		// Inject a Ping into the first message's continuation boundary.
		pf := readWireFrames(t, partialWire.Bytes())
		msg1Count := 0
		for i, f := range pf {
			if i > 0 && f.opcode != continuationFrame {
				break
			}
			msg1Count++
		}
		var partialStream bytes.Buffer
		writeRawFrame(&partialStream, pf[0].fin, pf[0].rsv1, pf[0].opcode, pf[0].payload)
		var pingOnly bytes.Buffer
		appendFrame(&pingOnly, true, false, PingMessage, []byte("during-partial"))
		partialStream.Write(pingOnly.Bytes())
		for _, f := range pf[1:] {
			writeRawFrame(&partialStream, f.fin, f.rsv1, f.opcode, f.payload)
		}
		preader := newWireReader(bytes.NewReader(partialStream.Bytes()))
		partialPongs := 0
		preader.SetPingHandler(func(string) error { partialPongs++; return nil })
		_, r, err := preader.NextReader()
		c.Check(err == nil, "partial: NextReader failed: %v", err)
		head := make([]byte, 100)
		n, err := io.ReadFull(r, head)
		c.Check(err == nil, "partial read failed: %v", err)
		c.Check(n == 100 && bytes.Equal(head, partA[:100]), "partial read returned wrong prefix")
		// Advance without reading the rest.
		_, r2, err := preader.NextReader()
		c.Check(err == nil, "partial: second NextReader failed: %v", err)
		got2, err := io.ReadAll(r2)
		c.Check(err == nil, "partial: second message read failed: %v", err)
		c.Check(bytes.Equal(got2, partA), "partial: second dependent message mismatch len=%d", len(got2))
		c.Check(partialPongs == 1, "partial: interleaved ping should be handled, got %d", partialPongs)

		// --- Decompression errors are persistent connection read errors.
		var badWire bytes.Buffer
		good := randomPayload(31, 500)
		bw := newTestConn(nil, io.Discard, true)
		bw.newCompressionWriter = compressNoContextTakeover
		bw.writeContextTakeover = true
		var bwBuf bytes.Buffer
		bw.conn = fakeNetConn{Writer: &bwBuf}
		bw.WriteMessage(BinaryMessage, good)
		badWire.Write(bwBuf.Bytes())
		var garbage bytes.Buffer
		appendFrame(&garbage, true, true, BinaryMessage, []byte{0xff, 0xff, 0xff, 0xff})
		badWire.Write(garbage.Bytes())
		br := newWireReader(bytes.NewReader(badWire.Bytes()))
		_, _, err = br.ReadMessage()
		c.Check(err == nil, "first good message: %v", err)
		_, r3, err := br.NextReader()
		if err == nil {
			_, err = io.ReadAll(r3)
		}
		c.Check(err != nil, "corrupt compressed message should produce a read error")
		_, _, err2 := br.NextReader()
		c.Check(err2 != nil && err2 == err, "read error should persist: first %v, then %v", err, err2)

		// --- EnableWriteCompression(false) plaintext neither adds to nor
		// clears the history; re-enabling continues from the old history.
		plw, plWire := newWireWriter(t)
		shared := randomPayload(37, 2500)
		c.Check(plw.WriteMessage(BinaryMessage, shared) == nil, "plaintext test: first compressed write")
		historyLenBefore := len(plw.writeHistory)
		c.Check(historyLenBefore > 0, "plaintext test: write history should be non-empty")
		plw.EnableWriteCompression(false)
		c.Check(plw.WriteMessage(BinaryMessage, []byte("this is plaintext in the middle")) == nil,
			"plaintext write should succeed")
		c.Check(len(plw.writeHistory) == historyLenBefore && bytes.Equal(plw.writeHistory, shared),
			"a plaintext message must neither add to nor clear the compression history")
		plw.EnableWriteCompression(true)
		c.Check(plw.WriteMessage(BinaryMessage, shared) == nil, "re-enabled compressed write")
		plf := readWireFrames(t, plWire.Bytes())
		plmsgs := messagesFromFrames(plf)
		c.Check(len(plmsgs) == 3, "plaintext test: expected 3 messages, got %d", len(plmsgs))
		if len(plmsgs) == 3 {
			// The plaintext message is not compressed and not RSV1.
			plainSeen := false
			for _, f := range plf {
				if f.opcode == BinaryMessage && !f.rsv1 {
					plainSeen = true
					c.Check(string(f.payload) == "this is plaintext in the middle", "plaintext payload altered")
				}
			}
			c.Check(plainSeen, "plaintext frame should not have RSV1")
			c.Check(len(plmsgs[2]) < len(plmsgs[0])/5,
				"message after plaintext should still reference earlier compressed history: %d vs %d", len(plmsgs[2]), len(plmsgs[0]))
			// The middle message is uncompressed, so decode only the two
			// compressed messages with the standard library; the plaintext
			// message must pass through untouched and must not seed history.
			decodedFirst := decodeMessagesWithFlate(t, [][]byte{plmsgs[0]}, nil)
			c.Check(bytes.Equal(decodedFirst[0], shared), "plaintext test: first payload")
			c.Check(bytes.Equal(plmsgs[1], []byte("this is plaintext in the middle")), "plaintext test: middle payload")
			decodedLast := decodeMessagesWithFlate(t, [][]byte{plmsgs[2]}, shared)
			c.Check(bytes.Equal(decodedLast[0], shared), "plaintext test: last payload")

			// The same wire stream must read back correctly through the
			// connection's takeover reader: compressed, plaintext, compressed.
			plReader := newWireReader(plWire)
			for i, want := range [][]byte{shared, []byte("this is plaintext in the middle"), shared} {
				_, got, err := plReader.ReadMessage()
				c.Check(err == nil, "plaintext stream read %d: %v", i, err)
				c.Check(bytes.Equal(got, want), "plaintext stream message %d payload mismatch", i)
			}
		}

		// --- SetCompressionLevel must keep writer and reader in sync.
		lw, lwWire := newWireWriter(t)
		if err := lw.SetCompressionLevel(flate.BestCompression); err != nil {
			c.Check(false, "SetCompressionLevel: %v", err)
		}
		lvlA := randomPayload(41, 3000)
		lw.WriteMessage(BinaryMessage, lvlA)
		// Change the level between messages; the reader never tracks the
		// level, and the receiver must still decode both.
		if err := lw.SetCompressionLevel(flate.BestSpeed); err != nil {
			c.Check(false, "SetCompressionLevel: %v", err)
		}
		lw.WriteMessage(BinaryMessage, lvlA)
		lr := newWireReader(bytes.NewReader(lwWire.Bytes()))
		for i := 0; i < 2; i++ {
			_, got, err := lr.ReadMessage()
			c.Check(err == nil, "level change message %d: %v", i, err)
			c.Check(bytes.Equal(got, lvlA), "level change message %d payload mismatch", i)
		}

		// --- Two connections alternating sends keep independent histories.
		// Each connection sends a different payload repeatedly; a message on
		// one connection must never reference the other connection's data.
		sharedA := randomPayload(67, 2000)
		sharedB := randomPayload(71, 2000)
		connX, wireX := newWireWriter(t)
		connY, wireY := newWireWriter(t)
		for i := 0; i < 3; i++ {
			connX.WriteMessage(BinaryMessage, sharedA)
			connY.WriteMessage(BinaryMessage, sharedB)
		}
		// The two streams must each decode with their own history only.
		xMsgs := messagesFromFrames(readWireFrames(t, wireX.Bytes()))
		yMsgs := messagesFromFrames(readWireFrames(t, wireY.Bytes()))
		c.Check(len(xMsgs) == 3 && len(yMsgs) == 3, "alternating: message counts %d/%d", len(xMsgs), len(yMsgs))
		decX := decodeMessagesWithFlate(t, xMsgs, nil)
		decY := decodeMessagesWithFlate(t, yMsgs, nil)
		for i := range decX {
			c.Check(bytes.Equal(decX[i], sharedA), "alternating X message %d", i)
			c.Check(bytes.Equal(decY[i], sharedB), "alternating Y message %d", i)
		}
		// Cross-decoding X's later messages with Y's history must fail or
		// produce different data, showing the frames really are
		// history-specific.
		var cross bytes.Buffer
		cross.Write(xMsgs[1])
		cross.Write([]byte{0, 0, 0xff, 0xff, 0x01, 0, 0, 0xff, 0xff})
		drCross := flate.NewReaderDict(&cross, sharedB)
		gotCross, errCross := io.ReadAll(drCross)
		drCross.Close()
		c.Check(errCross != nil || !bytes.Equal(gotCross, sharedA),
			"X's message must not decode against Y's history")

		// --- A negotiated connection (real Dialer handshake over a pipe)
		// decodes messages produced by a foreign, plain compress/flate peer
		// using the retained history.
		clientConn, peerConn := net.Pipe()
		peerErr := make(chan error, 1)
		e2ePayload := randomPayload(73, 2500)
		go func() {
			defer peerConn.Close()
			req, err := http.ReadRequest(bufio.NewReader(peerConn))
			if err != nil {
				peerErr <- err
				return
			}
			response := "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n" +
				"Sec-WebSocket-Accept: " + computeAcceptKey(req.Header.Get("Sec-WebSocket-Key")) + "\r\n" +
				"Sec-WebSocket-Extensions: permessage-deflate\r\n\r\n"
			if _, err := peerConn.Write([]byte(response)); err != nil {
				peerErr <- err
				return
			}
			var peerHistory []byte
			for i := 0; i < 2; i++ {
				var b bytes.Buffer
				var fw *flate.Writer
				if len(peerHistory) == 0 {
					fw, _ = flate.NewWriter(&b, flate.BestSpeed)
				} else {
					fw, _ = flate.NewWriterDict(&b, flate.BestSpeed, peerHistory)
				}
				fw.Write(e2ePayload)
				fw.Flush()
				seg := append([]byte(nil), b.Bytes()[:b.Len()-4]...)
				fw.Close()
				var fb bytes.Buffer
				appendFrame(&fb, true, true, BinaryMessage, seg)
				if _, err := peerConn.Write(fb.Bytes()); err != nil {
					peerErr <- err
					return
				}
				appendWindow(&peerHistory, e2ePayload)
			}
			peerErr <- nil
		}()
		e2eDialer := Dialer{
			EnableCompression:     true,
			EnableContextTakeover: true,
			NetDial:               func(network, addr string) (net.Conn, error) { return clientConn, nil },
			HandshakeTimeout:      5 * time.Second,
		}
		e2eConn, _, err := e2eDialer.Dial("ws://example.com/", nil)
		c.Check(err == nil, "e2e: negotiated dial failed: %v", err)
		if err == nil {
			e2eConn.SetReadDeadline(time.Now().Add(3 * time.Second))
			for i := 0; i < 2; i++ {
				_, got, err := e2eConn.ReadMessage()
				c.Check(err == nil, "e2e: read %d: %v", i, err)
				c.Check(bytes.Equal(got, e2ePayload), "e2e: message %d payload", i)
			}
			e2eConn.Close()
		}
		clientConn.Close()
		<-peerErr

		// --- Empty messages still participate in the protocol and keep the
		// history intact.
		emptyConn, emptyWire := newWireWriter(t)
		emptyConn.WriteMessage(BinaryMessage, sharedA)
		emptyConn.WriteMessage(BinaryMessage, nil)
		emptyConn.WriteMessage(BinaryMessage, sharedA)
		emptyFrames := readWireFrames(t, emptyWire.Bytes())
		emptyMsgs := messagesFromFrames(emptyFrames)
		c.Check(len(emptyMsgs) == 3, "empty: expected 3 messages, got %d", len(emptyMsgs))
		if len(emptyMsgs) == 3 {
			emptyReader := newWireReader(emptyWire)
			for i, want := range [][]byte{sharedA, nil, sharedA} {
				_, got, err := emptyReader.ReadMessage()
				c.Check(err == nil, "empty: read message %d: %v", i, err)
				c.Check(bytes.Equal(got, want), "empty: message %d payload", i)
			}
		}
	})
}

// writeRawFrame writes a parsed frame back to a buffer without a mask.
func writeRawFrame(buf *bytes.Buffer, fin, rsv1 bool, opcode int, payload []byte) {
	appendFrame(buf, fin, rsv1, opcode, payload)
}

// countRSV1FirstFrames counts data frames that start a message and carry RSV1.
func countRSV1FirstFrames(frames []rawFrame) int {
	n := 0
	for _, f := range frames {
		if (f.opcode == TextMessage || f.opcode == BinaryMessage) && f.rsv1 {
			n++
		}
	}
	return n
}

// ---------------------------------------------------------------------------
// Group 3: PreparedMessage interaction with context takeover.
// ---------------------------------------------------------------------------

func TestTakeoverPrepared(t *testing.T) {
	taskcheck.Run(t, func(c *taskcheck.C) {
		// Seed connA's history first so the prepared payload can reference it.
		historyA := randomPayload(47, 4000)
		// The prepared payload is the tail of A's history: compressed against
		// A's history it references it and becomes very small.
		seed := append([]byte(nil), historyA[len(historyA)-2500:]...)
		pm, err := NewPreparedMessage(BinaryMessage, seed)
		c.Check(err == nil, "NewPreparedMessage: %v", err)

		// Two connections with different write histories must each produce a
		// frame consistent with their own history. A cached frame from one
		// connection cannot be reused on the other.
		mkConn := func() (*Conn, *bytes.Buffer) {
			conn := newTestConn(nil, io.Discard, true)
			var buf bytes.Buffer
			conn.conn = fakeNetConn{Writer: &buf}
			conn.newCompressionWriter = compressNoContextTakeover
			conn.writeContextTakeover = true
			return conn, &buf
		}
		connA, wireA := mkConn()
		connB, wireB := mkConn()
		// Give the two connections different histories of different lengths.
		historyB := randomPayload(53, 900)
		c.Check(connA.WriteMessage(BinaryMessage, historyA) == nil, "seed conn A history")
		c.Check(connB.WriteMessage(BinaryMessage, historyB) == nil, "seed conn B history")
		c.Check(!bytes.Equal(connA.writeHistory, connB.writeHistory), "test setup: histories should differ")

		c.Check(connA.WritePreparedMessage(pm) == nil, "write prepared on A")
		c.Check(connB.WritePreparedMessage(pm) == nil, "write prepared on B")

		// Each connection's prepared frame must decode using only its own
		// history. Decode the captured streams message by message.
		decodeStream := func(name string, wire []byte, hist []byte, want [][]byte) {
			segs := messagesFromFrames(readWireFrames(t, wire))
			c.Check(len(segs) == len(want), "%s: expected %d messages, got %d", name, len(want), len(segs))
			history := append([]byte(nil), hist[:]...)
			for i, seg := range segs {
				var rb bytes.Buffer
				rb.Write(seg)
				rb.Write([]byte{0, 0, 0xff, 0xff, 0x01, 0, 0, 0xff, 0xff})
				var dr io.ReadCloser
				if len(history) == 0 {
					dr = flate.NewReader(&rb)
				} else {
					dr = flate.NewReaderDict(&rb, history)
				}
				got, derr := io.ReadAll(dr)
				dr.Close()
				c.Check(derr == nil, "%s: message %d decode: %v", name, i, derr)
				c.Check(bytes.Equal(got, want[i]), "%s: message %d mismatch", name, i)
				appendWindow(&history, want[i])
			}
		}

		// connA: [historyA, seed]. Note: the prepared frame is encoded against
		// historyA, so it must decode with that history.
		decodeStream("connA", wireA.Bytes(), nil, [][]byte{historyA, seed})
		// connB: [historyB, seed].
		decodeStream("connB", wireB.Bytes(), nil, [][]byte{historyB, seed})

		// A prepared frame encoded for A must *not* decode against B's history.
		// This catches an implementation that caches one frame and reuses it.
		aFrameSegs := messagesFromFrames(readWireFrames(t, wireA.Bytes()))
		if len(aFrameSegs) == 2 {
			var rb bytes.Buffer
			rb.Write(aFrameSegs[1])
			rb.Write([]byte{0, 0, 0xff, 0xff, 0x01, 0, 0, 0xff, 0xff})
			dr := flate.NewReaderDict(&rb, historyB)
			got, derr := io.ReadAll(dr)
			dr.Close()
			c.Check(derr != nil || !bytes.Equal(got, seed),
				"a frame prepared against A's history must not decode against B's history (err=%v, %d bytes)", derr, len(got))
		}

		// Re-sending the same PreparedMessage on one connection must advance
		// history consistently, and a subsequent ordinary WriteMessage must
		// see the same history as the prepared messages.
		connC, wireC := mkConn()
		c.Check(connC.WritePreparedMessage(pm) == nil, "prepared 1 on C")
		c.Check(connC.WritePreparedMessage(pm) == nil, "prepared 2 on C")
		c.Check(connC.WriteMessage(BinaryMessage, seed) == nil, "ordinary write on C")
		c.Check(bytes.Contains(connC.writeHistory, seed[:64]),
			"connection history should contain the prepared payload after repeated sends")
		decodeStream("connC", wireC.Bytes(), nil, [][]byte{seed, seed, seed})

		// The ordinary writer must be able to reference the history produced
		// by prepared messages: write a message omitted from the start and
		// confirm it compresses against the prepared history, not a fresh one.
		connD, wireD := mkConn()
		tail := randomPayload(59, 2000)
		connD.WriteMessage(BinaryMessage, tail)
		connD.WritePreparedMessage(pm)
		connD.WriteMessage(BinaryMessage, pm.data)
		segsD := messagesFromFrames(readWireFrames(t, wireD.Bytes()))
		c.Check(len(segsD) == 3, "connD: expected 3 messages, got %d", len(segsD))
		if len(segsD) == 3 {
			c.Check(len(segsD[2]) < len(segsD[1]),
				"ordinary write after prepared should reference prepared history: %d vs %d", len(segsD[2]), len(segsD[1]))
		}
		decodeStream("connD", wireD.Bytes(), nil, [][]byte{tail, seed, seed})

		// Legacy no-context-takeover connections must keep using the
		// pre-encoded frame cache. We verify this by confirming that
		// compressNoContextTakeover is used (writeContextTakeover false) and
		// that two identical sends produce identical frames on the wire.
		legacy, legacyWire := mkConn()
		legacy.writeContextTakeover = false
		c.Check(legacy.WritePreparedMessage(pm) == nil, "legacy prepared 1")
		first := legacyWire.Len()
		c.Check(legacy.WritePreparedMessage(pm) == nil, "legacy prepared 2")
		second := legacyWire.Len() - first
		c.Check(first == second, "legacy prepared frames should be byte-identical in size: %d vs %d", first, second)
		if first == second {
			wireBytes := legacyWire.Bytes()
			c.Check(bytes.Equal(wireBytes[:first], wireBytes[first:]), "legacy prepared frames should be byte-identical")
		}
		// And the legacy frames decode independently with no history.
		legacySegs := messagesFromFrames(readWireFrames(t, legacyWire.Bytes()))
		for i, seg := range legacySegs {
			var rb bytes.Buffer
			rb.Write(seg)
			rb.Write([]byte{0, 0, 0xff, 0xff, 0x01, 0, 0, 0xff, 0xff})
			dr := flate.NewReader(&rb)
			got, derr := io.ReadAll(dr)
			dr.Close()
			c.Check(derr == nil && bytes.Equal(got, seed), "legacy prepared message %d decode", i)
		}

		// The prepared message also works uncompressed (no compression
		// negotiated) on a takeover-configured connection; there must be no
		// interaction with history.
		plainConn := newTestConn(nil, io.Discard, true)
		var plainWire bytes.Buffer
		plainConn.conn = fakeNetConn{Writer: &plainWire}
		c.Check(plainConn.WritePreparedMessage(pm) == nil, "uncompressed prepared write")
		plainSegs := messagesFromFrames(readWireFrames(t, plainWire.Bytes()))
		c.Check(len(plainSegs) == 1 && bytes.Equal(plainSegs[0], seed),
			"uncompressed prepared message should be the raw payload")
		c.Check(len(plainConn.writeHistory) == 0, "uncompressed write must not populate compression history")
	})
}

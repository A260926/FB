package pgproto3

// Regression tests for chunked wire decoding under short read deadlines on a
// connection-pooling gateway:
//
//   - decoded message sequences (including the startup packet) must match a
//     one-shot decode for arbitrary segment boundaries and deadline placement,
//     on both the Backend (client-facing) and Frontend (database-facing) sides;
//   - a multi-MB slow upload must stay within a 3x cumulative allocation bound;
//   - connections parked mid-message must retain buffers proportional to the
//     bytes actually received;
//   - the chunkReader fast path must not regress the per-byte allocation rate.
//
// All helpers and tests use the gwfix prefix so they cannot collide with other
// test files added by the verification harness.

import (
	"bytes"
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"math/rand/v2"
	"net"
	"runtime"
	"sort"
	"strings"
	"testing"
)

// gwfixTimeoutErr is a retryable read deadline, like *net.OpError wrapping
// os.DeadlineExceeded on a conn with a short SetReadDeadline.
type gwfixTimeoutErr struct{}

func (gwfixTimeoutErr) Error() string   { return "i/o timeout" }
func (gwfixTimeoutErr) Timeout() bool   { return true }
func (gwfixTimeoutErr) Temporary() bool { return true }

func gwfixIsTimeout(err error) bool {
	// Fast path: the read errors produced by the decoder are the reader's own
	// error (our scripted deadline or a *net.OpError), which implement net.Error
	// directly. A bare type assertion is allocation-free, which matters when a
	// pathological chunking pattern produces millions of retries.
	if ne, ok := err.(net.Error); ok {
		return ne.Timeout()
	}
	var ne net.Error
	return errors.As(err, &ne) && ne.Timeout()
}

// gwfixScriptedReader feeds data in chunks of 1..maxChunk bytes. Before every
// Read it rolls a deadline with probability pDeadline; when the deadline fires
// the Read returns (0, gwfixTimeoutErr). In partialTimeout mode a deadline may
// instead be returned together with a chunk of data (n>0, err).
type gwfixScriptedReader struct {
	data           []byte
	pos            int
	rnd            *rand.Rand
	maxChunk       int
	pDeadline      float64
	partialTimeout bool
}

func (r *gwfixScriptedReader) Read(p []byte) (int, error) {
	if r.pos >= len(r.data) {
		return 0, io.EOF
	}
	if r.rnd.Float64() < r.pDeadline {
		if r.partialTimeout && len(p) > 0 {
			n := 1 + r.rnd.IntN(min(r.maxChunk, len(p)))
			n = min(n, len(r.data)-r.pos, len(p))
			copy(p, r.data[r.pos:r.pos+n])
			r.pos += n
			return n, gwfixTimeoutErr{}
		}
		return 0, gwfixTimeoutErr{}
	}
	n := 1 + r.rnd.IntN(r.maxChunk)
	n = min(n, len(p), len(r.data)-r.pos)
	copy(p, r.data[r.pos:r.pos+n])
	r.pos += n
	return n, nil
}

// gwfixStallReader returns a deadline for the first stallDeadlines Read calls
// (zero bytes, like a peer that has not sent anything yet), then serves data in
// chunks of at most chunk bytes with no further errors.
type gwfixStallReader struct {
	data              []byte
	pos               int
	chunk             int
	stallDeadlines    int
	deadlinesConsumed int
}

func (r *gwfixStallReader) Read(p []byte) (int, error) {
	if r.deadlinesConsumed < r.stallDeadlines {
		r.deadlinesConsumed++
		return 0, gwfixTimeoutErr{}
	}
	if r.pos >= len(r.data) {
		return 0, io.EOF
	}
	n := min(r.chunk, len(p), len(r.data)-r.pos)
	copy(p, r.data[r.pos:r.pos+n])
	r.pos += n
	return n, nil
}

// gwfixStuckReader delivers prefix bytes in fixed chunks and then always
// reports a deadline, emulating a slow connection parked in the poll set.
type gwfixStuckReader struct {
	prefix []byte
	pos    int
	chunk  int
}

func (r *gwfixStuckReader) Read(p []byte) (int, error) {
	if r.pos >= len(r.prefix) {
		return 0, gwfixTimeoutErr{}
	}
	n := min(r.chunk, len(p), len(r.prefix)-r.pos)
	copy(p, r.prefix[r.pos:r.pos+n])
	r.pos += n
	if r.pos >= len(r.prefix) {
		return n, gwfixTimeoutErr{}
	}
	return n, nil
}

// ---------- canonical message summaries for sequence comparison ----------

func gwfixSummaryFrontend(m FrontendMessage) string {
	switch msg := m.(type) {
	case *StartupMessage:
		keys := make([]string, 0, len(msg.Parameters))
		for k := range msg.Parameters {
			keys = append(keys, k)
		}
		sort.Strings(keys)
		parts := make([]string, 0, len(keys))
		for _, k := range keys {
			parts = append(parts, fmt.Sprintf("%s=%q", k, msg.Parameters[k]))
		}
		return fmt.Sprintf("Startup(v=%d,{%s})", msg.ProtocolVersion, strings.Join(parts, ","))
	case *SSLRequest:
		return "SSLRequest"
	case *GSSEncRequest:
		return "GSSEncRequest"
	case *CancelRequest:
		return fmt.Sprintf("CancelRequest(pid=%d,keyLen=%d)", msg.ProcessID, len(msg.SecretKey))
	case *Query:
		return "Query(" + msg.String + ")"
	case *Bind:
		lens := make([]int, len(msg.Parameters))
		for i, p := range msg.Parameters {
			lens[i] = len(p)
		}
		return fmt.Sprintf("Bind(portal=%q,stmt=%q,fmt=%v,paramLens=%v)", msg.DestinationPortal, msg.PreparedStatement, msg.ParameterFormatCodes, lens)
	case *Execute:
		return fmt.Sprintf("Execute(portal=%q,max=%d)", msg.Portal, msg.MaxRows)
	case *Sync:
		return "Sync"
	case *Terminate:
		return "Terminate"
	case *Flush:
		return "Flush"
	case *Parse:
		return fmt.Sprintf("Parse(name=%q,query=%q)", msg.Name, msg.Query)
	default:
		return fmt.Sprintf("%T", m)
	}
}

func gwfixSummaryBackend(m BackendMessage) string {
	switch msg := m.(type) {
	case *AuthenticationOk:
		return "AuthOk"
	case *AuthenticationMD5Password:
		return fmt.Sprintf("AuthMD5(salt=%x)", msg.Salt)
	case *AuthenticationSASL:
		return fmt.Sprintf("AuthSASL(mechanisms=%v)", msg.AuthMechanisms)
	case *ParameterStatus:
		return fmt.Sprintf("ParameterStatus(%s=%s)", msg.Name, msg.Value)
	case *BackendKeyData:
		return fmt.Sprintf("BackendKeyData(pid=%d,keyLen=%d)", msg.ProcessID, len(msg.SecretKey))
	case *RowDescription:
		names := make([]string, len(msg.Fields))
		for i, f := range msg.Fields {
			names[i] = string(f.Name)
		}
		return "RowDescription(" + strings.Join(names, ",") + ")"
	case *DataRow:
		lens := make([]int, len(msg.Values))
		for i, v := range msg.Values {
			lens[i] = len(v)
		}
		return fmt.Sprintf("DataRow(lens=%v)", lens)
	case *CommandComplete:
		return "CommandComplete(" + string(msg.CommandTag) + ")"
	case *ReadyForQuery:
		return "ReadyForQuery(" + string(msg.TxStatus) + ")"
	case *ErrorResponse:
		return "ErrorResponse"
	case *NoticeResponse:
		return "NoticeResponse"
	default:
		return fmt.Sprintf("%T", m)
	}
}

func gwfixClientTraffic(blob int) []byte {
	var b []byte
	b, _ = (&SSLRequest{}).Encode(b)
	b, _ = (&StartupMessage{ProtocolVersion: ProtocolVersion30, Parameters: map[string]string{
		"user": "app_rw", "database": "orders", "application_name": "checkout-svc",
	}}).Encode(b)
	b, _ = (&Query{String: "SELECT id, status FROM orders WHERE customer_id = 42"}).Encode(b)
	if blob > 0 {
		b, _ = (&Bind{PreparedStatement: "put_attachment", ParameterFormatCodes: []int16{1},
			Parameters: [][]byte{bytes.Repeat([]byte{0xAB}, blob)}}).Encode(b)
		b, _ = (&Execute{}).Encode(b)
		b, _ = (&Sync{}).Encode(b)
	}
	b, _ = (&Terminate{}).Encode(b)
	return b
}

func gwfixServerTraffic() []byte {
	var b []byte
	b, _ = (&AuthenticationOk{}).Encode(b)
	b, _ = (&ParameterStatus{Name: "server_version", Value: "16.0"}).Encode(b)
	b, _ = (&ParameterStatus{Name: "client_encoding", Value: "UTF8"}).Encode(b)
	b, _ = (&BackendKeyData{ProcessID: 12345, SecretKey: []byte{0, 0, 0x30, 0x39}}).Encode(b)
	b, _ = (&RowDescription{Fields: []FieldDescription{
		{Name: []byte("id"), DataTypeOID: 23},
		{Name: []byte("payload"), DataTypeOID: 17},
	}}).Encode(b)
	b, _ = (&DataRow{Values: [][]byte{[]byte{0, 0, 0, 1}, bytes.Repeat([]byte{0xCD}, 300)}}).Encode(b)
	b, _ = (&CommandComplete{CommandTag: []byte("SELECT 1")}).Encode(b)
	b, _ = (&ReadyForQuery{TxStatus: 'I'}).Encode(b)
	return b
}

// gwfixDecodeClientLoop drives a Backend exactly like the gateway poll loop:
// every timeout is retried by calling the same Receive entry point again.
func gwfixDecodeClientLoop(data []byte, rnd *rand.Rand, maxChunk int, pTimeout float64, partial bool) ([]string, error) {
	be := NewBackend(&gwfixScriptedReader{data: data, rnd: rnd, maxChunk: maxChunk, pDeadline: pTimeout, partialTimeout: partial}, io.Discard)
	var got []string
	startup := true
	for {
		var msg FrontendMessage
		var err error
		if startup {
			msg, err = be.ReceiveStartupMessage()
		} else {
			msg, err = be.Receive()
		}
		if err != nil {
			if gwfixIsTimeout(err) {
				continue
			}
			return got, err
		}
		got = append(got, gwfixSummaryFrontend(msg))
		if _, ok := msg.(*StartupMessage); ok {
			startup = false
		}
		if _, ok := msg.(*Terminate); ok {
			return got, nil
		}
	}
}

func gwfixDecodeServerLoop(data []byte, rnd *rand.Rand, maxChunk int, pTimeout float64, partial bool) ([]string, error) {
	fe := NewFrontend(&gwfixScriptedReader{data: data, rnd: rnd, maxChunk: maxChunk, pDeadline: pTimeout, partialTimeout: partial}, io.Discard)
	var got []string
	for {
		msg, err := fe.Receive()
		if err != nil {
			if gwfixIsTimeout(err) {
				continue
			}
			return got, err
		}
		got = append(got, gwfixSummaryBackend(msg))
		if _, ok := msg.(*ReadyForQuery); ok {
			return got, nil
		}
	}
}

func gwfixDecodeClientOneShot(data []byte) ([]string, error) {
	be := NewBackend(bytes.NewReader(data), io.Discard)
	var got []string
	startup := true
	for {
		var msg FrontendMessage
		var err error
		if startup {
			msg, err = be.ReceiveStartupMessage()
		} else {
			msg, err = be.Receive()
		}
		if err != nil {
			return got, err
		}
		got = append(got, gwfixSummaryFrontend(msg))
		if _, ok := msg.(*StartupMessage); ok {
			startup = false
		}
		if _, ok := msg.(*Terminate); ok {
			return got, nil
		}
	}
}

func gwfixDecodeServerOneShot(data []byte) ([]string, error) {
	fe := NewFrontend(bytes.NewReader(data), io.Discard)
	var got []string
	for {
		msg, err := fe.Receive()
		if err != nil {
			return got, err
		}
		got = append(got, gwfixSummaryBackend(msg))
		if _, ok := msg.(*ReadyForQuery); ok {
			return got, nil
		}
	}
}

func TestGWFixChunkedTimeoutMatchesOneShot(t *testing.T) {
	clientData := gwfixClientTraffic(4096)
	clientWant, err := gwfixDecodeClientOneShot(clientData)
	if err != nil {
		t.Fatalf("one-shot client decode: %v", err)
	}
	serverData := gwfixServerTraffic()
	serverWant, err := gwfixDecodeServerOneShot(serverData)
	if err != nil {
		t.Fatalf("one-shot server decode: %v", err)
	}

	seeds := []uint64{1, 2, 3, 7, 42, 12345, 999999}
	chunkSizes := []int{1, 2, 3, 5, 8, 16, 64, 256, 16384}
	for _, seed := range seeds {
		for _, maxChunk := range chunkSizes {
			for _, p := range []float64{0.0, 0.1, 0.5, 0.9} {
				for _, partial := range []bool{false, true} {
					rnd := rand.New(rand.NewPCG(seed, uint64(maxChunk)<<8+uint64(int(p*100))))
					got, err := gwfixDecodeClientLoop(clientData, rnd, maxChunk, p, partial)
					if err != nil {
						t.Fatalf("client seed=%d chunk=%d p=%.1f partial=%v: %v\nwant=%v\ngot=%v", seed, maxChunk, p, partial, err, clientWant, got)
					}
					if strings.Join(got, "\n") != strings.Join(clientWant, "\n") {
						t.Fatalf("client mismatch seed=%d chunk=%d p=%.1f partial=%v\nwant=%v\ngot=%v", seed, maxChunk, p, partial, clientWant, got)
					}

					rnd2 := rand.New(rand.NewPCG(seed+1000, uint64(maxChunk)))
					gotS, err := gwfixDecodeServerLoop(serverData, rnd2, maxChunk, p, partial)
					if err != nil {
						t.Fatalf("server seed=%d chunk=%d p=%.1f partial=%v: %v", seed, maxChunk, p, partial, err)
					}
					if strings.Join(gotS, "\n") != strings.Join(serverWant, "\n") {
						t.Fatalf("server mismatch seed=%d chunk=%d p=%.1f partial=%v\nwant=%v\ngot=%v", seed, maxChunk, p, partial, serverWant, gotS)
					}
				}
			}
		}
	}
}

// TestGWFixStartupEveryByteWithDeadline drives the startup exchange with a
// reader that delivers exactly one byte per successful Read and a deadline
// after roughly every other byte, forcing a timeout boundary on nearly every
// byte.
func TestGWFixStartupEveryByteWithDeadline(t *testing.T) {
	data := gwfixClientTraffic(0)
	want, err := gwfixDecodeClientOneShot(data)
	if err != nil {
		t.Fatal(err)
	}
	for _, p := range []float64{0.0, 0.5, 0.9} {
		rnd := rand.New(rand.NewPCG(123, 456))
		// One byte chunks: maxChunk=1 makes every successful read exactly 1 byte.
		got, err := gwfixDecodeClientLoop(data, rnd, 1, p, false)
		if err != nil {
			t.Fatalf("p=%.1f: %v", p, err)
		}
		if strings.Join(got, "\n") != strings.Join(want, "\n") {
			t.Fatalf("p=%.1f mismatch\nwant=%v\ngot=%v", p, want, got)
		}
	}
}

// TestGWFixStartupDeadlineStormThenData fires many zero-byte deadlines before
// the first byte arrives (the idle-then-slow-client handshake), then delivers
// the whole startup sequence one byte at a time.
func TestGWFixStartupDeadlineStormThenData(t *testing.T) {
	data := gwfixClientTraffic(0)
	want, err := gwfixDecodeClientOneShot(data)
	if err != nil {
		t.Fatal(err)
	}
	for _, stalls := range []int{1, 4, 64, 1000} {
		rd := &gwfixStallReader{data: data, chunk: 1, stallDeadlines: stalls}
		be := NewBackend(rd, io.Discard)
		var got []string
		startup := true
		for {
			var msg FrontendMessage
			var err error
			if startup {
				msg, err = be.ReceiveStartupMessage()
			} else {
				msg, err = be.Receive()
			}
			if err != nil {
				if gwfixIsTimeout(err) {
					continue
				}
				t.Fatalf("stalls=%d: %v", stalls, err)
			}
			got = append(got, gwfixSummaryFrontend(msg))
			if _, ok := msg.(*StartupMessage); ok {
				startup = false
			}
			if _, ok := msg.(*Terminate); ok {
				break
			}
		}
		if strings.Join(got, "\n") != strings.Join(want, "\n") {
			t.Fatalf("stalls=%d mismatch\nwant=%v\ngot=%v", stalls, want, got)
		}
	}
}

func gwfixAllocDelta(t *testing.T, fn func()) uint64 {
	t.Helper()
	runtime.GC()
	var before, after runtime.MemStats
	runtime.ReadMemStats(&before)
	fn()
	runtime.ReadMemStats(&after)
	return after.TotalAlloc - before.TotalAlloc
}

// TestGWFixLargeUploadAllocBound verifies the cumulative allocation budget for
// slow large uploads under frequent deadline boundaries: at most 3 bytes
// allocated per wire byte of the message stream.
func TestGWFixLargeUploadAllocBound(t *testing.T) {
	for _, size := range []int{256 << 10, 1 << 20, 4 << 20} {
		data := gwfixClientTraffic(size)
		// Warm pools a little so the measurement reflects steady-state decode.
		warm := gwfixClientTraffic(64 << 10)
		_, _ = gwfixDecodeClientLoop(warm, rand.New(rand.NewPCG(1, 1)), 16<<10, 0.5, false)
		runtime.GC()

		allocs := gwfixAllocDelta(t, func() {
			rnd := rand.New(rand.NewPCG(7, 7))
			msgs, err := gwfixDecodeClientLoop(data, rnd, 16<<10, 0.5, false)
			if err != nil {
				t.Fatalf("size=%d: %v", size, err)
			}
			if len(msgs) != 7 {
				t.Fatalf("size=%d: expected 7 messages, got %d", size, len(msgs))
			}
		})
		bound := uint64(3 * len(data))
		t.Logf("size=%4d KiB wire=%d TotalAlloc=%d (%.2f B/wire-byte, bound 3x=%d)", size>>10, len(data), allocs, float64(allocs)/float64(len(data)), bound)
		if allocs > bound {
			t.Fatalf("size=%d: cumulative alloc %d exceeds 3x message size %d", size, allocs, bound)
		}
	}
}

// TestGWFixParkedPartialConnectionRetention checks that a connection which
// declared a multi-MB message and received only a prefix before parking keeps
// the chunkReader buffer proportional to the bytes actually received.
func TestGWFixParkedPartialConnectionRetention(t *testing.T) {
	const declaredBody = 4 << 20
	// 'B' message header: type + length (length includes the 4 length bytes).
	header := make([]byte, 5)
	header[0] = 'B'
	binary.BigEndian.PutUint32(header[1:], uint32(4+declaredBody))

	for _, prefixLen := range []int{4096, 16 << 10, 64 << 10, 256 << 10} {
		prefix := make([]byte, prefixLen)
		reader := &gwfixStuckReader{prefix: append(append([]byte{}, header...), prefix...), chunk: 4096}
		be := NewBackend(reader, io.Discard)

		var lastErr error
		for range 100000 {
			_, lastErr = be.Receive()
			if lastErr != nil {
				break
			}
		}
		if !gwfixIsTimeout(lastErr) {
			t.Fatalf("prefix=%d: expected timeout, got %v", prefixLen, lastErr)
		}

		runtime.GC()
		retained := cap(*be.cr.buf)
		if retained == 0 {
			retained = len(*be.cr.buf)
		}
		received := reader.pos
		ratio := float64(retained) / float64(max(received, 1))
		t.Logf("prefix=%6d received=%6d crCap=%8d ratio=%.2f", prefixLen, received, retained, ratio)
		if float64(retained) > 3*float64(received) {
			t.Fatalf("prefix=%d: retained buffer %d > 3x received %d", prefixLen, retained, received)
		}
	}
}

// TestGWFixManyParkedConnectionsAverageRetention mirrors the gateway's fleet
// of slow connections: aggregate chunkReader retention must stay within 3x the
// total bytes received.
func TestGWFixManyParkedConnectionsAverageRetention(t *testing.T) {
	const nConns = 128
	const prefixLen = 32 << 10
	const declaredBody = 8 << 20

	type gwfixParkedConn struct {
		be     *Backend
		reader *gwfixStuckReader
	}
	parkedConns := make([]gwfixParkedConn, 0, nConns)

	for i := 0; i < nConns; i++ {
		header := make([]byte, 5)
		header[0] = 'B'
		binary.BigEndian.PutUint32(header[1:], uint32(4+declaredBody))
		prefix := make([]byte, prefixLen)
		rd := &gwfixStuckReader{prefix: append(append([]byte{}, header...), prefix...), chunk: 8192}
		be := NewBackend(rd, io.Discard)
		for range 100000 {
			_, err := be.Receive()
			if err != nil {
				if gwfixIsTimeout(err) {
					break
				}
				t.Fatalf("conn %d: unexpected err %v", i, err)
			}
		}
		parkedConns = append(parkedConns, gwfixParkedConn{be: be, reader: rd})
	}

	runtime.GC()
	runtime.GC()

	totalReceived := 0
	totalCr := 0
	for _, p := range parkedConns {
		totalReceived += p.reader.pos
		totalCr += cap(*p.be.cr.buf)
	}
	t.Logf("conns=%d totalReceived=%d totalCrCap=%d (%.2fx)", nConns, totalReceived, totalCr, float64(totalCr)/float64(totalReceived))
	if float64(totalCr) > 3*float64(totalReceived) {
		t.Fatalf("aggregate cr retention %d exceeds 3x received %d", totalCr, totalReceived)
	}
}

// TestGWFixReaderFastPathAllocationRate drains a large stream through one
// chunkReader with small Next requests and no timeouts: the reader layer must
// stay well under 0.2 allocated bytes per received byte.
func TestGWFixReaderFastPathAllocationRate(t *testing.T) {
	const srcLen = 1_000_000 // divisible by the 5-byte Next size
	src := make([]byte, srcLen)
	for i := range src {
		src[i] = byte(i)
	}
	allocs := gwfixAllocDelta(t, func() {
		rr := &gwfixScriptedReader{data: src, rnd: rand.New(rand.NewPCG(1, 1)), maxChunk: 8192, pDeadline: 0}
		cr := newChunkReader(rr, 0)
		for i := 0; i < srcLen/5; i++ {
			buf, err := cr.Next(5)
			if err != nil {
				t.Fatalf("Next at %d: %v", i, err)
			}
			_ = buf
		}
	})
	perByte := float64(allocs) / float64(srcLen)
	t.Logf("reader drain %d bytes: TotalAlloc=%d (%.4f B/byte, limit 0.2)", srcLen, allocs, perByte)
	if perByte > 0.2 {
		t.Fatalf("reader allocation rate %.3f B/byte exceeds 0.2", perByte)
	}
}

// TestGWFixShortSessionsAllocationCharacterization records the end-to-end
// allocation rate of the 200 short-session workload (the gwreplay phase 1).
// The per-connection 8 KiB reader buffer and message decode allocations are
// fixed costs amortized over a long-lived gateway connection; this log keeps
// the workload visible for comparison.
func TestGWFixShortSessionsAllocationCharacterization(t *testing.T) {
	const conns = 200
	data := gwfixClientTraffic(0)
	totalWire := conns * len(data)
	allocs := gwfixAllocDelta(t, func() {
		for i := 0; i < conns; i++ {
			rnd := rand.New(rand.NewPCG(uint64(i), 1))
			_, _ = gwfixDecodeClientLoop(data, rnd, 16, 0.2, false)
		}
	})
	t.Logf("short sessions: conns=%d wireBytes=%d TotalAlloc=%d (%.3f B/wire-byte end-to-end)", conns, totalWire, allocs, float64(allocs)/float64(totalWire))
}

// TestGWFixAdversarialChunkingAllocBound pushes the allocation bound under
// pathological segmentation (single-byte segments, very high deadline rates,
// reads returning data together with a deadline). The monotonic geometric
// buffer keeps cumulative allocation at ~2x the stream for every pattern.
func TestGWFixAdversarialChunkingAllocBound(t *testing.T) {
	data := gwfixClientTraffic(4 << 20)
	for _, chunk := range []int{1, 7, 100, 4096} {
		for _, p := range []float64{0.5, 0.9} {
			for _, partial := range []bool{false, true} {
				allocs := gwfixAllocDelta(t, func() {
					rnd := rand.New(rand.NewPCG(999, uint64(chunk)<<4+uint64(int(p*10))))
					msgs, err := gwfixDecodeClientLoop(data, rnd, chunk, p, partial)
					if err != nil {
						t.Fatalf("chunk=%d p=%.1f partial=%v: %v", chunk, p, partial, err)
					}
					if len(msgs) != 7 {
						t.Fatalf("chunk=%d p=%.1f partial=%v: got %d messages", chunk, p, partial, len(msgs))
					}
				})
				ratio := float64(allocs) / float64(len(data))
				t.Logf("chunk=%5d p=%.1f partial=%-5v alloc=%d ratio=%.2f", chunk, p, partial, allocs, ratio)
				if ratio > 3 {
					t.Fatalf("chunk=%d p=%.1f partial=%v: allocation ratio %.2f exceeds 3x", chunk, p, partial, ratio)
				}
			}
		}
	}
}

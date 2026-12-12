package dbus

import (
	"bytes"
	"encoding/binary"
	"errors"
	"io"
	"math/rand"
	"net"
	"runtime"
	"testing"
	"time"
)

// flakyReader returns its data in random small chunks and occasionally
// returns (0, nil), which the io.Reader contract explicitly allows.
type flakyReader struct {
	data []byte
	max  int
	rnd  *rand.Rand
}

func (r *flakyReader) Read(p []byte) (int, error) {
	if len(r.data) == 0 {
		return 0, io.EOF
	}
	if r.rnd.Intn(4) == 0 {
		return 0, nil
	}
	n := 1 + r.rnd.Intn(r.max)
	if n > len(r.data) {
		n = len(r.data)
	}
	if n > len(p) {
		n = len(p)
	}
	copy(p, r.data[:n])
	r.data = r.data[n:]
	return n, nil
}

// encodeSignals encodes n signals carrying the values 0..n-1 into a stream.
func encodeSignals(tb testing.TB, n int) []byte {
	tb.Helper()
	buf := new(bytes.Buffer)
	for i := 0; i < n; i++ {
		msg := &Message{
			Type: TypeSignal,
			Headers: map[HeaderField]Variant{
				FieldPath:      MakeVariant(ObjectPath("/com/example/Test")),
				FieldInterface: MakeVariant("com.example.Test"),
				FieldMember:    MakeVariant("Changed"),
				FieldSignature: MakeVariant(SignatureOf(int64(0))),
				FieldSender:    MakeVariant(":1.42"),
			},
			Body: []any{int64(i)},
		}
		if err := msg.EncodeTo(buf, binary.LittleEndian); err != nil {
			tb.Fatal(err)
		}
	}
	return buf.Bytes()
}

func decodeAllMessages(tb testing.TB, r io.Reader) []*Message {
	tb.Helper()
	var out []*Message
	for {
		msg, err := DecodeMessage(r)
		if err == io.EOF {
			return out
		}
		if err != nil {
			tb.Fatalf("unexpected error after %d messages: %v", len(out), err)
		}
		out = append(out, msg)
	}
}

// TestDecodeMessageChunkingConsistency checks that the decoded message
// sequence does not depend on how the input is chunked, including readers
// that return (0, nil).
func TestDecodeMessageChunkingConsistency(t *testing.T) {
	stream := encodeSignals(t, 500)
	want := decodeAllMessages(t, bytes.NewReader(stream))
	if len(want) != 500 {
		t.Fatalf("reference decode got %d messages", len(want))
	}
	for seed := int64(0); seed < 20; seed++ {
		rnd := rand.New(rand.NewSource(seed))
		got := decodeAllMessages(t, &flakyReader{data: append([]byte(nil), stream...), max: 9, rnd: rnd})
		if len(got) != len(want) {
			t.Fatalf("seed %d: got %d messages, want %d", seed, len(got), len(want))
		}
		for i := range got {
			if got[i].Body[0].(int64) != want[i].Body[0].(int64) {
				t.Fatalf("seed %d: message %d body = %v, want %v",
					seed, i, got[i].Body[0], want[i].Body[0])
			}
		}
	}
}

// TestDecodeMessageBigEndian checks that big-endian messages (including the
// multi-byte fields of the fixed header) decode correctly, chunked or not.
func TestDecodeMessageBigEndian(t *testing.T) {
	buf := new(bytes.Buffer)
	for i := 0; i < 20; i++ {
		msg := &Message{
			Type: TypeSignal,
			Headers: map[HeaderField]Variant{
				FieldPath:      MakeVariant(ObjectPath("/com/example/Test")),
				FieldInterface: MakeVariant("com.example.Test"),
				FieldMember:    MakeVariant("Changed"),
				FieldSignature: MakeVariant(SignatureOf(int64(0), "s")),
				FieldSender:    MakeVariant(":1.42"),
			},
			Body: []any{int64(i), "payload"},
		}
		if err := msg.EncodeTo(buf, binary.BigEndian); err != nil {
			t.Fatal(err)
		}
	}
	stream := buf.Bytes()
	for _, chunked := range []bool{false, true} {
		var r io.Reader = bytes.NewReader(stream)
		if chunked {
			r = &flakyReader{data: append([]byte(nil), stream...), max: 5, rnd: rand.New(rand.NewSource(1))}
		}
		msgs := decodeAllMessages(t, r)
		if len(msgs) != 20 {
			t.Fatalf("chunked=%v: got %d messages", chunked, len(msgs))
		}
		for i, m := range msgs {
			if m.Body[0].(int64) != int64(i) || m.Body[1].(string) != "payload" {
				t.Fatalf("chunked=%v: message %d body = %v", chunked, i, m.Body)
			}
		}
	}
}

// corruptMember rewrites the member name inside an encoded message to an
// invalid one of the same length, keeping the frame intact.
func corruptMember(t *testing.T, msg []byte, from, to string) []byte {
	t.Helper()
	if len(from) != len(to) {
		t.Fatal("from and to must have the same length")
	}
	i := bytes.Index(msg, []byte(from))
	if i < 0 {
		t.Fatalf("%q not found in encoded message", from)
	}
	out := append([]byte(nil), msg...)
	copy(out[i:], to)
	return out
}

// TestDecodeMessageSkippable checks that a message whose frame is complete
// but which fails header validation is reported, and that the reader is left
// at the next message boundary.
func TestDecodeMessageSkippable(t *testing.T) {
	good := encodeSignals(t, 2)
	one := good[:len(good)/2]
	// "Changed" -> "Change " is not valid either (trailing space); use a
	// clearly invalid member of the same length.
	bad := corruptMember(t, one, "Changed", "Ch nged")
	stream := append(append([]byte(nil), bad...), good...)
	r := bytes.NewReader(stream)

	if _, err := DecodeMessage(r); err == nil {
		t.Fatal("expected error for invalid member name")
	} else {
		if _, ok := err.(InvalidMessageError); !ok {
			t.Fatalf("expected InvalidMessageError, got %T (%v)", err, err)
		}
		if isFatalMessageError(err) {
			t.Fatalf("header validation error must not be fatal: %v", err)
		}
	}
	// The following two messages must still decode correctly.
	for i := int64(0); i < 2; i++ {
		msg, err := DecodeMessage(r)
		if err != nil {
			t.Fatalf("message after the invalid one: %v", err)
		}
		if msg.Body[0].(int64) != i {
			t.Fatalf("got body %v, want %d", msg.Body[0], i)
		}
	}
}

// TestDecodeMessageFramingErrors checks the fatal framing error cases.
func TestDecodeMessageFramingErrors(t *testing.T) {
	stream := encodeSignals(t, 1)

	t.Run("ByteOrder", func(t *testing.T) {
		bad := append([]byte{0x00}, stream...)
		_, err := DecodeMessage(bytes.NewReader(bad))
		if err != errInvalidByteOrder {
			t.Fatalf("got %v, want %v", err, errInvalidByteOrder)
		}
		if !isFatalMessageError(err) {
			t.Fatal("invalid byte order must be fatal")
		}
		var ime InvalidMessageError
		if !errors.As(err, &ime) {
			t.Fatalf("error must remain an InvalidMessageError, got %T", err)
		}
	})

	t.Run("TooLong", func(t *testing.T) {
		head := make([]byte, 16)
		head[0] = 'l'
		head[1] = byte(TypeSignal)
		head[3] = 1
		binary.LittleEndian.PutUint32(head[4:8], 1<<27) // body length alone hits the limit
		binary.LittleEndian.PutUint32(head[8:12], 1)
		_, err := DecodeMessage(io.MultiReader(bytes.NewReader(head), bytes.NewReader(stream)))
		if err != errMessageTooLong {
			t.Fatalf("got %v, want %v", err, errMessageTooLong)
		}
		if !isFatalMessageError(err) {
			t.Fatal("oversized message must be fatal")
		}
	})

	t.Run("TruncatedMidMessage", func(t *testing.T) {
		// Cut the stream in the middle of the second message.
		two := encodeSignals(t, 2)
		cut := len(two) * 3 / 4
		r := bytes.NewReader(two[:cut])
		if _, err := DecodeMessage(r); err != nil {
			t.Fatalf("first message: %v", err)
		}
		_, err := DecodeMessage(r)
		if err == nil {
			t.Fatal("expected error for truncated message")
		}
		if !isFatalMessageError(err) {
			t.Fatalf("truncated message must be fatal, got %v", err)
		}
	})
}

// countingRWC is an io.ReadWriteCloser that counts Read calls.
type countingRWC struct {
	r     io.Reader
	reads *int
}

func (c countingRWC) Read(p []byte) (int, error) {
	*c.reads++
	return c.r.Read(p)
}

func (countingRWC) Write(p []byte) (int, error) { return len(p), nil }
func (countingRWC) Close() error                { return nil }

// TestGenericTransportReadCount checks that reading a batch of small
// messages needs less than half a read on the underlying connection per
// message on average.
func TestGenericTransportReadCount(t *testing.T) {
	const n = 4000
	stream := encodeSignals(t, n)
	var reads int
	tr := newGenericTransport(countingRWC{r: bytes.NewReader(stream), reads: &reads})
	for i := 0; i < n; i++ {
		msg, err := tr.ReadMessage()
		if err != nil {
			t.Fatalf("message %d: %v", i, err)
		}
		if msg.Body[0].(int64) != int64(i) {
			t.Fatalf("message %d: body %v", i, msg.Body[0])
		}
	}
	if avg := float64(reads) / n; avg > 0.5 {
		t.Fatalf("average reads per message = %v, want <= 0.5 (%d reads for %d messages)", avg, reads, n)
	}
}

// TestGenericTransportAlloc checks the average memory allocated per message
// when decoding a batch of small messages.
func TestGenericTransportAlloc(t *testing.T) {
	const n = 4000
	stream := encodeSignals(t, n)

	// Warm up the reusable buffers.
	tr := newGenericTransport(countingRWC{r: bytes.NewReader(stream), reads: new(int)})
	for i := 0; i < n; i++ {
		if _, err := tr.ReadMessage(); err != nil {
			t.Fatal(err)
		}
	}

	tr = newGenericTransport(countingRWC{r: bytes.NewReader(stream), reads: new(int)})
	runtime.GC()
	var before, after runtime.MemStats
	runtime.ReadMemStats(&before)
	for i := 0; i < n; i++ {
		if _, err := tr.ReadMessage(); err != nil {
			t.Fatal(err)
		}
	}
	runtime.ReadMemStats(&after)
	perMsg := float64(after.TotalAlloc-before.TotalAlloc) / n
	if perMsg > 3072 {
		t.Fatalf("average allocation per message = %.0f bytes, want <= 3072", perMsg)
	}
}

// TestConnBadFrameStopsDelivery checks that once a frame is broken, messages
// before it are delivered, nothing after it is, and the connection is closed
// instead of hanging.
func TestConnBadFrameStopsDelivery(t *testing.T) {
	good := encodeSignals(t, 3)
	one := good[:len(good)/3]
	two := good[:2*len(good)/3]

	cases := map[string][]byte{
		"byte order": append([]byte{0x00}, one...),
		"too long": func() []byte {
			head := make([]byte, 16)
			head[0] = 'l'
			head[1] = byte(TypeSignal)
			head[3] = 1
			binary.LittleEndian.PutUint32(head[4:8], 1<<27)
			binary.LittleEndian.PutUint32(head[8:12], 1)
			return head
		}(),
	}
	for name, badFrame := range cases {
		t.Run(name, func(t *testing.T) {
			server, client := pipeConn(t)
			conn, err := newConn(newGenericTransport(client))
			if err != nil {
				t.Fatal(err)
			}
			sigCh := make(chan *Signal, 8)
			conn.Signal(sigCh)
			go conn.inWorker()

			// one good message, then the broken frame, then more good ones
			go func() {
				for _, chunk := range [][]byte{one, badFrame, two} {
					if _, err := server.Write(chunk); err != nil {
						return
					}
					// give the reader a chance to process chunk by chunk
					time.Sleep(10 * time.Millisecond)
				}
			}()

			// The first signal must be delivered.
			select {
			case s := <-sigCh:
				if s == nil || s.Body[0].(int64) != 0 {
					t.Fatalf("unexpected first signal: %v", s)
				}
			case <-time.After(5 * time.Second):
				t.Fatal("first signal was not delivered")
			}

			// The connection must close promptly and the signal channel must
			// be closed without delivering anything else.
			deadline := time.After(5 * time.Second)
			for {
				select {
				case s, ok := <-sigCh:
					if !ok {
						// channel closed: good. Connection must be down.
						if conn.Connected() {
							t.Fatal("signal channel closed but connection is still up")
						}
						return
					}
					t.Fatalf("unexpected signal after bad frame: %v", s)
				case <-deadline:
					t.Fatal("connection did not close after the broken frame")
				}
			}
		})
	}
}

// TestConnSkipsInvalidMessage checks that a message which fails header
// validation but is framed correctly is skipped, while the connection keeps
// delivering the messages around it.
func TestConnSkipsInvalidMessage(t *testing.T) {
	good := encodeSignals(t, 3)
	third := len(good) / 3
	bad := corruptMember(t, good[third:2*third], "Changed", "Ch nged")
	stream := append(append(append([]byte(nil), good[:third]...), bad...), good[2*third:]...)

	server, client := pipeConn(t)
	conn, err := newConn(newGenericTransport(client))
	if err != nil {
		t.Fatal(err)
	}
	defer conn.Close()
	sigCh := make(chan *Signal, 8)
	conn.Signal(sigCh)
	go conn.inWorker()

	go func() {
		// drip-feed the stream in small chunks
		for len(stream) > 0 {
			n := 17
			if n > len(stream) {
				n = len(stream)
			}
			if _, err := server.Write(stream[:n]); err != nil {
				return
			}
			stream = stream[n:]
			time.Sleep(time.Millisecond)
		}
	}()

	// The invalid message (body 1) must be skipped; bodies 0 and 2 arrive.
	for _, want := range []int64{0, 2} {
		select {
		case s := <-sigCh:
			if s == nil {
				t.Fatal("signal channel closed unexpectedly")
			}
			if got := s.Body[0].(int64); got != want {
				t.Fatalf("got signal body %d, want %d", got, want)
			}
		case <-time.After(5 * time.Second):
			t.Fatalf("signal with body %d was not delivered", want)
		}
	}
	if !conn.Connected() {
		t.Fatal("connection must stay up after a skippable invalid message")
	}
}

// TestDecodeMessageConsumesExactlyOneMessage checks that DecodeMessage
// consumes exactly the bytes of one message, so the caller can continue
// reading the next message from the same reader.
func TestDecodeMessageConsumesExactlyOneMessage(t *testing.T) {
	stream := encodeSignals(t, 2)
	one := stream[:len(stream)/2]
	r := bytes.NewReader(stream)
	msg, err := DecodeMessage(r)
	if err != nil {
		t.Fatal(err)
	}
	if msg.Body[0].(int64) != 0 {
		t.Fatalf("got body %v, want 0", msg.Body[0])
	}
	rest, err := io.ReadAll(r)
	if err != nil {
		t.Fatal(err)
	}
	if !bytes.Equal(rest, stream[len(one):]) {
		t.Fatalf("DecodeMessage consumed %d bytes too many or too few: %d left, want %d",
			len(stream)-len(rest), len(rest), len(stream)-len(one))
	}
}

// TestConnTruncatedStreamCloses checks that when the stream ends in the
// middle of a message, the messages before it are delivered and the
// connection is closed instead of hanging.
func TestConnTruncatedStreamCloses(t *testing.T) {
	good := encodeSignals(t, 2)
	one := good[:len(good)/2]

	server, client := pipeConn(t)
	conn, err := newConn(newGenericTransport(client))
	if err != nil {
		t.Fatal(err)
	}
	sigCh := make(chan *Signal, 8)
	conn.Signal(sigCh)
	go conn.inWorker()

	go func() {
		// one full message, then two thirds of another one, then EOF
		server.Write(one)
		time.Sleep(10 * time.Millisecond)
		server.Write(one[:2*len(one)/3])
		server.Close()
	}()

	select {
	case s := <-sigCh:
		if s == nil || s.Body[0].(int64) != 0 {
			t.Fatalf("unexpected first signal: %v", s)
		}
	case <-time.After(5 * time.Second):
		t.Fatal("first signal was not delivered")
	}

	select {
	case s, ok := <-sigCh:
		if ok {
			t.Fatalf("unexpected signal after truncation: %v", s)
		}
		// channel closed; the connection must be down
		if conn.Connected() {
			t.Fatal("signal channel closed but connection is still up")
		}
	case <-time.After(5 * time.Second):
		t.Fatal("connection did not close after the stream was truncated")
	}
}

// pipeConn returns a connected pair of in-memory connections.
func pipeConn(t *testing.T) (server, client io.ReadWriteCloser) {
	t.Helper()
	a, b := net.Pipe()
	t.Cleanup(func() {
		a.Close()
		b.Close()
	})
	return a, b
}

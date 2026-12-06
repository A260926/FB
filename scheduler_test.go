// Copyright IBM Corp. 2014, 2026
// SPDX-License-Identifier: MPL-2.0

package yamux

import (
	"bytes"
	"encoding/binary"
	"fmt"
	"io"
	"sync"
	"sync/atomic"
	"testing"
	"time"
)

// slowConn throttles writes to simulate a slow connection: each Write is
// split into mtu sized chunks with a fixed delay after each chunk.
type slowConn struct {
	io.ReadWriteCloser
	mtu   int
	delay time.Duration
}

func (c *slowConn) Write(b []byte) (int, error) {
	total := 0
	for total < len(b) {
		n := len(b) - total
		if n > c.mtu {
			n = c.mtu
		}
		m, err := c.ReadWriteCloser.Write(b[total : total+n])
		total += m
		if err != nil {
			return total, err
		}
		if c.delay > 0 {
			time.Sleep(c.delay)
		}
	}
	return total, nil
}

// testConnSlow returns a pair of in-memory connections throttled to
// roughly mtu/delay bytes per second in each direction.
func testConnSlow(t testing.TB, mtu int, delay time.Duration) (io.ReadWriteCloser, io.ReadWriteCloser) {
	client, server := testConnPipe(t)
	return &slowConn{ReadWriteCloser: client, mtu: mtu, delay: delay},
		&slowConn{ReadWriteCloser: server, mtu: mtu, delay: delay}
}

// testConfScheduler returns a config with the send scheduler enabled and
// a generous write timeout, since scheduled frames may legitimately wait
// behind other streams on a slow connection.
func testConfScheduler() *Config {
	conf := testConfNoKeepAlive()
	conf.EnableSendScheduler = true
	conf.ConnectionWriteTimeout = 10 * time.Second
	return conf
}

// schedPatternFill fills buf with a stream of 64-bit big endian counters
// starting from seq, returning the next sequence value.
func schedPatternFill(buf []byte, seq uint64) uint64 {
	for i := 0; i < len(buf); i += 8 {
		binary.BigEndian.PutUint64(buf[i:], seq)
		seq++
	}
	return seq
}

// schedPatternVerify checks n bytes of buf against the expected counter
// stream starting from seq, returning the next sequence value.
func schedPatternVerify(buf []byte, n int, seq uint64) (uint64, error) {
	if n%8 != 0 {
		return seq, fmt.Errorf("unaligned read: %d", n)
	}
	for i := 0; i < n; i += 8 {
		if got := binary.BigEndian.Uint64(buf[i:]); got != seq {
			return seq, fmt.Errorf("word %d out of order: got %d", seq, got)
		}
		seq++
	}
	return seq, nil
}

// schedSender continuously writes the counter pattern to the stream until
// done is closed or a write fails.
func schedSender(done <-chan struct{}, stream *Stream, size int, wg *sync.WaitGroup) {
	defer wg.Done()
	buf := make([]byte, size)
	var seq uint64
	for {
		select {
		case <-done:
			return
		default:
		}
		seq = schedPatternFill(buf, seq)
		if _, err := stream.Write(buf); err != nil {
			return
		}
	}
}

// schedReceiver verifies the counter pattern from the stream and counts
// the received bytes in counts[idx].
func schedReceiver(t *testing.T, stream *Stream, counts []int64, idx int, wg *sync.WaitGroup) {
	defer wg.Done()
	buf := make([]byte, 32*1024)
	var seq uint64
	for {
		n, err := io.ReadFull(stream, buf)
		if n > 0 {
			var verr error
			seq, verr = schedPatternVerify(buf, n, seq)
			if verr != nil {
				t.Errorf("stream %d: %v", idx, verr)
				return
			}
			atomic.AddInt64(&counts[idx], int64(n))
		}
		if err != nil {
			return
		}
	}
}

// TestSendScheduler_WeightedFairness runs two bulk streams over a slow
// connection and verifies that the long term share of transferred bytes
// tracks the configured weights.
func TestSendScheduler_WeightedFairness(t *testing.T) {
	run := func(t *testing.T, weightA, weightB uint32, setWeights bool, minRatio, maxRatio float64) {
		clientConn, serverConn := testConnSlow(t, 2048, time.Millisecond)
		conf := testConfScheduler()
		conf.SchedulerMaxFrameSize = 8 * 1024
		conf.MaxStreamWindowSize = 512 * 1024
		client, server := testClientServerConfig(t, clientConn, serverConn, conf, conf.Clone())

		streamA, err := client.OpenStream()
		if err != nil {
			t.Fatalf("err: %v", err)
		}
		streamB, err := client.OpenStream()
		if err != nil {
			t.Fatalf("err: %v", err)
		}
		if setWeights {
			streamA.SetSendWeight(weightA)
			streamB.SetSendWeight(weightB)
		}
		serverA, err := server.AcceptStream()
		if err != nil {
			t.Fatalf("err: %v", err)
		}
		serverB, err := server.AcceptStream()
		if err != nil {
			t.Fatalf("err: %v", err)
		}

		done := make(chan struct{})
		var sendWg sync.WaitGroup
		sendWg.Add(2)
		go schedSender(done, streamA, 512*1024, &sendWg)
		go schedSender(done, streamB, 512*1024, &sendWg)

		counts := make([]int64, 2)
		var recvWg sync.WaitGroup
		recvWg.Add(2)
		go schedReceiver(t, serverA, counts, 0, &recvWg)
		go schedReceiver(t, serverB, counts, 1, &recvWg)

		// Run until the B stream has moved enough bytes for the long
		// term share to be meaningful.
		target := int64(3 * 1024 * 1024)
		deadline := time.Now().Add(60 * time.Second)
		for atomic.LoadInt64(&counts[1]) < target {
			if time.Now().After(deadline) {
				t.Fatalf("transfer too slow: A=%d B=%d",
					atomic.LoadInt64(&counts[0]), atomic.LoadInt64(&counts[1]))
			}
			time.Sleep(10 * time.Millisecond)
		}

		// Shut everything down and wait for all goroutines to exit.
		close(done)
		_ = client.Close()
		sendWg.Wait()
		recvWg.Wait()

		a := atomic.LoadInt64(&counts[0])
		b := atomic.LoadInt64(&counts[1])
		if a == 0 || b == 0 {
			t.Fatalf("stream starved: A=%d B=%d", a, b)
		}
		ratio := float64(b) / float64(a)
		t.Logf("weights %d:%d -> bytes A=%d B=%d ratio %.2f", weightA, weightB, a, b, ratio)
		if ratio < minRatio || ratio > maxRatio {
			t.Fatalf("byte share ratio %.2f outside [%v, %v]", ratio, minRatio, maxRatio)
		}
	}

	t.Run("weights 1 and 3", func(t *testing.T) {
		run(t, 1, 3, true, 2.5, 3.5)
	})
	t.Run("default weights are equal", func(t *testing.T) {
		run(t, 1, 1, false, 0.75, 1.33)
	})
}

// TestSendScheduler_InteractiveAndPing verifies that a small interactive
// stream and session pings see bounded wait while a bulk stream keeps the
// connection busy.
func TestSendScheduler_InteractiveAndPing(t *testing.T) {
	clientConn, serverConn := testConnSlow(t, 1024, 4*time.Millisecond)
	conf := testConfScheduler()
	conf.SchedulerMaxFrameSize = 8 * 1024
	conf.MaxStreamWindowSize = 1024 * 1024
	client, server := testClientServerConfig(t, clientConn, serverConn, conf, conf.Clone())

	// A bulk stream saturating the link with large queued writes. It is
	// not closed gracefully: a graceful close would have to wait for its
	// queued data to flush at the throttled rate.
	heavy, err := client.OpenStream()
	if err != nil {
		t.Fatalf("err: %v", err)
	}
	serverHeavy, err := server.AcceptStream()
	if err != nil {
		t.Fatalf("err: %v", err)
	}

	stop := make(chan struct{})
	defer close(stop)
	go func() {
		buf := make([]byte, 1024*1024)
		for {
			select {
			case <-stop:
				return
			default:
			}
			if _, err := heavy.Write(buf); err != nil {
				return
			}
		}
	}()
	go func() { _, _ = io.Copy(io.Discard, serverHeavy) }()

	// Let the bulk flow establish a deep queue.
	time.Sleep(300 * time.Millisecond)

	// An interactive stream must not wait behind the bulk queue.
	interactive, err := client.OpenStream()
	if err != nil {
		t.Fatalf("err: %v", err)
	}
	defer func() { _ = interactive.Close() }()
	serverInteractive, err := server.AcceptStream()
	if err != nil {
		t.Fatalf("err: %v", err)
	}
	defer func() { _ = serverInteractive.Close() }()

	msg := []byte("interactive request")
	received := make(chan error, 1)
	go func() {
		buf := make([]byte, len(msg))
		_, err := io.ReadFull(serverInteractive, buf)
		if err == nil && !bytes.Equal(buf, msg) {
			err = fmt.Errorf("got %q", buf)
		}
		received <- err
	}()

	start := time.Now()
	if _, err := interactive.Write(msg); err != nil {
		t.Fatalf("err: %v", err)
	}
	select {
	case err := <-received:
		if err != nil {
			t.Fatalf("err: %v", err)
		}
	case <-time.After(5 * time.Second):
		t.Fatal("interactive stream starved by bulk stream")
	}
	if latency := time.Since(start); latency > time.Second {
		t.Fatalf("interactive latency too high: %v", latency)
	}
	t.Logf("interactive latency: %v", time.Since(start))

	// A ping must bypass the queued bulk data as well.
	start = time.Now()
	if _, err := client.Ping(); err != nil {
		t.Fatalf("err: %v", err)
	}
	if rtt := time.Since(start); rtt > time.Second {
		t.Fatalf("ping RTT too high: %v", rtt)
	}
	t.Logf("ping RTT: %v", time.Since(start))
}

// TestSendScheduler_WindowExhausted verifies that a stream whose send
// window is fully exhausted does not hold a scheduling round: other
// streams keep flowing, and the starved stream resumes once the window
// reopens.
func TestSendScheduler_WindowExhausted(t *testing.T) {
	clientConn, serverConn := testConnSlow(t, 2048, time.Millisecond)
	conf := testConfScheduler()
	conf.SchedulerMaxFrameSize = 8 * 1024
	client, server := testClientServerConfig(t, clientConn, serverConn, conf, conf.Clone())

	streamA, err := client.OpenStream()
	if err != nil {
		t.Fatalf("err: %v", err)
	}
	defer func() { _ = streamA.Close() }()
	streamB, err := client.OpenStream()
	if err != nil {
		t.Fatalf("err: %v", err)
	}
	defer func() { _ = streamB.Close() }()
	serverA, err := server.AcceptStream()
	if err != nil {
		t.Fatalf("err: %v", err)
	}
	defer func() { _ = serverA.Close() }()
	serverB, err := server.AcceptStream()
	if err != nil {
		t.Fatalf("err: %v", err)
	}
	defer func() { _ = serverB.Close() }()

	// Stream A writes twice the window; nobody reads from it, so it
	// blocks once the window is exhausted.
	window := int(client.config.MaxStreamWindowSize)
	aDone := make(chan error, 1)
	go func() {
		_, err := streamA.Write(make([]byte, 2*window))
		aDone <- err
	}()

	// Wait for the window to fully drain.
	deadline := time.Now().Add(10 * time.Second)
	for atomic.LoadUint32(&streamA.sendWindow) != 0 {
		if time.Now().After(deadline) {
			t.Fatal("stream A window never exhausted")
		}
		time.Sleep(5 * time.Millisecond)
	}

	// Stream B must still get its data through promptly.
	bData := make([]byte, 16*1024)
	schedPatternFill(bData, 0)
	if _, err := streamB.Write(bData); err != nil {
		t.Fatalf("err: %v", err)
	}
	readBuf := make([]byte, len(bData))
	if err := serverB.SetReadDeadline(time.Now().Add(5 * time.Second)); err != nil {
		t.Fatalf("err: %v", err)
	}
	if _, err := io.ReadFull(serverB, readBuf); err != nil {
		t.Fatalf("stream B starved by window-exhausted stream A: %v", err)
	}
	if !bytes.Equal(readBuf, bData) {
		t.Fatal("stream B data corrupted")
	}

	// Stream A must still be blocked on its exhausted window.
	select {
	case err := <-aDone:
		t.Fatalf("stream A write finished while window exhausted: %v", err)
	default:
	}

	// Drain stream A; the blocked write completes and no bytes are lost.
	copyDone := make(chan int64, 1)
	go func() {
		n, _ := io.CopyN(io.Discard, serverA, int64(2*window))
		copyDone <- n
	}()
	select {
	case err := <-aDone:
		if err != nil {
			t.Fatalf("stream A write failed: %v", err)
		}
	case <-time.After(10 * time.Second):
		t.Fatal("stream A write did not complete after window reopened")
	}
	select {
	case n := <-copyDone:
		if n != int64(2*window) {
			t.Fatalf("stream A lost bytes: got %d want %d", n, 2*window)
		}
	case <-time.After(10 * time.Second):
		t.Fatal("stream A drain incomplete")
	}
}

// TestSendScheduler_StreamResetReleasesWriter verifies that resetting a
// stream with data queued in the scheduler releases its blocked writer,
// while a concurrent stream keeps flowing without losing bytes.
func TestSendScheduler_StreamResetReleasesWriter(t *testing.T) {
	clientConn, serverConn := testConnSlow(t, 2048, time.Millisecond)
	conf := testConfScheduler()
	conf.SchedulerMaxFrameSize = 8 * 1024
	serverConf := conf.Clone()
	serverConf.StreamCloseTimeout = 100 * time.Millisecond
	client, server := testClientServerConfig(t, clientConn, serverConn, conf, serverConf)

	streamA, err := client.OpenStream()
	if err != nil {
		t.Fatalf("err: %v", err)
	}
	streamB, err := client.OpenStream()
	if err != nil {
		t.Fatalf("err: %v", err)
	}
	defer func() { _ = streamB.Close() }()
	serverA, err := server.AcceptStream()
	if err != nil {
		t.Fatalf("err: %v", err)
	}
	serverB, err := server.AcceptStream()
	if err != nil {
		t.Fatalf("err: %v", err)
	}
	defer func() { _ = serverB.Close() }()

	// Stream A floods forever.
	aErr := make(chan error, 1)
	go func() {
		buf := make([]byte, 256*1024)
		for {
			if _, err := streamA.Write(buf); err != nil {
				aErr <- err
				return
			}
		}
	}()

	// Stream B sends the counter pattern forever; the receiver verifies
	// that no byte is lost or reordered for the whole test.
	stopB := make(chan struct{})
	var bWg sync.WaitGroup
	bWg.Add(1)
	go schedSender(stopB, streamB, 4*1024, &bWg)
	bCounts := make([]int64, 1)
	bWg.Add(1)
	go schedReceiver(t, serverB, bCounts, 0, &bWg)

	// The server reads a little from A and then closes its side. The
	// client never closes back, so after StreamCloseTimeout the server
	// resets the stream.
	if _, err := io.CopyN(io.Discard, serverA, 64*1024); err != nil {
		t.Fatalf("err: %v", err)
	}
	if err := serverA.Close(); err != nil {
		t.Fatalf("err: %v", err)
	}

	// The reset must release A's blocked writer.
	select {
	case err := <-aErr:
		if err != ErrConnectionReset {
			t.Fatalf("expected ErrConnectionReset, got %v", err)
		}
	case <-time.After(10 * time.Second):
		t.Fatal("stream A writer not released by reset")
	}

	// Stream B must still be healthy after A was cancelled.
	if atomic.LoadInt64(&bCounts[0]) == 0 {
		t.Fatal("stream B made no progress while A was flooding")
	}
	close(stopB)
	_ = client.Close()
	bWg.Wait()
}

// TestSendScheduler_SessionCloseReleasesWriters verifies that closing the
// session with data queued in the scheduler releases all blocked writers
// and lets the goroutines exit.
func TestSendScheduler_SessionCloseReleasesWriters(t *testing.T) {
	clientConn, serverConn := testConnSlow(t, 2048, time.Millisecond)
	conf := testConfScheduler()
	client, server := testClientServerConfig(t, clientConn, serverConn, conf, conf.Clone())

	var wg sync.WaitGroup
	errs := make(chan error, 2)
	for i := 0; i < 2; i++ {
		stream, err := client.OpenStream()
		if err != nil {
			t.Fatalf("err: %v", err)
		}
		serverStream, err := server.AcceptStream()
		if err != nil {
			t.Fatalf("err: %v", err)
		}
		defer func() { _ = serverStream.Close() }()
		go func() { _, _ = io.Copy(io.Discard, serverStream) }()

		wg.Add(1)
		go func() {
			defer wg.Done()
			buf := make([]byte, 256*1024)
			for {
				if _, err := stream.Write(buf); err != nil {
					errs <- err
					return
				}
			}
		}()
	}

	// Let the scheduler backlog build up, then close the session.
	time.Sleep(200 * time.Millisecond)
	if err := client.Close(); err != nil {
		t.Fatalf("err: %v", err)
	}

	wait := make(chan struct{})
	go func() {
		wg.Wait()
		close(wait)
	}()
	select {
	case <-wait:
	case <-time.After(5 * time.Second):
		t.Fatal("writers not released by session close")
	}
	for i := 0; i < 2; i++ {
		if err := <-errs; err == nil {
			t.Fatal("expected writers to fail after session close")
		}
	}

	// The server session must observe the closed connection too.
	deadline := time.Now().Add(5 * time.Second)
	for !server.IsClosed() {
		if time.Now().After(deadline) {
			t.Fatal("server session did not close")
		}
		time.Sleep(5 * time.Millisecond)
	}
}

// TestSendScheduler_CloseAfterWrite verifies that a stream's FIN cannot
// overtake data that was accepted before it: the peer must observe all
// bytes and only then the close.
func TestSendScheduler_CloseAfterWrite(t *testing.T) {
	clientConn, serverConn := testConnSlow(t, 2048, time.Millisecond)
	conf := testConfScheduler()
	conf.SchedulerMaxFrameSize = 8 * 1024
	client, server := testClientServerConfig(t, clientConn, serverConn, conf, conf.Clone())

	stream, err := client.OpenStream()
	if err != nil {
		t.Fatalf("err: %v", err)
	}
	serverStream, err := server.AcceptStream()
	if err != nil {
		t.Fatalf("err: %v", err)
	}
	defer func() { _ = serverStream.Close() }()

	data := make([]byte, 256*1024)
	schedPatternFill(data, 0)

	writeDone := make(chan struct{})
	go func() {
		defer close(writeDone)
		_, _ = stream.Write(data)
	}()

	// Close while most of the data is still queued in the scheduler.
	time.Sleep(20 * time.Millisecond)
	if err := stream.Close(); err != nil {
		t.Fatalf("err: %v", err)
	}

	// The server must receive every byte, in order, and then EOF.
	if err := serverStream.SetReadDeadline(time.Now().Add(10 * time.Second)); err != nil {
		t.Fatalf("err: %v", err)
	}
	got := make([]byte, len(data))
	if _, err := io.ReadFull(serverStream, got); err != nil {
		t.Fatalf("err: %v", err)
	}
	if !bytes.Equal(got, data) {
		t.Fatal("data corrupted or reordered")
	}
	if _, err := serverStream.Read(make([]byte, 1)); err != io.EOF {
		t.Fatalf("expected EOF after data, got %v", err)
	}
	<-writeDone
}

// TestSendScheduler_InteropPlainPeer verifies that a session with the
// send scheduler enabled interoperates with a peer running the stock
// configuration: the wire format is unchanged.
func TestSendScheduler_InteropPlainPeer(t *testing.T) {
	clientConn, serverConn := testConnPipe(t)
	clientConf := testConfScheduler()
	serverConf := testConfNoKeepAlive()
	client, server := testClientServerConfig(t, clientConn, serverConn, clientConf, serverConf)

	clientStream, err := client.OpenStream()
	if err != nil {
		t.Fatalf("err: %v", err)
	}
	defer func() { _ = clientStream.Close() }()
	serverStream, err := server.AcceptStream()
	if err != nil {
		t.Fatalf("err: %v", err)
	}
	defer func() { _ = serverStream.Close() }()

	const size = 512 * 1024
	errCh := make(chan error, 2)

	// Scheduled client to unscheduled server.
	go func() {
		buf := make([]byte, size)
		schedPatternFill(buf, 0)
		_, err := clientStream.Write(buf)
		errCh <- err
	}()
	// Unscheduled server to scheduled client.
	go func() {
		buf := make([]byte, size)
		schedPatternFill(buf, 1<<40)
		_, err := serverStream.Write(buf)
		errCh <- err
	}()

	got := make([]byte, size)
	if _, err := io.ReadFull(serverStream, got); err != nil {
		t.Fatalf("err: %v", err)
	}
	want := make([]byte, size)
	schedPatternFill(want, 0)
	if !bytes.Equal(got, want) {
		t.Fatal("client to server data corrupted")
	}

	got = make([]byte, size)
	if _, err := io.ReadFull(clientStream, got); err != nil {
		t.Fatalf("err: %v", err)
	}
	want = make([]byte, size)
	schedPatternFill(want, 1<<40)
	if !bytes.Equal(got, want) {
		t.Fatal("server to client data corrupted")
	}

	for i := 0; i < 2; i++ {
		if err := <-errCh; err != nil {
			t.Fatalf("err: %v", err)
		}
	}
}

// TestSendScheduler_WriteTimeoutDetachesBuffer verifies that when a write
// times out while its frame is queued in the scheduler, the queued data
// no longer references the caller's buffer: the original bytes are still
// delivered even if the caller reuses the buffer.
func TestSendScheduler_WriteTimeoutDetachesBuffer(t *testing.T) {
	conf := testConfScheduler()
	conf.ConnectionWriteTimeout = 250 * time.Millisecond

	clientConn, serverConn := testConnPipe(t)
	client, server := testClientServerConfig(t, clientConn, serverConn, conf, conf.Clone())

	stream, err := client.OpenStream()
	if err != nil {
		t.Fatalf("err: %v", err)
	}
	defer func() { _ = stream.Close() }()
	serverStream, err := server.AcceptStream()
	if err != nil {
		t.Fatalf("err: %v", err)
	}
	defer func() { _ = serverStream.Close() }()

	// Block outbound writes so the frame sits in the scheduler.
	conn := clientConn.(*pipeConn)
	conn.writeBlocker.Lock()

	buf := []byte("hello")
	n, err := stream.Write(buf)
	if err != ErrConnectionWriteTimeout {
		t.Fatalf("expected ErrConnectionWriteTimeout, got %v", err)
	}
	if n != 0 {
		t.Fatalf("lied about writes: %d", n)
	}

	// The caller reuses the buffer; the queued frame must be unaffected.
	copy(buf, "world")
	conn.writeBlocker.Unlock()

	got := make([]byte, 5)
	if err := serverStream.SetReadDeadline(time.Now().Add(5 * time.Second)); err != nil {
		t.Fatalf("err: %v", err)
	}
	if _, err := io.ReadFull(serverStream, got); err != nil {
		t.Fatalf("err: %v", err)
	}
	if string(got) != "hello" {
		t.Fatalf("queued frame referenced reused buffer: got %q", got)
	}
}

func TestStream_SetSendWeight(t *testing.T) {
	clientConn, serverConn := testConnPipe(t)
	client, _ := testClientServerConfig(t, clientConn, serverConn, testConf(), testConf())

	stream, err := client.OpenStream()
	if err != nil {
		t.Fatalf("err: %v", err)
	}
	defer func() { _ = stream.Close() }()

	if got := stream.SendWeight(); got != 1 {
		t.Fatalf("default weight: got %d want 1", got)
	}
	stream.SetSendWeight(7)
	if got := stream.SendWeight(); got != 7 {
		t.Fatalf("got %d want 7", got)
	}
	stream.SetSendWeight(0)
	if got := stream.SendWeight(); got != 1 {
		t.Fatalf("zero weight should clamp to 1, got %d", got)
	}
}

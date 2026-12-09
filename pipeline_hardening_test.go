package redcon

import (
	"bytes"
	"fmt"
	"io"
	"net"
	"os"
	"runtime"
	"strings"
	"sync"
	"testing"
	"time"
)

// hardeningChunkReader hands out the underlying bytes in reads of at most n
// bytes, the way a socket delivers a stream in segments.
type hardeningChunkReader struct {
	b   []byte
	n   int
	pos int
}

func (r *hardeningChunkReader) Read(p []byte) (int, error) {
	if r.pos >= len(r.b) {
		return 0, io.EOF
	}
	n := r.n
	if n > len(p) {
		n = len(p)
	}
	if rem := len(r.b) - r.pos; n > rem {
		n = rem
	}
	copy(p, r.b[r.pos:r.pos+n])
	r.pos += n
	return n, nil
}

// hardeningEchoPipeline builds n legal ECHO commands whose payloads are the
// zero-padded sequence index, so replies can be ordered and counted.
func hardeningEchoPipeline(n int) []byte {
	var b []byte
	for i := 0; i < n; i++ {
		seq := fmt.Sprintf("%06d", i)
		b = append(b, fmt.Sprintf("*2\r\n$4\r\nECHO\r\n$6\r\n%s\r\n", seq)...)
	}
	return b
}

var hardeningBadPayloads = []struct {
	name string
	data []byte
	want string // suffix of errProtocol.Error() after "Protocol error: "
}{
	{"invalid bulk length (letter)", []byte("*3\r\n$3\r\nSET\r\n$9\r\nlast:seen\r\n$1o\r\n1765290000\r\n"), "invalid bulk length"},
	{"invalid multibulk length (letter)", []byte("*a\r\n$1\r\nA\r\n"), "invalid multibulk length"},
	{"multibulk missing CR", []byte("*2\n$1\r\nA\r\n$1\r\nB\r\n"), "invalid multibulk length"},
	{"expected dollar", []byte("*2\r\n:1\r\n$1\r\nA\r\n"), "expected '$', got ':'"},
	{"negative bulk length", []byte("*1\r\n$-1\r\n"), "invalid bulk length"},
	{"bad bulk terminator", []byte("*1\r\n$3\r\nABX\n\n"), "invalid bulk length"},
	{"unbalanced telnet quotes", []byte("SET \"abc\r\n"), "unbalanced quotes in request"},
}

func hardeningReplayCount(t *testing.T, data []byte, readSize int) (int, error) {
	t.Helper()
	rd := NewReader(&hardeningChunkReader{b: data, n: readSize})
	total := 0
	for {
		batch, err := rd.ReadCommands()
		total += len(batch)
		if err != nil {
			return total, err
		}
	}
}

// TestHardeningCaptureReplayDeterminism replays the recorded client session at
// every socket segmentation and requires the same result: all 420 legal
// commands before the malformed bulk are delivered, followed by the original
// protocol error.
func TestHardeningCaptureReplayDeterminism(t *testing.T) {
	data, err := os.ReadFile("testdata/captures/client_session.resp")
	if err != nil {
		t.Fatal(err)
	}
	const prefixCount = 420
	for _, n := range []int{len(data), 1460, 512, 7, 1} {
		count, err := hardeningReplayCount(t, data, n)
		if count != prefixCount {
			t.Fatalf("read size %d: delivered %d commands, want %d", n, count, prefixCount)
		}
		if err == nil || err.Error() != "Protocol error: invalid bulk length" {
			t.Fatalf("read size %d: err=%v, want %q", n, err, "Protocol error: invalid bulk length")
		}
	}
}

// TestHardeningErrorPrefixIndependentOfChunking covers every protocol error
// class with a long legal prefix and many segment sizes.
func TestHardeningErrorPrefixIndependentOfChunking(t *testing.T) {
	prefix := hardeningEchoPipeline(420)
	for _, bc := range hardeningBadPayloads {
		data := append(append([]byte{}, prefix...), bc.data...)
		for _, sz := range []int{len(data), 4096, 512, 137, 7, 3, 1} {
			count, err := hardeningReplayCount(t, data, sz)
			if count != 420 {
				t.Fatalf("%s size %d: delivered %d, want 420", bc.name, sz, count)
			}
			if err == nil || !strings.HasSuffix(err.Error(), bc.want) {
				t.Fatalf("%s size %d: err=%v, want suffix %q", bc.name, sz, err, bc.want)
			}
		}
	}
}

// TestHardeningReadCommandDeliversPrefixFirst checks the one-command-at-a-time
// API surfaces every prefix command before the terminal error.
func TestHardeningReadCommandDeliversPrefixFirst(t *testing.T) {
	data := append(hardeningEchoPipeline(5), hardeningBadPayloads[0].data...)
	rd := NewReader(&hardeningChunkReader{b: data, n: 1})
	got := 0
	var err error
	for {
		_, err = rd.ReadCommand()
		if err != nil {
			break
		}
		got++
	}
	if got != 5 {
		t.Fatalf("ReadCommand delivered %d prefix commands, want 5", got)
	}
	if err == nil || err.Error() != "Protocol error: invalid bulk length" {
		t.Fatalf("terminal err=%v", err)
	}
}

// hardeningPipeServer drives the real connection handle loop over an
// in-memory net.Pipe pair (no TCP port is bound). It returns the bytes the
// client received and the error delivered to the server's closed callback.
func hardeningPipeServer(t *testing.T, data []byte, writeChunk int) (string, error) {
	t.Helper()
	cli, srv := net.Pipe()
	defer cli.Close()

	var mu sync.Mutex
	var closedErr error
	handler := func(c Conn, cmd Command) {
		// Echo the sequence payload so reply order is observable.
		if len(cmd.Args) == 2 {
			c.WriteBulk(cmd.Args[1])
		} else {
			c.WriteString("OK")
		}
	}
	s := NewServerNetwork("tcp", "pipe", handler, nil, func(c Conn, err error) {
		mu.Lock()
		closedErr = err
		mu.Unlock()
	})
	c := &conn{conn: srv, addr: "pipe", wr: NewWriter(srv), rd: NewReader(srv)}
	go handle(s, c)

	go func() {
		for i := 0; i < len(data); i += writeChunk {
			end := i + writeChunk
			if end > len(data) {
				end = len(data)
			}
			if _, err := cli.Write(data[i:end]); err != nil {
				return
			}
		}
	}()

	resp, _ := io.ReadAll(cli)
	deadline := time.Now().Add(2 * time.Second)
	for time.Now().Before(deadline) {
		mu.Lock()
		e := closedErr
		mu.Unlock()
		if e != nil {
			break
		}
		time.Sleep(time.Millisecond)
	}
	mu.Lock()
	defer mu.Unlock()
	return string(resp), closedErr
}

// TestHardeningServerWireOrder verifies end to end that the handler executes
// every legal prefix command, that all of their replies reach the client
// before the protocol error line, and that the connection is then closed with
// the original protocol error.
func TestHardeningServerWireOrder(t *testing.T) {
	prefix := hardeningEchoPipeline(420)
	for _, bc := range hardeningBadPayloads {
		data := append(append([]byte{}, prefix...), bc.data...)
		for _, sz := range []int{len(data), 4096, 137, 1} {
			resp, closedErr := hardeningPipeServer(t, data, sz)
			wantLine := "-ERR Protocol error: " + bc.want + "\r\n"
			if !strings.HasSuffix(resp, wantLine) {
				tail := resp
				if len(tail) > 160 {
					tail = tail[len(tail)-160:]
				}
				t.Fatalf("%s chunk %d: response does not end with %q; tail=%q",
					bc.name, sz, wantLine, tail)
			}
			if n := bytes.Count([]byte(resp), []byte("$6\r\n")); n != 420 {
				t.Fatalf("%s chunk %d: got %d echo replies, want 420", bc.name, sz, n)
			}
			errIdx := strings.LastIndex(resp, wantLine)
			lastEcho := strings.LastIndex(resp, "000419\r\n")
			if lastEcho < 0 || lastEcho > errIdx {
				t.Fatalf("%s chunk %d: last echo (idx %d) is not before error (idx %d)",
					bc.name, sz, lastEcho, errIdx)
			}
			if closedErr == nil || !strings.HasSuffix(closedErr.Error(), bc.want) {
				t.Fatalf("%s chunk %d: closed callback err=%v", bc.name, sz, closedErr)
			}
		}
	}
}

// TestHardeningReaderMemoryBounded replays the long pipelined session from the
// capture (the bad command removed) and requires the reader's retained heap to
// stay within the 256 KiB per-connection budget.
func TestHardeningReaderMemoryBounded(t *testing.T) {
	data, err := os.ReadFile("testdata/captures/client_session.resp")
	if err != nil {
		t.Fatal(err)
	}
	good := data[:bytes.Index(data, []byte("$1o\r\n"))]
	good = good[:bytes.LastIndex(good, []byte("*3\r\n"))]
	var long []byte
	for len(long) < 8<<20 {
		long = append(long, good...)
	}

	rd := NewReader(&hardeningChunkReader{b: long, n: 4096})
	runtime.GC()
	var ms runtime.MemStats
	runtime.ReadMemStats(&ms)
	before := ms.HeapAlloc
	cmds := 0
	for {
		got, err := rd.ReadCommands()
		cmds += len(got)
		if err != nil {
			break
		}
	}
	runtime.GC()
	runtime.GC()
	runtime.ReadMemStats(&ms)
	deltaKiB := int64(ms.HeapAlloc-before) / 1024
	t.Logf("long session: %d commands, reader cap=%d, retained heap delta=%d KiB",
		cmds, cap(rd.buf), deltaKiB)
	if cap(rd.buf) > maxBufferCap {
		t.Fatalf("read buffer cap=%d exceeds %d", cap(rd.buf), maxBufferCap)
	}
	if deltaKiB > 256 {
		t.Fatalf("retained heap delta=%d KiB exceeds 256 KiB", deltaKiB)
	}
}

// TestHardeningLargeCommandReleasesBuffer sends a 4 MiB command amid a steady
// pipeline and requires the reader buffer to shrink back to the small size
// after the command is consumed.
func TestHardeningLargeCommandReleasesBuffer(t *testing.T) {
	var stream []byte
	for i := 0; i < 2000; i++ {
		stream = append(stream, []byte("*2\r\n$4\r\nPING\r\n$1\r\nx\r\n")...)
	}
	big := bytes.Repeat([]byte{'v'}, 4<<20)
	stream = AppendArray(stream, 3)
	stream = AppendBulk(stream, []byte("SET"))
	stream = AppendBulk(stream, []byte("big"))
	stream = AppendBulk(stream, big)
	for i := 0; i < 2000; i++ {
		stream = append(stream, []byte("*2\r\n$4\r\nPING\r\n$1\r\nx\r\n")...)
	}

	rd := NewReader(&hardeningChunkReader{b: stream, n: 4096})
	runtime.GC()
	var ms runtime.MemStats
	runtime.ReadMemStats(&ms)
	before := ms.HeapAlloc
	cmds := 0
	for {
		got, err := rd.ReadCommands()
		cmds += len(got)
		if err != nil {
			break
		}
	}
	runtime.GC()
	runtime.GC()
	runtime.ReadMemStats(&ms)
	deltaKiB := int64(ms.HeapAlloc-before) / 1024
	t.Logf("large-command session: %d commands, reader cap=%d, retained heap delta=%d KiB",
		cmds, cap(rd.buf), deltaKiB)
	if cap(rd.buf) > maxBufferCap {
		t.Fatalf("read buffer cap=%d still oversized after large command", cap(rd.buf))
	}
	if deltaKiB > 256 {
		t.Fatalf("retained heap delta=%d KiB exceeds 256 KiB after large command", deltaKiB)
	}
}

// TestHardeningAllocationBudget checks the cumulative allocation rate on a
// byte-rich pipelined cache workload: no more than 2 allocated bytes per
// received byte.
func TestHardeningAllocationBudget(t *testing.T) {
	val := bytes.Repeat([]byte("v"), 256)
	var stream []byte
	for i := 0; i < 100000; i++ {
		stream = AppendArray(stream, 3)
		stream = AppendBulk(stream, []byte("SET"))
		stream = AppendBulk(stream, []byte("key"))
		stream = AppendBulk(stream, val)
	}

	runtime.GC()
	var m0, m1 runtime.MemStats
	runtime.ReadMemStats(&m0)
	rd := NewReader(&hardeningChunkReader{b: stream, n: 4096})
	cmds := 0
	for {
		got, err := rd.ReadCommands()
		cmds += len(got)
		if err != nil {
			break
		}
	}
	runtime.ReadMemStats(&m1)
	allocated := m1.TotalAlloc - m0.TotalAlloc
	ratio := float64(allocated) / float64(len(stream))
	t.Logf("SET256 pipeline: %d bytes, %d commands, alloc ratio %.2f B/B", len(stream), cmds, ratio)
	if ratio > 2 {
		t.Fatalf("allocation rate %.2f B/B exceeds the 2 B/B budget", ratio)
	}
}
